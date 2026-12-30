// Shared helpers of the K9 menus (main, splash, options, save, load, credits, help): the stick repeat, colours, clicks,
// the intro-music hooks (Minor keeps the music voices private) and the persisted options.
#pragma once
#include <string>
#include "x360/menus/menu_base.h"
#include "x360/minor.h"
#include <xna/gamepad.h>

namespace x360 {

// Intro music is owned by Minor (private MusicVoice). K8/main360 sets these three; null = no intro music.
struct MenuHooks {
    bool (*introPlaying)(Minor&) = nullptr;
    void (*introStart)(Minor&) = nullptr;  // start the looping intro track unless it is already playing
    void (*introStop)(Minor&) = nullptr;
    // GAME: L1k main-menu "Play PC version (extra)": shown when pcAvailable() (PC pack present); switchToPc saves the
    // choice and asks main360 to relaunch into the PC game. Null = entry hidden (host tests, no PC pack).
    bool (*pcAvailable)() = nullptr;
    void (*switchToPc)(Minor&) = nullptr;
};
MenuHooks& menuHooks();

// Options (OptionsMenu): the port persists them in a text file of key=value lines.
struct Options {
    bool borderVisibleFix = false;  // "Extended viewable area"
    std::string glyphStyle;         // K12 button symbols, key glyph_style: "vita" / "xbox" (original); "" = not set (Vita)
    int musicVolume = 100;          // K25 percent of the original music level, 0..200 step 10 (key music_volume)
    int sfxVolume = 100;            // K25 percent of the original sound-effect level, 0..100 step 10 (key sfx_volume)
    bool treeSeeThrough = true;     // K27 front trees see-through near the tent / shop (key tree_see_through; false = original)
    // GAME: sliders, percent of the original (100 = unchanged; keys tree_radius_pct, rumble_pct, shake_pct)
    int treeRadiusPct = 100;        // see-through radius 50..200 (original 98 px at 100)
    int rumblePct = 100;            // pad rumble strength 0..300
    int shakePct = 100;             // camera shake 0..300
    // L1k: the game version is no longer an options key; it lives in game_version.cfg (gameVersionPath()).
};
// GAME: L1k selector file shared by both versions (game_select.h); default "ux0:data/MinerDigDeepVita/game_version.cfg".
void setGameVersionPath(const std::string& path);
const std::string& gameVersionPath();
// Test-switch file that forces Xbox glyphs over the option (main360: <data>/switch_glyph_xbox); "" = none.
void setGlyphSwitchPath(const std::string& path);
extern const char* kDefaultOptionsPath;  // "ux0:data/MinerDigDeepVita/360/options"
void setOptionsPath(const std::string& path);
const std::string& optionsPath();
bool loadOptions(Options* o);                 // false = no file (defaults kept)
bool saveOptions(const Options& o);           // temp file + rename, makes the parent folder
void setOptionsAsync(bool on);               // FW: true = saveOptions writes on a thread (call flushOptions before exit)
void flushOptions();                         // waits for a pending options write
// GAME: sink for "[opt] name old->new" lines (main360 sets it to its logf_); nullptr = no logging
void setOptionsLog(void (*fn)(const char* line));
void applyOptions(Minor& game);              // load the file into game (view area, trees, glyph style) + volumes (once after Minor exists)

// One 360 menu stick step: the C# "menuChange += dt * 10 * stick.Y" with the 0.01 dead zone (0 when idle).
inline float stickRepeat(float menuChange, float deltaTime) {
    xna::GamePadState pad = xna::GamePad::GetState(xna::PlayerIndex::One);
    if (!pad.IsConnected()) return menuChange;
    float y = pad.LeftThumbstick().Y;
    if (y > 0.01f || y < -0.01f) return menuChange + deltaTime * 10.0f * y;
    return 0.0f;
}

inline uint8_t alphaOf(float t) { return (uint8_t)(int)(255.0f * t); }
// Minor.menuTextColour (black) / menuTextSelectedColour, alpha = transition.
inline xna::Color colText(float transition) { return xna::Color(0, 0, 0, alphaOf(transition)); }
inline xna::Color colTextSel(float transition) { return xna::Color(180, 0, 0, alphaOf(transition)); }

inline void playClick(Minor& g) { if (g.clickSound) g.clickSound->Play(); }
inline void playAffirm(Minor& g) { if (g.affirmSound) g.affirmSound->Play(); }

// spriteBatch.DrawString(guiFonts[getFontSize(size)], ...) with the font-missing case (host tests) tolerated.
inline void drawText(xna::SpriteBatch& sb, Minor& g, int size, const std::string& s, xna::Vector2 pos, xna::Color c) {
    const xna::SpriteFont* f = g.guiFonts[g.getFontSize(size)];
    if (f) sb.DrawString(f, s, pos, c);
}

// mkdir -p (a folder that exists already is fine; failures are left to the later fopen).
void makeDirs(const std::string& path);

// Registers every K9 factory in menuDispatch (MainMenu, OptionsMenu, SaveMenu, LoadMenu, SplashScreen, Credits, HelpScreen).
void registerMenus1();

}  // namespace x360
