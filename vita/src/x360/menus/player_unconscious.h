// PlayerUnconsciousMenu (D360 PlayerUnconsciousMenu.cs): "You have fallen unconscious" after a boulder or a fall; A
// returns to the game (the player was reset to the surface). Base state TeleporterMenu, as the C#.
#pragma once
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class PlayerUnconsciousMenu : public MenuBase {
public:
    PlayerUnconsciousMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "unconscious"; }
};

MenuBase* makePlayerUnconsciousMenu(Minor& game, GameState previous);

}  // namespace x360
