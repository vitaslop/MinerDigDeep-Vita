// TutorialScreen (D360 TutorialScreen.cs): the 23 tutorial / hint pages drawn over the fly-over camera. The factory sets
// the start page from Minor.tutorialScreen (Minor.Update: setScreenNumber(this.tutorialScreen)).
#pragma once
#include <string>
#include "x360/menus/menu_base.h"
#include "x360/minor.h"

namespace x360 {

class TutorialScreen : public MenuBase {
public:
    TutorialScreen(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "tutorial"; }
    int getScreenNumber() const { return screenNumber_; }
    void setScreenNumber(int n) { screenNumber_ = n; }
    std::string pageText() const;  // the body text of the current page (draw and host test)

private:
    int coolDownTime_ = 0;
    int screenNumber_ = 0;
    int screenCount_ = 8;
};

MenuBase* makeTutorialScreen(Minor& game, GameState previous);
// Minor.drawGame's camera uses currentMenu.getScreenNumber(): -1 when `m` is not the tutorial screen.
int tutorialScreenNumber(const MenuBase* m);

}  // namespace x360
