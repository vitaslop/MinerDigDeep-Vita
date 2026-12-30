// OptionsMenu.cs port + the persisted options file. "Change storage device" is gone (one fixed device); item 1 is the
// port's button-symbol setting (K12: Vita / Xbox = original); items 2-3 are the port's music / sound-effect volumes
// (K25: percent of the original levels, 100 = original); item 4 is the port's see-through trees (K27, Off =
// original); Back is item 5. The Game version row was removed (the PC version is chosen from the main menu and the
// pause menu). K26's old tree_fade key is ignored and dropped on the next save.
#include "x360/menus/options_menu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <sys/stat.h>
#include <sys/types.h>
#include "safe_file.h"
#include "x360/devtune.h"
#include "x360/glyphs.h"
#include "x360/scenery.h"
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
// GAME: slider ranges (percent of the original, whole steps of 10)
static const int kRadMin = 50, kRadMax = 200, kRumMax = 300, kShkMax = 300;
static int clampPct(int v, int lo, int hi) {
    v = (v + 5) / 10 * 10;
    return v < lo ? lo : (v > hi ? hi : v);
}
static void (*g_optLog)(const char*) = nullptr;
void setOptionsLog(void (*fn)(const char*)) { g_optLog = fn; }
// GAME: one "[opt] name old->new" line per changed option, only when the value really changed
static void optLog(const char* name, const char* oldV, const char* newV) {
    if (!g_optLog || strcmp(oldV, newV) == 0) return;
    char b[160];
    snprintf(b, sizeof b, "[opt] %s %s->%s", name, oldV, newV);
    g_optLog(b);
}
static void optLogInt(const char* name, int a, int b) {
    char x[16], y[16];
    snprintf(x, sizeof x, "%d", a);
    snprintf(y, sizeof y, "%d", b);
    optLog(name, x, y);
}
// GAME: DEV MENU table (playtest build). One line per tunable: key, label, min, max, step, default (all percent of
// the original; 100 = unchanged), current value, runtime float it drives (x360/devtune.h). Ranges are wider than the
// original game exposes. Nothing here can raise render size or allocations above native 960x544.
struct DevEntry { const char* key; const char* label; int mn, mx, step, def, val; float* fp; const char* cfg; };
static DevEntry g_dev_tab[] = {
    {"dev_light_pct",   "Light radius (miner lamp)",         0, 300, 10, 100, 100, &g_dev.light},
    {"dev_move_pct",    "Move speed",          20, 400, 10, 100, 100, &g_dev.move},
    {"dev_jump_pct",    "Jump strength",       20, 300, 10, 100, 100, &g_dev.jump},
    {"dev_gravity_pct", "Player gravity",      10, 400, 10, 100, 100, &g_dev.grav},
    {"dev_dig_pct",     "Digging speed",    10, 1000, 10, 100, 100, &g_dev.dig},
    {"dev_pcount_pct",  "Dust and chip amount",   0, 300, 50, 100, 100, &g_dev.pcount, "particles_pct"},
    {"dev_plife_pct",   "Dust and chip lifetime",   10, 400, 10, 100, 100, &g_dev.plife},
    {"dev_pgrav_pct",   "Dust and chip fall",     0, 400, 10, 100, 100, &g_dev.pgrav},
    {"dev_scen_pct",    "Cloud speed", 0, 300, 10, 100, 100, &g_dev.scen, "anim_speed_pct"},
    {"dev_boulder_pct", "Boulder fall speed",     10, 400, 10, 100, 100, &g_dev.boulder},
    // GAME: draw extent: share of the screen's tiles drawn, centred (below 100 the edges go blank); never above native
    {"dev_cull_pct",    "Screen area drawn", 20, 100, 10, 100, 100, &g_dev.cull, "view_distance_pct"},
    // GAME: frame cap, percent of 60 fps: 70..100 = 60, 50..60 = 30, 10..40 = 20, 0 = vsync off (may tear; still 60 max, the fixed step)
    {"dev_fps_pct",     "Frame rate cap", 0, 100, 10, 100, 100, &g_dev.fps, "fps_cap"},
};
static const int kDevN = (int)(sizeof g_dev_tab / sizeof g_dev_tab[0]);
static void applyDev() {
    for (int i = 0; i < kDevN; i++) *g_dev_tab[i].fp = g_dev_tab[i].val / 100.0f;
}
// FW: ux0:data/xcc/dev_tuning.cfg keys become the DEFAULTS of the matching dev values (the options file still overrides).
// Not mapped (no matching runtime value here): lod_bias, cull_enable, cull_margin_pct, shadows, vsync.
static void applyDevCfgDefaults() {
    static bool done = false;
    if (done) return;
    done = true;
    for (int i = 0; i < kDevN; i++) {
        DevEntry& e = g_dev_tab[i];
        if (!e.cfg) continue;
        bool found = false;
        int v = devCfgGet(e.cfg, 0, &found);
        if (!found) continue;
        v = devCfgMapValue(e.cfg, v, e.mn, e.mx);
        e.def = e.val = v;
        char b[96];
        snprintf(b, sizeof b, "[tune] %s=%d from cfg (%s)", e.cfg, v, e.key);
        if (g_optLog) g_optLog(b);
    }
}
static void applyScales(Minor& game, const Options& o) {
    applyDev();
    treefade::setRadiusScale(o.treeRadiusPct / 100.0f);
    game.rumbleScale = o.rumblePct / 100.0f;
    game.shakeScale = o.shakePct / 100.0f;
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

static int g_optionsReads = 0;
int optionsReadCount() { return g_optionsReads; }

// FW: settings written behind the menu: the card write takes 40-215 ms on the Vita. One thread at a time writes the newest
// text; loadOptions reads the text waiting to be written, so a second change never sees the older file.
static bool g_optAsync = false;
static std::mutex g_optMutex;
static std::thread g_optThread;
static std::string g_optPending;   // newest text (valid while g_optHave)
static bool g_optHave = false, g_optDirty = false, g_optBusy = false;
void setOptionsAsync(bool on) { flushOptions(); g_optAsync = on; }
void flushOptions() {
    if (g_optThread.joinable()) g_optThread.join();
}
static void optionsWriter() {
    std::unique_lock<std::mutex> lk(g_optMutex);
    while (g_optDirty) {
        const std::string text = g_optPending, path = g_optionsPath;
        g_optDirty = false;
        lk.unlock();
        const size_t slash = path.find_last_of('/');
        if (slash != std::string::npos) makeDirs(path.substr(0, slash));
        const bool ok = safefile::replace(path, text);
        lk.lock();
        if (!g_optDirty) g_optHave = false;  // on the card (or failed: the old file counts again, as with the direct write)
        if (!ok && g_optLog) g_optLog("[opt] options file write FAILED");
    }
    g_optBusy = false;
}

bool loadOptions(Options* o) {
    g_optionsReads++;
    std::string text;
    bool waiting;
    {
        std::lock_guard<std::mutex> lk(g_optMutex);
        waiting = g_optHave;
        if (waiting) text = g_optPending;
    }
    if (!waiting && safefile::read(g_optionsPath, text) != safefile::OK) return false;
    for (size_t pos = 0, end = 0; pos < text.size(); pos = end) {
        end = text.find('\n', pos);
        end = end == std::string::npos ? text.size() : end + 1;
        const std::string row = text.substr(pos, end - pos);
        const char* line = row.c_str();
        if (strncmp(line, "borderVisibleFix=", 17) == 0) o->borderVisibleFix = atoi(line + 17) != 0;
        if (strncmp(line, "glyph_style=", 12) == 0) {
            std::string v(line + 12);
            while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' ')) v.pop_back();
            o->glyphStyle = v;
        }
        if (strncmp(line, "music_volume=", 13) == 0) o->musicVolume = clampVolume(atoi(line + 13), kMusicMax);
        if (strncmp(line, "sfx_volume=", 11) == 0) o->sfxVolume = clampVolume(atoi(line + 11), kSfxMax);
        if (strncmp(line, "tree_see_through=", 17) == 0) o->treeSeeThrough = atoi(line + 17) != 0;
        if (strncmp(line, "tree_radius_pct=", 16) == 0) o->treeRadiusPct = clampPct(atoi(line + 16), kRadMin, kRadMax);
        if (strncmp(line, "rumble_pct=", 11) == 0) o->rumblePct = clampPct(atoi(line + 11), 0, kRumMax);
        if (strncmp(line, "shake_pct=", 10) == 0) o->shakePct = clampPct(atoi(line + 10), 0, kShkMax);
        for (int i = 0; i < kDevN; i++) {  // GAME: dev tunables, missing key = default (keeps old files working)
            DevEntry& e = g_dev_tab[i];
            const size_t kl = strlen(e.key);
            if (strncmp(line, e.key, kl) == 0 && line[kl] == '=') {
                int v = atoi(line + kl + 1);
                e.val = v < e.mn ? e.mn : (v > e.mx ? e.mx : v);
            }
        }
        // L1k: an old game_version= line is ignored here (game_version.cfg migrates it at boot) and dropped on save
    }
    return true;
}

