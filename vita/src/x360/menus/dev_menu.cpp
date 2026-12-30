// GAME: hidden dev menu body (see dev_menu.h). Cheats and the warp use the player's own functions; the Vita switches are
// the Options dev tunables (shared table in options_menu.cpp) plus the quality ladder (Minor::setQuality).
#include "x360/menus/dev_menu.h"
#include <cstdio>
#include "x360/menus/options_menu.h"
#include "x360/player.h"
#include "x360/world.h"

namespace x360 {

DevMenu::DevMenu(Minor& g) : game(g) {}

int DevMenu::rows() const { return kFirstTune + devTuneCount() + 2; }

void DevMenu::activate(int dir) {
    const int nt = devTuneCount();
    if (sel_ >= kFirstTune && sel_ < kFirstTune + nt) { devTuneStep(game, sel_ - kFirstTune, dir); return; }
    if (sel_ == kFirstTune + nt + 1) { if (dir == 0) closed_ = true; return; }
    if (sel_ == kFirstTune + nt) { if (dir == 0) devTuneReset(game); return; }
    if (sel_ == kQuality) {
        const int q = game.quality() + (dir < 0 ? -1 : 1);
        game.setQuality(q < 0 ? game.maxQuality() : q > game.maxQuality() ? 0 : q);
        status_ = "Quality " + std::to_string(game.quality());
        return;
    }
    if (dir != 0) return;
    if (!game.isGameRunning() || !game.player) { status_ = "Start or load a game first"; return; }
    Player& p = *game.player;
    if (sel_ == kMoney) { p.increaseMoney(kMoneyAmount); status_ = "Money +1000"; }
    else if (sel_ == kFuel) { p.addFuel(p.getFuelMaximum()); status_ = "Fuel full"; }
    else if (sel_ == kOil) { p.addOil(p.getLanternOilMaximum() - p.getLanternOilAmount()); status_ = "Lantern oil full"; }
    else if (sel_ == kWarp) {  // the same spot Player::kill/teleport use (surface, middle of the map), none of their side effects
        p.position.X = (float)(tileSize * (worldWidth / 2));
        p.position.Y = (float)(tileSize * earthTop);
        p.velocity.X = 0.0f;
        p.velocity.Y = 0.0f;
        status_ = "Warped to the surface";
    }
}

void DevMenu::update(float dt) {
    if (game.keyBHit || game.keyEscapeHit) { closed_ = true; return; }
    if (swallowDown_ && game.keyDownHit) { swallowDown_ = false; return; }
    menuChange_ = stickRepeat(menuChange_, dt);
    const int n = rows();
    if (game.keyUpHit || menuChange_ >= 1.0f) sel_ = sel_ > 0 ? sel_ - 1 : 0;
    if (game.keyDownHit || menuChange_ <= -1.0f) sel_ = sel_ < n - 1 ? sel_ + 1 : n - 1;
    if (menuChange_ < -1.0f || menuChange_ > 1.0f) menuChange_ = 0.0f;
    if (game.keyLeftHit) activate(-1);
    else if (game.keyRightHit) activate(1);
    else if (game.keyEnterHit) activate(0);
}

void DevMenu::draw(xna::SpriteBatch& sb) {
    const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
    const int nt = devTuneCount(), n = rows(), visible = 8;
    game.begin(sb);
    drawText(sb, game, 18, "Dev menu", xna::Vector2(W / 2, 0.06f * H), colText(1.0f));
    int top = sel_ - visible + 1;
    if (top < 0) top = 0;
    for (int r = 0; r < visible && top + r < n; r++) {
        const int i = top + r;
        char buf[96];
        if (i == kMoney) snprintf(buf, sizeof buf, "Cheat: +%d money", kMoneyAmount);
        else if (i == kFuel) snprintf(buf, sizeof buf, "Cheat: refill fuel");
        else if (i == kOil) snprintf(buf, sizeof buf, "Cheat: refill lantern oil");
        else if (i == kWarp) snprintf(buf, sizeof buf, "Warp: to the surface");
        else if (i == kQuality) snprintf(buf, sizeof buf, "Graphics quality: %d of %d", game.quality(), game.maxQuality());
        else if (i < kFirstTune + nt) snprintf(buf, sizeof buf, "%s: %d%%", devTuneLabel(i - kFirstTune), devTuneValue(i - kFirstTune));
        else snprintf(buf, sizeof buf, "%s", i == kFirstTune + nt ? "Reset dev values" : "Close");
        xna::Color c = colText(1.0f);
        float x = 0.0f;
        if (sel_ == i) { c = colTextSel(1.0f); x = 16.0f; }
        drawText(sb, game, 18, buf, xna::Vector2(W / 2 + x, H / 6 + 30.0f * r), c);
    }
    if (!status_.empty()) drawText(sb, game, 18, status_, xna::Vector2(W * 0.1f, H * 0.7f), colText(1.0f));
    game.drawString(sb, 18, "{dup} and {ddown} Move   {dleft} and {dright} Change   {a} Select", xna::Vector2(W * 0.1f, H * 0.8f), colText(1.0f));
    game.drawString(sb, 18, "{b} Close", xna::Vector2(W * 0.1f, H * 0.85f), colText(1.0f));
    sb.End();
}

}  // namespace x360
