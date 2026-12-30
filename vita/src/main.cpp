// Miner: Dig Deep (Vita): vitaGL window, game loop (PhysicsSim player, world render, camera, HUD), save/load,
// heartbeat log, screenshot/quit request files.
#include <vitasdk.h>
#include <vitaGL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <vector>
#include "collection.h"
#include "xgc/mdd_guide.h"
#include "input.h"
#include "render/render.h"
#include "render/surface_logic.h"
#include "audio/audio.h"
#include "ui/ui.h"
#include "ui/ui_model_core.h"
#include "ui/ui_core.h"
#include "ui/ui_hud.h"
#include "ui/ui_screens2.h"
#include "steam_perf.h"
#include "render/render_stats.h"
#include "render/world_objects.h"
#include "render/particles.h"
#include "game/player_anim.h"
#include "game/tiles.h"
#include "game/sfx_map.h"
#include "game/music_map.h"
#include "game/world.h"
#include "game/inventory.h"
#include "game/save_store.h"
#include "game/dotnet_random.h"
#include "game/physics_sim.h"
#include "mdd_awards.h"
#include "x360/main360.h"
#include "steam_autoplay.h"
#include "game_select.h"
#include "x360/log_ring.h"     // header-only helpers shared with the 360 path (not changed)
#include "x360/thread_prio.h"
#include "x360/shot_bmp.h"
#include "x360/boot_text.h"
#include "pc_conv/pc_pack.h"
#include "pc_conv/pc_find.h"
#include "pc_conv/pc_cleanup.h"
#include <string>
#include <malloc.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

#define DATA_DIR "ux0:data/MinerDigDeepVita/"
#define LOG_PATH(n) mdd_xgc::log_path(n).c_str()    // FW: logs and test files (collection.h)
#define SAVE_PATH(n) mdd_xgc::save_path(n).c_str()  // FW: saves and settings (per profile in the collection)
#define W 960
#define H 544

// Heap for malloc; vitaGL takes its own memory from vglInit's budget.
extern "C" {
unsigned int _newlib_heap_size_user = 128 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 1 * 1024 * 1024;
}

using namespace mdd;
using namespace mdd::phys;

static FILE* g_log;
static bool g_noAudio;   // switch_no_audio (E5 bisection): no audio_init, sfx or music
// FW: L1g: async log (same as the 360 path, K21/K22). Each per-line fflush on ux0 cost 4-100 ms on the main thread
// (every EV_DIG line, 52-55 fps while digging). After the first three frames logf_ only appends to a RAM ring and
// mdd_log (prio 184, below game and audio) writes it every 100 ms. switch_steam_synclog keeps the per-line fflush.
static x360::LogRing<256 * 1024> g_logRing;
static volatile int g_logLock, g_logQuit;
static bool g_logAsync;
static SceUID g_logThread = -1;
static volatile unsigned g_logWriteUsMax;   // slowest write+fflush since the last slow-second line
// FW: test request files (quit_request, screenshot_request) are looked for by mdd_log at 2 Hz: a stat on the main
// thread blocked behind a slow ux0 write (0.1-0.3 s frames during a 2.8 s save write). switch_steam_mainpoll = old poll.
static volatile int g_reqQuit, g_reqShot;
static bool g_mainPoll;
static void logf_(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt);
    if (!g_logAsync) { vfprintf(g_log, fmt, ap); va_end(ap); fputc('\n', g_log); fflush(g_log); return; }
#ifdef __vita__
    char line[2048];
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    while (__atomic_test_and_set(&g_logLock, __ATOMIC_ACQUIRE)) sceKernelDelayThread(50);   // audio threads log too
    g_logRing.push(line, (size_t)n);
    __atomic_clear(&g_logLock, __ATOMIC_RELEASE);
#else
    va_end(ap);
#endif
}
#ifdef __vita__   // host runs (tests/mainloop) have no threads: the log stays synchronous there
static void log_drain() {
    static char chunk[64 * 1024];
    size_t n;
    while ((n = g_logRing.pop(chunk, sizeof chunk)) > 0) {
        const unsigned long long t0 = sceKernelGetProcessTimeWide();
        fwrite(chunk, 1, n, g_log); fflush(g_log);
        const unsigned us = (unsigned)(sceKernelGetProcessTimeWide() - t0);
        if (us > g_logWriteUsMax) g_logWriteUsMax = us;
    }
}
static int log_thread(SceSize, void*) {
    for (unsigned tick = 0;;) {
        const bool quit = g_logQuit; log_drain(); if (quit) break; sceKernelDelayThread(100000);
        if (!g_mainPoll && ++tick >= 5) {
            tick = 0; SceIoStat st;
            if (sceIoGetstat(LOG_PATH("quit_request"), &st) >= 0) g_reqQuit = 1;
            if (sceIoGetstat(LOG_PATH("screenshot_request"), &st) >= 0) g_reqShot = 1;
        }
    }
    return 0;
}
#endif
static void log_start() {
#ifdef __vita__
    if (!g_log || g_logThread >= 0) return;
    g_logThread = sceKernelCreateThread("mdd_log", log_thread, x360::kPrioLogThread, 0x4000, 0, 0, NULL);
    int rc = g_logThread < 0 ? g_logThread : sceKernelStartThread(g_logThread, 0, NULL);
    if (rc >= 0) g_logAsync = true;
    else if (g_logThread >= 0) { sceKernelDeleteThread(g_logThread); g_logThread = -1; }
    logf_("log: %s rc=0x%x", g_logAsync ? "async" : "sync", (unsigned)(rc < 0 ? rc : 0));
#endif
}
static void log_close() {   // every line logged so far reaches the file
#ifdef __vita__
    if (g_logAsync && g_logThread >= 0) {
        g_logQuit = 1;
        sceKernelWaitThreadEnd(g_logThread, NULL, NULL);
        sceKernelDeleteThread(g_logThread);
        g_logThread = -1; g_logAsync = false;
    }
#endif
    if (g_log) { fclose(g_log); g_log = 0; }
}

