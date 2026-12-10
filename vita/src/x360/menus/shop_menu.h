// ShopMenu (D360 ShopMenu.cs): the store. Menu choice 0 = Sell (left/right over the sellable items, A sells one at half
// value, X sells every resource), 1 = Buy (the next tier of each upgrade, refills, ladders, elevators, bags; A buys,
// X auto-refills oil or fuel). TL/TR switch menus, B/Back exits.
#pragma once
#include <string>
#include <vector>
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class ShopMenu : public MenuBase {
public:
    ShopMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "shop"; }

    // Read-only state for the host test.
    int subChoice() const { return menuSubChoice_; }
    int choice() const { return menuChoice; }
    bool showingMessage() const { return showingMessage_; }
    const std::string& message() const { return message_; }
    bool buyingAllowed() const { return buyingAllowed_; }
    float refillAmount() const { return refillAmount_; }
    const std::vector<Item>* items() const { return shopItems_; }

private:
    void buildBuyList();
    int menuSubChoice_ = 0;
    std::vector<Item> buyList_;
    std::vector<Item>* shopItems_ = nullptr;  // null, the player's own list (sell) or buyList_ (buy)
    bool buyingAllowed_ = false;
    float refillAmount_ = 0.0f;
    bool showingMessage_ = false;
    std::string message_;
    bool maxItemsReached_ = false;
    int lastDirection_ = 1;
};

MenuBase* makeShopMenu(Minor& game, GameState previous);

}  // namespace x360