bool saveOptions(const Options& o) {
    std::string text = "borderVisibleFix=" + std::to_string(o.borderVisibleFix ? 1 : 0) + "\n";
    if (!o.glyphStyle.empty()) text += "glyph_style=" + o.glyphStyle + "\n";
    text += "music_volume=" + std::to_string(o.musicVolume) + "\nsfx_volume=" + std::to_string(o.sfxVolume) + "\n";
    text += "tree_see_through=" + std::to_string(o.treeSeeThrough ? 1 : 0) + "\n";
    text += "tree_radius_pct=" + std::to_string(o.treeRadiusPct) + "\nrumble_pct=" + std::to_string(o.rumblePct) +
            "\nshake_pct=" + std::to_string(o.shakePct) + "\n";
    for (int i = 0; i < kDevN; i++)
        if (g_dev_tab[i].val != g_dev_tab[i].def) text += std::string(g_dev_tab[i].key) + "=" + std::to_string(g_dev_tab[i].val) + "\n";
    if (g_optAsync) {
        std::lock_guard<std::mutex> lk(g_optMutex);
        g_optPending = text;
        g_optHave = g_optDirty = true;
        if (!g_optBusy) {
            if (g_optThread.joinable()) g_optThread.join();  // already past its last lock: returns at once
            g_optBusy = true;
            g_optThread = std::thread(optionsWriter);
        }
        return true;
    }
    size_t slash = g_optionsPath.find_last_of('/');
    if (slash != std::string::npos) makeDirs(g_optionsPath.substr(0, slash));
    return safefile::replace(g_optionsPath, text);  // FW: a kill or full card keeps the old options
}

