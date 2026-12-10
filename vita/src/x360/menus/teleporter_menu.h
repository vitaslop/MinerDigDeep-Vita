// TeleporterMenu (D360 TeleporterMenu.cs): "teleport with your resources to the surface?" A = go, B/Back = stay.
// Its base state is GameState::TeleporterMenu, as the C#.
#pragma once
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class TeleporterMenu : public MenuBase {
public:
    TeleporterMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "teleporter"; }
};

MenuBase* makeTeleporterMenu(Minor& game, GameState previous);

}  // namespace x360
