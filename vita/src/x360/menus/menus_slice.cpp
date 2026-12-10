// K8 slice menus (see menus_slice.h). Ported screens keep the C# text and keys; stubs say which card replaces them.
#include "x360/menus/menus_slice.h"
#include "x360/minor.h"

namespace x360 {

float MenuBase::transitionTime = 0.2f;
const char* kSlotFile = "game0.sav";

namespace {

// Draws the world behind the menu when Minor.Draw does not (it does for Main/Load/Options/Save/Help/Splash).
void drawBehind(Minor& g, int ms) {
    GameState s = g.getGameState();
    bool drawn = s == GameState::LoadMenu || s == GameState::MainMenu || s == GameState::OptionsMenu ||
                 s == GameState::SaveMenu || s == GameState::HelpScreen || s == GameState::SplashScreen;
    if (!drawn && g.player) g.drawGame(ms);
}

class MessageStub : public MenuBase {
public:
    MessageStub(Minor& g, GameState st, GameState prev, const char* text, GameState back)
        : MenuBase(g, st, prev), text_(text), back_(back) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (game.keyEnterHit || game.keyBHit || game.keyBackHit) game.setGameState(back_);
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        drawBehind(game, ms);
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.9f, 0.4f), text_, transition);
        sb.End();
    }
    const char* name() const override { return "stub"; }
private:
    const char* text_;
    GameState back_;
};

// MainMenu while a game runs: the slice's pause menu (K9 replaces it with the 360 main menu).
class PauseMenu : public MenuBase {
public:
    PauseMenu(Minor& g, GameState prev) : MenuBase(g, GameState::MainMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (game.keyUpHit) menuChoice = (menuChoice + 4) % 5;
        if (game.keyDownHit) menuChoice = (menuChoice + 1) % 5;
        if (game.keyBHit || game.keyStartHit) { game.setGameState(GameState::GameLoop); return; }
        if (!game.keyEnterHit) return;
        switch (menuChoice) {
        case 0: game.setGameState(GameState::GameLoop); break;
        case 1: game.setGameState(GameState::SaveMenu); break;  // saved from the Save menu state, as the 360
        case 2: game.setGameState(GameState::LoadMenu); break;
        case 3:
            game.startGameInProgress = 2;  // newGame's "second call keeps the splash map" rule: force a new map
            game.newGame();
            game.setGameState(GameState::GameLoop);
            break;
        default: game.setGameState(GameState::ExitGame); break;
        }
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        (void)ms;
        static const char* items[5] = {"Continue", "Save Game", "Load Game", "New Game", "Exit Game"};
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.6f, 0.5f), "\n  Paused\n", transition);
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        for (int i = 0; i < 5; i++) {
            xna::Color c = i == menuChoice ? xna::Color(255, 220, 60, (uint8_t)(255 * transition))
                                           : xna::Color(255, 255, 255, (uint8_t)(255 * transition));
            game.drawString(sb, 18, items[i], xna::Vector2(0.5f * W - 0.25f * H, (0.4f + 0.06f * i) * H), c);
        }
        game.drawString(sb, 16, "{a} Select   {b} Back", xna::Vector2(0.5f * W - 0.25f * H, 0.72f * H),
                        xna::Color(255, 255, 255, (uint8_t)(255 * transition)));
        sb.End();
    }
    const char* name() const override { return "pause(stub)"; }
};

// SaveMenu: saves to the one slot at once (SaveMenu.cs slot list is K9), then back to the game.
class SaveStub : public MenuBase {
public:
    SaveStub(Minor& g, GameState prev) : MenuBase(g, GameState::SaveMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (!done_) {
            done_ = true;
            ok_ = game.saveGame(kSlotFile);
        }
        if (game.keyEnterHit || game.keyBHit || timer_ > 0.8f) game.setGameState(GameState::GameLoop);
        timer_ += dt;
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        (void)ms;
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.6f, 0.2f), ok_ ? "\n  Game saved" : "\n  Saving failed", transition);
        sb.End();
    }
    const char* name() const override { return "save(stub)"; }
private:
    bool done_ = false, ok_ = false;
    float timer_ = 0.0f;
};

class LoadStub : public MenuBase {
public:
    LoadStub(Minor& g, GameState prev) : MenuBase(g, GameState::LoadMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (tried_) {
            if (game.keyEnterHit || game.keyBHit) game.setGameState(GameState::GameLoop);
            return;
        }
        tried_ = true;
        if (game.loadGame(kSlotFile)) {
            if (game.getGameState() == GameState::LoadMenu) game.setGameState(GameState::GameLoop);
        }
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        (void)ms;
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.7f, 0.25f), "\n  No saved game to load\n\n  {a} Back", transition);
        sb.End();
    }
    const char* name() const override { return "load(stub)"; }
private:
    bool tried_ = false;
};

// TutorialScreen (K11): dismissed at once, like the golden harness does.
class TutorialStub : public MenuBase {
public:
    TutorialStub(Minor& g, GameState prev) : MenuBase(g, GameState::TutorialScreen, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (game.log) game.log("x360: tutorial %d skipped (TutorialScreen is card K11)", game.tutorialScreen);
        game.setGameState(GameState::GameLoop);
    }
    void draw(xna::SpriteBatch& sb, int ms) override { (void)sb; drawBehind(game, ms); }
    const char* name() const override { return "tutorial(stub)"; }
};

