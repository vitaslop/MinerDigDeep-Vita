// Port of decomp Granite/LiftModel.cs and the collider part of LiftObject.OnPresentationUpdate.
#include "physics_lift.h"
#include "physics_sim.h"
#include "world.h"

namespace mdd {
namespace phys {

const float LiftModel::MoveSpeed = 8.0f;

void LiftModel::OnCellBecomingSolid(int x, int y) {
    if (state.bottomCellLoc.x == x && state.bottomCellLoc.y == y && state.bottomCellLoc.y < state.topCellLoc.y)
        state.bottomCellLoc.y++;
}

bool LiftModel::ContainsCell(int x, int y) const {
    if (x == state.topCellLoc.x && y <= state.topCellLoc.y) return y >= state.bottomCellLoc.y;
    return false;
}

void LiftModel::Update(PhysicsSim& sim, float deltaTime) {
    World& w = *sim.world;
    LiftState& st = state;
    digTime += deltaTime;
    while (digTime >= 2.0f / 3.0f) {
        digTime -= 2.0f / 3.0f;
        if (st.topCellLoc.y - st.bottomCellLoc.y >= st.maxLength) continue;
        int cx = st.bottomCellLoc.x, cy = st.bottomCellLoc.y - 1;
        if (g_rules.LiftsDigUnderRocks)
            while (w.CalculateTileAtCell(cx, cy) == TILE_ROCK) cy--;
        uint8_t tt = w.CalculateTileAtCell(cx, cy);
        if (tt != TILE_BARRIER_1 && tt != TILE_BARRIER_2 && tt != TILE_BLUEPRINT_1 && tt != TILE_BLUEPRINT_2 &&
            tt != TILE_RESOURCE) {
            TileData dug;
            if (sim.DigCell(cx, cy, 1, 1.5f, false, 0, &dug) == DIG_NOTHING && dug.type == TILE_EMPTY) TryToExtend(w);
        }
    }
    if (st.hasSeekPlatformDepth) {
        float num = mf_abs(st.seekPlatformDepth - st.platformDepth);
        if (num < 0.01f) {
            platformVelocity = 0.0f;
            st.platformDepth = st.seekPlatformDepth;
            st.hasSeekPlatformDepth = false;
        } else {
            float num2 = 12.0f * seekSpeedScale;
            num2 *= (num < 1.0f) ? num : 1.0f;
            platformVelocity = (st.seekPlatformDepth < st.platformDepth) ? num2 : -num2;
        }
    }
    if (platformVelocity != 0.0f) {
        st.platformDepth -= platformVelocity * deltaTime;
        float num3 = mf_clamp(st.platformDepth, 1.0f, (float)(st.topCellLoc.y - st.bottomCellLoc.y + 1));
        if (num3 != st.platformDepth) {
            platformVelocity = 0.0f;
            st.platformDepth = num3;
        }
    }
}

void LiftModel::RaiseLiftPlatform() {
    SeekPosition(v2((float)state.topCellLoc.x, (float)state.topCellLoc.y + 1.0f), 1.0f, true);
}

void LiftModel::SeekPosition(Vec2 seekPosition, float speedScale, bool silently) {
    float num = 1.0f + (float)state.topCellLoc.y;
    state.hasSeekPlatformDepth = true;
    state.seekPlatformDepth = num - seekPosition.y;
    state.seekPlatformDepth =
        mf_clamp(state.seekPlatformDepth, 1.0f, (float)(state.topCellLoc.y - state.bottomCellLoc.y + 1));
    seekSpeedScale = speedScale;
    seekSilently = silently;
}

bool LiftModel::CanPlatformMove(float verticalInput) const {
    if (verticalInput > 0.0f) {
        if (state.platformDepth <= 1.0f) return false;
    } else if (state.platformDepth >= (float)(state.topCellLoc.y - state.bottomCellLoc.y + 1)) {
        return false;
    }
    return true;
}

void LiftModel::SetVelocity(float verticalInput) {
    state.hasSeekPlatformDepth = false;
    platformVelocity = CanPlatformMove(verticalInput) ? 8.0f * verticalInput : 0.0f;
}

void LiftModel::CreateCellArea(int* minX, int* minY, int* maxX, int* maxY) const {
    *minX = state.bottomCellLoc.x;
    *minY = state.bottomCellLoc.y;
    *maxX = state.topCellLoc.x;
    *maxY = state.topCellLoc.y;
}

void LiftModel::TryToExtend(World& w) {
    int cx = state.bottomCellLoc.x, cy = state.bottomCellLoc.y - 1;
    if (w.IsEmpty(cx, cy)) {
        state.bottomCellLoc.y--;
        w.SetTile(cx, cy, TILE_LIFT);
    }
}

void LiftModel::PresentationInit() {
    presBottomLeftY = BottomLeftPosition().y;
    int idx = World::CalculateDepthOfCellY(state.topCellLoc.y) / 50;
    bucket = idx < 0 ? 0 : (idx > 29 ? 29 : idx);
    PresentationUpdate(0.0f);
}

void LiftModel::PresentationUpdate(float deltaTime) {
    Vec2 top = TopLeftPosition();
    float bottomY = BottomLeftPosition().y;
    if (presBottomLeftY > bottomY) {
        presBottomLeftY -= deltaTime / 0.4f;
        bottomY = presBottomLeftY;
    } else {
        presBottomLeftY = bottomY;
    }
    float cx = top.x + 0.5f, cy = top.y * 0.5f + bottomY * 0.5f;
    float num2 = top.y - bottomY - 1.0f;
    shaftBox = box_make(cx, cy, 0.3f, num2 + 1.0f);
    callBox = box_make(cx, cy, 4.0f, num2);
}

} // namespace phys
} // namespace mdd