void applyOptions(Minor& game) {
    Options o;
    o.borderVisibleFix = game.borderVisibleFix;
    o.treeSeeThrough = game.treeFade;
    applyDevCfgDefaults();
    if (loadOptions(&o)) {
        game.borderVisibleFix = o.borderVisibleFix;
        game.treeFade = o.treeSeeThrough;
    }
    applyVolumes(o);  // no file: 100 / 100 = the original mix
    applyScales(game, o);
    // Only an explicit option or the switch file changes the style the game was configured with.
    GlyphStyle sw = ResolveGlyphStyle(nullptr, g_glyphSwitchPath);
    if (!o.glyphStyle.empty() || sw == GlyphXbox) game.setGlyphStyle(ResolveGlyphStyle(o.glyphStyle.c_str(), g_glyphSwitchPath));
}

// GAME: the dev tunables, shared by the Options dev page and the hidden dev menu (menus/dev_menu.cpp).
int devTuneCount() { return kDevN; }
const char* devTuneLabel(int i) { return i >= 0 && i < kDevN ? g_dev_tab[i].label : ""; }
int devTuneValue(int i) { return i >= 0 && i < kDevN ? g_dev_tab[i].val : 0; }
int devTuneDefault(int i) { return i >= 0 && i < kDevN ? g_dev_tab[i].def : 0; }
void devTuneSave(Minor& game) {
    applyDev();
    int keep[32];  // loadOptions re-reads the dev keys from the old file: put ours back before saving
    for (int i = 0; i < kDevN; i++) keep[i] = g_dev_tab[i].val;
    Options o;
    loadOptions(&o);  // keeps the other options as saved
    for (int i = 0; i < kDevN; i++) g_dev_tab[i].val = keep[i];
    o.borderVisibleFix = game.borderVisibleFix;
    o.treeSeeThrough = game.treeFade;
    saveOptions(o);
}
void devTuneStep(Minor& game, int i, int dir) {
    if (i < 0 || i >= kDevN) return;
    DevEntry& e = g_dev_tab[i];
    const int before = e.val;
    if (dir < 0) e.val = e.val - e.step < e.mn ? e.mn : e.val - e.step;
    else if (dir > 0) e.val = e.val + e.step > e.mx ? e.mx : e.val + e.step;
    else e.val = e.val >= e.mx ? e.mn : (e.val + e.step > e.mx ? e.mx : e.val + e.step);
    optLogInt(e.key, before, e.val);
    devTuneSave(game);
}
void devTuneReset(Minor& game) {
    for (int i = 0; i < kDevN; i++) {
        optLogInt(g_dev_tab[i].key, g_dev_tab[i].val, g_dev_tab[i].def);
        g_dev_tab[i].val = g_dev_tab[i].def;
    }
    devTuneSave(game);
}

