// PlayerResetMenu (D360 PlayerResetMenu.cs): LT+RT underground (Vita: the mapped chord) = wait for rescue, lose the
// mined resources, return to the surface. Base state TeleporterMenu, as the C#.
#pragma once
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class PlayerResetMenu : public MenuBase {
public:
    PlayerResetMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "reset"; }
};

MenuBase* makePlayerResetMenu(Minor& game, GameState previous);

}  // namespace x360