// InventoryMenu (K11): equips the next usable item (setCurrentItem as InventoryMenu's A does), then back.
class InventoryStub : public MenuBase {
public:
    InventoryStub(Minor& g, GameState prev) : MenuBase(g, GameState::InventoryMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (done_) return;
        done_ = true;
        Player& p = *game.player;
        int n = (int)p.getItems().size();
        int start = p.currentItemIndex();
        for (int k = 1; k <= n; k++) {
            int i = (start + k + n) % n;
            if (i < 0) continue;
            if ((p.getItems()[i].usage & ItemUse::Usable) && p.setCurrentItem(i)) break;
        }
        game.setGameState(GameState::GameLoop);
    }
    void draw(xna::SpriteBatch& sb, int ms) override { (void)sb; drawBehind(game, ms); }
    const char* name() const override { return "inventory(stub)"; }
private:
    bool done_ = false;
};

// PlayerUnconsciousMenu.cs (ported; base state TeleporterMenu is the C#'s).
class PlayerUnconsciousMenu : public MenuBase {
public:
    PlayerUnconsciousMenu(Minor& g, GameState prev) : MenuBase(g, GameState::TeleporterMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        Player& p = *game.player;
        if (p.DiedByTeleporter) {
            game.setGameState(previousState);
            p.isDead = false;
        }
        if (game.keyEnterHit) {
            p.DiedByBoulder = false;
            p.DiedByFall = false;
            p.DiedByTeleporter = false;
            p.isDead = false;
            game.setGameState(previousState);
        }
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        game.drawGame(ms);
        Player& p = *game.player;
        game.begin(sb);
        sb.Draw(game.dark, xna::Rectangle(-100, 0, game.getScreenWidth() * 3, game.getScreenHeight()),
                xna::Color(0, 0, 0, (uint8_t)(255.0f * transition)));
        std::string text;
        if (!p.DiedByTeleporter) {
            if (p.getLanternOilAmount() < 10) {
                if (p.DiedByBoulder) text = "Digging under boulders in the\ndark is dangerous.";
                if (p.DiedByFall) text = "You have fallen from a great\nheight in the dark.";
            } else {
                if (p.DiedByBoulder) text = "You were hit by a falling boulder.";
                if (p.DiedByFall) text = "You have fallen from a great height.";
            }
            game.drawMessage(sb, xna::Vector2(1.0f, 1.0f),
                             "\n\n" + text +
                                 "\nYou have fallen unconscious.\n\nFortunately you have been rescued and\nreturned to the "
                                 "surface.\n\nUnfortunately the resources you\nmined have been lost.\n\n\n{a} Continue",
                             transition);
        } else {
            game.setGameState(previousState);
            p.isDead = false;
        }
        if (!transitionIn)
            sb.Draw(game.dark, xna::Rectangle(0, 0, game.getScreenWidth(), game.getScreenHeight()),
                    xna::Color(255, 255, 255, (uint8_t)(255.0f * transition)));
        sb.End();
    }
    const char* name() const override { return "unconscious"; }
};

// PlayerResetMenu.cs (LT+RT underground; Vita: SELECT+L+R).
class PlayerResetMenu : public MenuBase {
public:
    PlayerResetMenu(Minor& g, GameState prev) : MenuBase(g, GameState::TeleporterMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        Player& p = *game.player;
        if (game.keyEnterHit) {
            p.kill();
            p.DiedByBoulder = false;
            p.DiedByFall = false;
            p.DiedByTeleporter = false;
            p.isDead = false;
            game.setGameState(previousState);
        }
        if (game.keyBackHit || game.keyBHit) game.setGameState(previousState);
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        game.drawGame(ms);
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.8f, 0.4f),
                         "By waiting for rescue\nyou will lose your mined resources,\nbut return to the surface.\n\n\n{a} "
                         "Continue\n{b} Back",
                         transition);
        sb.End();
    }
    const char* name() const override { return "reset"; }
};

// TeleporterMenu.cs.
class TeleporterMenu : public MenuBase {
public:
    TeleporterMenu(Minor& g, GameState prev) : MenuBase(g, GameState::TeleporterMenu, prev) {}
    void update(float dt) override {
        MenuBase::update(dt);
        if (game.keyEnterHit) {
            game.player->teleport();
            game.player->DiedByTeleporter = true;
            game.setGameState(previousState);
        }
        if (game.keyBackHit || game.keyBHit) game.setGameState(previousState);
    }
    void draw(xna::SpriteBatch& sb, int ms) override {
        game.drawGame(ms);
        game.begin(sb);
        game.drawMessage(sb, xna::Vector2(0.8f, 0.4f),
                         "Do you wish to teleport with\nyour resources to the surface?\n\n\n\n{a} Continue\n{b} Back",
                         transition);
        sb.End();
    }
    const char* name() const override { return "teleporter"; }
};

}  // namespace

MenuBase* makeStubMenu(Minor& g, GameState s, GameState prev) {
    switch (s) {
    case GameState::MainMenu: return new PauseMenu(g, prev);
    case GameState::SaveMenu: return new SaveStub(g, prev);
    case GameState::LoadMenu: return new LoadStub(g, prev);
    case GameState::TutorialScreen: return new TutorialStub(g, prev);
    case GameState::InventoryMenu: return new InventoryStub(g, prev);
    case GameState::PlayerUnconsciousMenu: return new PlayerUnconsciousMenu(g, prev);
    case GameState::PlayerResetMenu: return new PlayerResetMenu(g, prev);
    case GameState::TeleporterMenu: return new TeleporterMenu(g, prev);
    case GameState::ShopMenu:
        return new MessageStub(g, s, prev, "\n  The store is not ported yet (card K11).\n\n  {b} Back", GameState::GameLoop);
    case GameState::FoundCrystalMenu:
        return new MessageStub(g, s, prev, "\n  You found the crystal!\n  (end scenes: card K11)\n\n  {a} Continue",
                               GameState::GameLoop);
    default:
        return new MessageStub(g, s, prev, "\n  This screen is not ported yet (card K9).\n\n  {b} Back", GameState::GameLoop);
    }
}


}  // namespace x360
