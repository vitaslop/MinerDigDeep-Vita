// SaveMenu.cs port over one fixed folder: no sign-in, no storage selector, no free-space probe.
#include "x360/menus/save_menu.h"
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

namespace x360 {

const int kMaxSavedGames = 8;

static std::string join(const std::string& dir, const std::string& f) {
    return dir.empty() || dir[dir.size() - 1] == '/' ? dir + f : dir + "/" + f;
}

// GAME: X2 a kill inside Minor::writeSaveFile leaves only gameN.sav.bak (+ .tmp): nothing read those, and the list
// stopped at the gap, hiding every higher slot. Returns the number of slots put back.
int recoverSaveSlots(const std::string& saveDir) {
    int n = 0;
    for (int i = 0; i < kMaxSavedGames; i++) {
        const std::string p = join(saveDir, "game" + std::to_string(i) + ".sav");
        const std::string bak = p + ".bak", tmp = p + ".tmp";
        struct stat st;
        if (stat(p.c_str(), &st) != 0 && stat(bak.c_str(), &st) == 0 && rename(bak.c_str(), p.c_str()) == 0) n++;
        remove(tmp.c_str());
    }
    return n;
}

std::vector<SaveSlot> listSaveSlots(const std::string& saveDir) {
    std::vector<SaveSlot> out;
    for (int n = 0; n < kMaxSavedGames; n++) {
        SaveSlot s;
        s.file = "game" + std::to_string(n) + ".sav";
        struct stat st;
        if (stat(join(saveDir, s.file).c_str(), &st) != 0) break;  // the C# stops at the first gap
        char when[32] = "";
        time_t t = st.st_mtime;
        struct tm* lt = localtime(&t);
        if (lt) strftime(when, sizeof when, "%m/%d/%Y %H:%M:%S", lt);
        s.name = "game " + std::to_string(n + 1) + "   " + when;
        out.push_back(s);
    }
    return out;
}

static bool copyFile(const std::string& from, const std::string& to) {
    FILE* f = fopen(from.c_str(), "rb");
    if (!f) return false;
    std::string data;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    fclose(f);
    FILE* g = fopen(to.c_str(), "wb");
    if (!g) return false;
    bool ok = fwrite(data.data(), 1, data.size(), g) == data.size();
    return (fclose(g) == 0) && ok;
}

bool deleteSaveSlot(const std::string& saveDir, const std::vector<SaveSlot>& slots, int idx) {
    if (idx < 0 || idx >= (int)slots.size()) return false;
    for (int i = idx + 1; i < (int)slots.size(); i++) {
        if (!copyFile(join(saveDir, slots[i].file), join(saveDir, slots[i - 1].file))) return false;
        remove((join(saveDir, slots[i - 1].file) + ".bak").c_str());
    }
    const std::string last = join(saveDir, slots.back().file);
    remove(last.c_str());
    remove((last + ".bak").c_str());
    return true;
}

namespace {

class SaveMenu : public MenuBase {
public:
    SaveMenu(Minor& g, GameState prev) : MenuBase(g, GameState::SaveMenu, prev) {}

