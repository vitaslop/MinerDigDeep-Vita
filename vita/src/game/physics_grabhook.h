// Grabhook: port of decomp Granite/Grabhook.cs. The C# advances by Time.fixedDeltaTime (0.016 s) although the
// player calls it once per 0.002 s movement substep, so the hook runs 8x faster than its constants suggest;
// that is the shipped behaviour and is kept (callers pass GRABHOOK_FIXED_DT).
#pragma once
#include "physics_common.h"

namespace mdd {
class World;
namespace phys {

static const float GRABHOOK_FIXED_DT = 0.016f; // Time.fixedDeltaTime (TimeManager.asset)

struct Grabhook {
    enum State { UNUSED, EXTENDING, RETRACTING, RAISING_PLAYER, HOLDING_PLAYER };
    int state = UNUSED;
    Vec2 playerPosition = {0.0f, 0.0f};
    float length = 0.0f, maxLength = 0.0f, usageCooldown = -1.0f;

    float CooldownProgress() const { return 1.0f - usageCooldown / 0.5f; }
    Vec2 TopPosition() const { return v2(playerPosition.x, playerPosition.y + length); }
    bool IsInUse() const { return state != UNUSED; }
    bool IsSupportingPlayer() const { return state == HOLDING_PLAYER || state == RAISING_PLAYER; }
    bool IsHoldingPlayer() const { return state == HOLDING_PLAYER; }
    bool CanBeUsed() const { return usageCooldown <= 0.0f && !IsInUse(); }
    bool IsMoving() const { return state != UNUSED && state != HOLDING_PLAYER; }

    void Use(Vec2 startLocation, float maxLen);          // GraniteError -> game_error
    void UpdateFixedTimestep(const World& w, float fixedDeltaTime = GRABHOOK_FIXED_DT);
    void ReleasePlayer();
};

} // namespace phys
} // namespace mdd
