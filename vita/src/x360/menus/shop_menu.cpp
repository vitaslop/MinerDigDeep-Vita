// ShopMenu.cs port. The decompiled goto chain is kept in its original order: exit check last, X-hit refill after the
// buy, sell-all after the single sell. The C# also tests Keyboard Up/Down for the menu switch; the Vita has no keyboard.
#include "x360/menus/shop_menu.h"
#include "x360/menus/menu_util.h"
#include <xna/gamepad.h>

namespace x360 {

namespace {
bool has(int usage, int bit) { return (usage & bit) != 0; }
}  // namespace

ShopMenu::ShopMenu(Minor& g, GameState previousState) : MenuBase(g, GameState::ShopMenu, previousState) {
    lastDirection_ = 1;
    showingMessage_ = false;
    menuSubChoice_ = 0;
    menuChoice = 1;
    buyingAllowed_ = false;
    game.keyBackHit = false;
    game.keyBHit = false;
    game.keyXHit = false;
}

MenuBase* makeShopMenu(Minor& g, GameState previous) { return new ShopMenu(g, previous); }

// The buy list: the next tier of each upgrade line (ShopMenu.update, buy branch).
void ShopMenu::buildBuyList() {
    Player& p = *game.player;
    buyList_.clear();
    std::vector<Item>& l = buyList_;
    l.push_back(Item(Items::OilRefill));
    bool fuelOwned = false;
    l.push_back(Item(Items::Ladder));
    l.push_back(Item(Items::ElevatorMachineShort));
    l.push_back(Item(Items::ElevatorMachineLong));
    if (p.getItem(Items::FuelTankSmall) != -1) { l.push_back(Item(Items::FuelTankMedium)); fuelOwned = true; }
    else if (p.getItem(Items::FuelTankMedium) != -1) { l.push_back(Item(Items::FuelTankLarge)); fuelOwned = true; }
    else if (p.getItem(Items::FuelTankLarge) != -1) { l.push_back(Item(Items::FuelTankHuge)); fuelOwned = true; }
    else if (p.getItem(Items::FuelTankHuge) != -1) { l.push_back(Item(Items::FuelTankGigantic)); fuelOwned = true; }
    else if (p.getItem(Items::FuelTankGigantic) != -1) { l.push_back(Item(Items::FuelTankColossal)); fuelOwned = true; }
    if (p.getItem(Items::FuelTankColossal) != -1) fuelOwned = true;
    if (fuelOwned) l.push_back(Item(Items::FuelRefill));
    if (p.getItem(ItemType::PickAxe) != -1 && p.getItems()[p.getItem(ItemType::PickAxe)].level >= 2) {
        if (p.getItem(Items::DrillSlow) != -1) l.push_back(Item(Items::DrillMedium));
        else if (p.getItem(Items::DrillMedium) != -1) {
            if (p.getItem(Items::BluePrint_2_5) != -1) l.push_back(Item(Items::DrillFast));
        }
        else if (p.getItem(Items::DrillFast) != -1) l.push_back(Item(Items::DrillLaser));
        else if (p.getItem(Items::DrillLaser) != -1) l.push_back(Item(Items::DrillGigantic));
        else if (p.getItem(Items::DrillGigantic) != -1) l.push_back(Item(Items::DrillColossal));
        else if (p.getItem(Items::DrillColossal) == -1) l.push_back(Item(Items::DrillSlow));
    }
    if (p.getItemMaximum() < Item::getBagCapacity(Items::BagSmall)) l.push_back(Item(Items::BagSmall));
    else if (p.getItemMaximum() < Item::getBagCapacity(Items::BagMedium)) l.push_back(Item(Items::BagMedium));
    else if (p.getItemMaximum() < Item::getBagCapacity(Items::BagLarge)) l.push_back(Item(Items::BagLarge));
    else if (p.getItemMaximum() < Item::getBagCapacity(Items::BagHuge)) l.push_back(Item(Items::BagHuge));
    else if (p.getItemMaximum() < Item::getBagCapacity(Items::BagGigantic)) l.push_back(Item(Items::BagGigantic));
    else if (p.getItemMaximum() < Item::getBagCapacity(Items::BagColossal)) l.push_back(Item(Items::BagColossal));
    if (p.getItem(Items::GrabHookShort) != -1) l.push_back(Item(Items::GrabHookMedium));
    else if (p.getItem(Items::GrabHookMedium) != -1) l.push_back(Item(Items::GrabHookLarge));
    else if (p.getItem(Items::GrabHookLarge) != -1) l.push_back(Item(Items::GrabHookHuge));
    else if (p.getItem(Items::GrabHookHuge) != -1) l.push_back(Item(Items::GrabHookGigantic));
    else if (p.getItem(Items::GrabHookGigantic) != -1) l.push_back(Item(Items::GrabHookColossal));
    else if (p.getItem(Items::GrabHookColossal) == -1) l.push_back(Item(Items::GrabHookShort));
    if (p.getItem(Items::LanternSmall) != -1) l.push_back(Item(Items::LanternMedium));
    else if (p.getItem(Items::LanternMedium) != -1) l.push_back(Item(Items::LanternLarge));
    else if (p.getItem(Items::LanternLarge) != -1) l.push_back(Item(Items::LanternHuge));
    else if (p.getItem(Items::LanternHuge) != -1) l.push_back(Item(Items::LanternGigantic));
    else if (p.getItem(Items::LanternGigantic) != -1) l.push_back(Item(Items::LanternColossal));
    else if (p.getItem(Items::LanternColossal) == -1) l.push_back(Item(Items::LanternSmall));
    if (p.getItem(Items::PickAxeSmall) != -1) l.push_back(Item(Items::PickAxeMedium));
    else if (p.getItem(Items::PickAxeMedium) != -1) {
        if (p.getItem(Items::BluePrint_1_5) != -1) l.push_back(Item(Items::PickAxeLarge));
    }
    else if (p.getItem(Items::PickAxeLarge) != -1) l.push_back(Item(Items::PickAxeHuge));
    else if (p.getItem(Items::PickAxeHuge) != -1) l.push_back(Item(Items::PickAxeGigantic));
    else if (p.getItem(Items::PickAxeGigantic) != -1) l.push_back(Item(Items::PickAxeColossal));
}

void ShopMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    if (showingMessage_) {
        if (game.keyEnterHit) {
            message_.clear();
            showingMessage_ = false;
        }
        return;
    }
    Player& p = *game.player;
    xna::GamePadState pad = xna::GamePad::GetState(xna::PlayerIndex::One);
    if (game.keyBackPressed || game.keyEscapeHit) game.setGameState(GameState::GameLoop);
    if (pad.IsConnected()) {
        float lx = pad.LeftThumbstick().X;
        if (lx > 0.005f || lx < -0.005f) menuChange += deltaTime * 9.0f * lx;
        else menuChange = 0.0f;
    }
    lastDirection_ = 1;
    if (game.keyLeftHit || menuChange <= -1.0f) {
        lastDirection_ = -1;
        menuSubChoice_--;
        if (shopItems_ && menuSubChoice_ < 0) menuSubChoice_ = (int)shopItems_->size() - 1;
        menuPlay(game.clickSound);
    }
    if (game.keyRightHit || menuChange >= 1.0f) {
        lastDirection_ = 1;
        menuSubChoice_++;
        if (shopItems_ && menuSubChoice_ >= (int)shopItems_->size()) menuSubChoice_ = 0;
        menuPlay(game.clickSound);
    }
    if (menuChange < -1.0f) menuChange = 0.0f;
    if (menuChange > 1.0f) menuChange = 0.0f;
    if (game.keyTLHit) {
        menuChoice--;
        menuPlay(game.clickSound);
        if (menuChoice < 0) menuChoice = 1;
    }
    if (game.keyTRHit) {
        menuChoice++;
        menuPlay(game.clickSound);
        if (menuChoice > 1) menuChoice = 0;
    }