    void update(float dt) override {
        MenuBase::update(dt);
        const std::string& dir = game.config().saveDir;
        if (!listed_) { slots_ = listSaveSlots(dir); listed_ = true; }
        if (failed_) {
            if (game.keyEnterHit || game.keyBHit || game.keyBackHit || game.keyEscapeHit) game.setGameState(GameState::GameLoop);
            return;
        }
        if (!overWriteConfirm_ && !confirmDelete_ && (game.keyBackHit || game.keyBHit || game.keyEscapeHit)) {
            game.setGameState(GameState::GameLoop);
            playClick(game);
        }
        if (readyToSaveOver_) {
            readyToSaveOver_ = false;
            if (menuChoice != (int)slots_.size() && menuChoice >= 0 && menuChoice < (int)slots_.size()) {
                makeDirs(dir);
                if (!game.saveGame(slots_[menuChoice].file)) { failed_ = true; return; }
                game.setGameState(GameState::GameLoop);
            }
        }
        readyToSaveOver_ = false;
        if (overWriteConfirm_) {
            if (game.keyBackHit || game.keyBHit || game.keyEscapeHit) {
                overWriteConfirm_ = false;
                playClick(game);
            }
            if (game.keyEnterHit) {
                overWriteConfirm_ = false;
                readyToSaveOver_ = true;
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
            if (menuChoice > (int)slots_.size()) menuChoice = (int)slots_.size();
            playAffirm(game);
            return;
        }
        if (overWriteConfirm_ || confirmDelete_) return;
        if (xna::GamePad::GetState(xna::PlayerIndex::One).Back() || game.keyEscapeHit) {
            playClick(game);
            game.setGameState(GameState::GameLoop);
        }
        menuChange = stickRepeat(menuChange, dt);
        const int count = (int)slots_.size();
        if (game.keyUpHit || menuChange >= 1.0f) {
            menuChoice--;
            if (menuChoice < 0) {
                menuChoice = count;
                if (menuChoice == kMaxSavedGames) {
                    menuChoice = kMaxSavedGames - 1;
                    if (menuChoice < 0) menuChoice = 0;
                }
            } else {
                playClick(game);
            }
        }
        if (game.keyDownHit || menuChange <= -1.0f) {
            menuChoice++;
            if (menuChoice == kMaxSavedGames) menuChoice = 0;
            if (menuChoice > count) menuChoice = 0;
            else playClick(game);
        }
        if (menuChange < -1.0f) menuChange = 0.0f;
        if (menuChange > 1.0f) menuChange = 0.0f;
        if (readyToSave_) {
            if (menuChoice == count) {
                makeDirs(dir);
                if (!game.saveGame("game" + std::to_string(menuChoice) + ".sav")) {
                    failed_ = true;
                    readyToSave_ = false;
                    return;
                }
                game.setGameState(GameState::GameLoop);
            } else {
                overWriteConfirm_ = true;
            }
        }
        readyToSave_ = false;
        if (game.keyEnterHit || game.keyStartHit) {
            readyToSave_ = true;
            playAffirm(game);
        }
        if ((!game.keyInventoryHit && !game.keyYHit) || menuChoice == count) return;
        confirmDelete_ = true;
        playClick(game);
    }

    void draw(xna::SpriteBatch& sb, int) override {
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Save game", xna::Vector2((float)(game.getScreenWidth() / 2), H * 0.1f), colText(transition));
        float y = 0.0f;
        for (int i = 0; i < (int)slots_.size(); i++) {
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (menuChoice == i) { c = colTextSel(transition); x = 16.0f; }
            drawText(sb, game, 18, slots_[i].name, xna::Vector2((float)(game.getScreenWidth() / 3) + x, (float)(game.getScreenHeight() / 4) + y), c);
            y += 24.0f;
        }
        xna::Color c = colText(transition);
        float x = 0.0f;
        if (menuChoice == (int)slots_.size()) { c = colTextSel(transition); x = 16.0f; }
        if ((int)slots_.size() != kMaxSavedGames)
            drawText(sb, game, 18, "New saved game", xna::Vector2((float)(game.getScreenWidth() / 3) + x, (float)(game.getScreenHeight() / 4) + y), c);
        if (confirmDelete_) {
            sb.Draw(game.dark, xna::Rectangle(0, 0, game.getScreenWidth(), game.getScreenHeight()), xna::Color(0, 0, 0, 200));
            game.drawString(sb, 18, "Delete saved game?", xna::Vector2(W * 0.1f, H * 0.5f), xna::Color::White());
            game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.8f), xna::Color::White());
            game.drawString(sb, 18, "{a} Confirm Delete", xna::Vector2(W * 0.1f, H * 0.85f), xna::Color::White());
        } else {
            game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.7f), colText(transition));
            game.drawString(sb, 18, "{a} Save", xna::Vector2(W * 0.1f, H * 0.75f), colText(transition));
            game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
            if (!slots_.empty() && menuChoice != (int)slots_.size())
                game.drawString(sb, 18, "{y} Delete", xna::Vector2(W * 0.1f, H * 0.85f), colText(transition));
        }
        if (readyToSave_ || readyToSaveOver_) {
            game.drawMessage(sb, xna::Vector2(3.0f, 1.0f), "", 1.0f);
            drawText(sb, game, 18, "Saving...",
                     xna::Vector2((float)(game.getScreenWidth() / 2) - 64.0f * game.config().screenScale, H * 0.5f), xna::Color::White());
        } else if (overWriteConfirm_) {
            game.drawMessage(sb, xna::Vector2(0.6f, 0.31f), "Are you sure you want to\noverwrite this save game?\n\n\n{a} Confirm\n{b} Back", 1.0f);
        } else if (failed_) {
            game.drawMessage(sb, xna::Vector2(0.6f, 0.31f), "\nThe game could not be saved.\n\n\n{a} Back", 1.0f);
        }
        sb.End();
    }
    const char* name() const override { return "save"; }

private:
    std::vector<SaveSlot> slots_;
    bool listed_ = false, failed_ = false;
    bool confirmDelete_ = false, readyToSave_ = false, readyToSaveOver_ = false, overWriteConfirm_ = false;
};

}  // namespace

MenuBase* makeSaveMenu(Minor& g, GameState prev) { return new SaveMenu(g, prev); }

}  // namespace x360
