// InventoryMenu.cs port (see inventory_menu.h).
#include "x360/menus/inventory_menu.h"
#include "x360/menus/menu_util.h"
#include <xna/gamepad.h>

namespace x360 {

InventoryMenu::InventoryMenu(Minor& g, GameState previousState) : MenuBase(g, GameState::InventoryMenu, previousState) {
    menuChoice = 0;
}

MenuBase* makeInventoryMenu(Minor& g, GameState previous) { return new InventoryMenu(g, previous); }

void InventoryMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    Player& p = *game.player;
    xna::GamePadState pad = xna::GamePad::GetState(xna::PlayerIndex::One);
    if (game.keyBackPressed || game.keyEscapeHit) game.setGameState(GameState::GameLoop);
    if (pad.IsConnected()) {
        float lx = pad.LeftThumbstick().X;
        if (lx > 0.005f || lx < -0.005f) menuChange += deltaTime * 9.0f * lx;
        else menuChange = 0.0f;
    }
    if (game.keyLeftHit || menuChange <= -1.0f) {
        menuChoice--;
        if (menuChoice < 0) menuChoice = (int)p.getItems().size() - 1;
        menuPlay(game.clickSound);
    }
    if (game.keyRightHit || menuChange >= 1.0f) {
        menuChoice++;
        if (menuChoice >= (int)p.getItems().size()) menuChoice = 0;
        menuPlay(game.clickSound);
    }
    if (menuChange < -1.0f) menuChange = 0.0f;
    if (menuChange > 1.0f) menuChange = 0.0f;
    if (coolDownTime_ > 0) coolDownTime_ -= (int)(deltaTime * 1000.0f);
    if (coolDownTime_ <= 0 && game.keyEnterHit) {
        coolDownTime_ = 1000;
        if (p.setCurrentItem(menuChoice)) {
            game.setGameState(GameState::GameLoop);
            menuPlay(playerEnv.equipItemSound);
        } else {
            menuPlay(game.errorSound);
        }
    }
    if (game.keyBHit) game.setGameState(GameState::GameLoop);
}

void InventoryMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    Minor& g = game;
    const int W = g.getScreenWidth(), H = g.getScreenHeight();
    float num = (float)(-W) * (1.0f - transition);
    if (!transitionIn) num = (float)W * (1.0f - transition);
    const int numI = (int)num;
    g.drawGame(elapsedMs);
    const xna::Color white = xna::Color::White();
    const float num2 = 0.8f, num3 = 0.8f, num4 = 0.1f, num5 = 0.1f, num6 = 0.08f;
    const int num7 = (int)(num2 / num6);
    xna::Rectangle val;
    xna::Rectangle val2((int)(num5 * (float)W) + numI, (int)(num4 * (float)H), (int)(num2 * (float)W), (int)(num3 * (float)H));
    g.begin(sb);
    sb.Draw(g.menuTexture, val2, xna::Color(0, 0, 0, 192));
    menuText(g, sb, 18, "Inventory", xna::Vector2((float)(int)(0.4f * (float)W) + num, (float)(int)(0.12f * (float)H)), white);
    menuText(g, sb, 16, "$" + menuInt(g.player->getMoney()),
             xna::Vector2((float)(int)(0.1f * (float)W) + num, (float)(int)(0.13f * (float)H)), white);
    std::vector<Item>& items = g.player->getItems();
    val.X = (int)(num5 * (float)W) + numI;
    val.Y = (int)(num4 * 2.0f * (float)H);
    val.Width = (int)(num6 * (float)W);
    val.Height = (int)(num6 * (float)W);
    for (int i = menuChoice - num7 / 2 + 1; i < menuChoice + num7 / 2; i++) {
        if (i >= 0 && i < (int)items.size()) {
            xna::Color gray(255, 255, 255, 130);
            if (i == menuChoice) {
                gray = xna::Color(255, 255, 255, 255);
                sb.Draw(g.whiteTexture, val, xna::Color::White());
            }
            sb.Draw(items[i].image, val, gray);
            if (items[i].count > 1) menuText(g, sb, 18, menuInt(items[i].count), xna::Vector2((float)val.X + num, (float)val.Y), white);
        }
        val.X += val.Width;
    }
    if (menuChoice >= 0 && menuChoice < (int)items.size()) {
        const Item& it = items[menuChoice];
        std::string t = it.name + "\n";
        if (it.value > 0) t += "Value: $" + menuInt(it.value / 2) + "\n";
        t += it.description + "\n";
        t += "\n";
        if (it.usage & ItemUse::Usable) t += "Can be equipped.\n";
        if (it.usage & ItemUse::Sellable) t += "Can be sold at the store.\n";
        menuText(g, sb, 16, t, xna::Vector2((num5 + 0.01f) * (float)W + num, (float)(val.Y + val.Height) + 0.01f * (float)W), white);
    }
    g.drawString(sb, 18, "{dleft} {dright} Move", xna::Vector2((float)W * 0.4f + num, (float)H * 0.8f), white);
    g.drawString(sb, 18, "{a} Select", xna::Vector2((float)W * 0.1f + num, (float)H * 0.85f), white);
    g.drawString(sb, 18, "{b} Exit", xna::Vector2((float)W * 0.78f + num, (float)H * 0.85f), white);
    sb.End();
}

}  // namespace x360
