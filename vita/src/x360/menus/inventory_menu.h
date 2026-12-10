// InventoryMenu (D360 InventoryMenu.cs): left/right over the bag, A equips (setCurrentItem), B/Back leaves.
#pragma once
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class InventoryMenu : public MenuBase {
public:
    InventoryMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "inventory"; }
    int choice() const { return menuChoice; }

private:
    int coolDownTime_ = 0;
};

MenuBase* makeInventoryMenu(Minor& game, GameState previous);

}  // namespace x360
