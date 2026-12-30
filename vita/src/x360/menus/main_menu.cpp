// MainMenu.cs port. Dropped: trial/purchase/upsell screens (isTrialMode is false in the port), Guide.IsVisible.
#include "x360/menus/main_menu.h"
#include "x360/menus/credits.h"
#include "x360/menus/dev_menu.h"
#include "x360/menus/help_screen.h"
#include "x360/menus/load_menu.h"
#include "x360/menus/options_menu.h"
#include "x360/menus/save_menu.h"
#include "x360/menus/splash.h"

namespace x360 {

MenuHooks& menuHooks() {
    static MenuHooks h;
    return h;
}

namespace {

class MainMenu : public MenuBase {
public:
    MainMenu(Minor& g, GameState prev) : MenuBase(g, GameState::MainMenu, prev) {
        MenuHooks& h = menuHooks();
        splashScreenMusic_ = h.introPlaying && h.introPlaying(g);
        menuChoice = 0;
        if (!game.isGameRunning()) menuChoice = 1;
        pcEntry_ = h.pcAvailable && h.switchToPc && h.pcAvailable();
    }

    void update(float dt) override {
        MenuBase::update(dt);
        // GAME: hidden dev menu (DEVMENU.md): while open it owns input and drawing; closed = the chord test only
        if (dev_) {
            devChordPressed(game, prevDown_);
            dev_->update(dt);
            if (dev_->closed()) dev_.reset();
            return;
        }
        if (devChordPressed(game, prevDown_)) { dev_.reset(new DevMenu(game)); return; }
        MenuHooks& h = menuHooks();
        if (splashScreenMusic_ && transitionIn && h.introStart && h.introPlaying && !h.introPlaying(game)) h.introStart(game);
        if ((game.keyBackHit || game.keyEscapeHit || game.keyBHit) && game.isGameRunning())
            game.setGameState(GameState::GameLoop);
        menuChange = stickRepeat(menuChange, dt);
        // GAME: L1k slot 6 (the trial's "Unlock game" slot in the C#) holds "PC version" when available
        const bool pc = pcOn();
        if (game.keyUpHit || menuChange >= 1.0f) {
            menuChoice--;
            if (menuChoice == 6 && !pc) menuChoice--;  // the "Unlock game" slot only exists in the trial
            if (menuChoice < 0) menuChoice = 0;
            else playClick(game);
        }
        if (!game.isGameRunning() && menuChoice == 0) menuChoice = 1;
        if (game.keyDownHit || menuChange <= -1.0f) {
            menuChoice++;
            if (menuChoice == 6 && !pc) menuChoice++;
            if (menuChoice > 7) menuChoice = 7;
            else playClick(game);
        }
        if (menuChange < -1.0f) menuChange = 0.0f;
        if (menuChange > 1.0f) menuChange = 0.0f;
        if (menuChoice == 6 && !pc) menuChoice--;
        if (!game.keyEnterHit && !game.keyStartHit) return;
        if (menuChoice == 0 && game.isGameRunning()) game.setGameState(GameState::GameLoop);
        if (menuChoice == 1) {
            game.newGame();
            game.setGameState(GameState::TutorialScreen);
            game.tutorialScreen = 1;
            if (h.introStop) h.introStop(game);
        } else if (menuChoice == 2) {
            game.setGameState(GameState::LoadMenu);
        } else if (menuChoice == 3) {
            game.setGameState(GameState::HelpScreen);
        } else if (menuChoice == 4) {
            game.setGameState(GameState::OptionsMenu);
        } else if (menuChoice == 5) {
            game.setGameState(GameState::Credits);
        } else if (menuChoice == 6 && pc) {  // GAME: L1k save the choice, leave; main360 relaunches as the PC game
            h.switchToPc(game);
            game.setGameState(GameState::ExitGame);
        } else if (menuChoice == 7) {
            if (game.isGameRunning()) game.shutDownGame();
            else game.setGameState(GameState::ExitGame);
        }
        playClick(game);
    }

    void draw(xna::SpriteBatch& sb, int) override {
        if (dev_) { dev_->draw(sb); return; }
        static const char* items[6] = {"Continue", "New game", "Load", "Help", "Options", "Credits"};
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Miner: Dig Deep",
                 xna::Vector2((float)(game.getScreenWidth() / 2) - 96.0f * game.config().screenScale, H * 0.1f), colText(transition));
        float y = 0.0f;
        const bool pc = pcOn();
        for (int choice = 0; choice < 8; choice++) {  // slots 0..5, [6 = L1k PC entry], Exit (7), one 24 px step each
            if (choice == 6 && !pc) continue;
            const int i = choice;
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (menuChoice == choice) { c = colTextSel(transition); x = 16.0f; }
            const char* label = i < 6 ? items[i] : i == 6 ? "PC version"  // GAME: L1k port string
                                                          : (game.isGameRunning() ? "End Current Game" : "Exit");
            if (i == 0 && !game.isGameRunning()) c.A = 0;
            drawText(sb, game, 18, label, xna::Vector2((float)(game.getScreenWidth() / 2) + x, (float)(game.getScreenHeight() / 3) + y), c);
            y += 24.0f;
        }
        game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
        game.drawString(sb, 18, "{a} Select", xna::Vector2(W * 0.1f, H * 0.85f), colText(transition));
        game.drawString(sb, 14, "Version 1.04", xna::Vector2(W * 0.7f, H * 0.85f), colText(transition));
        sb.End();
    }
    const char* name() const override { return "main"; }

private:
    bool splashScreenMusic_ = false;
    std::unique_ptr<DevMenu> dev_;  // GAME: open dev menu, null in normal play
    bool prevDown_ = false;
    bool pcEntry_ = false;  // L1k: PC pack present and main360 set the switch hook
    // Only on the title menu: a running 360 game is saved by the player through the Save menu (no autosave on the 360),
    // and "End Current Game" brings this menu back without a running game.
    bool pcOn() const { return pcEntry_ && !game.isGameRunning(); }
};

}  // namespace

MenuBase* makeMainMenu(Minor& g, GameState prev) { return new MainMenu(g, prev); }

void registerMenus1() {
    menuDispatch[(int)GameState::MainMenu] = &makeMainMenu;
    menuDispatch[(int)GameState::OptionsMenu] = &makeOptionsMenu;
    menuDispatch[(int)GameState::SaveMenu] = &makeSaveMenu;
    menuDispatch[(int)GameState::LoadMenu] = &makeLoadMenu;
    menuDispatch[(int)GameState::SplashScreen] = &makeSplashScreen;
    menuDispatch[(int)GameState::Credits] = &makeCreditsScreen;
    menuDispatch[(int)GameState::HelpScreen] = &makeHelpScreen;
}

}  // namespace x360
