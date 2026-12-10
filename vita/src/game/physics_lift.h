// Lifts: port of decomp Granite/LiftModel.cs plus the parts of LiftObject.cs / LiftPresentation.cs that decide
// the trigger boxes the player touches (shaft box 0.3 wide and "lift call volume" 4 wide, both resized every
// presentation update; the shaft bottom slides down at 2.5 u/s after an extension).
#pragma once
#include "physics_common.h"
#include "session_storage.h"

namespace mdd {
class World;
namespace phys {
struct PhysicsSim;

struct LiftModel {
    static const float MoveSpeed; // 8

    LiftState state;
    float platformVelocity = 0.0f;
    float digTime = 0.0f;
    float seekSpeedScale = 1.0f;
    bool seekSilently = false;

    // LiftObject presentation state (drives the trigger boxes)
    float presBottomLeftY = 0.0f; // LiftObject._bottomLeftPosition.y
    int bucket = 0;               // LiftPresentation bucket (top depth / 50, clamped), fixed at creation
    Box shaftBox = {0, 0, 0, 0};  // root BoxCollider2D (has LiftObject): touching = _touchingLifts
    Box callBox = {0, 0, 0, 0};   // child "lift call volume": _callingLifts
    // trigger bookkeeping (PhysicsSim)
    bool playerInShaft = false, playerInCall = false;

    Vec2 TopLeftPosition() const { return v2((float)state.topCellLoc.x, (float)(state.topCellLoc.y + 1)); }
    Vec2 BottomLeftPosition() const { return v2((float)state.bottomCellLoc.x, (float)state.bottomCellLoc.y); }
    float PlatformTop() const { return state.platformDepth; }
    Vec2 PlatformPosition() const { Vec2 t = TopLeftPosition(); return v2(t.x + 0.5f, t.y - PlatformTop()); }
    int RemainingExtension() const { return state.maxLength - (state.topCellLoc.y - state.bottomCellLoc.y); }
    bool IsSeekingSilently() const { return seekSilently; }

    void OnCellBecomingSolid(int x, int y);
    bool ContainsCell(int x, int y) const;
    // LiftModel.Update. Digs through PhysicsSim::DigCell (so dug cells trigger moving tiles and cave-ins as in
    // World.DigCell).
    void Update(PhysicsSim& sim, float deltaTime);
    void RaiseLiftPlatform();
    void SeekPosition(Vec2 seekPosition, float speedScale, bool silently);
    bool CanPlatformMove(float verticalInput) const;
    void SetVelocity(float verticalInput);
    void CreateCellArea(int* minX, int* minY, int* maxX, int* maxY) const;

    // LiftObject.SetLiftDescriber + OnPresentationUpdate(dt) (collider part only).
    void PresentationInit();
    void PresentationUpdate(float deltaTime);

private:
    void TryToExtend(World& w);
};

} // namespace phys
} // namespace mdd
