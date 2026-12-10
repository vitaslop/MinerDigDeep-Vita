// OptionsMenu.cs port + the persisted options file. "Change storage device" is gone (one fixed device); item 1 is the
// port's button-symbol setting (K12: Vita / Xbox = original); items 2-3 are the port's music / sound-effect volumes
// (K25: percent of the original levels, 100 = original); Back is item 4. The Game version row was removed (the
// PC version is chosen from the main menu and the pause menu). K27 removed K26's tree-fade item (always on);
// an old file's tree_fade key is ignored and dropped on the next save.
#include "x360/menus/options_menu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <sys/types.h>
#include "x360/glyphs.h"
#include <xna/sound.h>

namespace x360 {

const char* kDefaultOptionsPath = "ux0:data/MinerDigDeepVita/360/options";
static std::string g_optionsPath = kDefaultOptionsPath;
static std::string g_glyphSwitchPath;
static std::string g_gameVersionPath = "ux0:data/MinerDigDeepVita/game_version.cfg";  // GAME: L1k

void setGameVersionPath(const std::string& path) { g_gameVersionPath = path; }
const std::string& gameVersionPath() { return g_gameVersionPath; }
void setOptionsPath(const std::string& path) { g_optionsPath = path; }
const std::string& optionsPath() { return g_optionsPath; }
void setGlyphSwitchPath(const std::string& path) { g_glyphSwitchPath = path; }

static const int kMusicMax = 200, kSfxMax = 100;
static int clampVolume(int v, int maxV) {
    v = v < 0 ? 0 : (v + 5) / 10 * 10;  // whole steps of 10 %
    return v > maxV ? maxV : v;
}
static void applyVolumes(const Options& o) { xna::SetUserVolumes(o.musicVolume / 100.0f, o.sfxVolume / 100.0f); }

void makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); i++) {
        if (i == path.size() || path[i] == '/') {
            std::string part = path.substr(0, i);
            if (!part.empty() && part[part.size() - 1] != ':') mkdir(part.c_str(), 0777);
        }
    }
}

bool loadOptions(Options* o) {
    FILE* f = fopen(g_optionsPath.c_str(), "rb");
    if (!f) return false;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "borderVisibleFix=", 17) == 0) o->borderVisibleFix = atoi(line + 17) != 0;
        if (strncmp(line, "glyph_style=", 12) == 0) {
            std::string v(line + 12);
            while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' ')) v.pop_back();
            o->glyphStyle = v;
        }
        if (strncmp(line, "music_volume=", 13) == 0) o->musicVolume = clampVolume(atoi(line + 13), kMusicMax);
        if (strncmp(line, "sfx_volume=", 11) == 0) o->sfxVolume = clampVolume(atoi(line + 11), kSfxMax);
        // L1k: an old game_version= line is ignored here (game_version.cfg migrates it at boot) and dropped on save
    }
    fclose(f);
    return true;
}

bool saveOptions(const Options& o) {
    size_t slash = g_optionsPath.find_last_of('/');
    if (slash != std::string::npos) makeDirs(g_optionsPath.substr(0, slash));
    std::string tmp = g_optionsPath + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fprintf(f, "borderVisibleFix=%d\n", o.borderVisibleFix ? 1 : 0) > 0;
    if (!o.glyphStyle.empty()) ok = fprintf(f, "glyph_style=%s\n", o.glyphStyle.c_str()) > 0 && ok;
    ok = fprintf(f, "music_volume=%d\nsfx_volume=%d\n", o.musicVolume, o.sfxVolume) > 0 && ok;
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(tmp.c_str()); return false; }
    remove(g_optionsPath.c_str());  // rename onto an existing file fails on some libcs
    return rename(tmp.c_str(), g_optionsPath.c_str()) == 0;
}

void applyOptions(Minor& game) {
    Options o;
    o.borderVisibleFix = game.borderVisibleFix;
    if (loadOptions(&o)) game.borderVisibleFix = o.borderVisibleFix;
    applyVolumes(o);  // no file: 100 / 100 = the original mix
    // Only an explicit option or the switch file changes the style the game was configured with.
    GlyphStyle sw = ResolveGlyphStyle(nullptr, g_glyphSwitchPath);
    if (!o.glyphStyle.empty() || sw == GlyphXbox) game.setGlyphStyle(ResolveGlyphStyle(o.glyphStyle.c_str(), g_glyphSwitchPath));
}