    if (menuChoice == 0) {
        shopItems_ = &p.getItems();
        std::vector<Item>& it = *shopItems_;
        const int n = (int)it.size();
        bool any = false;
        for (int i = 0; i < n; i++)
            if (has(it[i].usage, ItemUse::Sellable)) any = true;
        if (menuSubChoice_ < 0) menuSubChoice_ = n - 1;
        else if (menuSubChoice_ >= n) menuSubChoice_ = 0;
        if (any) {
            int start = menuSubChoice_;
            while (!has(it[menuSubChoice_].usage, ItemUse::Sellable)) {
                menuSubChoice_ += lastDirection_;
                if (menuSubChoice_ < 0) menuSubChoice_ = (int)it.size() - 1;
                else if (menuSubChoice_ >= (int)it.size()) menuSubChoice_ = 0;
                if (start == menuSubChoice_) break;
            }
            if (menuSubChoice_ < 0) menuSubChoice_ = (int)it.size() - 1;
            else if (menuSubChoice_ >= (int)it.size()) menuSubChoice_ = 0;
            if (has(it[menuSubChoice_].usage, ItemUse::Sellable) && game.keyEnterHit) {
                p.increaseMoney(it[menuSubChoice_].value / 2);
                p.removeItem(menuSubChoice_);
                menuPlay(game.sellSound);
            }
            if (p.controls[5] || game.keyXPressed) {  // sell every resource
                bool again, sold = false;
                int total = 0;
                do {
                    again = false;
                    for (size_t j = 0; j < it.size(); j++) {
                        if (has(it[j].usage, ItemUse::Sellable) && has(it[j].usage, ItemUse::Resource)) {
                            total += it[j].value / 2;
                            p.increaseMoney(it[j].value / 2);
                            p.removeItem((int)j);
                            again = true;
                            sold = true;
                        }
                    }
                } while (again);
                if (sold) {
                    menuPlay(game.sellAllSound);
                    showingMessage_ = true;
                    message_ = "Total resources sold: $ " + menuInt(total);
                    message_ += "\n\n\n\n\n\n{a} Continue";
                }
            }
        }
    } else {
        buildBuyList();
        shopItems_ = &buyList_;
        std::vector<Item>& l = buyList_;
        if (menuSubChoice_ < 0) menuSubChoice_ = 0;
        else if (menuSubChoice_ >= (int)l.size()) menuSubChoice_ = (int)l.size() - 1;
        const Item sel = l[menuSubChoice_];
        buyingAllowed_ = true;
        if (sel.type == Items::OilRefill) {
            if (p.getItem(ItemType::Lantern) == -1) buyingAllowed_ = false;
            if (p.getLanternOilPercent() >= 1.0f) buyingAllowed_ = false;
        } else if (sel.type == Items::FuelRefill) {
            if (p.getItem(ItemType::FuelTank) == -1) buyingAllowed_ = false;
            if (p.getFuelPercent() >= 1.0f) buyingAllowed_ = false;
        }
        maxItemsReached_ = p.isItemMaxReached();
        if (sel.level > 0 || !has(sel.usage, ItemUse::CapacityAdd)) maxItemsReached_ = false;
        if (game.keyEnterHit) {
            if (p.getMoney() >= sel.value && buyingAllowed_ && !maxItemsReached_) {
                if (sel.type == Items::DrillSlow) {
                    if (p.getItemMaximum() - p.getItemCount() >= 2) {
                        if (p.addItem(sel.type)) {
                            p.reduceMoney(sel.value);
                            p.addItem(Items::FuelTankSmall);  // the first drill comes with its tank
                            menuPlay(game.buySound);
                        } else {
                            menuPlay(game.errorSound);
                        }
                    }
                } else if (p.addItem(sel.type)) {
                    p.reduceMoney(sel.value);
                    if (sel.type == Items::PickAxeLarge && p.getItem(Items::BluePrint_1_5) != -1)
                        p.removeItem(p.getItem(Items::BluePrint_1_5));
                    if (sel.type == Items::DrillFast && p.getItem(Items::BluePrint_2_5) != -1)
                        p.removeItem(p.getItem(Items::BluePrint_2_5));
                    menuPlay(game.buySound);
                } else {
                    menuPlay(game.errorSound);
                }
            } else {
                menuPlay(game.errorSound);
            }
        }
        float num5 = 0.0f;
        refillAmount_ = 0.0f;
        if (sel.type == Items::OilRefill) {
            num5 = 120000.0f / (float)sel.value;
            refillAmount_ = (float)p.getMoney();
            if (refillAmount_ * num5 + (float)p.getLanternOilAmount() > (float)p.getLanternOilMaximum())
                refillAmount_ = (float)(p.getLanternOilMaximum() - p.getLanternOilAmount()) / num5;
        } else if (sel.type == Items::FuelRefill) {
            num5 = 5000.0f / (float)sel.value;
            refillAmount_ = (float)p.getMoney();
            if (refillAmount_ * num5 + (float)p.getFuelAmount() > (float)p.getFuelMaximum())
                refillAmount_ = (float)(p.getFuelMaximum() - p.getFuelAmount()) / num5;
        }
        if (game.keyXHit) {
            if (p.getMoney() > 0 && buyingAllowed_ && num5 > 0.0f && refillAmount_ > 0.0f) {
                if (sel.type == Items::OilRefill) {
                    p.reduceMoney((int)refillAmount_);
                    p.addOil((int)(refillAmount_ * num5));
                } else if (sel.type == Items::FuelRefill) {
                    p.reduceMoney((int)refillAmount_);
                    p.addFuel((int)(refillAmount_ * num5));
                }
                menuPlay(game.buySound);
            } else {
                menuPlay(game.errorSound);
            }
        }
    }
    if (game.keyBackHit || game.keyBHit || game.keyEscapeHit) {
        shopItems_ = nullptr;
        game.setGameState(GameState::GameLoop);
    }
}

void ShopMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    Minor& g = game;
    const int W = g.getScreenWidth(), H = g.getScreenHeight();
    const float scale = g.config().screenScale;
    float num = (float)(-W) * (1.0f - transition);
    if (!transitionIn) num = (float)W * (1.0f - transition);
    const int numI = (int)num;
    g.drawGame(elapsedMs);
    const xna::Color white = xna::Color::White();
    xna::Color gray;
    xna::Rectangle val;
    const float num4 = 0.1f, num5 = 0.1f, num6 = 0.07f;
    xna::Rectangle val2((int)(num5 * (float)W) + numI, (int)(num4 * (float)H), (int)(0.8f * (float)W), (int)(0.8f * (float)H));
    g.begin(sb);
    sb.Draw(g.menuTexture, val2, xna::Color(0, 0, 0, 192));
    menuText(g, sb, 18, "Shop", xna::Vector2((float)(int)(0.4f * (float)W) + num, (float)(int)(0.12f * (float)H)), white);
    menuText(g, sb, 14, "Money: " + menuInt(g.player->getMoney()),
             xna::Vector2((float)(int)(0.1f * (float)W) + num, (float)(int)(0.12f * (float)H)), white);
    if (shopItems_) {
        std::vector<Item>& it = *shopItems_;
        if (menuSubChoice_ >= (int)it.size()) menuSubChoice_ = (int)it.size() - 1;
        if (menuSubChoice_ < 0) menuSubChoice_ = 0;
        const bool haveSel = !it.empty();
        if (menuChoice == 0) {
            menuText(g, sb, 18, "Sell", xna::Vector2((float)(int)(0.4f * (float)W) + num, (float)(int)(0.17f * (float)H)), white);
            int sellable = 0;
            for (size_t i = 0; i < it.size(); i++)
                if (has(it[i].usage, ItemUse::Sellable)) sellable++;
            if (sellable > 0) {
                val.X = (int)(num5 * (float)W) + numI;
                val.Y = (int)(num4 * 2.0f * (float)H);
                val.Width = (int)(num6 * (float)W);
                val.Height = (int)(num6 * (float)W);
                while ((float)(sellable * val.Width + (int)(num5 * (float)W)) > (float)W * 0.9f) {
                    val.Width /= 2;
                    val.Height /= 2;
                }
                if (val.Height < 8) { val.Width = 8; val.Height = 8; }
                for (int j = 0; j < (int)it.size(); j++) {
                    if (!has(it[j].usage, ItemUse::Sellable)) continue;
                    xna::Rectangle v3 = val;
                    float e = 8.0f;
                    v3.X += (int)(e * scale) + numI;
                    v3.Y += (int)(e * scale);
                    v3.Width -= (int)(2.0f * e * scale);
                    v3.Height -= (int)(2.0f * e * scale);
                    sb.Draw(it[j].image, v3, xna::Color::White());
                    if (j == menuSubChoice_) {
                        gray = has(it[menuSubChoice_].usage, ItemUse::Sellable) ? xna::Color(0, 240, 0, 255)
                                                                                 : xna::Color(255, 96, 96, 255);
                        xna::Rectangle v4 = val;
                        e = 0.0f;
                        v4.X -= (int)(e * scale) + numI;  // sic: the C# subtracts the slide offset here
                        v4.Y -= (int)(e * scale);
                        v4.Width += (int)(2.0f * e * scale);
                        v4.Height += (int)(2.0f * e * scale);
                        sb.Draw(g.whiteTexture, v4, gray);
                    }
                    if (it[j].count > 1)
                        menuText(g, sb, 18, menuInt(it[j].count), xna::Vector2((float)val.X + num, (float)val.Y), white);
                    val.X += val.Width;
                }
                if (haveSel && has(it[menuSubChoice_].usage, ItemUse::Sellable)) {
                    int v = it[menuSubChoice_].value / 2;
                    std::string t = it[menuSubChoice_].name + "\n";
                    t += "Value: $" + menuInt(v) + "\n";
                    t += it[menuSubChoice_].description + "\n";
                    menuText(g, sb, 16, t,
                             xna::Vector2((num5 + 0.01f) * (float)W + num, (float)(val.Y + val.Height) + 0.01f * (float)W), white);
                }
            } else {
                menuText(g, sb, 18, "There are no items to be sold.",
                         xna::Vector2((num5 + 0.01f) * (float)W + num, 3.0f * (0.1f * (float)W)), white);
            }
        } else if (haveSel) {
            menuText(g, sb, 18, "Buy", xna::Vector2((float)(int)(0.4f * (float)W) + num, (float)(int)(0.17f * (float)H)), white);
            val.X = (int)(num5 * (float)W) + numI;
            val.Y = (int)(num4 * 2.0f * (float)H);
            val.Width = (int)(num6 * (float)W);
            val.Height = (int)(num6 * (float)W);
            for (int k = 0; k < (int)it.size(); k++) {
                xna::Rectangle v5 = val;
                float e = 8.0f;
                v5.X += (int)(e * scale);
                v5.Y += (int)(e * scale);
                v5.Width -= (int)(2.0f * e * scale);
                v5.Height -= (int)(2.0f * e * scale);
                sb.Draw(it[k].image, v5, xna::Color::White());
                if (k == menuSubChoice_) {
                    if (g.player->getMoney() >= it[menuSubChoice_].value && buyingAllowed_ && !maxItemsReached_)
                        gray = xna::Color(0, 240, 0, 255);
                    else
                        gray = xna::Color(255, 64, 64, 255);
                    sb.Draw(g.whiteTexture, val, gray);
                }
                val.X += val.Width;
            }
            std::string t = it[menuSubChoice_].name + "\n";
            t += "Value: $" + menuInt(it[menuSubChoice_].value) + "\n";
            t += it[menuSubChoice_].description + "\n";
            menuText(g, sb, 18, t,
                     xna::Vector2((num5 + 0.01f) * (float)W + num, (float)(val.Y + val.Height) + 0.01f * (float)W), white);
        }
        if (menuChoice == 0) {
            g.drawString(sb, 18, "{x} Sell Resources", xna::Vector2((float)W * 0.1f + num, (float)H * 0.75f), white);
            g.drawString(sb, 18, "{bl} Buy Menu", xna::Vector2((float)W * 0.67f + num, (float)H * 0.75f), white);
            g.drawString(sb, 18, "{a} Sell", xna::Vector2((float)W * 0.1f + num, (float)H * 0.85f), white);
            g.drawString(sb, 18, "{dleft} {dright} Move", xna::Vector2((float)W * 0.4f + num, (float)H * 0.8f), white);
        } else if (haveSel) {
            const Item& sel = it[menuSubChoice_];
            if (sel.type == Items::FuelRefill || sel.type == Items::OilRefill) {
                int amt = (int)refillAmount_;
                if (refillAmount_ > 0.0f)
                    g.drawString(sb, 18, "{x} Auto Refill: $" + menuInt(amt), xna::Vector2((float)W * 0.1f + num, (float)H * 0.75f),
                                 white);
                float width;
                if (sel.type == Items::OilRefill)
                    width = (float)g.player->getLanternOilMaximum() / (float)Item::getLanternCapacity(Items::LanternColossal) * 512.0f;
                else
                    width = (float)g.player->getFuelMaximum() / (float)Item::getFuelCapacity(Items::FuelTankColossal) * 512.0f;
                int bx = (int)(0.1f * (float)W) + numI;
                int by = (int)((float)H * 0.7f);
                by += (int)(8.0f * scale);
                xna::Rectangle r(bx + (int)(32.0f * scale), by, (int)(width * scale), (int)(16.0f * scale));
                sb.Draw(g.meter, r, xna::Color::Black());
                r = xna::Rectangle(bx + (int)(32.0f * scale), by, (int)(1.0f * scale), (int)(16.0f * scale));
                xna::Color c;
                float pct;
                if (sel.type == Items::OilRefill) { c = xna::Color::Blue(); pct = g.player->getLanternOilPercent(); }
                else { c = xna::Color::Green(); pct = g.player->getFuelPercent(); }
                r.Width = (int)(width * pct * scale);
                sb.Draw(g.meter, r, c);
                by -= (int)(8.0f * scale);
                r = xna::Rectangle(bx, by, (int)(32.0f * scale), (int)(32.0f * scale));
                sb.Draw(sel.type == Items::OilRefill ? g.oil : g.fuel, r, white);
            } else {
                int idx = g.player->getItem(sel.type);
                if (idx >= 0) {
                    int owned = g.player->getItems()[idx].count;
                    menuText(g, sb, 18, "Number Owned: " + menuInt(owned),
                             xna::Vector2((num5 + 0.01f) * (float)W + num, (float)H * 0.6f), white);
                }
            }
            g.drawString(sb, 18, "{bl} Sell Menu", xna::Vector2((float)W * 0.67f + num, (float)H * 0.75f), white);
            g.drawString(sb, 18, "{a} Buy", xna::Vector2((float)W * 0.1f + num, (float)H * 0.85f), white);
            g.drawString(sb, 18, "{dleft} {dright} Move", xna::Vector2((float)W * 0.4f + num, (float)H * 0.8f), white);
        }
        g.drawString(sb, 18, "{b} Exit", xna::Vector2((float)W * 0.78f + num, (float)H * 0.85f), white);
    }
    if (showingMessage_) g.drawMessage(sb, xna::Vector2(0.7f, 0.4f), message_, 1.0f);
    sb.End();
}

}  // namespace x360
