// GAME: hidden dev menu: L + R + D-pad Down on the main menu. Not a game state: MainMenu
// owns one while it is open and hands it update/draw. Closed = nothing drawn, only the chord check in MainMenu::update.
#pragma once
#include <memory>
#include "x360/menus/menus1_common.h"
namespace x360 {

class DevMenu {
public:
    // Rows: 0 money, 1 fuel, 2 lantern oil, 3 warp to the surface, 4 graphics quality, then the dev tunables
    // (devTuneCount), then "Reset dev values" and "Close".
    enum { kMoney = 0, kFuel, kOil, kWarp, kQuality, kFirstTune };
    explicit DevMenu(Minor& g);
    void update(float dt);             // reads game.key*Hit like every menu
    void draw(xna::SpriteBatch& sb);
    bool closed() const { return closed_; }
    int rows() const;
    int selected() const { return sel_; }
    const std::string& status() const { return status_; }
    static const int kMoneyAmount = 1000;
private:
    void activate(int dir);            // dir -1/+1 = left/right, 0 = A
    Minor& game;
    int sel_ = 0;
    bool closed_ = false;
    bool swallowDown_ = true;          // the chord's own D-pad Down release must not move the selection
    float menuChange_ = 0.0f;
    std::string status_;
};

// L + R held and D-pad Down newly pressed (prevDown carries the last frame's Down). Three bool tests per frame.
inline bool devChordPressed(const Minor& g, bool& prevDown) {
    const bool down = g.keyDownPressed;
    const bool fire = g.keyTLPressed && g.keyTRPressed && down && !prevDown;
    prevDown = down;
    return fire;
}

}  // namespace x360
