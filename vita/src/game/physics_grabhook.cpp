// Port of decomp Granite/Grabhook.cs (see header).
#include "physics_grabhook.h"
#include "world.h"

namespace mdd {
namespace phys {

void Grabhook::Use(Vec2 startLocation, float maxLen) {
    if (IsInUse()) { game_error("the grabhook cannot be used while in use"); return; }
    if (usageCooldown > 0.0f) { game_error("the grabhook cannot be used while it's in cooldown"); return; }
    state = EXTENDING;
    playerPosition = startLocation;
    length = 0.0f;
    maxLength = maxLen + 0.3f;
    usageCooldown = 0.5f;
}

void Grabhook::UpdateFixedTimestep(const World& w, float fdt) {
    if (usageCooldown > 0.0f) usageCooldown -= fdt;
    if (state == EXTENDING) {
        float num = mf_lerp(2.0f, 0.1f, length / maxLength);
        length += num * fdt;
        Vec2 top = TopPosition();
        if (w.IsSolidAtPosition(top.x, top.y)) state = RAISING_PLAYER;
        else if (length >= maxLength) state = RETRACTING;
    } else if (state == RETRACTING) {
        float num2 = mf_lerp(3.0f, 0.1f, length / maxLength);
        length -= num2 * fdt;
        if (length <= 0.0f) state = UNUSED;
    } else if (state == RAISING_PLAYER) {
        float num3 = 0.5f + 0.1f * mf_cos(length * PI_F);
        length -= num3 * fdt;
        playerPosition.y += num3 * fdt;
        if (w.IsSolidAtPosition(playerPosition.x, playerPosition.y)) state = HOLDING_PLAYER;
    } else if (state == HOLDING_PLAYER) {
        Vec2 top = TopPosition();
        if (!w.IsSolidAtPosition(top.x, top.y)) state = UNUSED;
    }
}

void Grabhook::ReleasePlayer() {
    if (!IsHoldingPlayer()) {
        game_error("the grabhook can only release the player when they're being held");
        return;
    }
    state = UNUSED;
}

} // namespace phys
} // namespace mdd