namespace {

class OptionsMenu : public MenuBase {
    enum { kMusic = 2, kSfx = 3, kTrees = 4, kRadius = 5, kRumble = 6, kShake = 7, kDev = 8, kBack = 9 };
    int page_ = 0;      // GAME: 0 = Options, 1 = Dev tunables page
    bool showOrig_ = false;  // GAME: Y toggles the original (key) names next to the dev rows
    int devSel_ = 0;    // GAME: dev page row: 0..kDevN-1 tunables, kDevN = Reset dev values, kDevN+1 = Back
    static const int kDevRows = 8;  // visible rows of the dev page (window scrolls)
public:
    Options shown_;  // GAME: slider values as saved, read once at open and after each save (draw never touches the file)
    OptionsMenu(Minor& g, GameState prev) : MenuBase(g, GameState::OptionsMenu, prev) {
        menuChoice = 0;
        loadOptions(&shown_);
    }

    // GAME: dev page input: up/down move, left/right step, A steps up (wraps), A on Reset/Back; B = back to Options
    void updateDev(float dt) {
        if (xna::GamePad::GetState(xna::PlayerIndex::One).Back() || game.keyBHit || game.keyEscapeHit) { page_ = 0; return; }
        if (game.keyYHit) showOrig_ = !showOrig_;
        menuChange = stickRepeat(menuChange, dt);
        if (game.keyUpHit || menuChange >= 1.0f) devSel_ = devSel_ > 0 ? devSel_ - 1 : 0;
        if (game.keyDownHit || menuChange <= -1.0f) devSel_ = devSel_ < kDevN + 1 ? devSel_ + 1 : kDevN + 1;
        if (menuChange < -1.0f || menuChange > 1.0f) menuChange = 0.0f;
        if (!(game.keyLeftHit || game.keyRightHit || game.keyEnterHit)) return;
        if (devSel_ == kDevN + 1) { if (game.keyEnterHit) page_ = 0; return; }
        if (devSel_ == kDevN) {
            if (!game.keyEnterHit) return;
            for (int i = 0; i < kDevN; i++) {
                optLogInt(g_dev_tab[i].key, g_dev_tab[i].val, g_dev_tab[i].def);
                g_dev_tab[i].val = g_dev_tab[i].def;
            }
        } else {
            devTuneStep(game, devSel_, game.keyLeftHit ? -1 : game.keyRightHit ? 1 : 0);
            return;
        }
        devTuneSave(game);
    }

