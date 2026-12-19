// LoadMenu.cs port over one fixed folder (slots from save_menu.h). No sign-in, no storage selector.
#include "x360/menus/load_menu.h"
#include "x360/menus/save_menu.h"

namespace x360 {
namespace {

class LoadMenu : public MenuBase {
public:
    LoadMenu(Minor& g, GameState prev) : MenuBase(g, GameState::LoadMenu, prev) {}

    void update(float dt) override {
        MenuBase::update(dt);
        const std::string& dir = game.config().saveDir;
        if (!listed_) { game.joinSave(); slots_ = listSaveSlots(dir); listed_ = true; }  // FW: never list (and repair) under a pending write
        if (failed_) {
            if (game.keyEnterHit || game.keyBHit || game.keyBackHit || game.keyEscapeHit) { failed_ = false; slots_ = listSaveSlots(dir); }
            return;
        }
        if (!confirmDelete_) {
            // C#: the Back button (held, not an edge) leaves for the game; the B/Back edge below then sends it to the main menu.
            if (xna::GamePad::GetState(xna::PlayerIndex::One).Back() || game.keyEscapeHit) {
                playClick(game);
                game.setGameState(GameState::GameLoop);
            }
        }
        if (confirmDelete_) {
            if (game.keyBackHit || game.keyBHit || game.keyEscapeHit) {
                confirmDelete_ = false;
                playClick(game);
            }
            if (!game.keyEnterHit) return;
            if (!deleteSaveSlot(dir, slots_, menuChoice)) { game.setGameState(GameState::GameLoop); return; }
            slots_ = listSaveSlots(dir);
            confirmDelete_ = false;
            if (menuChoice >= (int)slots_.size()) menuChoice = (int)slots_.size() - 1;
            playAffirm(game);
            return;
        }
        menuChange = stickRepeat(menuChange, dt);
        const int count = (int)slots_.size();
        if (game.keyUpHit || menuChange >= 1.0f) {
            menuChoice--;
            if (menuChoice < 0) menuChoice = count - 1;
            else playClick(game);
        }
        if (game.keyDownHit || menuChange <= -1.0f) {
            menuChoice++;
            if (menuChoice >= count) menuChoice = 0;
            else playClick(game);
        }
        if (menuChange < -1.0f) menuChange = 0.0f;
        if (menuChange > 1.0f) menuChange = 0.0f;
        if (readyToLoad_) {
            readyToLoad_ = false;
            if (menuChoice >= 0 && menuChoice < count && game.loadGame(slots_[menuChoice].file)) {
                game.setGameState(GameState::GameLoop);
                return;
            }
            failed_ = true;
            return;
        }
        if ((game.keyEnterHit || game.keyStartHit) && count > 0) {
            playAffirm(game);
            readyToLoad_ = true;
        }
        if (game.keyBackHit || game.keyBHit || game.keyEscapeHit) {
            playClick(game);
            game.setGameState(GameState::MainMenu);
        }
        if (!game.keyYHit || count <= 0) return;
        confirmDelete_ = true;
        playClick(game);
    }

    void draw(xna::SpriteBatch& sb, int) override {
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Load game", xna::Vector2((float)(game.getScreenWidth() / 2), H * 0.1f), colText(transition));
        float y = 0.0f;
        for (int i = 0; i < (int)slots_.size(); i++) {
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (menuChoice == i) { c = colTextSel(transition); x = 16.0f; }
            drawText(sb, game, 18, slots_[i].name, xna::Vector2((float)(game.getScreenWidth() / 3) + x, (float)(game.getScreenHeight() / 4) + y), c);
            y += 24.0f;
        }
        if (slots_.empty())
            drawText(sb, game, 18, "There are no saved games to be loaded.", xna::Vector2(W * 0.1f, (float)(game.getScreenHeight() / 4) + y),
                     colText(transition));
        if (confirmDelete_) {
            sb.Draw(game.dark, xna::Rectangle(0, 0, game.getScreenWidth(), game.getScreenHeight()), xna::Color(0, 0, 0, 200));
            game.drawString(sb, 18, "Delete saved game?", xna::Vector2(W * 0.1f, H * 0.5f), xna::Color::White());
            game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.8f), xna::Color::White());
            game.drawString(sb, 18, "{a} Confirm Delete", xna::Vector2(W * 0.1f, H * 0.85f), xna::Color::White());
        } else {
            if (!slots_.empty()) {
                game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.7f), colText(transition));
                game.drawString(sb, 18, "{a} Load", xna::Vector2(W * 0.1f, H * 0.75f), colText(transition));
            }
            game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
            if (!slots_.empty()) game.drawString(sb, 18, "{y} Delete", xna::Vector2(W * 0.1f, H * 0.85f), colText(transition));
        }
        if (readyToLoad_) {
            game.drawMessage(sb, xna::Vector2(3.0f, 1.0f), "", 1.0f);
            drawText(sb, game, 18, "Loading...",
                     xna::Vector2((float)(game.getScreenWidth() / 2) - 64.0f * game.config().screenScale, H * 0.5f), xna::Color::White());
        } else if (failed_) {
            game.drawMessage(sb, xna::Vector2(0.6f, 0.31f), "\nThis saved game could not be loaded.\n\n\n{a} Back", 1.0f);
        }
        sb.End();
    }
    const char* name() const override { return "load"; }

private:
    std::vector<SaveSlot> slots_;
    bool listed_ = false, failed_ = false;
    bool confirmDelete_ = false, readyToLoad_ = false;
};

}  // namespace

MenuBase* makeLoadMenu(Minor& g, GameState prev) { return new LoadMenu(g, prev); }

}  // namespace x360