// FW: hang watchdog (switch_steam_hangdump): its own thread and file, so it still reports when the main loop or the log
// thread is stuck; after 12 s without a main-loop stage mark it crashes on purpose to get a core dump with every stack.
static const char* volatile g_wdStage;
static volatile unsigned long long g_wdBeatUs, g_wdFrame;
#ifdef __vita__
static int watchdog_thread(SceSize, void*) {
    for (unsigned tick = 0;; tick++) {
        sceKernelDelayThread(1000000);
        const unsigned long long beat = g_wdBeatUs, now = sceKernelGetProcessTimeWide();
        if (!beat) continue;
        const double age = now > beat ? (now - beat) / 1000000.0 : 0.0;
        const bool hung = age > 12.0;
        if (!hung && age < 3.0 && tick % 5) continue;
        char line[200];
        const char* st = g_wdStage;
        int n = snprintf(line, sizeof line, "%s t=%.1f frame=%llu stage=%s age=%.1f\n", hung ? "HANG" : "wd", now / 1000000.0,
                         (unsigned long long)g_wdFrame, st ? st : "-", age);
        SceUID f = sceIoOpen(LOG_PATH("hang.txt"), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
        if (f >= 0) { sceIoWrite(f, line, n); sceIoClose(f); }
        if (hung) { sceKernelDelayThread(500000); *(volatile int*)0 = 0; }
    }
    return 0;
}
#endif
static void watchdog_start() {
#ifdef __vita__
    sceIoRemove(LOG_PATH("hang.txt"));
    SceUID t = sceKernelCreateThread("mdd_watchdog", watchdog_thread, 0x40, 0x4000, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
#endif
}

static bool file_exists(const char* p) { SceIoStat st; return sceIoGetstat(p, &st) >= 0; }
// FW: true when a request file was seen: the log thread's flag, or a 2 Hz main-thread poll without that thread
static bool request_seen(volatile int& flag, const char* path, unsigned long long frame) {
    if (g_logAsync && !g_mainPoll) { if (!flag) return false; flag = 0; return true; }
    return (frame % 30) == 0 && file_exists(path);
}

// FW: L1g: screenshots as on the 360 path (K22): the main thread only reads the pixels; mdd_shot encodes the BMP and
// writes it in one sceIoWrite (544 fwrites of 1.5 MB on the main thread were the 2.0/2.7 s frames at the autoplay shots).
// Same file bytes as before (shot_bmp.h). One shot in flight; the next request waits for it.
static unsigned char g_shotPx[W * H * 4];
static unsigned char g_shotBmp[54 + W * H * 3];
static char g_shotPath[256];
static volatile int g_shotState;   // 0 idle, 1 pending (pixels + path ready), 2 writing
static volatile int g_shotQuit;
static volatile unsigned g_shotLastUs;
static SceUID g_shotThread = -1;
#ifdef __vita__
static int shot_thread(SceSize, void*) {
    for (;;) {
        if (__atomic_load_n(&g_shotState, __ATOMIC_ACQUIRE) == 1) {
            __atomic_store_n(&g_shotState, 2, __ATOMIC_RELEASE);
            const unsigned long long t0 = sceKernelGetProcessTimeWide();
            const size_t n = x360::bmpEncodeRgba(g_shotPx, W, H, g_shotBmp);
            SceUID fd = sceIoOpen(g_shotPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
            if (fd >= 0) { sceIoWrite(fd, g_shotBmp, n); sceIoClose(fd); }
            g_shotLastUs = (unsigned)(sceKernelGetProcessTimeWide() - t0);
            __atomic_store_n(&g_shotState, 0, __ATOMIC_RELEASE);
            continue;
        }
        if (g_shotQuit) break;
        sceKernelDelayThread(10000);
    }
    return 0;
}
static bool shot_wait_idle(unsigned maxMs) {   // true = idle
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    while (__atomic_load_n(&g_shotState, __ATOMIC_ACQUIRE) != 0) {
        if (sceKernelGetProcessTimeWide() - t0 > (unsigned long long)maxMs * 1000ull) return false;
        sceKernelDelayThread(2000);
    }
    return true;
}
#endif

static void write_screenshot(const char* path = LOG_PATH("screenshot.bmp")) {
#ifdef __vita__
    if (g_shotThread < 0) {   // first use: start the writer
        g_shotThread = sceKernelCreateThread("mdd_shot", shot_thread, x360::kPrioShotThread, 0x4000, 0, 0, NULL);
        if (g_shotThread >= 0 && sceKernelStartThread(g_shotThread, 0, NULL) < 0) {
            sceKernelDeleteThread(g_shotThread); g_shotThread = -1;
        }
        if (g_shotThread < 0) logf_("shot: writer thread failed, shots written on the main thread");
    }
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    if (!shot_wait_idle(5000)) { logf_("shot: previous shot still writing after 5 s, %s skipped", path); return; }
    const unsigned long long t1 = sceKernelGetProcessTimeWide();
    if (t1 - t0 > 1000) logf_("shot: waited %.1f ms for the previous shot", (t1 - t0) / 1000.0);
#endif
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_shotPx);
    snprintf(g_shotPath, sizeof g_shotPath, "%s", path);
#ifdef __vita__
    logf_("shot: last write %.1f ms", g_shotLastUs / 1000.0);
    if (g_shotThread >= 0) { __atomic_store_n(&g_shotState, 1, __ATOMIC_RELEASE); return; }
#endif
    const size_t n = x360::bmpEncodeRgba(g_shotPx, W, H, g_shotBmp);   // no thread: write here
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fwrite(g_shotBmp, 1, n, f);
    fclose(f);
}

static void shot_close() {   // the last shot reaches the card before quitting
#ifdef __vita__
    if (g_shotThread < 0) return;
    if (!shot_wait_idle(10000)) logf_("shot: still writing at quit");
    g_shotQuit = 1;
    sceKernelWaitThreadEnd(g_shotThread, NULL, NULL);
    sceKernelDeleteThread(g_shotThread);
    g_shotThread = -1;
#endif
}

static void draw_quad(float x, float y, float w, float h, float r, float g, float b) {
    GLfloat v[] = {x, y, x + w, y, x, y + h, x + w, y + h};
    glColor4f(r, g, b, 1.0f);
    glVertexPointer(2, GL_FLOAT, 0, v);
    glEnableClientState(GL_VERTEX_ARRAY);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// ---- HUD text: 3x5 block font, one batched draw per colour (the pack has only TTF fonts so far) ----
static const char* glyph_bits(char c) {
    switch (c) {
    case '0': return "111101101101111"; case '1': return "010110010010111"; case '2': return "111001111100111";
    case '3': return "111001111001111"; case '4': return "101101111001001"; case '5': return "111100111001111";
    case '6': return "111100111101111"; case '7': return "111001001001001"; case '8': return "111101111101111";
    case '9': return "111101111001111"; case 'A': return "010101111101101"; case 'B': return "110101110101110";
    case 'C': return "011100100100011"; case 'D': return "110101101101110"; case 'E': return "111100110100111";
    case 'F': return "111100110100100"; case 'G': return "011100101101011"; case 'H': return "101101111101101";
    case 'I': return "111010010010111"; case 'J': return "001001001101010"; case 'K': return "101101110101101";
    case 'L': return "100100100100111"; case 'M': return "101111111101101"; case 'N': return "110101101101101";
    case 'O': return "010101101101010"; case 'P': return "110101110100100"; case 'Q': return "010101101110011";
    case 'R': return "110101110101101"; case 'S': return "011100010001110"; case 'T': return "111010010010010";
    case 'U': return "101101101101111"; case 'V': return "101101101101010"; case 'W': return "101101111111101";
    case 'X': return "101101010101101"; case 'Y': return "101101010010010"; case 'Z': return "111001010100111";
    case ':': return "000010000010000"; case '$': return "011110010011110"; case '/': return "001001010100100";
    case '%': return "101001010100101"; case '-': return "000000111000000"; case '.': return "000000000000010";
    case '>': return "100010001010100"; case '<': return "001010100010001"; case '!': return "010010010000010";
    default: return 0;
    }
}
static std::vector<GLfloat> g_txt;
static void text_add(float x, float y, float px, const char* s) {
    for (; *s; s++, x += 4 * px) {
        char c = *s;
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        const char* b = glyph_bits(c);
        if (!b) continue;
        for (int i = 0; i < 15; i++) {
            if (b[i] != '1') continue;
            float qx = x + (i % 3) * px, qy = y + (i / 3) * px;
            GLfloat q[12] = {qx, qy, qx + px, qy, qx, qy + px, qx + px, qy, qx + px, qy + px, qx, qy + px};
            g_txt.insert(g_txt.end(), q, q + 12);
        }
    }
}
static void text_flush(float r, float g, float b) {
    if (g_txt.empty()) return;
    glColor4f(r, g, b, 1.0f);
    glVertexPointer(2, GL_FLOAT, 0, &g_txt[0]);
    glEnableClientState(GL_VERTEX_ARRAY);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(g_txt.size() / 2));
    g_txt.clear();
}

// ---- game state ----
static SessionStorage g_ss;   // one for the app lifetime (world blueprint arrays alias it after a load)
static World* g_world;
static PlayerInventory* g_inv;
static PhysicsSim* g_sim;
static SaveStore* g_store;
static uint32_t g_saveId = 1;   // GameSession.SaveID of the running game
static mdd_ui::CoreUiModel* g_uiModel;
static bool g_uiOk;             // menus available (pack has the convert_ui.py data)
static bool g_quit;             // PauseScreen exit confirmed
static bool g_switchTo360;      // L1k: the quit path relaunches the app as the Xbox 360 game
// GAME: L1k save the choice (game_version.cfg: game_version=x360 + one-shot next=x360; the PC files in saves/ and the
// 360 files in 360/ are not touched) and leave through the normal save-and-quit path; the end of main() relaunches.
static void request_switch_to_360(const char* why) {
    const bool ok = game_select::request_switch(SAVE_PATH("game_version.cfg"), false);
    logf_("back to 360 (%s): game_version.cfg written ok=%d; saving and relaunching", why, (int)ok);
    g_switchTo360 = true;
    g_quit = true;
}
// GAME: H3 Vita gives normal apps no suspend notice, so a game closed from LiveArea loses what was not saved: autosave
// every 60 s on top of the original START and quit saves (switch_steam_oldsave = the original 300 s).
static float g_autosaveS = 60.0f;
static float g_saveCountdown = 60.0f;  // GameController.Update autosave
static uint8_t g_damage[WORLD_CELLS];  // renderer crack alpha 0..255 = tileDamage / maxDamage (World.TileSet)
static bool g_saveRequested;
static float g_caveInTimer;
// GAME: L2f splash / TutorialCleanupScreen state: FollowCamera.DestinationOverride and World._tutorialLight
static bool g_splashOn;
static bool g_camOverride; static float g_camOverX, g_camOverY;
static mdd_render::TutorialLight g_tutLight;   // World._tutorialLight (L2g)
// GAME: H11a teleporter / giant crystal prefabs (World.CreateMineObjects); switch_steam_notele = not drawn (old port).
static bool g_noTele;
static std::vector<int> g_teleYs;                    // teleporter cells at x 0, taken when the mine objects are made
static std::vector<mdd_wobj::TeleAnim> g_teleAnims;  // one Animator each (CullingMode CullCompletely: off screen = frozen)
static mdd_wobj::TeleAnim g_padAnim;                 // TeleporterGoDown at cell (17,721)
static mdd_anim::DrillAnim g_drillAnim;
static mdd_anim::SellCartAnim g_sellCart;
static mdd_anim::MoleyAnim g_moley;
static bool g_surfAnimOff;      // switch_pc_nosurfaceanim: sell cart and Moley as authored (A/B)
static bool particles_solid(int cx, int cy, void*) { return g_world && g_world->IsSolidAtCell(cx, cy); }
static bool g_lnySwitch;
static bool g_rescueHelp;       // HUD StuckInMineHelp shown (EventMayRequireRescue) until back above ground
static bool g_resSeen[RESOURCE_COUNT];   // Tutorial.HasResourceBeenDug cache of the running save
static char g_status[64];
static float g_statusTimer;
static int g_digSwings, g_digHits, g_cellsDug;  // EV_ANIM_SWING_PICK/HAMMER, EV_DIG digging|completed, EV_CELL_DUG
// Player Animator (Player.controller) and the HammerDestroyAnim; switch_no_anim = rig in its rest pose (A/B).
static mdd_anim::Animator g_anim;
static mdd_anim::HammerBroken g_hammerBroken;
static bool g_animOff;
static Vec2 g_pickWorld;          // last drawn pickaxe sprite position (HammerDestroyAnim spawn point)
static bool g_pickWorldValid;
// HUD: the original HUD.prefab (ui_hud) when the pack has UI data; switch_block_hud = the G1 block-font HUD.
static bool g_blockHud;
// GameScreen.OnInputContextChange result, recomputed on EV_INPUT_CONTEXT_CHANGED / item changes; world points are
// converted to the screen every frame (HUDControlHint.Update follows the world location).
struct HudContext {
    mdd_ui::HudHint hint1, hint3;
    float worldX, worldY;          // hint1 world location (loc == HL_WORLD)
    bool multiBall; float mbX, mbY;
};
static HudContext g_hudCtx;
static bool g_hudCtxDirty = true;
static Vec2 g_tutorialPos = {999999.0f, 999999.0f};

static void refresh_damage(int i) {
    if (g_world->tileDamage[i] == 0) { g_damage[i] = 0; return; }
    TileSet ts = g_world->CalculateTilesForIndex(i);
    float a = ts.hasDamage ? ts.damageAlpha : 0.0f;
    a = a < 0 ? 0 : (a > 1 ? 1 : a);
    g_damage[i] = (uint8_t)(a * 255.0f + 0.5f);
}
static void refresh_all_damage() { for (int i = 0; i < WORLD_CELLS; i++) refresh_damage(i); }
static void on_cell_changed(void*, int index) { if (index >= 0 && index < WORLD_CELLS) refresh_damage(index); }
static void on_save_request(void*) { g_saveRequested = true; }
static void on_game_error(const char* msg) { logf_("game_error: %s", msg); }
static void set_status(const char* s) { snprintf(g_status, sizeof g_status, "%s", s); g_statusTimer = 2.5f; }

// ---- Tutorial.cs: per-save flags in table d (key = TutorialKeys enum name), cached for the running save ----
enum TutKey { TK_FIRST_BLUEPRINT_COLLECTED, TK_FIRST_SHOP_OPEN, TK_FIRST_TIME_ENTERING_MINE, TK_FIRST_TIME_HIT_BY_ROCK,
              TK_FIRST_CAVE_IN_STARTED, TK_FIRST_TELEPORTER_LEVEL_REACHED, TK_NEW_GAME, TK_FIRST_CAVE_IN_WARNING,
              TK_FIRST_NO_LIFT_BUILD_REACHED, TK_FIRST_TIME_WARN_INVENTORY_FULL, TK_LNY2021_FIRST_SHOP_OPEN, TK_COUNT };
static const char* k_tutNames[TK_COUNT] = {
    "FirstBlueprintCollected", "FirstShopOpen", "FirstTimeEnteringMine", "FirstTimeHitByRock", "FirstCaveInStarted",
    "FirstTeleporterLevelReached", "NewGame", "FirstCaveInWarning", "FirstNoLiftBuildReached",
    "FirstTimeWarnInventoryFull", "LunarNewYear2021FirstShopOpen"};
static bool g_tut[TK_COUNT];
static void tutorial_refresh(uint32_t id) {   // Tutorial.RefreshCache (+ the resources-seen bitmask for sfx_map)
    for (int i = 0; i < TK_COUNT; i++) g_tut[i] = false;
    for (int i = 0; i < RESOURCE_COUNT; i++) g_resSeen[i] = false;
    sfx_clear_resources_dug();
    if (!g_store) return;
    std::vector<std::pair<std::string, int> > keys;
    if (g_store->GetTutorialKeys(id, keys))
        for (size_t k = 0; k < keys.size(); k++)
            for (int i = 0; i < TK_COUNT; i++)
                if (keys[k].first == k_tutNames[i]) g_tut[i] = keys[k].second != 0;
    bool present = false; uint64_t mask = 0;
    if (g_store->GetResourcesSeen(id, &present, &mask) && present)
        for (int r = 0; r < RESOURCE_COUNT && r < 32; r++)
            if (mask & (1ull << r)) { g_resSeen[r] = true; sfx_set_resource_dug(r); }
}
static bool tutorial_get(int k) { return g_tut[k]; }
static bool tutorial_get_and_set(int k) {
    bool v = g_tut[k];
    if (!v) { g_tut[k] = true; if (g_store) g_store->SetTutorialKey(g_saveId, k_tutNames[k]); }
    return v;
}

// ---- VC popups over the game (Base.InformationPopup / ConfirmWithPopup); without UI data only logged ----
static void popup_info(const char* key) {
    logf_("popup: %s", key);
    if (g_uiOk) mdd_ui::ui_show_information(key);
}
static void popup_info_then(const char* key, const char* next) {   // InformationPopupWithOnClose
    logf_("popup: %s", key);
    if (!g_uiOk) return;
    mdd_ui::Ui& ui = mdd_ui::ui_instance();
    std::string n = next;
    ui.information(ui.tr(key), [n]() { popup_info(n.c_str()); });
}
// No UI data: the confirmation is taken as accepted (the action still happens, as before this card).
static void popup_confirm(const char* key, void (*yes)(), void (*no)() = 0) {
    logf_("confirm: %s", key);
    if (!g_uiOk) { if (yes) yes(); return; }
    mdd_ui::Ui& ui = mdd_ui::ui_instance();
    ui.confirm(ui.tr(key), [yes]() { if (yes) yes(); }, [no]() { if (no) no(); });
}

// FollowCamera (REF_rigs_camera.md): fixed 0.016 s smoothing with slowness 50, height 10 above / 14 below ground
// (2 s SmoothStep), shifted up 2 above ground, clamped to the mine.
struct FollowCam {
    float x, y, prevX, prevY, acc, t;  // t: 0 = below-ground size, 1 = above
};
static FollowCam g_cam;
static float g_listenX, g_listenY;   // GAME: H7 AudioListener: the last rendered camera position (z -10)
// FollowCamera cave-in shake: centres of running cave-ins (EventStart/End) and the warning ramp; off with the
// "reduce visual flashes" option (misc "g"), as the original.
static std::vector<Vec2> g_shakeCaveIns;
static double g_camTime, g_warnStart;
static bool g_warnActive, g_reduceFlashes;
static void shake_cave_in_start(int ax, int ay, int bx, int by) {
    g_shakeCaveIns.push_back(v2((float)((ax + bx) / 2), (float)((ay + by) / 2)));   // CellArea.Center (int division)
}
static void shake_cave_in_end(int ax, int ay, int bx, int by) {
    Vec2 c = v2((float)((ax + bx) / 2), (float)((ay + by) / 2));
    for (size_t i = 0; i < g_shakeCaveIns.size(); i++)
        if (g_shakeCaveIns[i].x == c.x && g_shakeCaveIns[i].y == c.y) { g_shakeCaveIns.erase(g_shakeCaveIns.begin() + i); return; }
    // not found by centre: the first one inside the area's rect (min, size), like the original's fallback
    for (size_t i = 0; i < g_shakeCaveIns.size(); i++) {
        Vec2 p = g_shakeCaveIns[i];
        if (p.x >= ax && p.x < bx + 1 && p.y >= ay && p.y < by + 1) { g_shakeCaveIns.erase(g_shakeCaveIns.begin() + i); return; }
    }
}
static void shake_warning(int level) {
    double num = level == 0 ? 0.125 : (level == 1 ? 0.5 : 1.0);
    g_warnStart = g_camTime - (1.0 - num) * 1.0;
    g_warnActive = true;
}
static void cam_target(float* tx, float* ty) {
    if (g_camOverride) { *tx = g_camOverX; *ty = g_camOverY; return; }   // TutorialCleanupScreen DestinationOverride
    const Player& p = g_sim->player;
    *tx = p.pres.renderPos.x; *ty = p.pres.renderPos.y + (player_is_above_ground(p) ? 2.0f : 0.0f);
}
static void cam_snap() {
    float tx, ty; cam_target(&tx, &ty);
    g_cam.x = g_cam.prevX = tx; g_cam.y = g_cam.prevY = ty; g_cam.acc = 0;
    g_cam.t = player_is_above_ground(g_sim->player) ? 1.0f : 0.0f;
}
static mdd_render::Camera cam_update(float dt) {
    float tx, ty; cam_target(&tx, &ty);
    g_cam.acc += dt;
    while (g_cam.acc >= 0.016f) {
        g_cam.acc -= 0.016f;
        g_cam.prevX = g_cam.x; g_cam.prevY = g_cam.y;
        g_cam.x = (g_cam.x * 49.0f + tx) / 50.0f;
        g_cam.y = (g_cam.y * 49.0f + ty) / 50.0f;
        if (g_uiOk) mdd_ui::ui_loading().set_fade_to_black(
            sqrtf((g_cam.prevX - tx) * (g_cam.prevX - tx) + (g_cam.prevY - ty) * (g_cam.prevY - ty)) > 15.0f);
    }
    float step = 0.016f / 2.0f;  // advanced by fixedDeltaTime per Update like the original
    g_cam.t += player_is_above_ground(g_sim->player) ? step : -step;
    g_cam.t = g_cam.t < 0 ? 0 : (g_cam.t > 1 ? 1 : g_cam.t);
    float s = g_cam.t * g_cam.t * (3 - 2 * g_cam.t);
    float a = g_cam.acc / 0.016f;
    mdd_render::Camera c;
    c.x = g_cam.prevX + (g_cam.x - g_cam.prevX) * a;
    c.y = g_cam.prevY + (g_cam.y - g_cam.prevY) * a;
    c.height = 14.0f + (10.0f - 14.0f) * s;
    // FollowCamera.Update shake (dt 0 = paused: no time, as _isPaused returns early)
    static float shakeX, shakeY;   // kept while paused (the original leaves the camera where it was)
    if (dt <= 0.0f) { c.x += shakeX; c.y += shakeY; goto clamp; }
    {
    g_camTime += dt;
    float num2 = 0.0f;
    shakeX = shakeY = 0.0f;
    if (g_warnActive) {
        if (g_warnStart + 1.0 < g_camTime) g_warnActive = false;
        else num2 = 7.5f + (0.0f - 7.5f) * (float)((g_camTime - g_warnStart) / 1.0);
    }
    for (size_t i = 0; i < g_shakeCaveIns.size(); i++) {
        float d = fabsf(g_shakeCaveIns[i].x - g_cam.x) + fabsf(g_shakeCaveIns[i].y - g_cam.y);
        float k = 30.0f - d;
        num2 += k < 0 ? 0 : (k > 30 ? 30 : k);
    }
    if (!g_reduceFlashes && num2 > 0.0f) {
        num2 = num2 / 30.0f < 1.0f ? num2 / 30.0f : 1.0f;
        float zx = (float)sin(g_camTime * 6.0) + (float)rand() / ((float)RAND_MAX + 1.0f);
        float zy = (float)sin(g_camTime * 3.66) + (float)rand() / ((float)RAND_MAX + 1.0f);
        shakeX = zx * num2; shakeY = zy * num2;
    }
    c.x += shakeX; c.y += shakeY;
    }
clamp:
    float hh = c.height * 0.5f, hw = hh * (float)W / (float)H, lim = 30.95f - hw;
    if (c.x < -lim) c.x = -lim;
    if (c.x > lim) c.x = lim;
    if (c.y < -724.0f + hh + 0.05f) c.y = -724.0f + hh + 0.05f;
    g_listenX = c.x; g_listenY = c.y;
    return c;
}

// GAME: H11a the teleporter and giant crystal sprites for this frame (sorted by order) and the crystal's light mask.
// Animators advance by the game dt only while their teleporter is on screen (CullCompletely). Returns the sprite count.
static int world_objects_frame(const mdd_render::Camera& cam, float simDt, mdd_render::WorldSprite* out, int cap,
                               mdd_render::LightMask* crystalLight) {
    static mdd_wobj::Ids ids; static bool idsOk;
    if (!idsOk) {
        ids.circle = mdd_render::render_find_sprite("Circle"); ids.frame = mdd_render::render_find_sprite("teleporter frame"); ids.glow = mdd_render::render_find_sprite("glow area");
        const char* ef[4] = {"teleporter_effect_0", "teleporter_effect_1", "teleporter_effect_2", "teleporter_effect_3"};
        for (int i = 0; i < 4; i++) ids.effect[i] = mdd_render::render_find_sprite(ef[i]);
        ids.crystal = mdd_render::render_find_sprite("crystal cave end game"); ids.diamond = mdd_render::render_find_sprite("end game diamond");
        idsOk = true;
    }
    const float hh = cam.height * 0.5f + 1.5f, hw = cam.height * 0.5f * 960.0f / 544.0f + 1.5f;
    auto onScreen = [&](float x, float y) { return fabsf(x - cam.x) < hw && fabsf(y - cam.y) < hh; };
    int n = 0;
    for (size_t i = 0; i < g_teleYs.size() && n + mdd_wobj::kTeleSprites <= cap; i++) {
        const float y = g_teleYs[i] + 0.5f;
        if (!onScreen(0.5f, y)) continue;
        mdd_wobj::tele_anim_step(&g_teleAnims[i], true, simDt);   // World.CreateMineObjects: SetBool(isOn, true)
        n += mdd_wobj::tele_sprites(ids, mdd_wobj::TELE_NORMAL, g_teleAnims[i], 0.5f, y, out + n);
    }
    if (g_rules.ReturnTeleporter && onScreen(17.5f, 721.5f) && n + mdd_wobj::kTeleSprites <= cap) {
        mdd_wobj::tele_anim_step(&g_padAnim, g_ss.hasLastTeleporterLocation, simDt);   // TeleporterGoDown.Update
        n += mdd_wobj::tele_sprites(ids, mdd_wobj::TELE_GO_DOWN, g_padAnim, 17.5f, 721.5f, out + n);
    }
    if (n + mdd_wobj::kCrystalSprites <= cap) n += mdd_wobj::crystal_sprites(ids, out + n);   // culled by the renderer
    mdd_wobj::sort_by_order(out, n);
    *crystalLight = mdd_wobj::crystal_light();
    if (fabsf(crystalLight->x - cam.x) > hw + 8.0f || fabsf(crystalLight->y - cam.y) > hh + 8.0f) crystalLight->diameter = 0;
    return n;
}

// GAME: World.CreateMineObjects triggers: Teleporter prefab (box trigger 0.9) per teleporter cell at x 0, centre +0.5; the
// TeleporterGoDown at cell (17,721) when ReturnTeleporter; the giant crystal (child at +5.2, trigger 11x10) at cell (0,-723).
static void add_mine_triggers() {
    std::vector<int> ty = g_world->FindTeleporterCellYs();
    for (size_t i = 0; i < ty.size(); i++) g_sim->AddTaggedTrigger(TAG_TELEPORTER, 0.5f, ty[i] + 0.5f, 0.9f, 0.9f);
    g_teleYs = ty;   // GAME: H11a new prefab instances: Animators restart in teleporter_off
    g_teleAnims.assign(ty.size(), mdd_wobj::TeleAnim{false, 0.0f});
    g_padAnim = mdd_wobj::TeleAnim{false, 0.0f};
    if (g_rules.ReturnTeleporter) g_sim->AddTaggedTrigger(TAG_TELEPORTER_GO_DOWN, 17.5f, 721.5f, 0.9f, 0.9f);
    g_sim->AddTaggedTrigger(TAG_GIANT_CRYSTAL, 0.0f, -723.0f + 5.2f, 11.0f, 10.0f);
}

static void make_sim() {
    delete g_sim;
    g_sim = new PhysicsSim(g_world, &g_ss, g_inv, (int32_t)(sceKernelGetProcessTimeWide() & 0x7fffffff));
    // AboveGroundScene "Shop and cart": shop trigger (-8.21,725.34) + offset (0,2.53), size 3.61x4.63 (REF_tiles.md 4).
    g_sim->AddTaggedTrigger(TAG_SHOP, -8.21f, 725.34f + 2.53f, 3.61f, 4.63f);
    g_sim->AddTaggedTrigger(TAG_SELL_CART, -1.50f, 725.33f + 0.44f, 1.71f, 0.95f);
    g_sim->AddTaggedTrigger(TAG_VIEW_STATISTICS, -22.62f, 725.5f + 0.45f, 2.0f, 2.0f);
    add_mine_triggers();
    if (g_uiModel) g_sim->player.thumbstickDeadzone = g_uiModel->stick_deadzone();   // Inputs.ThumbstickDeadzone
    g_shakeCaveIns.clear(); g_warnActive = false;
    g_rescueHelp = false;
    g_anim.reset();
    g_sellCart = mdd_anim::SellCartAnim();
    g_hammerBroken.active = false;
    if (g_uiOk) mdd_ui::ui_hud().reset();
    g_tutorialPos = v2(999999.0f, 999999.0f);
    g_hudCtxDirty = true;
    sfx_reset();
    music_reset((unsigned)time(0));
}

// The running game becomes save `id`: misc "b" (last game, BeginGameSession) and the UI's current save.
static void set_current_save(uint32_t id) {
    g_saveId = id;
    if (g_store) g_store->SetMiscInt("b", (int32_t)id);
    if (g_uiModel) g_uiModel->set_current_save(true, id);
    tutorial_refresh(id);
}

static int32_t new_seed() { return (int32_t)(sceKernelGetProcessTimeWide() & 0x7fffffff); }

static void new_game(int32_t seed, int32_t mineType, uint32_t id) {
    g_ss.reset();
    g_ss.rndSeed = seed;
    g_ss.mineType = mineType;
    DotNetRandom rnd(seed);
    g_world->NewWorld(rnd, seed, mineType, true); g_tutLight.clear();
    inventory_new_game_kit(*g_inv);
    apply_rules_by_mine_type((MineType)mineType);
    make_sim();
    set_current_save(id);
    g_saveCountdown = g_autosaveS;
    player_set_storage(*g_sim);
    player_set_position(*g_sim, v2(-7.0f, 725.0f + PLAYER_SIZE / 2.0f));
    refresh_all_damage();
    cam_snap();
    g_saveRequested = true;  // NewGameCoroutine saves right away
    uint8_t dig = 0;
    bool hasDig = g_inv->CurrentDigItem(&dig);
    logf_("new world seed=%d mine=%d save=%u kit items=%d dig=%d/%d light=%d", (int)seed, (int)mineType,
          (unsigned)id, (int)g_ss.items.size(), (int)hasDig, (int)dig, g_inv->LightFuel());
}

static bool save_game() {
    if (!g_store || !g_sim) return false;
    int cx, cy; player_cell_location(g_sim->player, &cx, &cy);
    g_ss.playerCell.x = cx; g_ss.playerCell.y = cy;
    g_world->Save(g_ss);
    g_sim->SaveToStorage();
    // lastPlayed = DateTime.UtcNow (ticks since 0001-01-01; 621355968000000000 = 1970-01-01), shown by SelectSave
    g_ss.lastPlayedBinary = datetime_utc_to_binary(621355968000000000LL + (int64_t)time(0) * 10000000LL);
    // L2q2: deflate (and the file write) run on the mdd_save thread; same bytes as save_encode + WriteSave.
    std::vector<uint8_t> raw, summary;
    bool ok = save_encode_raw(g_ss, raw, summary);
    const unsigned rawBytes = (unsigned)raw.size();
    ok = ok && g_store->WriteSaveRaw(g_saveId, raw, summary, true);
    logf_("save %u %s (%u raw bytes)", (unsigned)g_saveId, ok ? "ok" : "FAILED", rawBytes);
    return ok;
}

// GAME: S2 the original shows load errors; the string table has no such key, so the text is English
static void popup_load_problem(const char* text) {
    logf_("popup text: %s", text);
    if (g_uiOk) mdd_ui::ui_instance().information(text);
}

static bool load_game(uint32_t id) {
    if (!g_store) return false;
    std::string err;
    const SaveLoadResult loaded = save_load_session(*g_store, id, g_ss, &err);   // g_ss untouched on failure
    bool ok = loaded != SAVE_LOAD_FAILED && g_world->Load(g_ss);
    if (ok) {
        apply_rules_by_mine_type((MineType)g_ss.mineType);
        make_sim();
        g_sim->LoadFromStorage();
        player_set_storage(*g_sim);
        player_set_position_by_cell(*g_sim, g_ss.playerCell.x, g_ss.playerCell.y);
        refresh_all_damage();
        cam_snap();
        set_current_save(id);
        g_saveCountdown = g_autosaveS;
    }
    logf_("load %u %s %s", (unsigned)id, !ok ? "FAILED" : loaded == SAVE_LOAD_BACKUP ? "ok (backup copy)" : "ok", err.c_str());
    if (!ok) {
        if (g_uiOk && !g_sim) mdd_ui::ui_loading().clear_loading_screen();   // no session would ever end the fade
        popup_load_problem(mdd_ui::ui_port_text(mdd_ui::PT_SAVE_NOT_LOADED));
    } else if (loaded == SAVE_LOAD_BACKUP) popup_load_problem(mdd_ui::ui_port_text(mdd_ui::PT_SAVE_BACKUP_LOADED));
    return ok;
}

// GameController.EndGameNewMine: same save, next mine (completionCount + 1), player back on the surface.
static void end_game_new_mine() {
    if (!g_sim) return;
    g_sim->movingTiles.Clear();   // TransientObjectCollection.Destroy: falling objects, lifts, cave-ins
    g_sim->ClearLifts();
    g_sim->caveIns.Clear(*g_sim);
    g_ss.rndSeed = new_seed();
    DotNetRandom rnd(g_ss.rndSeed);
    g_ss.hasGiantCrystal = false;
    g_ss.completionCount++;
    player_end_game_return_to_surface(*g_sim);
    g_world->NewWorld(rnd, g_ss.rndSeed, g_ss.mineType, false); g_tutLight.clear();
    // the mine objects are destroyed and recreated from the new tiles
    g_sim->RemoveTaggedTriggers(TAG_TELEPORTER);
    g_sim->RemoveTaggedTriggers(TAG_TELEPORTER_GO_DOWN);
    g_sim->RemoveTaggedTriggers(TAG_GIANT_CRYSTAL);
    add_mine_triggers();
    sfx_reset();
    music_reset((unsigned)time(0));
    g_shakeCaveIns.clear(); g_warnActive = false; g_rescueHelp = false;
    refresh_all_damage();
    cam_snap();
    save_game();
    logf_("end game: new mine seed=%d completions=%d", (int)g_ss.rndSeed, (int)g_ss.completionCount);
}

// ---- UI hooks (CoreHooks) ----
static bool hook_load_save(void*, uint32_t id) {
    if (g_uiOk) mdd_ui::ui_loading().begin_loading_fade_in();
    save_game(); return load_game(id);
}
static bool hook_new_game(void*, uint32_t newId, int mineType) {
    if (g_uiOk) mdd_ui::ui_loading().begin_loading_fade_in();
    save_game();   // keep the current game's progress before switching (no-op on first boot)
    new_game(new_seed(), mineType, newId);
    return true;
}
static void hook_end_game_new_mine(void*) { end_game_new_mine(); }
static void hook_quit(void*) { g_quit = true; }
// SoundsGUI.asset clips (pack audio stems): GUIConfirm, GUICancel, ChangeSelection (also screen open/close and the
// options SoundTestClip), ShopPurchase = ShopSellNonResource = coin drop.
static void hook_play_sound(void*, mdd_ui::UiSound s) { sfx_ui(s); }
// Volumes, Inputs.ThumbstickDeadzone and FollowCamera.ReduceVisualFlashes (content scale is not applied yet).
static void apply_settings() {
    if (!g_uiModel) return;
    audio_set_music_volume((int)floorf(g_uiModel->music_volume() * 10.0f + 0.5f));
    audio_set_sfx_volume((int)floorf(g_uiModel->sound_volume() * 10.0f + 0.5f));
    g_reduceFlashes = g_uiModel->reduce_flashes();
    if (g_sim) g_sim->player.thumbstickDeadzone = g_uiModel->stick_deadzone();
}
static void hook_settings_changed(void*) { apply_settings(); }

// BeginGameSession: load the last played save (misc "b") or the first one; no saves -> NewMineScreen(allowExit false).
static void begin_game_session() {
    if (g_uiOk) mdd_ui::ui_loading().begin_loading_fade_in();   // GameController.Start
    // FW: preload textures a later scene needs, behind the splash/loading screen (A/B: file switch_steam_nopreload)
    if (!file_exists(DATA_DIR "switch_steam_nopreload")) {
        const unsigned long long t0 = sceKernelGetProcessTimeWide();
        const int n = mdd_render::render_preload_surface();
        logf_("surface atlases preloaded: %d in %.0f ms", n, (sceKernelGetProcessTimeWide() - t0) / 1000.0);
    } else logf_("surface preload off (switch_steam_nopreload)");
    // FW: P4b warm-up: the first mine frame's atlases, shader and HUD textures now, behind the loading screen
    // (A/B: file switch_steam_nowarm = the old lazy uploads on frame 0)
    const bool warm = !file_exists(DATA_DIR "switch_steam_nowarm");
    if (warm) {
        double am = 0, sm = 0;
        const int n = mdd_render::render_preload_world(&am, &sm);
        logf_("stage: warm world atlases=%d atlas_ms=%.0f shader_ms=%.0f", n, am, sm);
    } else logf_("warm-up off (switch_steam_nowarm)");
    std::vector<SaveSlotInfo> saves;
    if (g_store) g_store->ListSaves(saves);
    if (!saves.empty()) {
        int32_t last = 0;
        uint32_t id = saves[0].id;
        if (g_store->GetMiscInt("b", &last))
            for (size_t i = 0; i < saves.size(); i++) if (saves[i].id == (uint32_t)last) id = (uint32_t)last;
        if (load_game(id)) {
            if (g_uiOk) {
                mdd_ui::ui_game_started();
                if (warm) {
                    const unsigned long long t1 = sceKernelGetProcessTimeWide();
                    const int nt = mdd_ui::ui_prewarm_hud();
                    logf_("stage: warm hud textures=%d ms=%.0f", nt, (sceKernelGetProcessTimeWide() - t1) / 1000.0);
                }
            }
            return;
        }
    }
    if (g_uiOk) {
        mdd_ui::ui_loading().clear_loading_screen();
        if (saves.size() > 1) mdd_ui::ui_open_select_save();   // GAME: S2 the other saves stay selectable
        else mdd_ui::ui_open_new_mine(false);                  // its id is last + 1, so a broken save is kept
        if (saves.empty()) logf_("no save: new mine screen");
        else logf_("load failed at start: %s", saves.size() > 1 ? "save list" : "new mine screen");
        return;
    }
    uint32_t id = 1;
    save_next_id(saves, &id);
    new_game(new_seed(), MINE_ORIGINAL, id);   // no menus in the pack: straight into a classic mine
}

// Unity Input System default StickDeadzone (radial, 0.125..0.925) on the raw Vita stick.
static void stick_value(int rx, int ry, float* ox, float* oy) {
    float x = (rx - 128) / 127.5f, y = -(ry - 128) / 127.5f;  // y up
    float m = sqrtf(x * x + y * y);
    if (m < 0.125f) { *ox = *oy = 0; return; }
    float k = ((m > 0.925f ? 0.925f : m) - 0.125f) / (0.925f - 0.125f) / m;
    *ox = x * k; *oy = y * k;
}

// Vita -> PlayerInput, following the PC gamepad bindings (InputsConfiguration): Move = left stick or d-pad (the larger
// wins), Dig + Interact = Square (west), Jump = Cross (south), Use = Circle (east). All through the rebinding table.
static PlayerInput map_player_input(const InputState& in, const SceCtrlData& pad) {
    PlayerInput pi;
    float sx, sy; stick_value(pad.lx, pad.ly, &sx, &sy);
    float dx = 0, dy = 0;
    if (in.gdown & BTN_LEFT) dx -= 1;
    if (in.gdown & BTN_RIGHT) dx += 1;
    if (in.gdown & BTN_UP) dy += 1;
    if (in.gdown & BTN_DOWN) dy -= 1;
    if (dx != 0 && dy != 0) { dx *= 0.70710677f; dy *= 0.70710677f; }  // 2DVector DigitalNormalized
    if (dx * dx + dy * dy > sx * sx + sy * sy) { sx = dx; sy = dy; }
    pi.moveX = sx; pi.moveY = sy;
    pi.digHeld = (in.gdown & BTN_ACTION) != 0;
    pi.interactPressed = (in.gpressed & BTN_INTERACT) != 0;
    pi.jumpPressed = (in.gpressed & BTN_CONFIRM) != 0;
    pi.usePressed = (in.gpressed & BTN_CANCEL) != 0;
    return pi;
}

// GAME: GameScreen item actions: ItemDigSwap (L), ItemUsableToggle (R), ItemUsablePrevious/Next (right stick left/right).
// Usable item changes also re-run OnInputContextChange with TutorialPosition (999999, 999999).
static void item_actions(const InputState& in) {
    // L2l: gameplay uses the rebound buttons (gpressed/gdown); defaults equal the old fixed map

    if ((in.gpressed & BTN_L) && g_inv->CycleDigItem()) sfx_equip();   // Sounds.EquipItem when it changed
    if ((in.gpressed & BTN_R) && g_inv->ToggleUsableItem()) {
        sfx_equip(); g_tutorialPos = v2(999999.0f, 999999.0f); g_hudCtxDirty = true;
    }
    const int rs = (in.gpressed & BTN_ITEM_NEXT) ? 1 : ((in.gpressed & BTN_ITEM_PREV) ? -1 : 0);
    if (rs != 0) {
        bool changed = false; g_inv->CycleUsableItem(rs, &changed);
        if (changed) { sfx_equip(); g_tutorialPos = v2(999999.0f, 999999.0f); g_hudCtxDirty = true; }
    }
}

// ---- GameScreen.OnInputContextChange (control hints, tutorial arrows) ----
// GAME: act = the input action the prompt names (-1 none); the HUD draws its current binding
static void hint_set(mdd_ui::HudHint& h, const char* key, int act, int loc, float x, float y) {
    h.visible = true; h.key = key; h.action = act; h.button = mdd_ui::hud_button_for_action(act); h.loc = loc; h.x = x; h.y = y;
}
static void hud_context_update() {
    using namespace mdd_ui;
    const Player& p = g_sim->player;
    HudContext c;
    c.worldX = c.worldY = 0; c.multiBall = false; c.mbX = c.mbY = 0;
    // InputControlHint3: put away / take out (ItemUsableToggle)
    if (g_ss.hasCurrentItem) {
        ItemID cur;
        bool enabled = g_inv->CurrentItem(&cur);
        hint_set(c.hint3, enabled ? "HUD current item put away input" : "HUD current item take out input", ACT_TOGGLE_ITEM,
                 HL_ORIGINAL, 0, 0);
    }
    const char* key = 0;
    int act = -1, loc = HL_ORIGINAL;
    float vx = -1000.0f, vy = 0.0f;
    switch (p.onTile) {   // tutorial tiles of the entrance pit
    case TILE_TUTORIAL_FIRST_DIG: key = "tutorial dig input"; act = ACT_DIG; loc = HL_WORLD;
        vx = g_tutorialPos.x - 1; vy = g_tutorialPos.y + 0.5f; break;
    case TILE_TUTORIAL_FIRST_JUMP: key = "tutorial jump input"; act = ACT_JUMP; loc = HL_WORLD;
        vx = g_tutorialPos.x - 1; vy = g_tutorialPos.y + 1; break;
    case TILE_TUTORIAL_FIRST_SCRAMBLE_HELP: loc = HL_WORLD;
        c.multiBall = true; c.mbX = g_tutorialPos.x + 1; c.mbY = g_tutorialPos.y + 1; break;
    case TILE_TUTORIAL_FIRST_LADDER_HELP: key = "tutorial climb input"; act = ACT_DOWN; loc = HL_WORLD;
        vx = g_tutorialPos.x - 1; vy = g_tutorialPos.y + 1; break;
    default: break;
    }
    if (p.usableItemAvailable) {
        ItemID cur;
        if (g_inv->CurrentItem(&cur)) {
            act = ACT_USE; loc = HL_SCREEN; vx = 0.4f; vy = 0.35f;
            switch (cur.type) {
            case ITEM_LADDER: key = "HUD use item ladder"; break;
            case ITEM_LIFT: key = "HUD use item lift"; break;
            case ITEM_GRABHOOK: key = "HUD use item grabhook"; loc = HL_ORIGINAL; break;
            default: key = "HUD use item"; break;
            }
        }
    }
    if (p.grabhook.IsHoldingPlayer()) {
        act = ACT_JUMP; loc = HL_SCREEN; vx = 0.4f; vy = 0.35f; key = "HUD release grabhook release";
    }
    // Interact prompts. World points: the tagged objects' transforms (REF_tiles.md 4 / make_sim triggers).
    const TouchTracker& t = g_sim->touch;
    if (t.IsTouchingTag(TAG_SELL_CART)) {
        if (shop::HasSomethingToSell(*g_inv)) { key = "HUD sell resources"; act = ACT_INTERACT; }
        else { key = "HUD nothing to sell"; act = -1; }
        loc = HL_WORLD; vx = -1.50f; vy = 725.33f + 1.4f;
    } else if (t.IsTouchingTag(TAG_SHOP)) {
        key = g_world->WillShopKeeperClearStones() ? "HUD shop keeper clear rocks" : "HUD open shop";
        act = ACT_INTERACT; loc = HL_WORLD; vx = -8.21f + 1.1f; vy = 725.34f + 1.9f;
    } else if (t.IsTouchingTag(TAG_TELEPORTER)) {
        key = "HUD teleport to surface input"; act = ACT_INTERACT; loc = HL_WORLD; vx = p.position.x; vy = p.position.y + 1.5f;
    } else if (t.IsTouchingTag(TAG_TELEPORTER_GO_DOWN) && g_ss.hasLastTeleporterLocation) {
        key = "HUD teleport down input"; act = ACT_INTERACT; loc = HL_WORLD; vx = 17.5f; vy = 721.5f + 1.5f;
    } else if (t.IsTouchingTag(TAG_GIANT_CRYSTAL)) {
        key = "HUD end-game diamond input"; act = ACT_INTERACT; loc = HL_WORLD; vx = 0.0f; vy = -723.0f + 5.2f + 1.5f;
    } else if (t.IsTouchingTag(TAG_VIEW_STATISTICS)) {
        key = "HUD statistics input"; act = ACT_INTERACT; loc = HL_WORLD; vx = -22.62f; vy = 725.5f + 1.8f;
    }
    if (key) { hint_set(c.hint1, key, act, loc, vx, vy); c.worldX = vx; c.worldY = vy; }
    g_hudCtx = c;
}

// World point -> screen px of this frame's camera (Canvas ScreenSpaceCamera with the game camera).
static void world_to_screen(const mdd_render::Camera& cam, float wx, float wy, float* sx, float* sy) {
    float k = (float)H / cam.height;
    *sx = (float)W * 0.5f + (wx - cam.x) * k;
    *sy = (float)H * 0.5f - (wy - cam.y) * k;
}

static mdd_ui::HudItem hud_item(const ItemID& id) {
    mdd_ui::HudItem h;
    h.valid = true; h.type = id.type; h.level = id.level; h.variation = id.variation;
    return h;
}

// HUDMainViewInterface.Update inputs + the context hints, for this frame.
static void hud_frame(const mdd_render::Camera& cam, float dt) {
    using namespace mdd_ui;
    if (g_hudCtxDirty) { hud_context_update(); g_hudCtxDirty = false; }
    const Player& p = g_sim->player;
    HudFrame f;
    f.depth = player_depth(p);
    f.aboveGround = player_is_above_ground(p);
    if (const Item* bag = g_inv->FindItemByType(ITEM_BAG)) f.bag = hud_item(bag->id);
    f.bagUsed = g_inv->CalculateBagSpaceUsed(); f.bagCap = g_inv->BagCapacity();
    uint8_t dig = 0;
    if (g_inv->CurrentDigItem(&dig)) {
        if (const Item* d = g_inv->FindItemByType(dig)) {
            f.dig = hud_item(d->id);
            f.digIsStack = item_desc::IsItemAStack(dig);
            f.digCount = d->count;
            if (dig == ITEM_HAMMER) item_desc::CalculateHammerAmount(d->count, &f.digCount, &f.hammerHealth);
        }
    }
    f.drillFuel = g_inv->DrillFuelAmount(); f.drillFuelCap = g_inv->DrillFuelCapacity();
    f.drillFuelCapLevel0 = item_desc::DrillFuelCapacityByLevel[0];
    if (const Item* tank = g_inv->FindItemByType(ITEM_DRILL_FUEL_CAPACITY)) f.drillTank = hud_item(tank->id);
    if (g_ss.hasCurrentItem) {
        if (const Item* it = g_inv->FindItemByID(g_ss.currentItem)) f.use = hud_item(it->id);
        ItemID cur; f.useEnabled = g_inv->CurrentItem(&cur);
    }
    f.hint1 = g_hudCtx.hint1; f.hint3 = g_hudCtx.hint3;
    if (f.hint1.visible && f.hint1.loc == HL_WORLD) world_to_screen(cam, g_hudCtx.worldX, g_hudCtx.worldY, &f.hint1.x, &f.hint1.y);
    f.multiBall = g_hudCtx.multiBall;
    if (f.multiBall) world_to_screen(cam, g_hudCtx.mbX, g_hudCtx.mbY, &f.multiBallX, &f.multiBallY);
    f.multiBallUp = g_rules.EdgeScrambleRule == GameplayRules::ONLY_WHEN_INPUT_UP;
    f.rescue = g_rescueHelp;
    if (!p.touchingLifts.empty()) {   // LiftExtension: TouchingLift = the first touching lift
        int li = p.touchingLifts[0];
        if (li >= 0 && li < (int)g_sim->lifts.size()) f.liftRemaining = g_sim->lifts[li].RemainingExtension();
    }
    ui_hud().update(f, dt);
}

// GameScreen.ShowSign with a sprite name (SignData) or an item/resource presentation.
static void hud_sign_sprite(const char* sprite, const char* key, bool urgent) {
    if (!g_uiOk) return;
    mdd_ui::Ui& ui = mdd_ui::ui_instance();
    mdd_ui::ui_hud().show_sign(ui.assets.find_sprite(sprite), key ? ui.tr(key) : std::string(), urgent);
}
static void hud_sign_item(const Item& it) {
    if (!g_uiOk) return;
    mdd_ui::Ui& ui = mdd_ui::ui_instance();
    if (it.id.type == ITEM_RESOURCE) {
        int r = it.id.resource;
        if (r < 0 || r >= (int)ui.assets.resources.size()) return;
        mdd_ui::ui_hud().show_sign(ui.assets.resources[r].icon, ui.tr(ui.assets.resources[r].name.c_str()), false);
        return;
    }
    mdd_ui::HudItem h = hud_item(it.id);
    int level = item_desc::DoesItemUseLevel(it.id.type) ? it.id.level
              : item_desc::DoesItemUseVariation(it.id.type) ? it.id.variation : 0;
    const mdd_ui::ItemPresentation* pr = ui.assets.find_item(it.id.type, level);
    mdd_ui::ui_hud().show_sign(mdd_ui::hud_item_icon(ui, h), pr ? ui.tr(pr->name.c_str()) : std::string(), false);
}

static const char* k_resNames[RESOURCE_COUNT] = {   // placeholder HUD names (block font, no localisation)
    "CITRINE", "RHODOLITE", "COPPER", "TIN", "EMERALD", "IRON", "COBALT", "SILVER", "RUBY", "JADE", "TITANIUM",
    "SAPPHIRE", "AURORALITE", "GOLD", "DIAMOND", "INCREDIOLITE", "HORRORLITE", "MYTHOLITE", "HEXIUM", "ROYALITE",
    "INFERNALITE", "DEATHIUM"};

// ---- GameScreen actions behind the popups ----
static void act_teleport() { if (g_sim) { player_teleport(*g_sim); logf_("teleport to surface"); } }
static void act_teleport_go_down() { if (g_sim) { player_teleport_go_down(*g_sim); logf_("teleport down"); } }
static void act_give_up() { if (g_sim) { player_gave_up(*g_sim); logf_("gave up: back to the surface"); } }
static void act_ignore_teleporter() { if (g_sim) player_ignore_teleporter(*g_sim); }

// GameScreen.ReturnToSurface (SELECT): below ground only, confirm by the mine's fainting rule.
static void return_to_surface() {
    if (!g_sim || player_is_above_ground(g_sim->player)) return;
    const char* k = g_rules.FaintingRemoveResourcesRule == GameplayRules::FAINT_NONE
                        ? "popup give up confirmation keep resources" : "popup give up confirmation lose resources";
    if (!g_uiOk) return;   // no popup data: never give up without a confirmation
    popup_confirm(k, act_give_up, act_ignore_teleporter);
}

// GameScreen.OnSellCart: Shop.SellResources, single/multiple coin sound, the HUD sell summary (placeholder status line).
static void sell_cart() {
    std::string sold, summary;   // summary: "<name> <value> ×<count>\n" per resource (GameScreen.OnSellCart)
    int onCart = 0, noSlot = 0;  // SellcartPresentation.AddResource, one per unit, before the sale
    for (size_t i = 0; i < g_ss.items.size(); i++) {
        const Item& it = g_ss.items[i];
        if (it.id.type != ITEM_RESOURCE) continue;
        int r = it.id.resource;
        char b[64];
        snprintf(b, sizeof b, "%s x%d", r >= 0 && r < RESOURCE_COUNT ? k_resNames[r] : "?", it.count);
        if (!sold.empty()) sold += ", ";
        sold += b;
        for (int k = 0; !g_surfAnimOff && k < it.count; k++) (g_sellCart.add_resource(r) ? onCart : noSlot)++;
        if (g_uiOk) {
            mdd_ui::Ui& ui = mdd_ui::ui_instance();
            std::string nm = r >= 0 && r < (int)ui.assets.resources.size() ? ui.tr(ui.assets.resources[r].name.c_str()) : "?";
            summary += nm + " " + mdd_ui::fetch_money(item_desc::GetResourceValue(r)) + " " + mdd_ui::fetch_count(it.count) + "\n";
        }
    }
    while (!summary.empty() && (summary[summary.size() - 1] == '\n' || summary[summary.size() - 1] == ' '))
        summary.erase(summary.size() - 1);   // TrimEnd
    int n = 0, money = 0;
    shop::SellResources(*g_inv, &n, &money);
    logf_("event: sell cart sold=%d money=%d (%s)", n, money, sold.c_str());
    if (n > 0) {
        sfx_sell_cart(n);
        if (!g_surfAnimOff) {   // Animator.Play("sellcart_use")
            g_sellCart.play();
            logf_("sellcart: use ores=%d no_slot=%d", onCart, noSlot);
        }
        char s[64]; snprintf(s, sizeof s, "SOLD %d FOR $%d", n, money); set_status(s);
        if (g_uiOk) {   // SellSummaryAnim "show" with HUDSellSummary {resources_sold} / {money_made}
            mdd_ui::Ui& ui = mdd_ui::ui_instance();
            std::vector<mdd_ui::FmtArg> a;
            a.push_back(mdd_ui::fmt_str("money_made", mdd_ui::fetch_money(money)));
            a.push_back(mdd_ui::fmt_str("resources_sold", summary));
            mdd_ui::ui_hud().show_sell_summary(ui.fmt("HUD sell summary", a));
        }
    }
}

// PopupStatistics (not ported as its own screen): the same lines in an information popup.
static void show_statistics() {
    logf_("event: view statistics play=%.0fs earned=%lld", g_sim->TotalPlayTimeSeconds(), (long long)g_ss.totalMoneyEarned);
    if (!g_uiOk || mdd_ui::ui_active() || mdd_ui::ui_input_blocked()) return;   // input blocked by another screen/popup
    mdd_ui::UiStatistics s;
    s.totalPlayTimeTicks = g_ss.totalPlayTimeTicks;
    s.mineType = g_ss.mineType;
    s.totalMoneyEarned = g_ss.totalMoneyEarned;
    s.resourceSoldCounts.assign(g_ss.resourceSoldCounts, g_ss.resourceSoldCounts + RESOURCE_COUNT);
    mdd_ui::ui_show_statistics(s);
}

// GAME: L2f World/FollowCamera side of TutorialCleanupScreen
static mdd_ui::TutorialCleanupHost tutorial_cleanup_host() {
    mdd_ui::TutorialCleanupHost h;
    h.create_tutorial_light = []() { g_tutLight.create(); };
    h.clear_tutorial_light = []() { g_tutLight.clear(); };
    h.clear_tutorial_stones = []() {
        std::vector<int> idx = g_world->ClearTutorialStones();
        if (mdd_render::particles_enabled())
            for (int i : idx) { Cell c = World::CalculateCellFromIndex(i); mdd_render::particles_sim().destroy_stone(c.x, c.y); }
        logf_("tutorial cleanup: %d stones cleared", (int)idx.size());
    };
    h.start_tutorial_light_shrink = []() { g_tutLight.start_shrink(); };
    h.camera_override = [](bool on, float x, float y) { g_camOverride = on; g_camOverX = x; g_camOverY = y; };
    h.camera_position = [](float* x, float* y) { *x = g_cam.prevX; *y = g_cam.prevY; };   // FollowCamera._position
    h.character_position = [](float* x, float* y) { *x = g_sim->player.pres.renderPos.x; *y = g_sim->player.pres.renderPos.y; };
    h.tutorial_light = [](float, float) {};   // the shrink is now TutorialLight (start_shrink + update)
    return h;
}

// GameScreen.OnPlayerDig: first-resource memory, blueprint tutorials, bag-full warning, barrier explanations.
static void on_player_dig(const SimEvent& e) {
    const int result = e.a, tile = e.b, overflow = e.c, res = e.d;
    TileData td;
    td.type = (uint8_t)tile; td.hasResource = tile == TILE_RESOURCE && res >= 0; td.resource = res >= 0 ? res : 0;
    Item given;
    bool hasGiven = tile_item_given(td, &given);
    if (result == DIG_COMPLETED && (tile == TILE_BLUEPRINT_1 || tile == TILE_BLUEPRINT_2)) {
        bool allDone = false;
        if (!tutorial_get_and_set(TK_FIRST_BLUEPRINT_COLLECTED)) {
            sfx_new_discovery();
            popup_info("tutorial first blueprint");
        } else if (g_inv->CountItemByType(tile == TILE_BLUEPRINT_1 ? ITEM_BLUEPRINT1 : ITEM_BLUEPRINT2) == 5) {
            popup_info(tile == TILE_BLUEPRINT_1 ? "tutorial pickaxe blueprint all collected"
                                                : "tutorial drill blueprint all collected");
            allDone = true;
        }   // BlueprintsAllCollected / BlueprintCollected clips are unassigned in Sounds.asset
        if (!allDone && hasGiven) hud_sign_item(given);   // blueprint sign (item icon + name)
        return;
    }
    if (result == DIG_COMPLETED && hasGiven) {
        if (overflow) {
            set_status("RESOURCE LOST");   // block HUD; sfx_map plays the clip
            hud_sign_sprite("sign bag overfilled", "HUD resource lost", true);
        } else {
            if (tile == TILE_RESOURCE && res >= 0 && res < RESOURCE_COUNT && !g_resSeen[res]) {
                g_resSeen[res] = true; if (g_store) g_store->AddResourceSeen(g_saveId, res);
            }
            hud_sign_item(given);   // resource / item sign
            if (item_desc::FetchItemSpaceUsed(given) > 0 && g_inv->CalculateBagSpaceRemaining() == 0) {
                sfx_bag_full_warning(); set_status("BAG FULL");
                hud_sign_sprite("sign_bag_filled", "HUD bag full", true);
            }
        }
    }
    if (result == DIG_NOTHING && tile == TILE_BARRIER_1) popup_info("tutorial first barrier explaination");
    if (result == DIG_NOTHING && tile == TILE_BARRIER_2) popup_info("tutorial second barrier explaination");
}

static void drain_events(float dt) {
    // Sounds first (SoundsPlayer reacts to the same events), with the loop state of this frame.
    SfxState st;
    st.loopClip = (int)g_sim->player.pres.loopClip; st.loopPlaying = g_sim->player.pres.loopPlaying;
    st.loopPitch = g_sim->player.pres.loopPitch; st.loopVolume = g_sim->player.pres.loopVolume;
    for (size_t i = 0; i < g_sim->lifts.size(); i++)   // GAME: every lift can be heard, silent seeks excluded
        sfx_add_lift(st, (int)i, g_sim->lifts[i].platformVelocity, g_sim->lifts[i].IsSeekingSilently());
    st.listenerX = g_listenX; st.listenerY = g_listenY;
    const unsigned long long tSfx0 = sceKernelGetProcessTimeWide();
    if (!g_noAudio) sfx_dispatch(g_sim->events.empty() ? 0 : &g_sim->events[0], (int)g_sim->events.size(), dt, &st);
    const unsigned long long tSfx1 = sceKernelGetProcessTimeWide();
    // Copy: popups may run game actions that emit new events (handled next frame).
    std::vector<SimEvent> evs;
    evs.swap(g_sim->events);
    // GAME: L1e: a slow event drain names its slowest event (sfx vs popups/signs/anim) in the log
    unsigned long long tEvMax = 0; int evMaxType = -1;
    for (size_t i = 0; i < evs.size(); i++) {
        const unsigned long long tEv0 = sceKernelGetProcessTimeWide();
        struct EvTimer {   // runs at every exit of the loop body (break / fallthrough)
            unsigned long long t0, *mx; int* mt; int type;
            ~EvTimer() { unsigned long long d = sceKernelGetProcessTimeWide() - t0; if (d > *mx) { *mx = d; *mt = type; } }
        } evTimer = {tEv0, &tEvMax, &evMaxType, (int)evs[i].type};
        const SimEvent& e = evs[i];
        switch (e.type) {
        case EV_PLAYER_DIED: logf_("event: player died (fainted)"); break;   // Death(): no screen in the original
        case EV_HIT_BY_ROCK:
            logf_("event: hit by rock");
            if (!tutorial_get_and_set(TK_FIRST_TIME_HIT_BY_ROCK)) {
                if (g_rules.FaintingRemoveResourcesRule == GameplayRules::FAINT_ALL)
                    popup_info("tutorial falling boulder lost resources");
                else if (g_rules.FaintingRemoveResourcesRule == GameplayRules::FAINT_NONE)
                    popup_info("tutorial falling boulder kept resources");
            }
            break;
        case EV_CAVEIN_START:
            g_caveInTimer = 3.0f;
            logf_("event: cave-in start %d,%d..%d,%d", e.a, e.b, e.c, e.d);
            {
                float cg, cp;
                sfx_cave_gain((float)((e.a + e.c) / 2), (float)((e.b + e.d) / 2), g_listenX, g_listenY, &cg, &cp);
                logf_("cave rumble gain %.2f pan %.2f listener %.1f,%.1f", cg, cp, g_listenX, g_listenY);
            }
            shake_cave_in_start(e.a, e.b, e.c, e.d);
            if (!tutorial_get_and_set(TK_FIRST_CAVE_IN_STARTED)) popup_info("popup cave-in happening");
            break;
        case EV_CAVEIN_END: shake_cave_in_end(e.a, e.b, e.c, e.d); break;
        case EV_CAVEIN_CLEAR: g_shakeCaveIns.clear(); break;
        case EV_CAVEIN_WARNING:
            logf_("event: cave-in warning %d", e.a);
            shake_warning(e.a);
            if (e.a == 2 && !tutorial_get(TK_FIRST_CAVE_IN_STARTED) && !tutorial_get_and_set(TK_FIRST_CAVE_IN_WARNING))
                popup_info("popup cave-in warning");
            break;
        case EV_CELL_DUG:
            g_cellsDug++; logf_("event: dug %d,%d tile %d (dug=%d)", e.a, e.b, e.c, g_cellsDug);
            if (mdd_render::particles_enabled()) mdd_render::particles_sim().dig_cell(e.a, e.b, e.c);   // c >= 128 = resource
            break;
        case EV_FX_DIG_PARTICLES:   // PlatformerCharacter.CreateDigParticles (DigProgressParticles)
            if (mdd_render::particles_enabled()) mdd_render::particles_sim().spawn_role(mdd_render::ROLE_DIG_PROGRESS, e.x, e.y);
            break;
        case EV_MO_IMPACT:          // FallingObjectHazard.OnImpact: particles + thud for FallingRock / FallingRockRound
            if (e.c == TILE_ROCK || e.c == TILE_ROCK_ROUND) {
                if (mdd_render::particles_enabled()) mdd_render::particles_sim().impact(e.x, e.y);
                // GAME: H1 ImpactOfFallingRock.prefab: 3D, log rolloff 6..30, listener = camera (z -10) on the player
                const float dx = e.x - g_sim->player.position.x, dy = e.y - g_sim->player.position.y;
                float d = sqrtf(dx * dx + dy * dy + 100.0f);
                if (d > 30.0f) d = 30.0f;
                mdd::sfx_rock_impact(d > 6.0f ? 6.0f / d : 1.0f);
                static int impactLogs = 0;   // GAME: H2 proof on the device log, first few only
                if (impactLogs < 4) { impactLogs++; logf_("rock impact thud tile=%d dist=%.1f gain=%.2f", (int)e.c, d, d > 6.0f ? 6.0f / d : 1.0f); }
            }
            break;
        case EV_ANIM_SWING_PICK: g_digSwings++; g_anim.set_trigger(mdd_anim::P_SWING_PICK); break;
        case EV_ANIM_SWING_HAMMER: g_digSwings++; g_anim.set_trigger(mdd_anim::P_SWING_HAMMER); break;
        case EV_ANIM_JUMP: g_anim.set_trigger(mdd_anim::P_JUMP); break;
        case EV_ANIM_LANDED: g_anim.set_trigger(mdd_anim::P_LANDED); break;
        case EV_ANIM_HAMMER_BROKEN:
            if (g_pickWorldValid) g_hammerBroken.start(g_pickWorld.x, g_pickWorld.y); else g_hammerBroken.start(e.x, e.y);
            logf_("event: hammer broken"); break;
        case EV_INPUT_CONTEXT_CHANGED:   // the character's args object keeps its last TutorialPosition
            g_tutorialPos = g_sim->player.tutorialPosition; g_hudCtxDirty = true; break;
        case EV_DIG:
            if (e.a != DIG_NOTHING) g_digHits++;
            {   // GAME: L1d: player cell, aim (sim direction) and target cell per swing
                const Player& pl = g_sim->player;
                static const char* kDir[] = {"right", "down", "left", "up"};   // PlayerDirection order
                int pcx, pcy; player_cell_location(pl, &pcx, &pcy);
                logf_("event: dig result=%d tile=%d at %d,%d from %d,%d aim=%s (swings=%d hits=%d dug=%d)", e.a, e.b,
                      (int)e.x, (int)e.y, pcx, pcy, pl.direction >= 0 && pl.direction < 4 ? kDir[pl.direction] : "?",
                      g_digSwings, g_digHits, g_cellsDug);
            }
            if (e.c) logf_("event: bag overflow");
            on_player_dig(e);
            break;
        case EV_LIGHT_FUEL_EMPTY:
            set_status("LIGHT FUEL EMPTY"); logf_("event: light fuel empty");
            hud_sign_sprite("sign_light_fuel_empty", "HUD light fuel empty", false);
            break;
        case EV_MO_SPAWN: logf_("event: moving object %d kind %d", e.a, e.b); break;
        case EV_ENTERING_MINE:
            logf_("event: entering mine");
            if (!tutorial_get_and_set(TK_FIRST_TIME_ENTERING_MINE))
                popup_info_then("tutorial enter mine 1", "tutorial enter mine 2");
            else if (g_inv->CalculateBagSpaceRemaining() <= 2 && g_inv->CountResources() == 0 &&
                     !tutorial_get_and_set(TK_FIRST_TIME_WARN_INVENTORY_FULL))
                popup_info("tutorial warn items using bag space");
            break;
        case EV_TELEPORTER_DEPTH:
            if (!tutorial_get_and_set(TK_FIRST_TELEPORTER_LEVEL_REACHED)) popup_info("popup teleporter nearby hint");
            break;
        case EV_NO_LIFTS_BELOW_HERE:
            if (!tutorial_get_and_set(TK_FIRST_NO_LIFT_BUILD_REACHED)) popup_info("tutorial first too deep for lifts");
            break;
        case EV_MAY_REQUIRE_RESCUE: g_rescueHelp = true; logf_("event: may require rescue"); break;
        case EV_OPEN_SHOP: {   // GameScreen.OnOpenShop: TutorialCleanupScreen while the shop keeper will clear the stones
            const bool clean = g_world->WillShopKeeperClearStones();
            logf_("event: open shop%s", clean ? " (tutorial cleanup)" : "");
            if (g_uiOk && !mdd_ui::ui_input_blocked()) {   // GAME: H7 GameScreen.TryOpenScreen
                if (clean) mdd_ui::ui_open_tutorial_cleanup(tutorial_cleanup_host());
                else if (mdd_ui::lunar_new_year_intro_gate(g_lnySwitch,
                                                           []() { return tutorial_get_and_set(TK_LNY2021_FIRST_SHOP_OPEN); }))
                    mdd_ui::ui_open_lunar_new_year_intro();   // test switch only: the shipped game never shows it
                else mdd_ui::ui_open_shop();
            }
            break;
        }
        case EV_FOUND_GIANT_CRYSTAL:
            logf_("event: found giant crystal");
            if (g_uiOk && !mdd_ui::ui_input_blocked()) mdd_ui::ui_open_end_game();
            break;
        case EV_SELL_CART: sell_cart(); break;
        case EV_TELEPORTER_USED: popup_confirm("popup teleport to surface confirmation", act_teleport); break;
        case EV_TELEPORTER_GO_DOWN_USED: popup_confirm("HUD teleport down input", act_teleport_go_down); break;
        case EV_VIEW_STATISTICS: show_statistics(); break;
        case EV_SND_LADDER_BUILT: logf_("event: ladder built"); break;
        case EV_SND_LIFT_BUILT: logf_("event: lift built"); break;
        default: break;
        }
    }
    {
        const double sfxMs = (tSfx1 - tSfx0) / 1000.0, evMs = tEvMax / 1000.0;
        if (sfxMs >= 4.0 || evMs >= 4.0)
            logf_("events_slow sfx_dispatch=%.1fms slowest_event type=%d %.1fms n=%d", sfxMs, evMaxType, evMs, (int)evs.size());
    }
    // Events emitted by actions run directly above (no-UI teleport) wait for the next frame; keep them.
}

// ---- world objects and player drawing ----
static int spr(const char* n) { return mdd_render::render_find_sprite(n); }
static void put(int sid, float x, float y, float sx = 1, float sy = 1, float rot = 0, float r = 1, float g = 1,
                float b = 1, float a = 1) {
    if (sid < 0) return;
    mdd_render::SpriteDraw d = {sid, x, y, sx, sy, rot, r, g, b, a};
    mdd_render::render_sprite(d);
}

static void draw_moving_object(void*, MovingObject& o, int) {
    static int sRock = spr("falling stone"), sRound = spr("rock round"), sDirt = spr("falling dirt"), sLadder = spr("ladder");
    int sid = o.type == TILE_ROCK ? sRock : o.type == TILE_ROCK_ROUND ? sRound : o.type == TILE_DIRT ? sDirt
            : o.type == TILE_LADDER ? sLadder : -1;
    put(sid, o.pos.x, o.pos.y, 1, 1, o.rotationDeg);
}

static void draw_lifts(float camY, float camH) {
    static int sCable = spr("lift cable_0"), sPlat = spr("Elevator Parts Split_0");
    for (size_t i = 0; i < g_sim->lifts.size(); i++) {
        const LiftModel& l = g_sim->lifts[i];
        int x = l.state.topCellLoc.x;
        for (int y = l.state.bottomCellLoc.y; y <= l.state.topCellLoc.y; y++) {
            if (y < camY - camH || y > camY + camH) continue;
            put(sCable, x + 0.5f, y + 0.5f);
        }
        Vec2 p = l.PlatformPosition();
        put(sPlat, p.x, p.y);
    }
}

// Player rig (world.unity Player/character, player_anim_data.h) posed by the Animator port: bones in the Player
// root's space (TRS chain, 2D), mirrored in x when facing left (character rotated 180 about y), sprites drawn in
// SpriteRenderer sorting order. Pickaxe / drill / parachute / light visibility as PlatformerCharacter sets them.
static void draw_player() {
    using namespace mdd_anim;
    static int sBone[MAX_BONES], sHammer = spr("hammer_ingame"), sLadder = spr("ladder"),
               sLiftIcon = spr("item icon lifts_0"), sCable = spr("hookshot_ingame_cable"),
               sArrow = spr("hookshot_ingame_arrow"), sBroken[4];
    static int sPick[6], sDrill[6];
    static int drawOrder[MAX_BONES];
    static bool init = false;
    if (!init) {
        char b[48];
        for (int i = 0; i < 6; i++) {
            snprintf(b, sizeof b, "pickaxes_ingame_%d", i); sPick[i] = spr(b);
            snprintf(b, sizeof b, "drills ingame_%d", i); sDrill[i] = spr(b);
        }
        for (int i = 0; i < kPlayerBonesCount && i < MAX_BONES; i++) {
            sBone[i] = kPlayerBones[i].sprite[0] ? spr(kPlayerBones[i].sprite) : -1;
            drawOrder[i] = i;
        }
        for (int i = 0; i < kHammerBonesCount && i < 4; i++) sBroken[i] = kHammerBones[i].sprite[0] ? spr(kHammerBones[i].sprite) : -1;
        // stable sort by sorting order (ties: hierarchy order)
        for (int i = 1; i < kPlayerBonesCount; i++)
            for (int j = i; j > 0 && kPlayerBones[drawOrder[j - 1]].order > kPlayerBones[drawOrder[j]].order; j--) {
                int t = drawOrder[j]; drawOrder[j] = drawOrder[j - 1]; drawOrder[j - 1] = t;
            }
        init = true;
    }
    const Player& p = g_sim->player;
    const PlayerPresentation& pr = p.pres;
    const float m = pr.facingLeft ? -1.0f : 1.0f;
    const float rx = pr.renderPos.x, ry = pr.renderPos.y;
    if (p.grabhook.IsInUse()) {
        Vec2 a = p.grabhook.playerPosition, t = p.grabhook.TopPosition();
        for (float y = a.y; y < t.y; y += 0.25f) put(sCable, a.x, y);
        put(sArrow, t.x, t.y);
    }
    Pose pose;
    if (g_animOff) pose.rest(kPlayerBones, kPlayerBonesCount);
    else g_anim.evaluate(pose);
    if (!g_animOff) g_drillAnim.apply(pose);
    // world (Player root space) transforms
    float wx[MAX_BONES], wy[MAX_BONES], wr[MAX_BONES], wsx[MAX_BONES], wsy[MAX_BONES];
    for (int i = 0; i < pose.bones; i++) {
        float lx = pose.v[CH_PX][i], ly = pose.v[CH_PY][i];
        int par = kPlayerBones[i].parent;
        if (par < 0) {
            wx[i] = lx; wy[i] = ly; wr[i] = pose.v[CH_ROT][i]; wsx[i] = pose.v[CH_SX][i]; wsy[i] = pose.v[CH_SY][i];
            continue;
        }
        float a = wr[par] * 0.017453292f, c = cosf(a), s = sinf(a);
        float qx = lx * wsx[par], qy = ly * wsy[par];
        wx[i] = wx[par] + c * qx - s * qy; wy[i] = wy[par] + s * qx + c * qy;
        wr[i] = wr[par] + pose.v[CH_ROT][i];
        wsx[i] = wsx[par] * pose.v[CH_SX][i]; wsy[i] = wsy[par] * pose.v[CH_SY][i];
    }
    // PlatformerCharacter.Colour* body tint by mine type
    float br = 0.10980392f, bg = 0.2509804f, bb = 0.6313726f;   // ColourClassic (Original mine)
    if (g_ss.mineType == MINE_PEACEFUL) { br = 0; bg = 0.4150943f; bb = 0.1903816f; }
    else if (g_ss.mineType == MINE_CHALLENGING) { br = 0.6313726f; bg = 0.043f; bb = 0.1681313f; }
    uint8_t dig = ITEM_PICKAXE;
    g_inv->CurrentDigItem(&dig);
    for (int k = 0; k < pose.bones; k++) {
        int i = drawOrder[k];
        const Bone& bo = kPlayerBones[i];
        int sid = sBone[i];
        bool on = bo.enabled != 0;
        if (!strcmp(bo.name, "pickaxe")) {
            on = pr.pickSpriteEnabled;
            sid = sHammer;
            if (dig != ITEM_HAMMER) {
                const Item* pk = g_inv->FindItemByType(ITEM_PICKAXE);
                int lv = pk ? pk->id.level : 0; lv = lv < 0 ? 0 : (lv > 5 ? 5 : lv);
                sid = sPick[lv];
            }
            g_pickWorld = v2(rx + m * wx[i], ry + wy[i]); g_pickWorldValid = true;
        } else if (!strcmp(bo.name, "drill")) {
            on = pr.drillSpriteEnabled;
            const Item* d = g_inv->FindItemByType(ITEM_DRILL);
            int lv = d ? d->id.level : 0; lv = lv < 0 ? 0 : (lv > 5 ? 5 : lv);
            sid = sDrill[lv];
        } else if (!strcmp(bo.name, "animation overlay")) {
            on = pr.drillSpriteEnabled && g_drillAnim.overlay_on();
        } else if (!strcmp(bo.name, "parachute")) on = pr.parachuteSpriteEnabled;
        else if (!strcmp(bo.name, "light")) on = pr.lightEnabled;
        if (!on || sid < 0) continue;
        float r = bo.r, g = bo.g, b = bo.b;
        if (!strcmp(bo.name, "body")) { r = br; g = bg; b = bb; }
        const float fy = (!strcmp(bo.name, "animation overlay") && g_drillAnim.overlay_flip_y()) ? -1.0f : 1.0f;
        put(sid, rx + m * wx[i], ry + wy[i], m * wsx[i], fy * wsy[i], m * wr[i], r, g, b, bo.a);
    }
    if (pr.placeActive) {
        int sid = pr.placeItem.type == ITEM_LADDER ? sLadder : pr.placeItem.type == ITEM_LIFT ? sLiftIcon : -1;
        put(sid, pr.placePos.x, pr.placePos.y, 1, 1, 0, 1, 1, 1, 0.5f);
    }
    // HammerDestroyAnim (world object at the pick sprite's position, not mirrored)
    if (g_hammerBroken.active) {
        Pose hp;
        g_hammerBroken.evaluate(hp);
        for (int i = 1; i < hp.bones && i < 4; i++)
            put(sBroken[i], g_hammerBroken.x + hp.v[CH_PX][i], g_hammerBroken.y + hp.v[CH_PY][i], hp.v[CH_SX][i],
                hp.v[CH_SY][i], hp.v[CH_ROT][i], 1, 1, 1, hp.v[CH_ALPHA][i]);
    }
}

// Animator parameters as PlatformerCharacter sets them this frame, then the Animator update (frozen in menus).
static void anim_update(float dt) {
    using namespace mdd_anim;
    const PlayerPresentation& pr = g_sim->player.pres;
    g_anim.set_float(P_MOVE_SPEED, pr.moveSpeed);
    g_anim.set_float(P_X_DIR, pr.xDir);
    g_anim.set_float(P_Y_DIR, pr.yDir);
    g_anim.set_float(P_CLIMB_SPEED, pr.climbSpeed);
    g_anim.set_bool(P_IS_CLIMBING, pr.isClimbing);
    g_anim.set_bool(P_IS_DRILLING, pr.isDrilling);
    g_anim.set_bool(P_USING_GRABHOOK, pr.usingGrabhook);
    g_anim.set_bool(P_GRABHOOK_SUPPORTING_CHARACTER, pr.grabhookSupportingCharacter);
    g_anim.set_bool(P_IS_WALKING_STARTED, pr.isWalkingStarted);
    g_anim.set_bool(P_IS_WALKING_ENDED, pr.isWalkingEnded);
    g_anim.set_bool(P_IS_LEDGE_SCRAMBLING, pr.isLedgeScrambling);
    g_anim.set_bool(P_TOUCHING_GROUND, pr.touchingGround);
    g_anim.set_bool(P_SWINGING_PICK, pr.swingingPick);
    g_anim.set_bool(P_PARACHUTE, pr.parachute);
    g_anim.set_bool(P_TOUCHING_LADDER, pr.touchingLadder);
    g_anim.update(dt);
    g_hammerBroken.update(dt);
    g_drillAnim.update(dt, pr.isDrilling);
}

// GAME: (cards H4/H5) SellCart.controller and Moley.controller for the above-ground scene; frozen in menus (dt 0).
static void surface_anim_retarget(const void*, int node, float* x, float* y, float* rotDeg, float* scaleY) {
    using namespace mdd_anim;
    if (node == mdd_render::SN_CART || node == mdd_render::SN_CART_BACK) {
        node_retarget(SellCartAnim::rest(), g_sellCart.root(), x, y, rotDeg, scaleY);
    } else if (node == mdd_render::SN_MOLE_HEAD || node == mdd_render::SN_MOLE_BODY) {
        const bool head = node == mdd_render::SN_MOLE_HEAD;
        const float px = -1.8f, py = 0.13f;   // "moley" sits at the origin of "shop" (-1.8, 0.13) in "Shop and cart"
        *x -= px; *y -= py;
        node_retarget(head ? MoleyAnim::head_rest() : MoleyAnim::body_rest(), head ? g_moley.head() : g_moley.body(),
                      x, y, rotDeg, scaleY);
        *x += px; *y += py;
    }
}

static const mdd_render::SurfaceAnim* surface_anim_update(float dt) {
    if (g_surfAnimOff) return 0;
    const bool wasUsing = g_sellCart.using_;
    const int ores = g_sellCart.resCount;
    const float moleyT = g_moley.t;
    g_sellCart.update(dt); g_moley.update(dt);
    if (ores && !g_sellCart.resCount) logf_("sellcart: clear ores=%d t=%.3f", ores, g_sellCart.t);
    if (wasUsing && !g_sellCart.using_) logf_("sellcart: idle");
    if (g_moley.t < moleyT) logf_("moley: loop");
    if (g_sim) g_sim->SetTagEnabled(TAG_SELL_CART, g_sellCart.collider_enabled());
    // ore icons = ResourcePresentation.icon (the UI data's resource icons), looked up once per resource
    static int iconId[RESOURCE_COUNT];   // render sprite id + 1; 0 = not looked up yet
    static mdd_render::CartResource res[mdd_anim::CART_SLOTS];
    for (int i = 0; i < g_sellCart.resCount; i++) {
        const int r = g_sellCart.resIds[i];
        int sid = -1;
        if (g_uiOk && r >= 0 && r < RESOURCE_COUNT) {
            if (!iconId[r]) {
                mdd_ui::Ui& ui = mdd_ui::ui_instance();
                const int ic = r < (int)ui.assets.resources.size() ? ui.assets.resources[r].icon : -1;
                iconId[r] = (ic >= 0 ? spr(ui.assets.sprites[ic].name.c_str()) : -1) + 1;
                if (!iconId[r]) logf_("sellcart: no icon sprite for resource %d", r);
            }
            sid = iconId[r] - 1;
        }
        res[i].sprite = sid;
        g_sellCart.resource_pose(i, &res[i].x, &res[i].y, &res[i].rotDeg, &res[i].scaleY);
    }
    static mdd_render::SurfaceAnim a;
    a.retarget = surface_anim_retarget; a.user = 0;
    a.cartBehind = g_sellCart.behind_shop();
    a.res = res; a.resCount = g_sellCart.resCount;
    return &a;
}

// ---- HUD ----
static const char* item_name(uint8_t t) {
    static const char* n[] = {"RESOURCE", "PICKAXE", "DRILL", "FUEL TANK", "DRILL FUEL", "LIGHT", "LIGHT FUEL",
                              "LADDER", "LIFT", "GRABHOOK", "BAG", "BLUEPRINT", "BLUEPRINT", "PARACHUTE",
                              "HOOK DIG", "DRILL ROCK", "PICK ROCK", "COIN", "HAMMER"};
    return t < sizeof n / sizeof n[0] ? n[t] : "?";
}

// Block-font HUD (G1/G2): the fallback without UI data in the pack, or with switch_block_hud (A/B vs HUD.prefab).
static void draw_hud(float fps) {
    const Player& p = g_sim->player;
    char b[96];
    const float px = 3;
    draw_quad(6, 6, 300, 32, 0, 0, 0);
    snprintf(b, sizeof b, "DEPTH %d", player_depth(p)); text_add(14, 14, px, b);
    snprintf(b, sizeof b, "$%d", g_inv->Money()); text_add(170, 14, px, b);
    snprintf(b, sizeof b, "%d FPS", (int)(fps + 0.5f)); text_add(W - 70, 8, 2, b);
    text_flush(1, 1, 1);
    // toolbar: L = dig tool (level shown 1-based), R = usable item, light fuel, bag fill
    const float ty = H - 30;
    draw_quad(0, ty - 8, W, 38, 0, 0, 0);
    uint8_t dig = 0;
    if (g_inv->CurrentDigItem(&dig)) {
        const Item* d = g_inv->FindItemByType(dig);
        if (dig == ITEM_HAMMER) snprintf(b, sizeof b, "L:HAMMER X%d", d ? d->count : 0);
        else if (dig == ITEM_DRILL) snprintf(b, sizeof b, "L:DRILL LV%d %d", d ? d->id.level + 1 : 0, g_inv->DrillFuelAmount());
        else snprintf(b, sizeof b, "L:%s LV%d", item_name(dig), d ? d->id.level + 1 : 0);
    } else snprintf(b, sizeof b, "L:NO TOOL");
    text_add(14, ty, px, b);
    ItemID cur;
    if (g_inv->CurrentItem(&cur)) {
        const Item* it = g_inv->FindItemByID(cur);
        snprintf(b, sizeof b, "R:%s X%d", item_name(cur.type), it ? it->count : 0);
    } else snprintf(b, sizeof b, "R:-");
    text_add(300, ty, px, b);
    int cap = g_inv->LightFuelCapacity();
    snprintf(b, sizeof b, "LIGHT %d%%", cap > 0 ? (int)((long long)g_inv->LightFuel() * 100 / cap) : 0);
    text_add(580, ty, px, b);
    snprintf(b, sizeof b, "BAG %d/%d", g_inv->CalculateBagSpaceUsed(), g_inv->BagCapacity());
    text_add(770, ty, px, b);
    text_flush(1, 1, 1);
    // resources held (right column)
    int row = 0;
    for (size_t i = 0; i < g_ss.items.size(); i++) {
        const Item& it = g_ss.items[i];
        if (it.id.type != ITEM_RESOURCE || !it.id.hasResource || it.count <= 0) continue;
        int r = it.id.resource;
        snprintf(b, sizeof b, "%s %d", r >= 0 && r < RESOURCE_COUNT ? k_resNames[r] : "?", it.count);
        text_add(W - 200, 30 + row * 18, 3, b);
        row++;
    }
    if (row) { text_flush(1, 0.85f, 0.3f); }
    // StuckInMineHelp (HUD "request rescue" hint; placeholder text until the HUD port)
    if (g_rescueHelp) { text_add(14, 48, 3, "STUCK: SELECT TO RETURN TO SURFACE"); text_flush(1, 0.8f, 0.4f); }
    if (g_caveInTimer > 0) { text_add(W / 2 - 150, H / 2 - 60, 8, "CAVE-IN!"); text_flush(1, 0.6f, 0.2f); }
    if (g_statusTimer > 0) { text_add(14, H - 64, 3, g_status); text_flush(1, 1, 0.5f); }
}

#ifdef __vita__  // host runs of main.cpp (tests/mainloop) have no converter and no device folders
// GAME: L2j5 first boot of the PC game: converts the player's Unity copy (pcgame/) into pack/ on the Vita.
// Output goes to pack.tmp/ and is renamed to pack/ only after convert_pc_game succeeded, so game_select (which tests
// pack/pack.json) never sees a half pack. switch_pc_reconvert forces a reconversion (old pack/ is replaced on success).
static void pcb_rect(int x, int y, int w, int h) { glScissor(x, H - y - h, w, h); glClear(GL_COLOR_BUFFER_BIT); }
static void pcb_text(const char* s, int y, int scale) {
    x360::bootTextRects(s, (W - x360::bootTextWidth(s, scale)) / 2, y, scale, [](int x, int yy, int w, int h) { pcb_rect(x, yy, w, h); });
}
static void pcb_screen(const char* title, const char* line, float fraction, const char* below = nullptr,
                       const char* below2 = nullptr) {
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(1, 1, 1, 1);
    pcb_text(title, 170, 4);
    if (line) pcb_text(line, 240, 2);
    if (below) pcb_text(below, 360, 2);
    if (below2) pcb_text(below2, 400, 2);
    if (fraction >= 0.0f) {
        glClearColor(0.35f, 0.35f, 0.35f, 1); pcb_rect(180, 300, 600, 24);
        glClearColor(1, 1, 1, 1);
        int fw = (int)(600 * (fraction > 1.0f ? 1.0f : fraction));
        if (fw > 0) pcb_rect(180, 300, fw, 24);
    }
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    vglSwapBuffers(GL_FALSE);
}
struct PcbProgress { unsigned long long lastDraw = 0; std::string stage; long long peak = 0; };
static long long pcb_heap() { return (long long)mallinfo().uordblks; }
static void pcb_progress(const char* stage, int done, int total, void* user) {
    // FW: long first-boot work gets no input: keep the Vita from dimming or auto-suspending
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
    PcbProgress& p = *static_cast<PcbProgress*>(user);
    const long long m = pcb_heap();
    if (m > p.peak) p.peak = m;
    const unsigned long long now = sceKernelGetProcessTimeWide();
    const bool newStage = p.stage != stage;
    if (newStage) { p.stage = stage; logf_("pc first boot: stage %s heap_kb=%lld", stage, m / 1024); }
    if (!newStage && now - p.lastDraw < 100000 && done != total) return;   // a swap waits for vblank: max 10/s
    p.lastDraw = now;
    char line[64];
    snprintf(line, sizeof line, "%s", stage);
    pcb_screen("Converting game files...", line, total > 0 ? (float)done / total : 0.0f);
}
static void pcb_fail(const char* title, const char* line, const char* below = nullptr) {
    for (int i = 0; i < 900; i++) pcb_screen(title, line, -1.0f, below);   // 15 s at 60 fps
}
// GAME: L2j6 offered once, right after a conversion whose pack was checked and renamed to pack/: delete pcgame/?
// Keeps the files on Cross and after 30 s (unattended boots go on); only a 2 s Triangle hold deletes.
static void pcb_offer_delete() {
    const std::string copy = pcconv::PcGameCopyDir(DATA_DIR);
    if (!file_exists(DATA_DIR "pack/pack.json") || !pcconv::PathExists(copy)) return;
    if (file_exists(DATA_DIR "switch_pc_keepcopy")) { logf_("pc first boot: delete offer off (switch_pc_keepcopy)"); return; }
    const long long bytes = pcconv::TreeSize(copy);
    char size[64], left[64];
    snprintf(size, sizeof size, "pcgame/ uses %lld MB", (bytes + 524288) / 1048576);
    logf_("pc first boot: delete offer bytes=%lld", bytes);
    pcconv::DeleteOffer offer(sceKernelGetProcessTimeWide());
    while (offer.result == pcconv::DeleteOffer::WAIT) {
        SceCtrlData pad;
        memset(&pad, 0, sizeof pad);
        sceCtrlPeekBufferPositive(0, &pad, 1);
        const unsigned long long now = sceKernelGetProcessTimeWide();
        offer.step(now, (pad.buttons & SCE_CTRL_CROSS) != 0, (pad.buttons & SCE_CTRL_TRIANGLE) != 0);
        snprintf(left, sizeof left, "Files are kept in %d s", offer.secondsLeft(now));
        // the boot font has no brackets
        pcb_screen("Converted pack verified", size, offer.holdFraction(),
                   "Cross: keep - default  /  hold Triangle 2 s: delete", left);
    }
    if (offer.result != pcconv::DeleteOffer::DELETE_COPY) { logf_("pc first boot: pcgame kept"); return; }
    for (int i = 0; i < 2; i++) pcb_screen("Deleting pcgame/ ...", size, -1.0f);
    const bool ok = pcconv::DeletePcGameCopy(DATA_DIR);
    logf_("pc first boot: pcgame delete %s", ok ? "ok" : "FAILED");
    if (!ok) pcb_fail("Delete incomplete", "Remove pcgame/ with VitaShell");
}
// Returns true when pack/pack.json exists afterwards (unchanged pack, fresh conversion) or nothing was needed.
static bool pc_first_boot_if_needed() {
    const bool force = file_exists(DATA_DIR "switch_pc_reconvert");
    const bool havePack = file_exists(DATA_DIR "pack/pack.json");
    if (havePack && !force) return true;
    const std::string game = pcconv::FindPcGame(DATA_DIR "pcgame");
    if (game.empty()) {
        if (force) remove(DATA_DIR "switch_pc_reconvert");
        if (havePack) return true;
        logf_("pc first boot: no pack and no pcgame/ (*_Data + UnityPlayer.dll)");
        // a new player lands here with no game file at all, or one that is not an Xbox 360 package
        pcb_fail("Game file not found", "Put 246447906ABC96AE73DA27729287EDBC1531E4A958 in ux0:data/MinerDigDeepVita/",
                 "Steam version: put the game folder in ux0:data/MinerDigDeepVita/pcgame/");
        return false;
    }
    if (force) remove(DATA_DIR "switch_pc_reconvert");   // one shot: a failing run must not loop
    logf_("pc first boot: converting %s%s", game.c_str(), force ? " (forced)" : "");
    const std::string tmp = DATA_DIR "pack.tmp";
    pcconv::RemoveTree(tmp);
    PcbProgress pp;
    pp.peak = pcb_heap();
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    std::string err;
    bool ok = convert_pc_game(game.c_str(), tmp.c_str(), pcb_progress, &pp, &err);
    const double secs = (sceKernelGetProcessTimeWide() - t0) / 1e6;
    long long written = 0;
    if (ok && !file_exists((tmp + "/pack.json").c_str())) { ok = false; err = "pack.json missing after conversion"; }
    if (ok) {   // size of the output for the log (top level + one level down is enough: files live in a few subfolders)
        std::vector<std::string> todo(1, tmp);
        while (!todo.empty()) {
            std::string d = todo.back(); todo.pop_back();
            DIR* dp = opendir(d.c_str());
            if (!dp) continue;
            while (struct dirent* e = readdir(dp)) {
                if (e->d_name[0] == '.') continue;
                std::string c = d + "/" + e->d_name;
                struct stat st;
                if (stat(c.c_str(), &st) != 0) continue;
                if (S_ISDIR(st.st_mode)) todo.push_back(c); else written += (long long)st.st_size;
            }
            closedir(dp);
        }
        if (havePack) pcconv::RemoveTree(DATA_DIR "pack");
        if (rename(tmp.c_str(), DATA_DIR "pack") != 0) { ok = false; err = "rename pack.tmp -> pack failed"; }
    }
    if (ok) {
        logf_("pc first boot: ok seconds=%.2f heap_peak=%lld written=%lld", secs, pp.peak, written);
        pcb_offer_delete();
        return true;
    }
    logf_("pc first boot: FAILED seconds=%.2f heap_peak=%lld reason=%s", secs, pp.peak, err.c_str());
    pcconv::RemoveTree(tmp);   // never leave a half pack
    pcb_fail("Conversion failed", "See vita.log");
    return false;
}
#endif  // __vita__

int main(int, char**) {
    // The Xbox 360 game is the default once its pack exists (card K8); switch_game_steam selects this Steam-based game.
#ifdef __vita__  // host runs of main.cpp (tests/mainloop) do not link the 360 game
    if (x360_selected()) return main360();
#endif
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir(DATA_DIR, 0777);
    g_log = fopen(LOG_PATH("vita.log"), "w");  // fresh log per run: the harness reads it first to see the app started
    logf_("MinerDigDeepVita start (G1 first playable)");
#ifdef __vita__
    logf_("launch param: '%s'", x360_launch_param());   // L1j
    logf_("game select: steam (%s)%s", x360_select_reason(),   // L1i
          x360_select_migrated() ? " [game_version.cfg migrated from 360/options]" : "");   // L1k
#endif
    // L2h: one `savetime ...` line per save from the save writer thread (logf_ is thread-safe on the Vita)
    save_store_set_logger(+[](const char* l) { logf_("%s", l); });

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

    logf_("stage: vglInit");
    vglInitExtended(0, W, H, 8 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrtho(0, W, H, 0, -1, 1);  // y down, pixel coordinates
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    // FW: end vitaGL's boot splash now: the first scene waits its fixed 1 s fade, and swaps before it never show (P4)
    if (!file_exists(DATA_DIR "switch_steam_novglkick")) {
        const unsigned long long t0 = sceKernelGetProcessTimeWide();
        glClear(GL_COLOR_BUFFER_BIT);
        vglSwapBuffers(GL_FALSE);
        logf_("stage: vgl splash end ms=%.1f", (sceKernelGetProcessTimeWide() - t0) / 1000.0);
    }

    const bool demo = file_exists(DATA_DIR "switch_render_demo");
    const char* packDir = DATA_DIR "pack/";
#ifdef __vita__
    // L2j5: pack missing + pcgame/ present -> convert; else an error screen (render_init then fails as before)
    if (!pc_first_boot_if_needed()) {  // FW: message shown, then leave (back to the menu inside the collection)
        log_close();
        if (mdd_xgc::in_collection()) mdd_xgc::return_to_menu();
        sceKernelExitProcess(0);
    }
#endif
    logf_("stage: render_init");
    bool renderOk = mdd_render::render_init(packDir, W, H);
    logf_("render_init %d", (int)renderOk);
    mdd_awards::open(+[](const char* l) { logf_("ach: %s", l); }, file_exists(DATA_DIR "switch_ach_test"));   // test switch: separate test unlock folder
    // Test switches (file present = off; default = the original look).
    if (file_exists(DATA_DIR "switch_no_supersample")) mdd_render::render_set_option("supersample", 0);
    if (file_exists(DATA_DIR "switch_no_surface")) mdd_render::render_set_option("surface", 0);
    if (file_exists(DATA_DIR "switch_steam_layertime")) mdd_render::render_set_option("layertime", 1);
    if (file_exists(DATA_DIR "switch_steam_dirtfull")) mdd_render::render_set_option("dirtlow", 0);
    g_noTele = file_exists(DATA_DIR "switch_steam_notele");   // H11a: no teleporter / giant crystal sprites or crystal light  // default: 4x reduced dirt pattern (same look, 60 fps)
    {   // GAME: clocks as the framework sets for the 360 path (xna_vita.cpp Init): arm 444, bus 222, gpu 222, xbar 166
        if (!file_exists(DATA_DIR "switch_steam_noclocks")) {
            int before = scePowerGetGpuClockFrequency();
            scePowerSetArmClockFrequency(444); scePowerSetBusClockFrequency(222);
            scePowerSetGpuClockFrequency(222); scePowerSetGpuXbarClockFrequency(166);
            logf_("clocks: gpu %d -> %d MHz arm %d bus %d", before, scePowerGetGpuClockFrequency(),
                  scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency());
        } else logf_("clocks: left at default (switch_steam_noclocks) gpu %d", scePowerGetGpuClockFrequency());
    }
    {   // L2k exact GPU speed-ups (on by default): switch_steam_nofast = all off, or one at a time; before any atlas loads
        const bool noFast = file_exists(DATA_DIR "switch_steam_nofast");
        if (noFast || file_exists(DATA_DIR "switch_steam_noswz")) mdd_render::render_set_option("swizzle", 0);
        if (noFast || file_exists(DATA_DIR "switch_steam_noopq")) mdd_render::render_set_option("opaque", 0);
        if (noFast || file_exists(DATA_DIR "switch_steam_nostclr")) mdd_render::render_set_option("stclr", 0);
        logf_("switches: swizzle=%d opaque=%d stclr=%d", mdd_render::render_get_option("swizzle"),
              mdd_render::render_get_option("opaque"), mdd_render::render_get_option("stclr"));
    }
    if (renderOk && mdd_render::particles_load(packDir))
        mdd_render::particles_set_enabled(!file_exists(DATA_DIR "switch_steam_noparticles"));
    logf_("particles %d", (int)mdd_render::particles_enabled());
    if (file_exists(DATA_DIR "switch_no_bplights")) mdd_render::render_set_option("bplights", 0);
    g_animOff = file_exists(DATA_DIR "switch_no_anim");      // player rig in its rest pose
    if (file_exists(DATA_DIR "switch_steam_oldsave")) g_autosaveS = g_saveCountdown = 300.0f;
    if (file_exists(DATA_DIR "switch_steam_hangdump")) watchdog_start();
    if (file_exists(DATA_DIR "switch_steam_mainpoll")) g_mainPoll = true;
    logf_("autosave every %.0f s", g_autosaveS);
    g_surfAnimOff = file_exists(DATA_DIR "switch_pc_nosurfaceanim");   // sell cart + Moley static
    logf_("switches: pc_nosurfaceanim=%d", (int)g_surfAnimOff);
    g_blockHud = file_exists(DATA_DIR "switch_block_hud") || file_exists(DATA_DIR "switch_no_hud");   // G1 block HUD
    // Crash bisection switches (E5): no menus/HUD/popups at all; no audio (no sfx, no music).
    const bool noUi = file_exists(DATA_DIR "switch_no_ui");
    g_noAudio = file_exists(DATA_DIR "switch_no_audio");
    logf_("switches: no_anim=%d block_hud=%d no_ui=%d no_audio=%d supersample=%d surface=%d", (int)g_animOff,
          (int)g_blockHud, (int)noUi, (int)g_noAudio, mdd_render::render_get_option("supersample"),
          mdd_render::render_get_option("surface"));
    audio_set_log(logf_);
    logf_("stage: audio_init");
    int audioRc = g_noAudio ? -1 : audio_init(DATA_DIR "pack/audio");
    logf_("audio_init %d", audioRc);
    if (!g_noAudio && audioRc == 0) audio_set_sfx_pan_enabled(1);   // GAME: H7 3D cave-in pan; pan 0 voices unchanged
    // L1e: decode every sfx on a background thread now, not on the main thread at first play (20-320 ms dig hitches)
    if (!g_noAudio && audioRc == 0 && !file_exists(DATA_DIR "switch_steam_nosfxpreload")) audio_preload_all_async();   // P4 A/B
    sceIoMkdir(SAVE_PATH("saves"), 0777);
    // L2l: PC-game control bindings (own file; the 360 options are never touched). Missing file = original map.
    bindings_set_path(SAVE_PATH("controls_pc.cfg"));
    bindings_load(input_bindings(), SAVE_PATH("controls_pc.cfg"));
    // Test switch: the PC SQLite DB `data` (original saves) when present or switch_sqlite exists, else the folder
    // backend saves/ (also the fallback when SQLite fails or is not built in).
    {
        const bool useSqlite = file_exists(SAVE_PATH("data")) || file_exists(DATA_DIR "switch_sqlite");
        std::string storeLog;
        logf_("stage: save store");
        g_store = save_store_open(mdd_xgc::save_dir().c_str(), useSqlite, &storeLog);
        logf_("save store: sqlite=%d %s", (int)useSqlite, storeLog.c_str());
    }
    set_game_error_handler(on_game_error);
    set_save_request_handler(on_save_request, 0);
    g_world = new World();
    g_world->onCellChanged = on_cell_changed;
    g_world->onCellChangedCtx = 0;
    g_inv = new PlayerInventory(g_ss);

    // Menus (F1a). switch_ui_demo runs the UI on a fake model instead (ui_demo_frame initialises it).
    const bool uiDemo = !demo && mdd_ui::ui_demo_enabled(DATA_DIR);
    if (!demo && !uiDemo) {
        mdd_ui::CoreHooks hooks;
        hooks.load_save = hook_load_save;
        hooks.new_game = hook_new_game;
        hooks.end_game_new_mine = hook_end_game_new_mine;
        hooks.quit = hook_quit;
        hooks.play_sound = hook_play_sound;
        hooks.settings_changed = hook_settings_changed;
        g_uiModel = new mdd_ui::CoreUiModel(g_inv, g_store, hooks);
        const char* uiErr = 0;
        logf_("stage: ui_init");
        if (!noUi) g_uiOk = mdd_ui::ui_init(packDir, mdd_ui::ui_pick_locale(DATA_DIR), g_uiModel, W, H, &uiErr);  // L2e
        if (g_uiOk && file_exists(DATA_DIR "switch_steam_nomenufade")) { mdd_ui::ui_set_transitions(false); logf_("menu fade off (switch_steam_nomenufade)"); }  // GAME: H7 A/B
        if (g_uiOk && file_exists(DATA_DIR "switch_steam_clicksounds")) { mdd_ui::ui_instance().clickSounds = true; logf_("menu click sounds on (switch_steam_clicksounds)"); }  // GAME: H9b A/B
        logf_("ui_init %d %s", (int)g_uiOk, g_uiOk ? "" : (noUi ? "switch_no_ui" : uiErr ? uiErr : "?"));
        logf_("stage: settings");
        apply_settings();
        // GAME: L2f SplashController: splash while the session loads (begin_game_session runs from the loop after the
        // first splash frame). Autoplay runs skip it unless switch_steam_splash exists; switch_steam_nosplash skips it.
        g_lnySwitch = file_exists(DATA_DIR "switch_steam_lny");
        g_splashOn = g_uiOk && (!file_exists(LOG_PATH("autoplay.txt")) || file_exists(DATA_DIR "switch_steam_splash")) &&
                     !file_exists(DATA_DIR "switch_steam_nosplash");
        if (g_splashOn) mdd_ui::ui_splash().start("2.3.17");
        else { logf_("stage: begin_game_session"); begin_game_session(); }
        logf_("stage: init done");
    }   // the render and UI demos need no game session (and must not touch the saves)
    // Music: MusicController (music_map, card G9) in the game; the demos keep the plain above-ground loop.
    if (demo || uiDemo) logf_("audio_play_music %d", audio_play_music("above_ground_music_0", 1));
    else if (!g_noAudio && !g_splashOn) music_reset((unsigned)time(0));   // splash.unity is silent

    InputState in = {};
    unsigned long long lastUs = sceKernelGetProcessTimeWide();
    unsigned long long frame = 0, lastBeat = sceKernelGetProcessTimeWide();
    unsigned int beatFrames = 0, beats = 0;
    double beatWorkMs = 0, beatMaxMs = 0;
    float fpsShown = 0;
    // First three frames log each stage (flushed), so a crash log names the step it died in (card E5).
    // FW: per-stage max ms per heartbeat (L1d: finds which stage a slow frame spends its time in). A stage runs from
    // its FIRST_FRAMES_STEP mark to the next mark; "swap" also covers the pad read / autoplay of the next frame.
    struct StageMax { const char* name; double ms; };
    StageMax stMax[16]; int stCount = 0; const char* stLast = 0; unsigned long long stLastUs = 0;
    auto st_mark = [&](const char* s) {
        unsigned long long t = sceKernelGetProcessTimeWide();
        if (stLast) {
            double ms = (t - stLastUs) / 1000.0;
            int i = 0;
            while (i < stCount && stMax[i].name != stLast) i++;
            if (i == stCount && stCount < 16) { stMax[stCount].name = stLast; stMax[stCount].ms = 0; stCount++; }
            if (i < stCount && ms > stMax[i].ms) stMax[i].ms = ms;
        }
        stLast = s; stLastUs = t;
        g_wdStage = s; g_wdBeatUs = t;
    };
#define FIRST_FRAMES_STEP(s) do { g_wdFrame = frame; st_mark(s); if (frame < 3) logf_("stage: frame %llu %s", frame, s); } while (0)
    // Steam-path autoplay (card L1b): autoplay.txt replaces the real pad; renamed to autoplay_last.txt once loaded.
    steam_ap::Script ap; bool apOn = false; unsigned long long apLastBeat = sceKernelGetProcessTimeWide(); unsigned apBeatFrames = 0;
    std::vector<std::string> apShots;
    const bool syncLog = file_exists(DATA_DIR "switch_steam_synclog");   // L1g: old per-line fflush log
    if (!demo && !uiDemo && file_exists(LOG_PATH("autoplay.txt"))) {
        std::string txt, err; char buf[4096]; size_t n;
        if (FILE* af = fopen(LOG_PATH("autoplay.txt"), "rb")) { while ((n = fread(buf, 1, sizeof buf, af)) > 0) txt.append(buf, n); fclose(af); }
        sceIoRemove(LOG_PATH("autoplay_last.txt"));
        sceIoRename(LOG_PATH("autoplay.txt"), LOG_PATH("autoplay_last.txt"));
        apOn = ap.parse(txt, &err);
        logf_("steam autoplay: loaded=%d %s", (int)apOn, err.c_str());
        // L3c: scripts press default buttons; a saved controls_pc.cfg (device had Up/Down swapped) must not apply (never persisted).
        if (apOn) { bindings_default(input_bindings()); logf_("steam autoplay: default bindings forced"); }
    }
    // L2b steam perf probe: switch_steam_gltiming = glFinish after the world draw; switch_steam_perf (or autoplay) logs a line per 10 s.
    const bool glTiming = file_exists(DATA_DIR "switch_steam_gltiming");
    const bool perfOn = file_exists(DATA_DIR "switch_steam_perf") || apOn;
    steam_perf::Stats perf; mdd_render::RenderStats perfPrev = mdd_render::render_stats();
    unsigned long long perfFrameStart = sceKernelGetProcessTimeWide(), perfDrawUs = 0;
    logf_("switches: gltiming=%d perf=%d", (int)glTiming, (int)perfOn);
    unsigned long long lastPowerTick = 0;
    const bool powerTickOn = !file_exists(DATA_DIR "switch_steam_notick");
    for (;;) {
#ifdef __vita__
        // FW: same as the framework's 360 loop: no auto-suspend or dim while the game runs (P5: app stops ~6 s after an unattended launch)
        if (powerTickOn && sceKernelGetProcessTimeWide() - lastPowerTick > 5000000ULL) {
            lastPowerTick = sceKernelGetProcessTimeWide();
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        }
#endif
        SceCtrlData pad; sceCtrlPeekBufferPositive(0, &pad, 1);
        int apTouch = -1, apTx = 0, apTy = 0;   // L2t: -1 = real panel, 0/1 = scripted finger up/down
        if (apOn) {
            steam_ap::Frame af = ap.begin();
            if (af.scripted) { apTouch = af.touch; apTx = af.tx; apTy = af.ty; }
            for (auto& l : af.logs) logf_("steam autoplay log: %s", l.c_str());
            for (auto& sn : af.shots) apShots.push_back(sn);
            if (af.giveRes > 0 && g_inv) {   // test only: every resource kind x giveRes
                for (int r = 0; r <= RES_DEATHIUM; r++) g_inv->AddItemIgnoreOverflow(make_item(itemid_resource(r), af.giveRes));
                logf_("steam autoplay: giveres %d", af.giveRes);
            }
            if (af.quit) { logf_("steam autoplay: quit"); g_quit = true; }
            if (af.scripted) {   // replace the real pad (sticks centred)
                unsigned b = 0;
                if (af.buttons & steam_ap::B_LEFT) b |= SCE_CTRL_LEFT;
                if (af.buttons & steam_ap::B_RIGHT) b |= SCE_CTRL_RIGHT;
                if (af.buttons & steam_ap::B_UP) b |= SCE_CTRL_UP;
                if (af.buttons & steam_ap::B_DOWN) b |= SCE_CTRL_DOWN;
                if (af.buttons & steam_ap::B_A) b |= SCE_CTRL_CROSS;
                if (af.buttons & steam_ap::B_B) b |= SCE_CTRL_CIRCLE;
                if (af.buttons & steam_ap::B_X) b |= SCE_CTRL_SQUARE;
                if (af.buttons & steam_ap::B_Y) b |= SCE_CTRL_TRIANGLE;
                if (af.buttons & steam_ap::B_L) b |= SCE_CTRL_LTRIGGER;
                if (af.buttons & steam_ap::B_R) b |= SCE_CTRL_RTRIGGER;
                if (af.buttons & steam_ap::B_START) b |= SCE_CTRL_START;
                if (af.buttons & steam_ap::B_SELECT) b |= SCE_CTRL_SELECT;
                pad.buttons = b; pad.lx = pad.ly = pad.rx = pad.ry = 128;
            } else if (ap.ended()) { apOn = false; logf_("steam autoplay: script ended after %d frames", ap.frames()); }
        }
        SceTouchData td; sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);
        bool touch = td.reportNum > 0;
        int rawTx = touch ? td.report[0].x : 0, rawTy = touch ? td.report[0].y : 0;
        if (apTouch >= 0) { touch = apTouch != 0; rawTx = apTx * 2; rawTy = apTy * 2; }   // panel units are 1920x1088
        input_map(in, pad.buttons, pad.lx, pad.ly, pad.rx, pad.ry, touch, rawTx, rawTy);
        if (apOn && g_uiOk) {   // L2t: log menu screen / focus changes so scripted taps can be checked
            mdd_ui::Ui& u = mdd_ui::ui_instance();
            static std::string last;
            std::string now = !mdd_ui::ui_active() || !u.screen ? std::string("none")
                : u.screen->name() + " focus=" + std::to_string(u.screen->focus) + " popups=" + std::to_string((int)u.overlays.size());
            if (now != last) { last = now; logf_("ui screen: %s", now.c_str()); }
        }
        if (in.pressed) logf_("buttons pressed=0x%x", in.pressed);
        {   // GAME: L1i/L1k shortcut back to the Xbox 360 game: hold L+R+SELECT+START 2 s -> save, relaunch as 360.
            const uint32_t combo = BTN_L | BTN_R | BTN_SELECT | BTN_START;
            static unsigned long long comboSinceUs = 0;
            if ((in.down & combo) == combo && !demo && !uiDemo) {
                unsigned long long t = sceKernelGetProcessTimeWide();
                if (!comboSinceUs) { comboSinceUs = t; logf_("back to 360: combo held"); }
                else if (t - comboSinceUs >= 2000000ULL && !g_quit) request_switch_to_360("combo");
            } else comboSinceUs = 0;
        }
        // GAME: L1k PauseScreen entry "Play Xbox 360 version" (Triangle, shown on the hint bar; PauseScreen has no
        // Triangle action of its own): confirm popup, then save, relaunch as the Xbox 360 game.
        // L1k6: the 6th pause button ("360 version") sets model->req360 and takes the same path.
        bool req360 = g_uiModel && g_uiModel->req360;
        if (req360) g_uiModel->req360 = false;
        if (g_uiOk && !demo && !uiDemo && ((in.pressed & BTN_ALT) || req360) && mdd_ui::ui_instance().screen &&
            mdd_ui::ui_instance().screen->name() == "PauseScreen" && mdd_ui::ui_instance().overlays.empty()) {
            in.pressed &= ~(uint32_t)BTN_ALT;
            logf_("back to 360: pause entry");
            mdd_ui::ui_instance().confirm(mdd_ui::ui_port_text(mdd_ui::PT_360_CONFIRM),
                                          []() { request_switch_to_360("pause entry"); });
        }

        static const std::string quitReq = mdd_xgc::log_path("quit_request"), shotReq = mdd_xgc::log_path("screenshot_request");
        if (request_seen(g_reqQuit, quitReq.c_str(), frame)) {   // L2q2: stat on ux0 can block
            sceIoRemove(LOG_PATH("quit_request"));
            logf_("quit requested after %llu frames", frame);
            if (!demo) save_game();  // autosave on quit
            break;
        }
        if (g_quit) {   // PauseScreen exit (Application.Quit; the original saves on focus loss/pause)
            logf_("quit from the pause menu after %llu frames", frame);
            save_game();
            break;
        }

        unsigned long long nowUs = sceKernelGetProcessTimeWide();
        float dt = (nowUs - lastUs) / 1e6f; lastUs = nowUs;  // real frame time (PhysicsSim clamps to 1/3 s)
        // GAME: scripted runs step a fixed 1/60 s per frame so a script walks the same route every run (the 6 s first frame
        // and screenshot stalls otherwise change the walk); real play is unchanged.
        if (apOn) dt = 1.0f / 60.0f;
        FIRST_FRAMES_STEP("audio_update");
        if (!g_noAudio) audio_update();

        if (demo) {
            glClearColor(0.08f, 0.10f, 0.16f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            float t = frame / 60.0f;
            draw_quad(100 + 380 * (0.5f + 0.5f * sinf(t * 1.5f)), 200 + 60 * sinf(t * 3.0f), 120, 120, 0.9f, 0.6f, 0.1f);
            draw_quad(20 + in.lx * 10, 20 + in.ly * 10, 40, 40, 0.3f, 0.8f, 0.4f);   // follows left stick
            if (in.touch) draw_quad(in.tx - 20, in.ty - 20, 40, 40, 0.9f, 0.2f, 0.2f);  // follows finger
            mdd_render::render_demo((unsigned)frame);  // test switch: replaces the game scene
        } else if (uiDemo) {
            glClearColor(0.08f, 0.10f, 0.16f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            mdd_ui::ui_demo_frame(packDir, in, dt);  // test switch: menus on a fake inventory
        } else {
            if (g_splashOn) {   // GAME: L2f splash scene (its own camera, no world yet)
                mdd_ui::Splash& sp = mdd_ui::ui_splash();
                if (sp.needs_load()) {
                    logf_("stage: begin_game_session (behind the splash)");
                    begin_game_session();
                    sp.set_loaded();
                    logf_("splash: session ready");
                }
                // GAME: H9i a finger tap (down, then up) accepts "Press START", so touch alone passes the splash
                static bool splashFinger = false;
                const bool tapped = splashFinger && !in.touch;
                splashFinger = in.touch;
                sp.update(in.pressed | (tapped ? BTN_START : 0), dt);
                glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                mdd_ui::ui_draw_splash();
                if (sp.done()) {
                    g_splashOn = false;
                    logf_("splash: begin game");
                    if (!g_noAudio) music_reset((unsigned)time(0));
                }
                goto frame_done;
            }
            // While a menu is open the game is paused (GameController.Pause) and gets no input; the menu takes it.
            bool menu = g_uiOk && mdd_ui::ui_active();
            // GAME: L2f TutorialCleanupScreen unpauses FollowCamera (the game stays paused); LoadingScreen.Update
            const bool tutCam = g_uiOk && mdd_ui::ui_tutorial_cleanup_tick(dt > 0.1f ? 0.1f : dt);
            if (g_uiOk) mdd_ui::ui_loading().update(dt, g_sim != 0);
            if (menu) mdd_ui::ui_update(in, dt);
            else if (g_uiOk) mdd_ui::ui_tick(dt);   // GAME: H7 the fade and submit debounce also run on the GameScreen
            if (!menu && g_uiOk && g_sim && (in.gpressed & (BTN_START | BTN_SELECT | BTN_ALT))) {   // L2l: rebound
                // GameScreen (gamepad bindings): START = Pause (saves, then PauseScreen; saves/load are there),
                // SELECT = ReturnToSurface (give-up confirmation below ground), Triangle = OpenInventory.
                // GAME: H7 GameScreen Pause/OpenInventory are ignored while IsInputBlocked; ReturnToSurface is not
                const bool blk = mdd_ui::ui_input_blocked();
                if (in.gpressed & BTN_START) { if (!blk) { save_game(); mdd_ui::ui_open_pause(); } }
                else if (in.gpressed & BTN_SELECT) return_to_surface();
                else if (!blk) mdd_ui::ui_open_inventory();
                menu = mdd_ui::ui_active();   // this frame's press opened it: the menu reads input from next frame
            } else if (!menu && !g_uiOk && g_sim) {   // no menu data in the pack: G1's START save / SELECT load fallback
                if (in.pressed & BTN_START) { set_status(save_game() ? "SAVED" : "SAVE FAILED"); }
                if (in.pressed & BTN_SELECT) { set_status(load_game(g_saveId) ? "LOADED" : "LOAD FAILED"); }
            }
            {   // GAME: L2f HUD.prefab StuckInMineHelp starts active: each new GameScreen view shows it below ground
                static bool hadScreen = true;
                const bool has = g_uiOk && mdd_ui::ui_instance().screen;
                if (hadScreen && !has && g_sim) g_rescueHelp = player_depth(g_sim->player) > 0;
                hadScreen = has;
            }

            if (!g_noAudio) sfx_set_paused(menu);   // L2p
            if (!menu && g_sim) {
                // ===== player_step: the real PlatformerCharacter + world simulation (card C3) =====
                item_actions(in);
                PlayerInput pi = map_player_input(in, pad);
                if ((in.gpressed & BTN_ACTION) && player_is_above_ground(g_sim->player) &&
                    !g_sim->touch.IsTouchingTag(TAG_SHOP)) {
                    // The original only digs below ground (y <= 725) and the surface grass can't be dug: the way in
                    // is the mine entrance hole at x 16..18 (first dig: left wall of the pit below it).
                    const Player& p = g_sim->player;   // status line shown by the block HUD only
                    set_status(p.position.x < 16.0f ? "DIG IN THE MINE: ENTRANCE >>" : "DIG IN THE MINE: ENTRANCE <<");
                    logf_("dig ignored: above ground at %.3f,%.3f (mine entrance x 16..18)", p.position.x, p.position.y);
                }
                FIRST_FRAMES_STEP("sim");
                g_sim->movingTiles.reduceVisualFlashes = g_reduceFlashes;   // GAME: H1 off = falling-block warning shakes sideways
                g_sim->Frame(pi, dt);
                FIRST_FRAMES_STEP("sim done");
                FIRST_FRAMES_STEP("events: sfx + popups");
                drain_events(dt);   // may open the shop / end-game screen / popups (also Animator triggers)
                if (player_depth(g_sim->player) <= 0) g_rescueHelp = false;   // HUD: depth <= 0 hides StuckInMineHelp
                // GameScreen.ViewPrepared: the new-game popup once per save
                if (!mdd_ui::ui_active() && !tutorial_get_and_set(TK_NEW_GAME)) popup_info("popup new game");
            }
            // GAME: GameController.Update: the autosave countdown also runs under menus (only play time stops). Menu actions
            // (shop, load, new game, new mine) finish inside ui_update, so the state saved here is always whole.
            if (g_sim) {
                g_saveCountdown -= dt;
                if (g_saveCountdown < 0) { g_saveCountdown = g_autosaveS; g_saveRequested = true; }
            }
            FIRST_FRAMES_STEP("save");   // P4b: serialise time apart from "events" (sell frame)
            if (g_saveRequested) { g_saveRequested = false; save_game(); }   // also shop buy/sell in the menu
            float hudDt = dt > 0.1f ? 0.1f : dt;
            if (!menu) { g_caveInTimer -= hudDt; g_statusTimer -= hudDt; }
            // MusicController: side from the player (sky = above ground before the first game); it runs on under menus.
            FIRST_FRAMES_STEP("music");
            if (!g_noAudio) music_update(g_sim ? player_is_above_ground(g_sim->player) : true, g_caveInTimer > 0, menu, dt);

            if (!g_sim) {   // first boot, NewMineScreen over the sky (BeginGameSession camera at (0,729) above ground)
                // GAME: H11b GameController first boot: Position (0,729), DestinationOverride (0,728), slowness 500, FixedUpdate
                // 0.016 + Update interpolation; not paused under NewMineScreen (Pause is only called from GameScreen).
                static float bootY = 729.0f, bootPrevY = 729.0f, bootAcc = 0.0f;
                bootAcc += dt > 0.1f ? 0.1f : dt;
                while (bootAcc >= 0.016f) { bootAcc -= 0.016f; bootPrevY = bootY; bootY = (bootY * 499.0f + 728.0f) / 500.0f; }
                mdd_render::Camera c0 = {0.0f, g_noTele ? 729.0f : bootPrevY + (bootY - bootPrevY) * (bootAcc / 0.016f), 10.0f};
                mdd_render::render_begin_frame(c0);
                mdd_render::WorldView none = {};   // tiles null: the above-ground scene only
                none.dt = menu ? 0.0f : dt;
                none.surfaceAnim = surface_anim_update(menu ? 0.0f : (dt > 0.1f ? 0.1f : dt));
                mdd_render::LightMask nl = {};
                mdd_render::render_world(none, nl);
                mdd_render::render_end_frame();
                mdd_ui::ui_draw();
                goto frame_done;
            }
            FIRST_FRAMES_STEP("cam");   // P4: frame 0 spends ~1 s between "music" and "world"; split it
            mdd_render::Camera cam = cam_update(menu && !tutCam ? 0.0f : (dt > 0.1f ? 0.1f : dt));
            FIRST_FRAMES_STEP("begin_frame");
            mdd_render::render_begin_frame(cam);
            mdd_render::WorldView wv = {};
            wv.tiles = g_world->tileData;
            wv.damage = g_damage;
            wv.blueprint1 = g_world->blueprint1Indexes ? g_world->blueprint1Indexes->data() : 0;
            wv.blueprint2 = g_world->blueprint2Indexes ? g_world->blueprint2Indexes->data() : 0;
            wv.damageSeed = g_world->seed;
            wv.dt = menu ? 0.0f : dt;   // cloud drift + leaf sway (PauseAnimation: frozen in menus)
            const PlayerPresentation& pr = g_sim->player.pres;
            mdd_render::LightMask light = { pr.renderPos.x, pr.renderPos.y, pr.lightEnabled ? pr.lightScale : 0.0f };
            FIRST_FRAMES_STEP("world");
            const float simDt = menu ? 0.0f : (dt > 0.1f ? 0.1f : dt);
            mdd_awards::poll(simDt, g_sim->player, g_inv, g_ss);   // GAME: avatar-award achievements
            wv.surfaceAnim = surface_anim_update(simDt);
            g_tutLight.update(simDt);
            mdd_render::LightMask extra[2] = {};   // tutorial light + the giant crystal's Light (H11a)
            if (g_tutLight.mask(&extra[0].x, &extra[0].y, &extra[0].diameter, &extra[0].diameterY))   // World.CreateTutorialLight
                wv.extraLightCount = 1;
            static mdd_render::WorldSprite objs[64];
            if (!g_noTele) {
                wv.objectCount = world_objects_frame(cam, simDt, objs, 64, &extra[wv.extraLightCount]);
                wv.objects = objs;
                wv.extraLightCount++;
            }
            wv.extraLights = wv.extraLightCount ? extra : nullptr;
            mdd_render::render_world(wv, light);
            if (mdd_render::particles_enabled()) {
                mdd_render::particles_sim().update(simDt, particles_solid, nullptr);
                mdd_render::particles_draw(cam, -1000, 0);   // under the player
            }
            FIRST_FRAMES_STEP("objects + player");
            draw_lifts(cam.y, cam.height);
            g_sim->movingTiles.ForEachObject(draw_moving_object, 0);
            anim_update(menu ? 0.0f : (dt > 0.1f ? 0.1f : dt));   // Animator disabled while paused
            draw_player();
            if (mdd_render::particles_enabled()) mdd_render::particles_draw(cam, 1, 1000);   // DigProgress over the player
            const unsigned long long perfD0 = sceKernelGetProcessTimeWide();
            mdd_render::render_end_frame();  // back to pixel projection for the HUD
            if (glTiming) glFinish();   // L2b: GPU-inclusive draw_ms
            perfDrawUs = sceKernelGetProcessTimeWide() - perfD0;
            if (g_uiOk) mdd_ui::ui_draw_loading_under();   // FadeBlackUnderUI: under the HUD and menus
            FIRST_FRAMES_STEP("hud");
            if (g_uiOk && !g_blockHud) {
                hud_frame(cam, menu ? 0.0f : hudDt);
                // HUD.prefab is GameScreen's view: hidden while another screen replaces it, kept under popups
                if (!mdd_ui::ui_instance().screen) mdd_ui::ui_draw_hud();
            } else draw_hud(fpsShown);
            FIRST_FRAMES_STEP("menus/popups");
            if (g_uiOk) mdd_ui::ui_draw();   // own projection; restore ours for the next frame's HUD
            if (g_uiOk) mdd_ui::ui_draw_loading_over();    // FadeBlackOverlay: over everything
            glViewport(0, 0, W, H);
            glMatrixMode(GL_PROJECTION); glLoadIdentity();
            glOrtho(0, W, H, 0, -1, 1);
            glMatrixMode(GL_MODELVIEW); glLoadIdentity();
            // GAME: no 3x5 hint over PauseScreen: its "360 version" button replaced it, and drawn after ui_draw it
            // inherited the UI texture state (white streaks over the Select/Back hints, w43 pause shot).
        }
    frame_done:

        // FW: P9 harness screenshots (glReadPixels ~42 ms) get their own stage, so they never show as "menus/popups"
        if (!apShots.empty()) FIRST_FRAMES_STEP("shot");
        for (auto& sn : apShots) write_screenshot((mdd_xgc::log_path("shot_") + sn + ".bmp").c_str());
        apShots.clear();
        if (apOn) {
            apBeatFrames++;
            unsigned long long t = sceKernelGetProcessTimeWide();
            if (t - apLastBeat >= 10000000ULL && g_sim) {
                const Player& p = g_sim->player;
                logf_("steam autoplay t=%llus fps=%.1f depth=%d pos=%.2f,%.2f script_frame=%d state=above=%d ground=%d ladder=%d dug=%d ui=%d",
                      t / 1000000ULL, apBeatFrames * 1e6f / (float)(t - apLastBeat), player_depth(p), p.position.x, p.position.y,
                      ap.frames(), (int)player_is_above_ground(p), (int)p.touchingGround, (int)p.touchingLadder, g_cellsDug,
                      (int)(g_uiOk && mdd_ui::ui_active()));
                apLastBeat = t; apBeatFrames = 0;
            }
        }
        if (request_seen(g_reqShot, shotReq.c_str(), frame)) {
            FIRST_FRAMES_STEP("shot");
            write_screenshot();  // before swap: reads the frame just drawn
            sceIoRemove(LOG_PATH("screenshot_request"));
            logf_("screenshot written");
        }
        unsigned long long workEnd = sceKernelGetProcessTimeWide();
        double workMs = (workEnd - nowUs) / 1000.0;
        beatWorkMs += workMs; if (workMs > beatMaxMs) beatMaxMs = workMs;
        FIRST_FRAMES_STEP("swap");
        {   // FW: collection Guide (pauses the game while up)
            unsigned long long paused; const int leave = mdd_guide::frame(&paused); lastUs += paused;
            if (leave) { g_quit = true; if (leave == mdd_guide::TURN_OFF) mdd_xgc::turn_off() = true; }
        }
        vglSwapBuffers(GL_FALSE);
        frame++; beatFrames++;
        if (frame == 3 && !syncLog) log_start();   // boot + first three frames stay flushed per line (crash logs)

        unsigned long long now = sceKernelGetProcessTimeWide();
        if (perfOn) {
            mdd_render::RenderStats rs = mdd_render::render_stats();
            const double frameMs = (now - perfFrameStart) / 1000.0;
            if (perf.frame(now, frameMs, perfDrawUs / 1000.0, workMs, (unsigned)(rs.batches - perfPrev.batches),
                           (unsigned)(rs.quads - perfPrev.quads))) {
                SceKernelFreeMemorySizeInfo fm; memset(&fm, 0, sizeof fm); fm.size = sizeof fm;
                sceKernelGetFreeMemorySize(&fm);
                logf_("%s", perf.line((unsigned)(fm.size_user / 1024)).c_str());
            }
            perfPrev = rs; perfFrameStart = now; perfDrawUs = 0;
        }
        if (now - lastBeat >= 1000000) {
            fpsShown = beatFrames * 1e6f / (float)(now - lastBeat);
            if (!file_exists(DATA_DIR "switch_log")) {   // FW: per-second log lines only on request
            } else if (!demo && g_sim) {
                const Player& p = g_sim->player;
                logf_("heartbeat %u frames=%llu fps=%u work_ms avg=%.2f max=%.2f pos=%.3f,%.3f vel=%.2f,%.2f depth=%d "
                      "ground=%d ladder=%d above=%d money=%d bag=%d swings=%d hits=%d dug=%d ui=%d save=%u", ++beats, frame,
                      beatFrames, beatFrames ? beatWorkMs / beatFrames : 0.0, beatMaxMs, p.position.x, p.position.y,
                      p.velocity.x, p.velocity.y, player_depth(p), (int)p.touchingGround, (int)p.touchingLadder,
                      (int)player_is_above_ground(p), g_inv->Money(), g_inv->CalculateBagSpaceUsed(), g_digSwings,
                      g_digHits, g_cellsDug, (int)(g_uiOk && mdd_ui::ui_active()), (unsigned)g_saveId);
                if (beatMaxMs > 20.0) {   // slow second: which stage held the worst frame (FW stage timer)
                    char sb[320]; int n = 0;
                    for (int i = 0; i < stCount && n < (int)sizeof sb - 40; i++)
                        if (stMax[i].ms >= 1.0) n += snprintf(sb + n, sizeof sb - n, " %s=%.1f", stMax[i].name, stMax[i].ms);
                    sb[n] = 0;
                    logf_("stage_max_ms%s log_write_max=%.1f", sb, g_logWriteUsMax / 1000.0);   // log thread, not main
                    g_logWriteUsMax = 0;
                }
            } else {
                logf_("heartbeat %u frames=%llu fps=%u", ++beats, frame, beatFrames);
            }
            for (int i = 0; i < stCount; i++) stMax[i].ms = 0;
            beatFrames = 0; beatWorkMs = 0; beatMaxMs = 0; lastBeat = now;
        }
    }
    if (!g_noAudio) audio_shutdown();
    if (g_uiOk) mdd_ui::ui_shutdown();   // before render_shutdown: UI holds shared atlas names
    // L2h: the last save may still be on the writer thread; the destructor joins it before the process ends
    delete g_store;
    g_store = nullptr;
#ifdef __vita__
    if (g_switchTo360) {   // GAME: L1k relaunch as the Xbox 360 game; on failure the choice is saved: ask for a restart
        logf_("back to 360: relaunching %s", mdd_xgc::self_path());
        log_close();
        const int rc = x360_relaunch_self();
        if (FILE* f = fopen(LOG_PATH("vita.log"), "a")) { fprintf(f, "back to 360: relaunch FAILED rc=0x%08x\n", rc); fclose(f); }
        for (int i = 0; i < 240; i++) {
            glViewport(0, 0, W, H);
            glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, W, H, 0, -1, 1);
            glMatrixMode(GL_MODELVIEW); glLoadIdentity();
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            // FW: fixed-function text after the UI pass: drop the texture and colour arrays it leaves enabled
            glDisable(GL_TEXTURE_2D); glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
            text_add(W / 2 - 14 * 12, H / 2 - 30, 6, "PLEASE RESTART");   // 4*px per char, centred
            text_add(W / 2 - 37 * 6, H / 2 + 20, 3, "THE XBOX 360 VERSION STARTS NEXT TIME");
            text_flush(1, 1, 1);
            vglSwapBuffers(GL_FALSE);
        }
    }
#endif
    mdd_render::render_shutdown();
    shot_close();
    log_close();
    mdd_xgc::return_to_menu();  // FW: collection only
    sceKernelExitProcess(0);
    return 0;
}