namespace {

class OptionsMenu : public MenuBase {
    enum { kMusic = 2, kSfx = 3, kBack = 4 };
public:
    OptionsMenu(Minor& g, GameState prev) : MenuBase(g, GameState::OptionsMenu, prev) { menuChoice = 0; }

    void update(float dt) override {
        MenuBase::update(dt);
        if (xna::GamePad::GetState(xna::PlayerIndex::One).Back() || game.keyBHit || game.keyEscapeHit)
            game.setGameState(GameState::MainMenu);
        menuChange = stickRepeat(menuChange, dt);
        if (game.keyUpHit || menuChange >= 1.0f) {
            menuChoice--;
            if (menuChoice < 0) menuChoice = 0;
        }
        if (game.keyDownHit || menuChange <= -1.0f) {
            menuChoice++;
            if (menuChoice > kBack) menuChoice = kBack;
        }
        if (menuChange < -1.0f) menuChange = 0.0f;
        if (menuChange > 1.0f) menuChange = 0.0f;
        // Volumes: left/right step 10 %; A steps up and wraps to 0 after the top.
        const bool volItem = menuChoice == kMusic || menuChoice == kSfx;
        if (volItem && (game.keyLeftHit || game.keyRightHit || game.keyEnterHit)) {
            Options o;
            loadOptions(&o);  // keep the other options as saved
            int& v = menuChoice == kMusic ? o.musicVolume : o.sfxVolume;
            const int maxV = menuChoice == kMusic ? kMusicMax : kSfxMax;
            if (game.keyLeftHit) v = v > 0 ? v - 10 : 0;
            else if (game.keyRightHit) v = v < maxV ? v + 10 : maxV;
            else v = v >= maxV ? 0 : v + 10;
            o.borderVisibleFix = game.borderVisibleFix;
            applyVolumes(o);
            saveOptions(o);
        } else if (game.keyEnterHit) {
            if (menuChoice == 0 || menuChoice == 1) {
                Options o;
                loadOptions(&o);  // keep the other options as saved
                if (menuChoice == 0) {
                    game.borderVisibleFix = !game.borderVisibleFix;
                } else {
                    game.setGlyphStyle(game.glyphStyle() == GlyphXbox ? GlyphVita : GlyphXbox);
                    o.glyphStyle = game.glyphStyle() == GlyphXbox ? "xbox" : "vita";
                }
                o.borderVisibleFix = game.borderVisibleFix;
                saveOptions(o);
            } else {
                game.setGameState(GameState::MainMenu);
            }
        }
    }

    void draw(xna::SpriteBatch& sb, int) override {
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Options", xna::Vector2((float)(game.getScreenWidth() / 2), 0.1f * H), colText(transition));
        char musicLabel[40], sfxLabel[40];
        snprintf(musicLabel, sizeof musicLabel, "Music volume: %d%%", (int)(xna::UserMusicVolume() * 100.0f + 0.5f));
        snprintf(sfxLabel, sizeof sfxLabel, "Sound effects volume: %d%%", (int)(xna::UserSfxVolume() * 100.0f + 0.5f));
        const char* const labels[kBack + 1] = {nullptr, nullptr, musicLabel, sfxLabel, "Back"};
        for (int i = 0; i <= kBack; i++) {
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (menuChoice == i) { c = colTextSel(transition); x = 16.0f; }
            const char* s = labels[i];
            if (i == 0) s = game.borderVisibleFix ? "Extended viewable area" : "Normal viewable area";
            if (i == 1) s = game.glyphStyle() == GlyphXbox ? "Button symbols: Xbox" : "Button symbols: Vita";
            drawText(sb, game, 18, s,
                     xna::Vector2((float)(game.getScreenWidth() / 2) + x, (float)(game.getScreenHeight() / 2 - 40 + 34 * i)), c);  // GAME: 34 px rows (20 overlapped the 24 px text since the volume entries were added; shot_options on the Vita 2026-11-28)
        }
        game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.75f), colText(transition));
        if (menuChoice == kMusic || menuChoice == kSfx)
            game.drawString(sb, 18, "{dleft} and {dright} Change", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
        else
            game.drawString(sb, 18, "{a} Change", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
        game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.85f), colText(transition));
        sb.End();
    }
    const char* name() const override { return "options"; }
};

}  // namespace

MenuBase* makeOptionsMenu(Minor& g, GameState prev) { return new OptionsMenu(g, prev); }

}  // namespace x360
