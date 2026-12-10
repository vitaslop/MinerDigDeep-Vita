// Port of decomp Granite/MovingTiles.cs and FallingObjectHazard.cs (see header).
#include "physics_moving_tiles.h"
#include <algorithm>
#include "physics_sim.h"
#include "tiles.h"
#include "world.h"

namespace mdd {
namespace phys {

static Vec2 centre_of_cell(int x, int y) { return v2((float)x + 0.5f, (float)y + 0.5f); } // CalculatePositionCentreFromCell

static MovingTileCommon make_common(uint8_t type, Vec2 startPos, double startPlayTime) {
    MovingTileCommon c;
    c.hasReserved = false;
    c.reservedX = c.reservedY = 0;
    c.type = type;
    c.startPos = startPos;
    c.startPlayTime = startPlayTime;
    return c;
}

MovingObject MovingTiles::MakeObject(PhysicsSim& sim, uint8_t type, Vec2 pos, int kind) {
    MovingObject o;
    o.id = nextId++;
    o.type = type;
    o.pos = pos;
    o.bodyPos = pos;
    o.rotationDeg = 0.0f;
    o.startY = pos.y;
    o.hasHitGround = false;
    // FetchPrefabForTile
    switch (type) {
    case TILE_ROCK: o.hasHazard = true; o.colliderSize = 0.95f; break;
    case TILE_ROCK_ROUND: o.hasHazard = true; o.colliderSize = 0.9f; break;
    case TILE_DIRT: o.hasHazard = true; o.colliderSize = 0.9f; break;
    case TILE_LADDER: o.hasHazard = false; o.colliderSize = 0.9f; break;
    default:
        game_error("no moving tile prefab for %d", (int)type);
        o.hasHazard = false; o.colliderSize = 0.9f;
        break;
    }
    sim.emit(EV_MO_SPAWN, o.id, kind, type, 0, pos.x, pos.y);
    return o;
}

void MovingTiles::Clear() {
    falls.clear();
    rolls.clear();
    fallWarnings.clear();
}

void MovingTiles::LoadFrom(PhysicsSim& sim, const SessionStorage& ss) {
    for (size_t i = 0; i < falls.size(); i++) sim.emit(EV_MO_REMOVE, falls[i].go.id, MO_FALL);
    falls.clear();
    for (size_t i = 0; i < ss.movingTileFalls.size(); i++) {
        const MovingTileFall& f = ss.movingTileFalls[i];
        int r[2] = {f.reservedCell.x, f.reservedCell.y};
        AddFalling(sim, f.type, f.startCell.x, f.startCell.y, f.initialFallSpeed,
                   sim.totalSecondsFn(f.startPlayTimeTicks), r);
    }
    for (size_t i = 0; i < rolls.size(); i++) sim.emit(EV_MO_REMOVE, rolls[i].go.id, MO_ROLL);
    rolls.clear();
    for (size_t i = 0; i < ss.movingTileRolls.size(); i++) {
        const MovingTileRoll& f = ss.movingTileRolls[i];
        int r[2] = {f.reservedCell.x, f.reservedCell.y};
        AddRoll(sim, f.type, f.startCell.x, f.startCell.y, f.endCell.x - f.startCell.x,
                sim.totalSecondsFn(f.startPlayTimeTicks), r);
    }
    for (size_t i = 0; i < fallWarnings.size(); i++) sim.emit(EV_MO_REMOVE, fallWarnings[i].go.id, MO_FALL_WARNING);
    fallWarnings.clear();
    for (size_t i = 0; i < ss.movingTileFallWarnings.size(); i++) {
        const MovingTileFallWarning& f = ss.movingTileFallWarnings[i];
        int r[2] = {f.reservedCell.x, f.reservedCell.y};
        AddFallWarning(sim, f.type, f.startCell.x, f.startCell.y, sim.totalSecondsFn(f.startPlayTimeTicks), r);
    }
}

static int64_t ticks_of(double seconds) {
    int64_t t = 0;
    if (!timespan_from_seconds(seconds, &t)) game_error("TimeSpan overflow");
    return t;
}

void MovingTiles::SaveTo(SessionStorage& ss) const {
    ss.movingTileFalls.clear();
    for (size_t i = 0; i < falls.size(); i++) {
        const MovingFall& x = falls[i];
        MovingTileFall f;
        f.reservedCell.x = x.common.reservedX;
        f.reservedCell.y = x.common.reservedY;
        f.type = x.common.type;
        f.startCell.x = mf_floor_to_int(x.common.startPos.x);
        f.startCell.y = mf_floor_to_int(x.common.startPos.y);
        f.startPlayTimeTicks = ticks_of(x.common.startPlayTime);
        f.initialFallSpeed = x.initialFallSpeed;
        ss.movingTileFalls.push_back(f);
    }
    ss.movingTileRolls.clear();
    for (size_t i = 0; i < rolls.size(); i++) {
        const MovingRoll& x = rolls[i];
        MovingTileRoll r;
        r.reservedCell.x = x.common.reservedX;
        r.reservedCell.y = x.common.reservedY;
        r.type = x.common.type;
        r.startCell.x = mf_floor_to_int(x.common.startPos.x);
        r.startCell.y = mf_floor_to_int(x.common.startPos.y);
        r.endCell.x = mf_floor_to_int(x.endPos.x);
        r.endCell.y = mf_floor_to_int(x.endPos.y);
        r.startPlayTimeTicks = ticks_of(x.common.startPlayTime);
        ss.movingTileRolls.push_back(r);
    }
    ss.movingTileFallWarnings.clear();
    for (size_t i = 0; i < fallWarnings.size(); i++) {
        const MovingFallWarning& x = fallWarnings[i];
        MovingTileFallWarning w;
        w.reservedCell.x = x.common.reservedX;
        w.reservedCell.y = x.common.reservedY;
        w.type = x.common.type;
        w.startCell.x = mf_floor_to_int(x.common.startPos.x);
        w.startCell.y = mf_floor_to_int(x.common.startPos.y);
        w.startPlayTimeTicks = ticks_of(x.common.startPlayTime);
        ss.movingTileFallWarnings.push_back(w);
    }
    for (size_t i = 0; i < ss.movingTileFalls.size(); i++)
        if (ss.movingTileFalls[i].type == TILE_EMPTY) { game_error("Invalid falling object type: empty"); return; }
    for (size_t i = 0; i < ss.movingTileRolls.size(); i++)
        if (ss.movingTileRolls[i].type == TILE_EMPTY) { game_error("Invalid rolling object type: empty"); return; }
    for (size_t i = 0; i < ss.movingTileFallWarnings.size(); i++)
        if (ss.movingTileFallWarnings[i].type == TILE_EMPTY) {
            game_error("Invalid fall warning object type: empty");
            return;
        }
}

void MovingTiles::CreateFallingObject(PhysicsSim& sim, uint8_t type, int cx, int cy) {
    if (g_rules.FallingRockWarningAnimation) AddFallWarning(sim, type, cx, cy, sim.TotalPlayTimeSeconds(), 0);
    else AddFalling(sim, type, cx, cy, 0.0f, sim.TotalPlayTimeSeconds(), 0);
}

void MovingTiles::AddFallWarning(PhysicsSim& sim, uint8_t type, int cx, int cy, double startPlayTime,
                                 const int* existingReserved) {
    Vec2 vector = centre_of_cell(cx, cy);
    MovingFallWarning item;
    item.common = make_common(type, vector, startPlayTime);
    item.common.hasReserved = true;
    if (!existingReserved) {
        item.common.reservedX = cx;
        item.common.reservedY = cy;
        sim.world->SetTile(cx, cy, TILE_RESERVE_ROCK_ROUND_SPACE);
    } else {
        item.common.reservedX = existingReserved[0];
        item.common.reservedY = existingReserved[1];
    }
    item.go = MakeObject(sim, type, vector, MO_FALL_WARNING);
    fallWarnings.push_back(item);
}

void MovingTiles::AddFalling(PhysicsSim& sim, uint8_t type, int cx, int cy, float initialFallSpeed,
                             double startPlayTime, const int* existingReserved) {
    Vec2 vector = centre_of_cell(cx, cy);
    MovingFall item;
    item.common = make_common(type, vector, startPlayTime);
    item.initialFallSpeed = initialFallSpeed;
    item.common.hasReserved = true;
    if (!existingReserved) {
        item.common.reservedX = cx;
        item.common.reservedY = cy;
        sim.world->SetTile(cx, cy, TILE_RESERVE_ROCK_ROUND_SPACE);
    } else {
        item.common.reservedX = existingReserved[0];
        item.common.reservedY = existingReserved[1];
    }
    item.go = MakeObject(sim, type, vector, MO_FALL);
    falls.push_back(item);
}

void MovingTiles::AddRoll(PhysicsSim& sim, uint8_t type, int cx, int cy, int horizontalDirection,
                          double startPlayTime, const int* existingReserved) {
    World& w = *sim.world;
    Vec2 vector = centre_of_cell(cx, cy);
    MovingRoll item;
    item.common = make_common(type, vector, startPlayTime);
    item.endPos = centre_of_cell(cx + horizontalDirection, cy - 1);
    item.common.hasReserved = true;
    if (!existingReserved) {
        Cell c = World::CalculateCellAtPosition(item.common.startPos.x, item.common.startPos.y);
        if (item.common.startPos.x < item.endPos.x) c.x++;
        else c.x--;
        if (!w.IsEmpty(c.x, c.y)) {
            if (CanPlaceMovingTileAtCell(sim, cx, cy)) w.SetTile(cx, cy, item.common.type);
            return;
        }
        item.common.reservedX = c.x;
        item.common.reservedY = c.y;
        w.SetTile(c.x, c.y, TILE_RESERVE_ROCK_ROUND_SPACE);
    } else {
        item.common.reservedX = existingReserved[0];
        item.common.reservedY = existingReserved[1];
    }
    item.go = MakeObject(sim, type, vector, MO_ROLL);
    rolls.push_back(item);
}

void MovingTiles::OnTileChangedToEmpty(PhysicsSim& sim, int cx, int cy, double totalPlayTime) {
    World& w = *sim.world;
    int ax = cx, ay = cy + 1; // vector3Int (above)
    uint8_t tt = w.CalculateTileAtCell(ax, ay);
    if (tile_does_fall_when_dug_under(tt)) {
        w.SetTile(ax, ay, TILE_EMPTY);
        CreateFallingObject(sim, tt, ax, ay);
    }
    struct L {
        static bool IsRoundBelow(World& w, int x, int y) { return w.CalculateTileAtCell(x, y - 1) == TILE_ROCK_ROUND; }
    };
    if (w.IsEmpty(cx, cy - 1)) {
        int x2 = cx + 1, y2 = cy;
        if (w.CalculateTileAtCell(x2, y2) == TILE_ROCK_ROUND && L::IsRoundBelow(w, x2, y2)) {
            w.SetTile(x2, y2, TILE_EMPTY);
            AddRoll(sim, TILE_ROCK_ROUND, x2, y2, -1, totalPlayTime, 0);
            if (w.CalculateTileAtCell(x2, y2) == TILE_EMPTY) OnTileChangedToEmpty(sim, x2, y2, totalPlayTime);
        }
        int x3 = cx - 1, y3 = cy;
        if (w.CalculateTileAtCell(x3, y3) == TILE_ROCK_ROUND && L::IsRoundBelow(w, x3, y3)) {
            w.SetTile(x3, y3, TILE_EMPTY);
            AddRoll(sim, TILE_ROCK_ROUND, x3, y3, 1, totalPlayTime, 0);
            if (w.CalculateTileAtCell(x3, y3) == TILE_EMPTY) OnTileChangedToEmpty(sim, x3, y3, totalPlayTime);
        }
    }
    if (!w.IsEmpty(ax, ay)) return;
    int x4 = cx + 1, y4 = cy + 1;
    if (w.CalculateTileAtCell(x4, y4) == TILE_ROCK_ROUND && L::IsRoundBelow(w, x4, y4)) {
        w.SetTile(x4, y4, TILE_EMPTY);
        AddRoll(sim, TILE_ROCK_ROUND, x4, y4, -1, totalPlayTime, 0);
        if (w.CalculateTileAtCell(x4, y4) == TILE_EMPTY) OnTileChangedToEmpty(sim, x4, y4, totalPlayTime);
    }
    int x5 = cx - 1, y5 = cy + 1;
    if (w.CalculateTileAtCell(x5, y5) == TILE_ROCK_ROUND && L::IsRoundBelow(w, x5, y5)) {
        w.SetTile(x5, y5, TILE_EMPTY);
        AddRoll(sim, TILE_ROCK_ROUND, x5, y5, 1, totalPlayTime, 0);
        if (w.CalculateTileAtCell(x5, y5) == TILE_EMPTY) OnTileChangedToEmpty(sim, x5, y5, totalPlayTime);
    }
}

bool MovingTiles::CanPlaceMovingTileAtCell(PhysicsSim& sim, int cx, int cy) const {
    if (cy >= 724) return false;
    if (World::CalculateIndexFromCell(cx, cy) == -1) return false;
    uint8_t tt = sim.world->CalculateTileAtCell(cx, cy);
    switch (tt) {
    case TILE_RESERVE_ROCK_ROUND_SPACE: return false; // Debug.LogError "Stomping reserved cell"
    case TILE_EDGE_OF_WORLD:
    case TILE_GRASS:
    case TILE_BLUEPRINT_1:
    case TILE_BLUEPRINT_2:
    case TILE_BARRIER_1:
    case TILE_BARRIER_2: return false;
    default: return tt != TILE_TELEPORTER;
    }
}

// RemoveMovingObjects: OnImpact for every removed object (descending index), then remove them.
template <class T> static void remove_moving_objects(PhysicsSim& sim, std::vector<int>& idx, std::vector<T>& mos, int kind) {
    std::sort(idx.begin(), idx.end());
    for (int n = (int)idx.size() - 1; n >= 0; n--) {
        const MovingObject& o = mos[idx[n]].go;
        if (o.hasHazard) {
            // FallingObjectHazard.OnImpact: impact prefab + visual when it hit ground and fell more than half a cell.
            bool flag = o.hasHitGround && o.bodyPos.y < o.startY - 0.5f;
            if (flag) sim.emit(EV_MO_IMPACT, o.id, kind, o.type, 0, o.bodyPos.x, o.bodyPos.y);
        }
    }
    for (int n = (int)idx.size() - 1; n >= 0; n--) {
        sim.emit(EV_MO_REMOVE, mos[idx[n]].go.id, kind);
        mos.erase(mos.begin() + idx[n]);
    }
    idx.clear();
}

void MovingTiles::Update(PhysicsSim& sim) {
    World& w = *sim.world;
    float num = 0.05f * PHYSICS2D_GRAVITY_Y;
    double totalSeconds = sim.TotalPlayTimeSeconds();
    double totalPlayTime = totalSeconds; // passed on as TimeSpan, used as TotalSeconds again
    std::vector<int> removeAt;
    int count = (int)falls.size();
    for (int i = 0; i < count; i++) {
        MovingFall value = falls[i];
        float num2 = (float)(totalSeconds - value.common.startPlayTime);
        float num3;
        if (num2 <= 1.3f) {
            num3 = 0.5f * num * num2 * num2;
        } else {
            float num4 = num * 1.3f;
            num3 = 0.5f * num * 1.3f * 1.3f + num4 * (num2 - 1.3f);
        }
        num3 -= num2 * value.initialFallSpeed;
        Vec2 vector = value.common.startPos + v2(0.0f, num3);
        value.go.pos = vector;
        Cell c = World::CalculateCellAtPosition(vector.x, vector.y + -0.5f);
        uint8_t tt = w.CalculateTileAtCell(c.x, c.y);
        int rx = value.common.reservedX, ry = value.common.reservedY;
        if (rx != c.x || ry != c.y) {
            if (w.IsEmpty(c.x, c.y)) {
                w.ClearReservedCell(rx, ry);
                w.SetTile(c.x, c.y, TILE_RESERVE_ROCK_ROUND_SPACE);
                value.common.reservedX = c.x;
                value.common.reservedY = c.y;
                OnTileChangedToEmpty(sim, rx, ry, totalPlayTime);
            } else if (tt == TILE_ROCK_ROUND) {
                Cell c3 = World::CalculateCellAtPosition(vector.x, vector.y);
                removeAt.push_back(i);
                value.go.hasHitGround = true;
                w.ClearReservedCell(rx, ry);
                if (w.IsEmpty(c3.x - 1, c3.y) && w.IsEmpty(c3.x - 1, c3.y - 1)) {
                    w.SetTile(c3.x, c3.y, TILE_EMPTY);
                    AddRoll(sim, value.common.type, c3.x, c3.y, -1, totalPlayTime, 0);
                } else if (w.IsEmpty(c3.x + 1, c3.y) && w.IsEmpty(c3.x + 1, c3.y - 1)) {
                    w.SetTile(c3.x, c3.y, TILE_EMPTY);
                    AddRoll(sim, value.common.type, c3.x, c3.y, 1, totalPlayTime, 0);
                } else if (CanPlaceMovingTileAtCell(sim, c3.x, c3.y)) {
                    w.SetTile(c3.x, c3.y, value.common.type);
                }
                if (w.CalculateTileAtCell(rx, ry) == TILE_EMPTY) OnTileChangedToEmpty(sim, rx, ry, totalPlayTime);
            } else {
                Cell cl = World::CalculateCellAtPosition(vector.x, vector.y);
                w.ClearReservedCell(rx, ry);
                if (CanPlaceMovingTileAtCell(sim, cl.x, cl.y)) w.SetTile(cl.x, cl.y, value.common.type);
                removeAt.push_back(i);
                value.go.hasHitGround = true;
                if (w.IsEmpty(rx, ry)) OnTileChangedToEmpty(sim, rx, ry, totalPlayTime);
            }
        } else if (tile_is_solid(tt) || tt == TILE_LADDER) {
            Cell c4 = World::CalculateCellAtPosition(vector.x, vector.y);
            if (c4.x != rx || c4.y != ry) {
                w.ClearReservedCell(rx, ry);
                if (CanPlaceMovingTileAtCell(sim, c4.x, c4.y)) w.SetTile(c4.x, c4.y, value.common.type);
                removeAt.push_back(i);
                OnTileChangedToEmpty(sim, rx, ry, totalPlayTime);
            } else {
                if (CanPlaceMovingTileAtCell(sim, c4.x, c4.y)) w.SetTile(c4.x, c4.y, value.common.type);
                removeAt.push_back(i);
            }
            value.go.hasHitGround = true;
        }
        falls[i] = value;
    }
    remove_moving_objects(sim, removeAt, falls, MO_FALL);

    int count2 = (int)rolls.size();
    for (int j = 0; j < count2; j++) {
        MovingRoll value2 = rolls[j];
        float num5 = (float)(totalSeconds - value2.common.startPlayTime) / 0.7f;
        bool num6 = num5 >= 0.5f;
        int r5x = value2.common.reservedX, r5y = value2.common.reservedY;
        Cell c6 = World::CalculateCellAtPosition(value2.endPos.x, value2.endPos.y);
        if (num6 && (r5x != c6.x || r5y != c6.y)) {
            if (!w.IsEmpty(c6.x, c6.y)) {
                removeAt.push_back(j);
                w.ClearReservedCell(r5x, r5y);
                if (CanPlaceMovingTileAtCell(sim, r5x, r5y)) w.SetTile(r5x, r5y, value2.common.type);
                rolls[j] = value2;
                continue;
            }
            w.ClearReservedCell(r5x, r5y);
            w.SetTile(c6.x, c6.y, TILE_RESERVE_ROCK_ROUND_SPACE);
            value2.common.reservedX = c6.x;
            value2.common.reservedY = c6.y;
            OnTileChangedToEmpty(sim, r5x, r5y, totalPlayTime);
        }
        float num7 = num5 * num5;
        float t = mf_sin(num7 * PI_F / 2.0f);
        float t2 = mf_cos((num7 + 2.0f) * PI_F / 2.0f) + 1.0f;
        value2.go.pos = v2(mf_lerp(value2.common.startPos.x, value2.endPos.x, t),
                           mf_lerp(value2.common.startPos.y, value2.endPos.y, t2));
        value2.go.rotationDeg = num7 * 360.0f * (value2.common.startPos.x - value2.endPos.x);
        if (num5 >= 1.0f) {
            removeAt.push_back(j);
            int r7x = value2.common.reservedX, r7y = value2.common.reservedY;
            w.ClearReservedCell(r7x, r7y);
            // AddFalling may grow `rolls`' sibling vectors only; value2 is written back by index below.
            AddFalling(sim, value2.common.type, r7x, r7y, 3.5f, totalPlayTime, 0);
        }
        rolls[j] = value2;
    }
    remove_moving_objects(sim, removeAt, rolls, MO_ROLL);

    int count3 = (int)fallWarnings.size();
    for (int k = 0; k < count3; k++) {
        MovingFallWarning value3 = fallWarnings[k];
        float num8 = (float)(totalSeconds - value3.common.startPlayTime);
        if (num8 < 1.5f) {
            float num9 = num8 / 1.5f;
            if (reduceVisualFlashes) value3.go.rotationDeg = (1.0f - num9) * 15.0f;
            else value3.go.pos = value3.common.startPos + v2(mf_sin(num9 * num9 * 30.0f) * num9 * num9 * 0.1f, 0.0f);
        } else {
            removeAt.push_back(k);
            int r8x = value3.common.reservedX, r8y = value3.common.reservedY;
            w.ClearReservedCell(r8x, r8y);
            AddFalling(sim, value3.common.type, r8x, r8y, 0.0f, totalPlayTime, 0);
        }
        fallWarnings[k] = value3;
    }
    remove_moving_objects(sim, removeAt, fallWarnings, MO_FALL_WARNING);
}

void MovingTiles::ForEachObject(void (*fn)(void* ctx, MovingObject& o, int kind), void* ctx) {
    for (size_t i = 0; i < falls.size(); i++) fn(ctx, falls[i].go, MO_FALL);
    for (size_t i = 0; i < rolls.size(); i++) fn(ctx, rolls[i].go, MO_ROLL);
    for (size_t i = 0; i < fallWarnings.size(); i++) fn(ctx, fallWarnings[i].go, MO_FALL_WARNING);
}

void falling_object_on_player_hit(PhysicsSim& sim, const MovingObject& o) {
    Player& p = sim.player;
    float size = o.colliderSize;
    float num = 0.0f - size / 2.0f;     // offset.y - size.y / 2
    float num2 = o.bodyPos.y + num;
    float y = p.position.y;
    float x = PLAYER_SIZE;
    float x2 = p.position.x;
    float x3 = size;
    float num3 = 0.0f + o.bodyPos.x;
    float num4 = !(x2 < num3) ? (num3 + x3 / 2.0f - (x2 - x / 2.0f)) : (x2 + x / 2.0f - (num3 - x3 / 2.0f));
    if (y < num2) {
        if (g_rules.FallingRockPushExtra) player_pushed_by_falling_object(sim, o.bodyPos, num4);
        else if (num4 < 0.2f) player_pushed_by_falling_object(sim, o.bodyPos, num4);
        else player_hit_by_falling_object(sim);
    }
}

} // namespace phys
} // namespace mdd