    void drawDev(xna::SpriteBatch& sb) {
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Dev tunables (percent of original)", xna::Vector2(W / 2, 0.1f * H), colText(transition));
        int top = devSel_ - kDevRows + 1;
        if (top < 0) top = 0;
        for (int r = 0; r < kDevRows && top + r < kDevN + 2; r++) {
            const int i = top + r;
            char buf[64];
            if (i < kDevN) snprintf(buf, sizeof buf, "%s: %d%%", g_dev_tab[i].label, g_dev_tab[i].val);
            else snprintf(buf, sizeof buf, "%s", i == kDevN ? "Reset dev values" : "Back");
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (devSel_ == i) { c = colTextSel(transition); x = 16.0f; }
            drawText(sb, game, 18, buf, xna::Vector2(W / 2 + x, H / 5 + 30.0f * r), c);
            if (showOrig_ && i < kDevN) game.drawString(sb, 18, g_dev_tab[i].key, xna::Vector2(W * 0.03f, H / 5 + 30.0f * r - 9.0f), colText(transition));
        }
        game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.75f), colText(transition));
        game.drawString(sb, 18, devSel_ < kDevN ? "{dleft} and {dright} Change" : "{a} Select", xna::Vector2(W * 0.1f, H * 0.8f), colText(transition));
        game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.85f), colText(transition));
        game.drawString(sb, 18, showOrig_ ? "{y} Hide original names" : "{y} Show original names", xna::Vector2(W * 0.5f, H * 0.85f), colText(transition));
        sb.End();
    }

    void update(float dt) override {
        MenuBase::update(dt);
        game.preloadOtherGlyphs();  // GAME: one per frame, so the button-symbol switch has nothing to decode
        if (page_ == 1) { updateDev(dt); return; }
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
        const bool volItem = menuChoice >= kMusic && menuChoice <= kSfx;
        const bool sliderItem = volItem || (menuChoice >= kRadius && menuChoice <= kShake);
        if (sliderItem && (game.keyLeftHit || game.keyRightHit || game.keyEnterHit)) {
            Options o;
            loadOptions(&o);  // keep the other options as saved
            int* pv = &o.musicVolume;
            int minV = 0, maxV = kMusicMax;
            if (menuChoice == kSfx) { pv = &o.sfxVolume; maxV = kSfxMax; }
            if (menuChoice == kRadius) { pv = &o.treeRadiusPct; minV = kRadMin; maxV = kRadMax; }
            if (menuChoice == kRumble) { pv = &o.rumblePct; maxV = kRumMax; }
            if (menuChoice == kShake) { pv = &o.shakePct; maxV = kShkMax; }
            int& v = *pv;
            const int before = v;
            if (game.keyLeftHit) v = v > minV ? v - 10 : minV;
            else if (game.keyRightHit) v = v < maxV ? v + 10 : maxV;
            else v = v >= maxV ? minV : v + 10;
            static const char* const names[] = {"", "", "music_volume", "sfx_volume", "", "tree_radius_pct", "rumble_pct", "shake_pct"};
            optLogInt(names[menuChoice], before, v);
            o.borderVisibleFix = game.borderVisibleFix;
            o.treeSeeThrough = game.treeFade;
            applyVolumes(o);
            applyScales(game, o);
            saveOptions(o);
            shown_ = o;
        } else if (game.keyEnterHit) {
            if (menuChoice == 0 || menuChoice == 1 || menuChoice == kTrees) {
                Options o;
                loadOptions(&o);  // keep the other options as saved
                if (menuChoice == 0) {
                    game.borderVisibleFix = !game.borderVisibleFix;
                    optLogInt("viewable_area_extended", !game.borderVisibleFix, game.borderVisibleFix);
                } else if (menuChoice == kTrees) {
                    game.treeFade = !game.treeFade;
                    optLogInt("tree_see_through", !game.treeFade, game.treeFade);
                } else {
                    const bool wasXbox = game.glyphStyle() == GlyphXbox;
                    game.setGlyphStyle(wasXbox ? GlyphVita : GlyphXbox);
                    o.glyphStyle = game.glyphStyle() == GlyphXbox ? "xbox" : "vita";
                    optLog("glyph_style", wasXbox ? "xbox" : "vita", o.glyphStyle.c_str());
                }
                o.borderVisibleFix = game.borderVisibleFix;
                o.treeSeeThrough = game.treeFade;
                saveOptions(o);
                shown_ = o;
            } else if (menuChoice == kDev) {
                page_ = 1;
                devSel_ = 0;
            } else {
                game.setGameState(GameState::MainMenu);
            }
        }
    }

    void draw(xna::SpriteBatch& sb, int) override {
        if (page_ == 1) { drawDev(sb); return; }
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Options", xna::Vector2((float)(game.getScreenWidth() / 2), 0.1f * H), colText(transition));
        char musicLabel[40], sfxLabel[40];
        snprintf(musicLabel, sizeof musicLabel, "Music volume: %d%%", (int)(xna::UserMusicVolume() * 100.0f + 0.5f));
        snprintf(sfxLabel, sizeof sfxLabel, "Sound effects volume: %d%%", (int)(xna::UserSfxVolume() * 100.0f + 0.5f));
        const Options& so = shown_;  // GAME: slider values as saved (kept in step by update)
        char radLabel[48], rumLabel[48], shkLabel[48];
        snprintf(radLabel, sizeof radLabel, "See-through size: %d%%", so.treeRadiusPct);
        snprintf(rumLabel, sizeof rumLabel, "Rumble strength: %d%%", so.rumblePct);
        snprintf(shkLabel, sizeof shkLabel, "Camera shake: %d%%", so.shakePct);
        const char* const labels[kBack + 1] = {nullptr, nullptr, musicLabel, sfxLabel,
                                               game.treeFade ? "See-through trees: On" : "See-through trees: Off",
                                               radLabel, rumLabel, shkLabel, "Dev tunables...", "Back"};
        for (int i = 0; i <= kBack; i++) {
            xna::Color c = colText(transition);
            float x = 0.0f;
            if (menuChoice == i) { c = colTextSel(transition); x = 16.0f; }
            const char* s = labels[i];
            if (i == 0) s = game.borderVisibleFix ? "Extended viewable area" : "Normal viewable area";
            if (i == 1) s = game.glyphStyle() == GlyphXbox ? "Button symbols: Xbox" : "Button symbols: Vita";
            drawText(sb, game, 18, s,
                     xna::Vector2((float)(game.getScreenWidth() / 2) + x, (float)(game.getScreenHeight() / 5 + 30 * i)), c);  // GAME: 30 px rows from H/5 so 9 rows end above the help text (unverified on the Vita)
        }
        game.drawString(sb, 18, "{dup} and {ddown} Move", xna::Vector2(W * 0.1f, H * 0.75f), colText(transition));
        if ((menuChoice >= kMusic && menuChoice <= kSfx) || (menuChoice >= kRadius && menuChoice <= kShake))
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
