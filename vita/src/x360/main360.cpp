// The 360 game's Vita main loop (card K8): vitaGL + audio + the XNA shim's VitaBackend, pack360/native content,
// Minor.Update steps of the XNA fixed step (ElapsedGameTime.Milliseconds = 16, catch-up when late: K25) + one Draw, vita.log with
// flushed `stage:` lines and a heartbeat, quit/screenshot request files, test switches (switch_360_*, read at boot).
#include "x360/main360.h"
#ifdef __vita__
#include <vitasdk.h>
#include <vitaGL.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "../audio/audio.h"
#include "../audio/decode.h"
#include "../collection.h"
#include "../xgc/mdd_guide.h"
#include "../game_select.h"
#include "x360/autoplay.h"
#include <algorithm>
#include <vector>
#include "x360/boot_text.h"
#include "x360/dense_plan.h"
#include "x360/conv/xma_audio.h"
#include "x360/first_boot.h"
#include "pc_conv/pc_find.h"
#include "x360/frame_step.h"
#include "x360/devtune.h"
#include "x360/glyphs.h"
#include "x360/log_ring.h"
#include "x360/shot_bmp.h"
#include "x360/thread_prio.h"
#include "x360/menus/found_crystal.h"
#include "x360/menus/menus1_common.h"
#include "x360/menus/menus2.h"
#include "x360/menus/menus_slice.h"
#include "x360/menus/save_menu.h"
#include "x360/minor.h"
#include <xna/gamepad.h>
#include <xna/sound.h>
#include <xna/perf.h>
#include <xna/quality.h>
#include "x360/vita_backend/xna_vita.h"

#define DATA_DIR "ux0:data/MinerDigDeepVita/"
#define LOG_PATH(n) mdd_xgc::log_path(n).c_str()    // FW: logs and test files (collection.h)
#define SAVE_PATH(n) mdd_xgc::save_path(n).c_str()  // FW: saves and settings (per profile in the collection)
#define PACK_DIR DATA_DIR "pack360/native/"
#define W 960
#define H 544

namespace {

FILE* g_log;
// K21: logf_ only appends to a RAM ring; mdd_log (a low-priority thread) writes it out every 100 ms in one write +
// fflush. switch_360_synclog keeps the old per-line fflush on the caller (lines then survive a crash to the last one).
x360::LogRing<256 * 1024> g_logRing;
volatile int g_logLock, g_logQuit;
bool g_logAsync;
SceUID g_logThread = -1;
volatile unsigned g_logWriteUsMax, g_logWrites;  // slowest write+fflush since the last heartbeat, writes total

void logf_(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    if (!g_logAsync) {
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fputc('\n', g_log);
        fflush(g_log);
        return;
    }
    char line[2048];
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    while (__atomic_test_and_set(&g_logLock, __ATOMIC_ACQUIRE)) sceKernelDelayThread(50);  // audio threads log too
    g_logRing.push(line, (size_t)n);
    __atomic_clear(&g_logLock, __ATOMIC_RELEASE);
}

void log_drain() {
    static char chunk[64 * 1024];
    size_t n;
    while ((n = g_logRing.pop(chunk, sizeof chunk)) > 0) {
        const unsigned long long t0 = sceKernelGetProcessTimeWide();
        fwrite(chunk, 1, n, g_log);
        fflush(g_log);
        const unsigned us = (unsigned)(sceKernelGetProcessTimeWide() - t0);
        if (us > g_logWriteUsMax) g_logWriteUsMax = us;
        g_logWrites++;
    }
}

int log_thread(SceSize, void*) {
    for (;;) {
        const bool quit = g_logQuit;
        log_drain();
        if (quit) break;
        sceKernelDelayThread(100000);
    }
    return 0;
}

int g_logStartRc = 0;  // K22: why the async log did not start (printed on the "log:" line)
void log_start(bool sync) {
    if (!g_log || sync) return;
    // lower priority than the game and audio threads: the card write may block for a long time without harm
    // (K22: K21's 0x10000120 was out of the user range, so the thread never started; see thread_prio.h)
    g_logThread = sceKernelCreateThread("mdd_log", log_thread, x360::kPrioLogThread, 0x4000, 0, 0, NULL);
    if (g_logThread < 0) {
        g_logStartRc = g_logThread;
        return;
    }
    const int rc = sceKernelStartThread(g_logThread, 0, NULL);
    if (rc >= 0) g_logAsync = true;
    else g_logStartRc = rc;
}

void log_close() {  // every line logged so far reaches the file
    if (g_logAsync && g_logThread >= 0) {
        g_logQuit = 1;
        sceKernelWaitThreadEnd(g_logThread, NULL, NULL);
        sceKernelDeleteThread(g_logThread);
        g_logThread = -1;
        g_logAsync = false;
    }
    if (g_log) { fclose(g_log); g_log = nullptr; }
}

bool file_exists(const char* p) {
    SceIoStat st;
    return sceIoGetstat(p, &st) >= 0;
}
bool sw(const char* name) { return file_exists((std::string(DATA_DIR) + name).c_str()); }

// FW: perf2 item 5 (switch_360_iopoll, default off): the quit/screenshot request files are stat'ed by a small low-priority
// thread every 100 ms into flags; the game thread reads the flags instead of two sceIoGetstat per 15 frames.
// Shot flag: 0 idle, 1 request seen, 2 being handled (the thread does not re-arm until the game sets 0 after removal).
volatile int g_pollQuitReq, g_pollShotReq, g_pollQuit;
SceUID g_pollThread = -1;
int poll_thread(SceSize, void*) {
    while (!g_pollQuit) {
        if (file_exists(LOG_PATH("quit_request"))) g_pollQuitReq = 1;
        if (g_pollShotReq == 0 && file_exists(LOG_PATH("screenshot_request")))
            __sync_bool_compare_and_swap(&g_pollShotReq, 0, 1);
        sceKernelDelayThread(100000);
    }
    return 0;
}
bool poll_start() {
    g_pollThread = sceKernelCreateThread("mdd_poll", poll_thread, x360::kPrioLogThread, 0x4000, 0, 0, NULL);
    if (g_pollThread < 0) return false;
    if (sceKernelStartThread(g_pollThread, 0, NULL) < 0) { sceKernelDeleteThread(g_pollThread); g_pollThread = -1; return false; }
    return true;
}
void poll_stop() {
    if (g_pollThread < 0) return;
    g_pollQuit = 1;
    sceKernelWaitThreadEnd(g_pollThread, NULL, NULL);
    sceKernelDeleteThread(g_pollThread);
    g_pollThread = -1;
}

// K22: screenshots. The game thread only reads the pixels (glReadPixels) and hands them over; mdd_shot encodes the BMP
// and writes it in one sceIoWrite. Before, 544 fwrites of 1.5 MB on the game thread (swap=2.5 s frames) and the card
// stayed slow for the next writes. One shot in flight; a second request waits for the first (logged).
unsigned char g_shotPx[W * H * 4];
unsigned char g_shotBmp[54 + W * H * 3];
char g_shotPath[256];
volatile int g_shotState;  // 0 idle, 1 pending (pixels + path ready), 2 writing
volatile int g_shotQuit;
volatile unsigned g_shotLastUs, g_shotLastRc, g_shotCount;
SceUID g_shotThread = -1;

int shot_thread(SceSize, void*) {
    for (;;) {
        if (__atomic_load_n(&g_shotState, __ATOMIC_ACQUIRE) == 1) {
            __atomic_store_n(&g_shotState, 2, __ATOMIC_RELEASE);
            const unsigned long long t0 = sceKernelGetProcessTimeWide();
            const size_t n = x360::bmpEncodeRgba(g_shotPx, W, H, g_shotBmp);
            SceUID fd = sceIoOpen(g_shotPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
            int rc = fd;
            if (fd >= 0) {
                rc = sceIoWrite(fd, g_shotBmp, n);
                sceIoClose(fd);
            }
            g_shotLastRc = (unsigned)rc;
            g_shotLastUs = (unsigned)(sceKernelGetProcessTimeWide() - t0);
            g_shotCount++;
            __atomic_store_n(&g_shotState, 0, __ATOMIC_RELEASE);
            continue;
        }
        if (g_shotQuit) break;
        sceKernelDelayThread(10000);
    }
    return 0;
}

// Waits up to maxMs for the writer to be idle; true = idle.
bool shot_wait_idle(unsigned maxMs) {
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    while (__atomic_load_n(&g_shotState, __ATOMIC_ACQUIRE) != 0) {
        if (sceKernelGetProcessTimeWide() - t0 > (unsigned long long)maxMs * 1000ull) return false;
        sceKernelDelayThread(2000);
    }
    return true;
}

void write_screenshot(const char* path = LOG_PATH("screenshot.bmp")) {
    if (g_shotThread < 0) {  // first use: start the writer
        g_shotThread = sceKernelCreateThread("mdd_shot", shot_thread, x360::kPrioShotThread, 0x4000, 0, 0, NULL);
        if (g_shotThread >= 0 && sceKernelStartThread(g_shotThread, 0, NULL) < 0) {
            sceKernelDeleteThread(g_shotThread);
            g_shotThread = -1;
        }
        if (g_shotThread < 0) logf_("x360 shot: writer thread failed, shots written on the game thread");
    }
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    if (!shot_wait_idle(5000)) {
        logf_("x360 shot: previous shot still writing after 5 s, %s skipped", path);
        return;
    }
    const unsigned long long t1 = sceKernelGetProcessTimeWide();
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_shotPx);
    snprintf(g_shotPath, sizeof g_shotPath, "%s", path);
    const unsigned long long t2 = sceKernelGetProcessTimeWide();
    if (t1 - t0 > 1000) logf_("x360 shot: waited %.1f ms for the previous shot", (t1 - t0) / 1000.0);
    logf_("x360 shot: read %.1f ms (game thread), last write %.1f ms rc=0x%x shots=%u", (t2 - t1) / 1000.0,
          g_shotLastUs / 1000.0, g_shotLastRc, g_shotCount);
    if (g_shotThread >= 0) {
        __atomic_store_n(&g_shotState, 1, __ATOMIC_RELEASE);
        return;
    }
    const size_t n = x360::bmpEncodeRgba(g_shotPx, W, H, g_shotBmp);  // no thread: write here (old behaviour)
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fwrite(g_shotBmp, 1, n, f);
    fclose(f);
}

void shot_close() {  // the last shot reaches the card before quitting
    if (g_shotThread < 0) return;
    if (!shot_wait_idle(10000)) logf_("x360 shot: still writing at quit");
    g_shotQuit = 1;
    sceKernelWaitThreadEnd(g_shotThread, NULL, NULL);
    sceKernelDeleteThread(g_shotThread);
    g_shotThread = -1;
}

// switch_360_demo: a built-in pad script (walk right to the mine entrance, drop in, dig down/left/right, jump) so a
// device run tests walk + dig + lantern without input. Then the real pad.
struct DemoStep { int frames; uint32_t buttons; };
const DemoStep kDemo[] = {
    {90, 0}, {60, xna::VB_RIGHT}, {20, xna::VB_RIGHT | xna::VB_CROSS}, {215, xna::VB_RIGHT}, {60, 0},
    {360, xna::VB_DOWN | xna::VB_SQUARE}, {40, 0}, {120, xna::VB_LEFT | xna::VB_SQUARE}, {60, xna::VB_RIGHT | xna::VB_SQUARE},
    {30, xna::VB_CROSS}, {240, xna::VB_DOWN | xna::VB_SQUARE}, {60, 0}};

// Forwards everything to the real backend; the pad comes from the demo script while it runs.
class DemoPadBackend : public xna::Backend {
public:
    explicit DemoPadBackend(xna::Backend* b) : b_(b) {}
    uint32_t CreateTexture(int w, int h, const uint8_t* p) override { return b_->CreateTexture(w, h, p); }
    void DestroyTexture(uint32_t h) override { b_->DestroyTexture(h); }
    bool DecodeImage(const std::string& p, int* w, int* h, std::vector<uint8_t>* o) override { return b_->DecodeImage(p, w, h, o); }
    uint32_t CreateRenderTarget(int w, int h, uint32_t* t) override { return b_->CreateRenderTarget(w, h, t); }
    void DestroyRenderTarget(uint32_t h) override { b_->DestroyRenderTarget(h); }
    uint32_t CreateEffect(const std::string& n, const std::string& v, const std::string& f) override { return b_->CreateEffect(n, v, f); }
    void DestroyEffect(uint32_t h) override { b_->DestroyEffect(h); }
    void Clear(uint32_t t, xna::Color c) override { b_->Clear(t, c); }
    void ClearRect(uint32_t t, xna::Color c, int x, int y, int w, int h) override { b_->ClearRect(t, c, x, y, w, h); }
    bool RenderTargetFlipsV() const override { return b_->RenderTargetFlipsV(); }
    void SetTextureNearest(uint32_t t) override { b_->SetTextureNearest(t); }  // K23: forward (K22 lesson)
    bool ReadTargetPixels(uint32_t t, int x, int y, int w, int h, std::vector<uint8_t>* o) override {
        return b_->ReadTargetPixels(t, x, y, w, h, o);
    }
    void DrawBatch(const xna::BatchInfo& i, const xna::Vertex* q, int n) override { batches++; quads += n; b_->DrawBatch(i, q, n); }
    int BackBufferWidth() const override { return b_->BackBufferWidth(); }
    int BackBufferHeight() const override { return b_->BackBufferHeight(); }
    uint32_t PlaySfx(const std::string& n, float v, float p, float pan, bool l) override { return b_->PlaySfx(n, v, p, pan, l); }
    void SetSfx(uint32_t v, float vol, float p, float pan) override { b_->SetSfx(v, vol, p, pan); }
    void StopSfx(uint32_t v) override { b_->StopSfx(v); }
    bool SfxActive(uint32_t v) override { return b_->SfxActive(v); }
    void PlayMusic(const std::string& n, bool l) override { if (music) b_->PlayMusic(n, l); }
    void StopMusic(int ms) override { b_->StopMusic(ms); }
    // K25: the instance volume goes to the mixer exactly (the Vita backend rounds to tenths: 0.45 fades stepped by 0.1).
    void SetMusicVolume(float v) override { if (exactMusicGain) audio_set_music_gain(v); else b_->SetMusicVolume(v); }
    bool exactMusicGain = true;
    bool MusicPlaying() override { return music ? b_->MusicPlaying() : true; }
    void SetMusicPitch(float r) override { b_->SetMusicPitch(r); }
    void SetVibration(int i, float l, float r) override { if (rumble) b_->SetVibration(i, l, r); }
    xna::PadState PollPad(int index) override {
        if (index == 0 && autoplay) return autoPad;  // K20: the autoplay script's pad for this frame
        if (index != 0 || !demo) {
            xna::PadState p = b_->PollPad(index);
            if (index == 0 && guideOn) {  // FW: the collection's Guide decides which of these presses the game sees
                const xna::PadState g = xna::MapVitaPad(guideButtons, 128, 128, 128, 128);
                p.A = g.A; p.B = g.B; p.X = g.X; p.Y = g.Y; p.Start = g.Start; p.Back = g.Back;
            }
            return p;
        }
        int f = demoFrame;
        for (const DemoStep& s : kDemo) {
            if (f < s.frames) return xna::MapVitaPad(s.buttons, 128, 128, 128, 128);
            f -= s.frames;
        }
        demo = false;
        logf_("demo script done");
        return b_->PollPad(index);
    }
    bool demo = false, music = true, rumble = true, autoplay = false, guideOn = false;
    uint32_t guideButtons = 0;
    xna::PadState autoPad;
    int demoFrame = 0;
    unsigned batches = 0, quads = 0;
private:
    xna::Backend* b_;
};

// First-boot screen (K18): black, the 5x7 boot font in white via scissored clears (no textures or shaders needed),
// the stage line and a progress bar. GL scissor y is bottom-up.
void boot_rect(int x, int y, int w, int h) {
    glScissor(x, H - y - h, w, h);
    glClear(GL_COLOR_BUFFER_BIT);
}
void boot_text(const char* s, int y, int scale) {
    x360::bootTextRects(s, (W - x360::bootTextWidth(s, scale)) / 2, y, scale,
                        [](int x, int yy, int w, int h) { boot_rect(x, yy, w, h); });
}
// GAME: switch_360_nofiles (S28) captures the no-files screen: the next boot screen is written to screenshot.bmp.
bool g_bootShot = false;
void draw_boot_screen(const char* title, const char* line, float fraction, const char* line2 = nullptr) {
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    boot_text(title, 170, 4);
    if (line) boot_text(line, 240, 2);
    if (line2) boot_text(line2, 280, 2);  // only without a progress bar (it starts at 300)
    if (fraction >= 0.0f) {
        const int bx = 180, by = 300, bw = 600, bh = 24;
        glClearColor(0.35f, 0.35f, 0.35f, 1.0f);
        boot_rect(bx, by, bw, bh);
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        int fw = (int)(bw * (fraction > 1.0f ? 1.0f : fraction));
        if (fw > 0) boot_rect(bx, by, fw, bh);
    }
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    if (g_bootShot) { g_bootShot = false; write_screenshot(); shot_wait_idle(5000); }
    vglSwapBuffers(GL_FALSE);
}

struct BootProgress { unsigned long long lastDraw = 0; int lastStage = 0; };
void boot_progress(int stage, int done, int total, const char* what, void* user) {
    BootProgress& p = *static_cast<BootProgress*>(user);
    unsigned long long now = sceKernelGetProcessTimeWide();
    if (stage != p.lastStage) logf_("first boot: stage %d/%d %s", stage, x360::FB_Stages, what);
    // Redraw on a stage change or every 100 ms (a swap waits for vblank: once per file would add seconds).
    if (stage == p.lastStage && now - p.lastDraw < 100000 && done != total) return;
    p.lastStage = stage;
    p.lastDraw = now;
    static const char* kNames[] = {"", "Reading the package", "Converting", "Checking"};
    char line[64];
    snprintf(line, sizeof line, "Step %d/%d: %s", stage, x360::FB_Stages, kNames[stage < 4 ? stage : 0]);
    float f = stage == x360::FB_StageRead ? 0.02f
              : stage == x360::FB_StageConvert ? 0.05f + 0.9f * (total > 0 ? (float)done / total : 0.0f)
                                               : 0.97f;
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);  // FW: a long conversion must not be suspended by the screen timer (R7)
    draw_boot_screen("Converting game files...", line, f);
}
double boot_now() { return sceKernelGetProcessTimeWide() / 1e6; }
long long boot_mem() { return (long long)mallinfo().uordblks; }

// Converts the player's 360 package into pack360/native when no finished pack exists. Returns false only on a failed
// conversion (the caller then shows the error screen).
bool first_boot_if_needed() {
    if (x360::NativePackPresent(PACK_DIR)) return true;
    std::string pkg = x360::FindPackage360(DATA_DIR);
    if (pkg.empty()) { logf_("first boot: no native pack and no 360 package"); return true; }
    logf_("first boot: converting %s", pkg.c_str());
    sceIoMkdir(DATA_DIR "pack360", 0777);
    BootProgress bp;
    x360::FirstBootHooks h;
    h.progress = boot_progress;
    h.user = &bp;
    h.now = boot_now;
    h.memUsed = boot_mem;
    x360::FirstBootResult r;
    bool ok = x360::RunFirstBoot(pkg, PACK_DIR, h, &r);
    logf_("first boot: ok=%d seconds=%.2f heap_peak_kb=%lld heap_start_kb=%lld textures=%d fonts=%d sounds=%d data=%d "
          "written_kb=%lld %s",
          (int)ok, r.seconds, r.peakBytes / 1024, r.startBytes / 1024, r.textures, r.fonts, r.sounds, r.data,
          r.bytesWritten / 1024, r.err.c_str());
    return ok;
}

// FW: DP1 plan mode (dense_plan.h): plan.txt in the log folder whose first line starts with `plan`. Reads the text; true = plan.
bool plan_read(std::string* text) {
    FILE* f = fopen(LOG_PATH("plan.txt"), "rb");
    if (!f) return false;
    std::string s;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    fclose(f);
    if (text) *text = s;
    return x360::dense_plan::isPlanText(s);
}

bool g_planMode;  // set by main360 when plan.txt was taken
FILE* g_planLog;  // log.txt of a plan run, flushed per line
void plan_log(const std::string& line) {
    if (!g_planLog) return;
    fputs(line.c_str(), g_planLog);
    fputc('\n', g_planLog);
    fflush(g_planLog);
}

}  // namespace

// The 360 game runs when its converted pack exists or the player's 360 package is there to convert (first boot),
// unless switch_game_steam or the Options "Game version: PC version (extra)" choice (L1i) picks the PC game.
static const char* g_selectReason = "";
static char g_launchParam[1024];  // raw sceAppMgrGetAppParam string (L1j), logged by both mains
static bool g_migrated;           // L1k: game_version.cfg created from the old 360/options key this boot
static game_select::Launch g_next = game_select::LAUNCH_NONE;  // L1k: in-app switch target consumed this boot
static bool g_switchToPc;         // L1k: main-menu "Play PC version (extra)" chosen: relaunch at exit
// GAME: L1i/L1j boot choice (game_select.h); the PC game needs its converted pack (pack/pack.json). The LiveArea
// frame1 button launches with param=pc for this launch only; the gate has no param.
bool x360_selected(void) {
    memset(g_launchParam, 0, sizeof g_launchParam);
    const int rc = sceAppMgrGetAppParam(g_launchParam);
    if (rc < 0) g_launchParam[0] = 0;
    g_launchParam[sizeof g_launchParam - 1] = 0;
    const game_select::Launch launch = game_select::parse_launch(g_launchParam);
    // GAME: L1k own selector file game_version.cfg (old 360/options key migrated once); next= is the one-shot target
    // of an in-app switch (consumed here, so it holds for exactly this boot).
    static const std::string cfgFile = mdd_xgc::save_path("game_version.cfg");
    const char* const kCfg = cfgFile.c_str();
    // GAME: DP1 plan mode runs the 360 game whatever the saved version is and writes nothing (no migration, no one-shot
    // next= consumed); main360 then keeps all saves in 360/plan_test/.
    const bool plan = plan_read(nullptr);
    if (!plan) g_migrated = game_select::migrate(kCfg, SAVE_PATH("360/options"));
    if (!plan) g_next = game_select::take_next(kCfg);
    const bool sw = file_exists(DATA_DIR "switch_game_steam");
    const bool pc = !sw && !plan && game_select::saved_choice(kCfg, SAVE_PATH("360/options")) == game_select::kPc;
    const bool x360 = !sw && (file_exists(PACK_DIR "manifest.json") || !x360::FindPackage360(DATA_DIR).empty());
    if (plan && x360) { g_selectReason = "plan.txt"; return true; }
    // L2j5: the PC game is also available when the player's pcgame/ copy can be converted on first boot (main.cpp).
    const bool steam = file_exists(DATA_DIR "pack/pack.json") || !pcconv::FindPcGame(DATA_DIR "pcgame").empty();
    return game_select::decide_boot(sw, g_next, launch, pc, x360, steam, &g_selectReason) == game_select::X360;
}
int x360_select_migrated(void) { return g_migrated ? 1 : 0; }

// FW: L1k restart the running title into the other game: sceAppMgrLoadExec("app0:eboot.bin") replaces this process
// (returns only on failure). Caller saves, joins writers, stops audio and flushes the log first.
int x360_relaunch_self(void) { return sceAppMgrLoadExec(mdd_xgc::self_path(), NULL, NULL); }
const char* x360_select_reason(void) { return g_selectReason; }
const char* x360_launch_param(void) { return g_launchParam; }

int main360(void) {
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir(DATA_DIR, 0777);
    g_log = fopen(LOG_PATH("vita.log"), "w");
    const bool syncLog = sw("switch_360_synclog");  // boot lines stay flushed per line; async starts at the game loop
    logf_("MinerDigDeepVita start: Xbox 360 game (K8 slice)");
    logf_("launch param: '%s'", g_launchParam);  // L1j
    logf_("game select: x360 (%s)%s", g_selectReason, g_migrated ? " [game_version.cfg migrated from 360/options]" : "");
    const bool native32 = sw("switch_360_native32"), noLight = sw("switch_360_nolight"), noParallax = sw("switch_360_noparallax");
    const bool noGrass = sw("switch_360_nograss"), noHud = sw("switch_360_nohud"), rtFlip = sw("switch_360_rtflip");
    const bool noAudio = sw("switch_360_noaudio"), noMusic = sw("switch_360_nomusic"), trial = sw("switch_360_trial");
    // GAME: DP1 plan mode: plan.txt (first line `plan`) is renamed to plan_last.txt, its other lines are the autoplay script;
    // saves/options go to 360/plan_test/; the boot switches that load or skip the title are ignored; log.txt gets the scenes.
    x360::Autoplay autoplay;
    bool autoplayOn = false;
    std::string planText;
    const bool planMode = plan_read(&planText);
    bool planFailed = false;
    g_planMode = planMode;
    const bool verboseLog = planMode || sw("switch_log");  // FW: per-second log lines only on request
    // FW: switch_360_cleanrun = release-equivalent proof run (Monitor rule 12-15): no per-frame logs, shots, perf files or
    // GPU sync; frame intervals go to a static buffer, one summary line at exit. clean=1 only if no instrumentation switch is set too.
    const bool clean = sw("switch_360_cleanrun") && !planMode && !sw("switch_log") && !sw("switch_360_gltiming") &&
                       !sw("switch_360_gpufinish") && !sw("switch_360_qsweep") && !sw("switch_360_synclog");
    if (planMode) {
        sceIoRemove(LOG_PATH("plan_last.txt"));
        sceIoRename(LOG_PATH("plan.txt"), LOG_PATH("plan_last.txt"));
        sceIoMkdir(LOG_PATH("shots"), 0777);
        g_planLog = fopen(LOG_PATH("log.txt"), "w");
        plan_log(x360::dense_plan::bootLine("MinerDigDeepVita 360 plan mode"));
        std::string err;
        autoplayOn = autoplay.parse(x360::dense_plan::planBody(planText), &err);
        planFailed = !autoplayOn;
        plan_log(x360::dense_plan::bootLine(autoplayOn ? "plan loaded" : "plan FAILED " + err));
        plan_log(x360::dense_plan::planLine(autoplayOn ? autoplay.sceneCount() : 0));
        logf_("plan mode: %s frames=%d scenes=%d %s", autoplayOn ? "loaded" : "FAILED", autoplay.totalFrames(),
              autoplay.sceneCount(), err.c_str());
    }
    const bool bootLoad = !planMode && sw("switch_360_load"), kit = !planMode && sw("switch_360_kit");
    const bool demo = !planMode && sw("switch_360_demo");
    const bool quick = !planMode && (sw("switch_360_quick") || demo || kit);  // straight into a new game, no splash / main menu
    logf_("switches: native32=%d nolight=%d noparallax=%d nograss=%d nohud=%d rtflip=%d noaudio=%d nomusic=%d trial=%d "
          "load=%d kit=%d demo=%d quick=%d",
          native32, noLight, noParallax, noGrass, noHud, rtFlip, noAudio, noMusic, trial, bootLoad, kit, demo, quick);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    // K20 autoplay: autoplay.txt is used once (renamed to autoplay_last.txt, so the player's next boot is normal);
    // switch_360_autoplay without a new file replays autoplay_last.txt, else the built-in menu -> dig script.
    if (!planMode) {
        std::string err;
        const bool apSw = sw("switch_360_autoplay");
        if (file_exists(LOG_PATH("autoplay.txt"))) {
            autoplayOn = autoplay.load(LOG_PATH("autoplay.txt"), &err);
            sceIoRemove(LOG_PATH("autoplay_last.txt"));
            sceIoRename(LOG_PATH("autoplay.txt"), LOG_PATH("autoplay_last.txt"));
        } else if (apSw && file_exists(LOG_PATH("autoplay_last.txt"))) {
            autoplayOn = autoplay.load(LOG_PATH("autoplay_last.txt"), &err);
        } else if (apSw) {
            autoplayOn = autoplay.parse("120\n5 start\n90\n5 a\n120\nlog built-in script: in game\n60 right\n20 right a\n"
                                        "215 right\n40\nrepeat 6\n300 down x\n40\n60 left x\n60 right x\nend\n"
                                        "shot autoplay_end\nquit\n", &err);
        }
        if (autoplayOn || !err.empty())
            logf_("x360 autoplay: script %s frames=%d %s", autoplayOn ? "loaded" : "FAILED", autoplay.totalFrames(),
                  err.c_str());
    }

    // K19: ms per start-up phase (one "x360 load_ms boot" line before the first frame).
    double lp[10] = {sceKernelGetProcessTimeWide() / 1000.0};
    auto mark = [&lp](int i) { lp[i] = sceKernelGetProcessTimeWide() / 1000.0; };
    logf_("stage: vglInit");
    vglInitExtended(0, W, H, 8 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    vglWaitVblankStart(GL_TRUE);  // K25: the 360 ran SynchronizeWithVerticalRetrace = true; swaps land on vblanks
    glViewport(0, 0, W, H);
    mark(1);
    logf_("stage: first boot");
    const bool converted = first_boot_if_needed();
    mark(2);
    logf_("stage: audio_init");
    // The pack's sounds are RIFF/XMA2 (.xma): decoded by the vendored FFmpeg xma2 decoder (K13). The first decoder is
    // opened on this thread by the sfx preloads below (its tables are initialised without a lock).
    static const DecPlugin kXma = {".xma", x360_xma_load_clip, x360_xma_open_stream};
    dec_register(&kXma);
    int audioRc = -1;
    if (!noAudio) {
        audio_set_log(logf_);
        // switch_360_audioprio (K21 A/B): output and decoder threads above the game thread (absolute 96 / 128; the
        // default pair is the process default and one step below it), so a busy game thread cannot starve the music.
        if (sw("switch_360_audioprio")) audio_set_thread_priorities(0x60, 0x80);
        // Music starts run on the decoder thread; hold them until the sfx preloads below have opened the first xma
        // decoder on this thread (FFmpeg's tables are initialised without a lock).
        audio_set_music_hold(1);
        audioRc = audio_init(PACK_DIR "sound");
        // IMP 26 A/B: XNA SoundEffect pan heard (default off = centred, the old mix exactly)
        audio_set_sfx_pan_enabled(sw("switch_360_sfxpan") ? 1 : 0);
    }
    logf_("audio_init %d", audioRc);
    mark(3);
    logf_("stage: backend");
    xna::SetVitaLog(logf_);
    const bool glTiming = sw("switch_360_gltiming");  // perf3 item 7: per-batch timers / sets (old always-on diagnostics)
    xna::SetVitaGlTiming(glTiming);
    // FW: perf4 items 4 and 8, both default off (original GL call pattern): switch_360_glcache shadows GL state in DrawBatch,
    // switch_360_ibo draws from a static element buffer.
    const bool glCache = sw("switch_360_glcache"), useIbo = sw("switch_360_ibo");
    xna::SetVitaGlCache(glCache);
    xna::SetVitaIbo(useIbo);
    const bool opaqueDraw = !sw("switch_360_noopaque");  // FW: opaque batches unblended (same picture)
    xna::SetVitaOpaque(opaqueDraw);
    logf_("switches: gltiming=%d glcache=%d ibo=%d opaque=%d", (int)glTiming, (int)glCache, (int)useIbo, (int)opaqueDraw);
    xna::Backend* vita = xna::CreateVitaBackend(W, H);
    DemoPadBackend backend(vita);
    backend.demo = demo;
    backend.music = !noMusic && !noAudio;
    backend.rumble = !sw("switch_360_norumble");  // K19: DualShock vibration on PS TV (the 360's GamePad.SetVibration)
    backend.exactMusicGain = !sw("switch_360_musictenths");  // K25 A/B: the old tenths-rounded music volume
    logf_("switches: norumble=%d warmup=%d musictenths=%d sfxpan=%d", (int)!backend.rumble, (int)sw("switch_360_warmup"),
          (int)!backend.exactMusicGain, (int)sw("switch_360_sfxpan"));
    xna::SetBackend(&backend);

    logf_("stage: content");
    xna::ContentManager content(PACK_DIR);
    logf_("content ok=%d %s textures=%d fonts=%d sounds=%d", (int)content.Ok(), content.Error().c_str(),
          content.Count("texture"), content.Count("font"), content.Count("sound"));
    const bool shotNoFiles = sw("switch_360_nofiles");
    if (!content.Ok() || shotNoFiles) {  // FW: say what is missing, then leave (back to the menu inside the collection)
        for (int i = 0; i < (shotNoFiles ? 61 : 900); i++)
            g_bootShot = shotNoFiles && i == 60, draw_boot_screen(converted ? "Game file not found" : "Conversion failed",
                             converted ? "Put 246447906ABC96AE73DA27729287EDBC1531E4A958 in ux0:data/MinerDigDeepVita/"
                                       : "Check that the file is your Miner Dig Deep package and ux0 has space", -1.0f,
                             converted ? "Steam version: put the game folder in ux0:data/MinerDigDeepVita/pcgame/" : nullptr);
        log_close();
        if (mdd_xgc::in_collection()) mdd_xgc::return_to_menu();
        sceKernelExitProcess(0);
    }
    // Shaders: a pack360/native/shaders override wins, else the copy in the VPK (app0:shaders360).
    if (file_exists(PACK_DIR "shaders/lantern.frag.cg")) content.SetShaderDir(PACK_DIR "shaders");
    else content.SetShaderDir("app0:shaders360");
    mark(4);

    x360::MinorConfig cfg;
    cfg.viewScale = native32 ? 2.0f / 3.0f : 0.75f;  // 36 px tiles (360 view: 15 rows) or the art's native 32 px
    cfg.screenW = (int)(W / cfg.viewScale + 0.5f);
    cfg.screenH = (int)(H / cfg.viewScale);
    cfg.lantern = !noLight;
    cfg.parallax = !noParallax;
    cfg.grassSway = !noGrass;
    cfg.hud = !noHud;
    cfg.rtFlipV = rtFlip;
    cfg.lightExact = sw("switch_360_lightexact");  // original lantern shader path; default is the cheap alpha-disc light (K17)
    cfg.music = !noMusic && !noAudio;
    cfg.asyncSave = !sw("switch_360_syncsave");  // FW: save-file write off the game thread; the switch = the old blocking write
    // K16 A/B switches (all exact; defaults on): batch merging, tile grouping by texture, lantern clip to the lit box.
    cfg.mergeBatches = !sw("switch_360_nomerge");
    cfg.groupTiles = !sw("switch_360_nogroup");
    // perf2 (all exact, default on; the file turns the original code back on): tile sort, particle/boulder compaction, mask reuse.
    cfg.tileSort = !sw("switch_360_tilesort");
    x360::compactUpdates = !sw("switch_360_compact");
    cfg.maskReuse = !sw("switch_360_maskreuse");
    logf_("switches: tilesort_fast=%d compact=%d maskreuse=%d", (int)cfg.tileSort, (int)x360::compactUpdates, (int)cfg.maskReuse);
    cfg.lightClip = !sw("switch_360_noclip");
    // K22 A/B switches (exact): lantern target before the back-buffer clear, lean mask passes, two alternating targets.
    cfg.lightFirst = !sw("switch_360_litlate");
    cfg.litLean = !sw("switch_360_litk17");
    cfg.rtDouble = sw("switch_360_rt2");
    const bool gpuFinish = sw("switch_360_gpufinish");  // diagnostic: glFinish before the swap, timed (no overlap)
    // K25: XNA fixed time step (catch-up Updates when a frame is late, so game speed and dig times do not follow fps);
    // switch_360_onestep = the old one Update per swap.
    const bool oneStep = sw("switch_360_onestep");
    logf_("switches: litlate=%d litk17=%d rt2=%d gpufinish=%d onestep=%d", (int)!cfg.lightFirst, (int)!cfg.litLean,
          (int)cfg.rtDouble, (int)gpuFinish, (int)oneStep);
    // K23 (GPU fill): lit rects per disc instead of one box (exact); presampled dirt atlas (kept only when the boot
    // self-check below finds 0 differing pixels; switch_360_atlasforce keeps it anyway, for a look at what differs).
    cfg.litRects = !sw("switch_360_onebox");
    cfg.dirtAtlas = !sw("switch_360_noatlas");
    const bool atlasForce = sw("switch_360_atlasforce");
    logf_("switches: onebox=%d noatlas=%d atlasforce=%d", (int)!cfg.litRects, (int)!cfg.dirtAtlas, (int)atlasForce);
    // K24 (exact): dirt wholly under the opaque sky is not drawn; switch_360_noskycull = the original draws.
    cfg.skyCull = !sw("switch_360_noskycull");
    logf_("switches: noskycull=%d", (int)!cfg.skyCull);
    // GAME: cost-map test only: leave one draw group out (MinorConfig::costSkip bits).
    cfg.costSkip = (sw("switch_360_skipdirt") ? 1 : 0) | (sw("switch_360_skipcomposite") ? 2 : 0) |
                   (sw("switch_360_skipsky") ? 4 : 0) | (sw("switch_360_skipscenery") ? 8 : 0) |
                   (sw("switch_360_skipempty") ? 16 : 0) | (sw("switch_360_skipobjects") ? 32 : 0);
    logf_("switches: costskip=%d", cfg.costSkip);
    // GAME: X1 (objectives/X1_report.md): cheaper exact routes of the quality-4 lantern shader (rung 4). Only used on the
    // exact path (quality 4 / switch_360_lightexact); no file = rung 4 unchanged. rects = E1 (K23 disc rects), cull = E2
    // (+ per-rect lantern cull), split = E3 (+ constant regions); nofx = E3 without the two constant-alpha programs.
    cfg.lightRoute = sw("switch_lantern_rim") ? 4 : sw("switch_lantern_split") ? 3 : sw("switch_lantern_cull") ? 2 : sw("switch_lantern_rects") ? 1 : 0;
    cfg.lightNoFx = sw("switch_lantern_nofx");
    cfg.lightNoShade = sw("switch_lantern_noshade");  // diagnostic
    cfg.helpOnce = !sw("switch_help_twice");  // S2: on by default (Vita: page 2 32 -> 60 fps, same picture); switch restores the double draw
    cfg.lightBand = sw("switch_lantern_bandb") ? 16 : sw("switch_lantern_banda") ? 8 : 4;
    const bool lanternCheck = sw("switch_lantern_check");  // boot readback: rung 4 vs E1/E2/E3/rung 3
    logf_("switches: x1 lantern route=%d nofx=%d check=%d noshade=%d band=%d", cfg.lightRoute, (int)cfg.lightNoFx,
          (int)lanternCheck, (int)cfg.lightNoShade, cfg.lightBand);
    // K12 button glyphs: Vita symbols by default; switch_glyph_xbox (or the Options item, applyOptions) = original Xbox.
    cfg.glyphStyle = x360::ResolveGlyphStyle(nullptr, DATA_DIR "switch_glyph_xbox");
    x360::setGlyphSwitchPath(DATA_DIR "switch_glyph_xbox");
    logf_("switches: lightexact=%d nomerge=%d nogroup=%d noclip=%d glyphs=%s", (int)cfg.lightExact, (int)!cfg.mergeBatches,
          (int)!cfg.groupTiles, (int)!cfg.lightClip, cfg.glyphStyle == x360::GlyphXbox ? "xbox" : "vita");
    sceIoMkdir(SAVE_PATH("360"), 0777);
    // GAME: DP1 SAVE SAFETY: in plan mode every save and options read/write goes to 360/plan_test/ (never 360/options or
    // 360/Minor); no migration or version choice is written either (game_version.cfg is redirected below).
    const std::string planRoot = SAVE_PATH("360/plan_test");
    if (planMode) {
        sceIoMkdir(planRoot.c_str(), 0777);
        sceIoMkdir((planRoot + "/Minor").c_str(), 0777);
        cfg.saveDir = planRoot + "/Minor";
    } else {
        sceIoMkdir(SAVE_PATH("360/Minor"), 0777);
        cfg.saveDir = SAVE_PATH("360/Minor");
    }
    cfg.trialMap = PACK_DIR "Resources/trial_map.sav";
    if (!sw("switch_360_nosaverecover")) {  // GAME: X2 restore a save cut mid-write (see recoverSaveSlots)
        const int rec = x360::recoverSaveSlots(cfg.saveDir);
        if (rec) logf_("x360 save: %d slot(s) restored from .bak", rec);
    }
    logf_("view %dx%d logic px, scale %.4f", cfg.screenW, cfg.screenH, cfg.viewScale);

    // Menus: K9 (splash, main, options, save, load, credits, help) and K11 (shop, inventory, tutorial, teleporter,
    // unconscious, reset, found crystal). A state without a registered menu gets the K8 stub (menus_slice.cpp).
    x360::registerMenus1();
    x360::registerMenus2();
    x360::tutorialPageHook = x360::tutorialScreenNumber;
    x360::crystalCameraHook = x360::foundCrystalMovesCamera;
    x360::CrystalHooks& ch = x360::crystalHooks();
    ch.stopAllMusic = [](x360::Minor& m) { m.stopAboveBelowMusic(); };
    ch.startFinalMusic = [](x360::Minor& m) { m.startFinalMusic(); };
    ch.stopFinalMusic = [](x360::Minor& m) { m.stopFinalMusic(); };
    x360::MenuHooks& hooks = x360::menuHooks();
    hooks.introPlaying = [](x360::Minor& m) { return m.introPlaying(); };
    hooks.introStart = [](x360::Minor& m) { m.startIntroMusic(); };
    hooks.introStop = [](x360::Minor& m) { m.stopIntroMusic(); };
    x360::setOptionsPath(planMode ? (planRoot + "/options").c_str() : SAVE_PATH("360/options"));
    x360::setOptionsAsync(cfg.asyncSave);  // FW: same switch as the save file (switch_360_syncsave = direct write)
    x360::setGameVersionPath(planMode ? (planRoot + "/game_version.cfg").c_str() : SAVE_PATH("game_version.cfg"));
    // GAME: L1k main-menu "Play PC version (extra)": only with the PC game's pack; writes game_version.cfg
    // (game_version=pc + one-shot next=pc), the menu then leaves through ExitGame and the end of main360 relaunches.
    // FW: stat the card once, not on every pause-menu build
    hooks.pcAvailable = []() {
        static const bool ok = file_exists(DATA_DIR "pack/pack.json");
        return ok;
    };
    hooks.switchToPc = [](x360::Minor&) {
        if (g_planMode) { logf_("plan mode: switch to pc ignored (nothing is written)"); return; }  // DP1 save safety
        const bool ok = game_select::request_switch(SAVE_PATH("game_version.cfg"), true);
        logf_("switch to pc: game_version.cfg written ok=%d; leaving to relaunch", (int)ok);
        g_switchToPc = true;
    };
    x360::Minor game(content, cfg);
    game.log = logf_;
    // FW: per-section GPU ms (switch_360_gpufinish): Minor syncs the GPU at the end of the lit-target scene.
    if (gpuFinish) game.gpuSync = []() { glFinish(); };
    if (audioRc == 0) xna::UserVolumeHook = audio_set_user_gains;  // K25 Options volumes -> mixer (before applyOptions)
    x360::setOptionsLog([](const char* s) { logf_("%s", s); });  // GAME: "[opt] name old->new" lines
    x360::applyOptions(game);
    logf_("stage: LoadContent");
    mark(5);
    std::string err;
    bool contentOk = content.Ok() && game.LoadContent(&err);
    logf_("LoadContent %d %s", (int)contentOk, err.c_str());
    if (!contentOk && !planMode && !autoplayOn) {  // R6: a damaged pack says so, then leaves (test plans keep the old loop)
        for (int i = 0; i < 600; i++)
            draw_boot_screen("Game files are missing or damaged",
                             "Delete ux0:data/MinerDigDeepVita/pack360 and start the game again", -1.0f);
        log_close();
        if (mdd_xgc::in_collection()) mdd_xgc::return_to_menu();
        sceKernelExitProcess(0);
    }
    if (contentOk && game.dirtAtlasOn()) {
        // K23 self-check: a grid of dirt tiles (every texture, colour, quarter phase) drawn the original way and from the
        // atlas, into the lantern target and the back buffer, read back and compared. Any difference: original draws.
        const unsigned long long c0 = sceKernelGetProcessTimeWide();
        const x360::DirtAtlasCheck ck = game.checkDirtAtlas(true);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        // GAME: S25: one level (of 255) off in under 1% of the pixels cannot be seen and saves GPU time (PS TV: 0.17%).
        // switch_360_atlasexact = keep the atlas only when every pixel is equal.
        const bool same = ck.diff == 0 || (!sw("switch_360_atlasexact") && ck.maxDiff <= 1 && ck.diff < ck.covered / 100);
        const bool keep = (ck.ran && same && ck.covered > ck.px / 4) || atlasForce;
        if (!keep) game.dropDirtAtlas();
        logf_("x360 k23 atlas check: ran=%d tiles=%d px=%ld covered=%ld diff=%ld max=%d ms=%.1f -> %s", (int)ck.ran,
              ck.tiles, ck.px, ck.covered, ck.diff, ck.maxDiff, (double)(sceKernelGetProcessTimeWide() - c0) / 1000.0, keep ? "atlas ON" : "atlas OFF (original)");
    }
    if (contentOk && lanternCheck) {
        // GAME: X1 self-check: six game-like light scenes over fixed lit/dirt patterns, every route into an FBO and the
        // back buffer, read back and compared per channel with rung 4. Expect 0 for e1/e2/e3/e3nofx, <= 2 LSB for rung3.
        const std::vector<x360::Minor::LightCheck> lc = game.checkLanternRoutes();
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (lc.empty()) logf_("x360 x1 check: not run (no lantern effect or target)");
        for (const x360::Minor::LightCheck& c : lc)
            logf_("x360 x1 check %s: ran=%d px=%ld diff_px=%ld max=%d/%d/%d/%d mean=%.4f/%.4f/%.4f/%.4f ms=%.1f", c.name,
                  (int)c.ran, c.px, c.diffPx, c.maxDiff[0], c.maxDiff[1], c.maxDiff[2], c.maxDiff[3], c.meanDiff[0],
                  c.meanDiff[1], c.meanDiff[2], c.meanDiff[3], c.ms);
    }
    mark(6);
    if (contentOk && audioRc == 0)
        for (const std::string& s : game.sfxStems) audio_preload(s.c_str());
    audio_set_music_hold(0);
    mark(7);
    // switch_360_warmup (K19 A/B): every program x blend x target kind drawn once, invisibly, over 3 swapped black
    // frames before the game starts, so a first-use cost (vitaGL shader build / program patch) is paid here.
    if (contentOk && sw("switch_360_warmup")) {
        int draws = 0;
        for (int i = 0; i < 3; i++) {
            draws += game.warmUp();
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            xna::VitaInvalidateGlCache();
            vglSwapBuffers(GL_FALSE);
            mark(8);
            logf_("x360 warmup round=%d draws=%d ms=%.1f", i, draws, lp[8] - (i ? lp[9] : lp[7]));
            lp[9] = lp[8];
        }
    }
    mark(8);
    game.Initialize();
    logf_("stage: new game");
    if (contentOk) {
        if (trial && game.loadTrialGame(cfg.trialMap)) {
            logf_("boot: trial map");
        } else if (bootLoad && game.loadGame(x360::kSlotFile)) {
            game.forceState(x360::GameState::GameLoop);
            logf_("boot: loaded %s", x360::kSlotFile);
        } else if (quick) {
            game.newGame();
            game.forceState(x360::GameState::GameLoop);
            if (kit && game.player) x360::giveTestKit(*game.player);
            logf_("boot: new game (switch_360_quick/demo/kit)");
        } else {
            logf_("boot: splash screen");  // Initialize's SplashScreen state: the splash builds the map, Start -> main menu
        }
    }
    logf_("stage: init done");
    // FW: per-scene frame-time recorder + quality ladder sweep (mixed with game logic). The game runs its own loop (not
    // xna::Game::Tick), so the PerfRecorder is fed here once per swap. Scene = game state (+ surface/mine in GameLoop).
    // perf.txt (ux0:data/MinerDigDeepVita/) gets one line per scene end and per sweep step. Files in DATA_DIR:
    // switch_360_qsweep = QualityAdvisor climbs from rung 0 (10 s per rung) and settles; quality_level.txt = a fixed rung.
    xna::PerfRecorder perf;
    perf.enabled = true;
    static const std::string perfFile = mdd_xgc::log_path("perf.txt");
    const char* const perfPath = perfFile.c_str();
    const bool qSweep = contentOk && file_exists(DATA_DIR "switch_360_qsweep");
    xna::QualityAdvisor adv;
    adv.maxLevel = contentOk ? game.maxQuality() : 0;
    // vsync-locked (60 Hz) frame time never drops below 16.7 ms, so the default "up when 1% low <= 14.5 ms" can never fire here (perf5 sweep stayed at rung 0): up when the 1% low is within 1.2 ms of one vblank, down above 18.5 as before.
    adv.upBelowMs = 17.9;
    if (contentOk) {
        int q = game.maxQuality() >= 3 ? 3 : game.maxQuality();  // shipped default = rung 3
        if (FILE* qf = fopen(LOG_PATH("quality_level.txt"), "r")) {
            int v = -1;
            if (fscanf(qf, "%d", &v) == 1 && v >= 0) q = v;
            fclose(qf);
        }
        if (qSweep) q = 0;
        game.setQuality(q);
        adv.level = game.quality();
        logf_("quality: rung %d of %d sweep=%d", game.quality(), adv.maxLevel, (int)qSweep);
    }
    std::string perfScene;
    int perfSkip = 0;
    const auto perfFlush = [&](const char* why) {
        if (clean) return;  // clean run: no perf file writes
        if (perf.Stats().frames < 120) return;  // too short to mean anything
        char label[160];
        snprintf(label, sizeof label, "build=rel2 scene=%s q=%d/%d %s", perfScene.c_str(), game.quality(), adv.maxLevel, why);
        perf.WriteSummary(perfPath, label);
    };
    mark(9);
    {
        const xna::VitaGpuStats& vs = xna::VitaStats();
        logf_("x360 load_ms boot vglinit=%.0f first_boot=%.0f audio_init=%.0f manifest=%.0f menus=%.0f loadcontent=%.0f "
              "sfx_preload=%.0f warmup=%.0f init_newgame=%.0f total=%.0f png_decode=%.0f tex_upload=%.0f textures=%u",
              lp[1] - lp[0], lp[2] - lp[1], lp[3] - lp[2], lp[4] - lp[3], lp[5] - lp[4], lp[6] - lp[5], lp[7] - lp[6],
              lp[8] - lp[7], lp[9] - lp[8], lp[9] - lp[0], vs.decodeMs, vs.texUploadMs, vs.texUploads);
    }
    static float cleanMs[108000];  // clean run: frame intervals (30 min at 60 fps), dumped once at exit
    unsigned cleanN = 0;
    std::vector<std::pair<unsigned, std::string>> cleanMarks;  // FW: first frame and name of each script mark
    cleanMarks.reserve(256);
    unsigned slowLines = 0;  // K19 per-frame lines: the first 5 frames and slow ones (capped)
    log_start(syncLog);
    if (clean) { logf_("[run] clean=1"); printf("[run] clean=1\n"); }
    logf_("log: %s start_rc=0x%x", g_logAsync ? "async (mdd_log thread, 100 ms batches)" : "sync (per-line fflush)",
          (unsigned)g_logStartRc);
    // GAME: perf2 measurements (one line each) that decide items 5 and 7: what a timer call and a card stat cost here.
    {
        unsigned long long t0 = sceKernelGetProcessTimeWide(), sink = 0;
        for (int i = 0; i < 10000; i++) sink += sceKernelGetProcessTimeWide();
        const unsigned long long t1 = sceKernelGetProcessTimeWide();
        logf_("x360 cost: timer_call 10000 calls = %.3f us/call (sink %llu)", (double)(t1 - t0) / 10000.0, sink & 1);
        double mn = 1e9, mx = 0, sum = 0;
        for (int i = 0; i < 100; i++) {
            const unsigned long long a = sceKernelGetProcessTimeWide();
            (void)file_exists(LOG_PATH("quit_request"));
            const double ms = (double)(sceKernelGetProcessTimeWide() - a) / 1000.0;
            sum += ms;
            if (ms < mn) mn = ms;
            if (ms > mx) mx = ms;
        }
        logf_("x360 cost: file_exists ux0 100 calls min=%.3f avg=%.3f max=%.3f ms", mn, sum / 100.0, mx);
    }
    const bool ioPoll = !sw("switch_360_noiopoll");  // perf2 item 5, default ON since 2026-11-28 (4 of 4 runs without it had a 120-200 ms hitch entering the mine, 0 of 1 with): stat the request files off the game thread; switch_360_noiopoll = the original game-thread stat
    const bool ioPollOn = ioPoll && poll_start();
    logf_("switches: iopoll=%d (thread %s)", (int)ioPoll, ioPollOn ? "started" : "off");
    double beatAudioMs = 0, beatAudioMax = 0;  // K21: audio_update ms per call, avg/max per heartbeat
    // K22: glFinish time per frame (switch_360_gpufinish) and the lantern target bind+clear (where a CPU wait for the
    // GPU used to land: 5-12 ms a frame in the 16:29 run).
    double beatGpuTail = 0, beatGpuTailMax = 0, beatLitClearMax = 0;

    unsigned long long frame = 0, lastBeat = sceKernelGetProcessTimeWide(), lastFrame = lastBeat;
    unsigned beatFrames = 0, beats = 0, slowFrames = 0;
    double beatWorkMs = 0, beatMaxMs = 0;
    x360::FixedStep fixedStep;
    unsigned long long lastTick = lastBeat;
    unsigned beatSteps = 0, beatMaxSteps = 0;  // Updates run in this heartbeat (60 per second = full game speed)
    x360::AutoplayStats apStats;  // K20: `x360 autoplay t=..` every 10 s while a script was loaded
    apStats.start(lastBeat);
#define FIRST_FRAMES_STEP(s) do { if (frame < 3) logf_("stage: frame %llu %s", frame, s); } while (0)
    // GAME: DP1 scene bookkeeping (dense_plan.h): STEP-BEGIN at a `scene` command, the STEP line when the scene ends.
    x360::dense_plan::SceneStats planStats;
    int planStep = 0;
    std::string planName;
    bool planNoshot = false, planOpen = false;
    const auto planEndScene = [&]() {
        if (!planOpen) return;
        plan_log(planStats.line(planStep, planName));
        planOpen = false;
    };
    for (;;) {
        if (planFailed || (planMode && !contentOk)) break;  // the plan did not parse / no content: PLAN-END below
        // request files: a stat per 15 frames, not per frame (card IO on the game thread)
        const bool pollFiles = frame % 15 == 0;
        if (ioPollOn ? g_pollQuitReq != 0 : (pollFiles && file_exists(LOG_PATH("quit_request")))) {
            sceIoRemove(LOG_PATH("quit_request"));
            logf_("quit requested after %llu frames", frame);
            break;
        }
        if (game.exitRequested()) {
            logf_("exit from the game after %llu frames", frame);
            break;
        }
        x360::AutoplayFrame apf;
        backend.guideOn = mdd_guide::input(&backend.guideButtons);
        if (autoplayOn && contentOk) {
            apf = autoplay.begin(game);
            for (const std::string& l : apf.logs) {
                logf_("x360 autoplay: %s (frame %llu)", l.c_str(), frame);
                if (clean) cleanMarks.emplace_back(cleanN, l);
            }
            if (planMode) {
                for (const x360::AutoplayScene& sc : apf.scenes) {  // ends the current scene, starts the next
                    planEndScene();
                    planStep++;
                    planName = sc.name;
                    planNoshot = sc.noshot;
                    plan_log(x360::dense_plan::stepBeginLine(planStep, planName, planNoshot));
                    planStats.begin(sceKernelGetProcessTimeWide());
                    planOpen = true;
                }
            }
            if (apf.quit) {
                logf_("x360 autoplay: quit after %llu frames", frame);
                break;
            }
            if (planMode && autoplay.ended()) break;  // the end of the script ends the last scene
            backend.autoplay = apf.scripted;
            backend.autoPad = apf.pad;
        }
        const unsigned b0 = backend.batches, q0 = backend.quads;
        unsigned long long t0 = sceKernelGetProcessTimeWide(), ta = t0, tu = t0;
        xna::VitaStats().resetFrame();
        xna::VitaStats().frame = (unsigned)frame;
        FIRST_FRAMES_STEP("audio_update");
        if (audioRc == 0) audio_update();
        ta = sceKernelGetProcessTimeWide();
        const double audioMs = (ta - t0) / 1000.0;
        beatAudioMs += audioMs;
        if (audioMs > beatAudioMax) beatAudioMax = audioMs;
        if (contentOk) {
            FIRST_FRAMES_STEP("update");
            int steps = 1;
            if (!oneStep) {  // XNA Game.Tick: as many 1/60 s steps as real time has passed (at most 500 ms of them)
                unsigned long long nowT = sceKernelGetProcessTimeWide();
                steps = fixedStep.tick(nowT - lastTick);
                lastTick = nowT;
                while (steps == 0) {  // early frame: XNA sleeps off the rest of the step
                    sceKernelDelayThread((SceUInt)fixedStep.waitMicros());
                    nowT = sceKernelGetProcessTimeWide();
                    steps = fixedStep.tick(nowT - lastTick);
                    lastTick = nowT;
                }
            }
            for (int i = 0; i < steps; i++) game.Update(16);  // ElapsedGameTime.Milliseconds = 16 every step, as on the 360
            beatSteps += (unsigned)steps;
            if ((unsigned)steps > beatMaxSteps) beatMaxSteps = (unsigned)steps;
            tu = sceKernelGetProcessTimeWide();
            FIRST_FRAMES_STEP("draw");
            game.Draw(16);
        } else {
            glClearColor(0.3f, 0.0f, 0.0f, 1.0f);  // content missing: red screen, see vita.log
            glClear(GL_COLOR_BUFFER_BIT);
            xna::VitaInvalidateGlCache();
        }
        if (backend.demo) backend.demoFrame++;
        if (!clean && (ioPollOn ? __sync_bool_compare_and_swap(&g_pollShotReq, 1, 2)
                     : (pollFiles && file_exists(LOG_PATH("screenshot_request"))))) {
            const unsigned long long s0 = sceKernelGetProcessTimeWide();
            write_screenshot();
            xna::VitaInvalidateGlCache();  // external GL use
            sceIoRemove(LOG_PATH("screenshot_request"));
            g_pollShotReq = 0;
            lastTick += sceKernelGetProcessTimeWide() - s0;  // a capture is not game time (no catch-up for it)
            perf.Pause();  // a capture is not a frame (autoplay shots showed up as the 46 ms "worst frame")
        }
        double gpuTailMs = -1.0;
        if (gpuFinish) {  // K22 diagnostic: how long the GPU still works on this frame once the CPU has issued it
            const unsigned long long g0 = sceKernelGetProcessTimeWide();
            glFinish();
            gpuTailMs = (sceKernelGetProcessTimeWide() - g0) / 1000.0;
            beatGpuTail += gpuTailMs;
            if (gpuTailMs > beatGpuTailMax) beatGpuTailMax = gpuTailMs;
        }
        if (game.lastLitMs[0] > beatLitClearMax) beatLitClearMax = game.lastLitMs[0];
        unsigned long long t1 = sceKernelGetProcessTimeWide();
        unsigned long long shotUs = 0;  // capture time inside this frame (not part of the scene's statistics)
        if (!clean && planMode && planOpen && apf.sceneLast && !planNoshot) {  // DP1: the scene's last frame
            const std::string path = mdd_xgc::log_path(x360::dense_plan::shotRelPath(planStep).c_str());
            const unsigned long long s0 = sceKernelGetProcessTimeWide();
            write_screenshot(path.c_str());
            xna::VitaInvalidateGlCache();  // external GL use
            lastTick += sceKernelGetProcessTimeWide() - s0;
            shotUs += sceKernelGetProcessTimeWide() - s0;
            perf.Pause();
            logf_("x360 plan: shot %s (frame %llu)", path.c_str(), frame);
        }
        if (!clean) for (const std::string& n : apf.shots) {  // after t1: a capture is not counted as work
            std::string path = mdd_xgc::log_path("shot_") + n + ".bmp";
            const unsigned long long s0 = sceKernelGetProcessTimeWide();
            write_screenshot(path.c_str());
            lastTick += sceKernelGetProcessTimeWide() - s0;
            shotUs += sceKernelGetProcessTimeWide() - s0;
            perf.Pause();  // a capture is not a frame (autoplay shots showed up as the 46 ms "worst frame")
            logf_("x360 autoplay: shot %s (frame %llu)", path.c_str(), frame);
        }
        // FW: keep the screen on (no power tick = the app is suspended mid-run and looks frozen)
        if (frame % 240 == 0) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        FIRST_FRAMES_STEP("swap");
        unsigned long long guidePaused; const int leave = mdd_guide::frame(&guidePaused);   // FW: collection Guide
        if (guidePaused) { lastTick += guidePaused; perf.Pause(); }
        if (leave) { if (leave == mdd_guide::TURN_OFF) mdd_xgc::turn_off() = true; break; }
        vglSwapBuffers(GL_FALSE);
        {   // GAME: dev fps cap (devtune.h fps = fraction of 60): extra vblank waits after the swap; the fixed step
            // catches up (2 steps per frame at 30). 0 = vsync off only (the fixed step still caps at 60). Default 1 = untouched.
            static bool vsyncOn = true;
            const float fp = x360::g_dev.fps;
            if (fp <= 0.0f && vsyncOn) { vglWaitVblankStart(GL_FALSE); vsyncOn = false; logf_("[opt] fps_cap vsync off"); }
            else if (fp > 0.0f && !vsyncOn) { vglWaitVblankStart(GL_TRUE); vsyncOn = true; logf_("[opt] fps_cap vsync on"); }
            for (int k = 0, extra = x360::fpsExtraVblanks(fp); k < extra; k++) sceDisplayWaitVblankStart();
        }
        const unsigned long long ts = sceKernelGetProcessTimeWide();
        // GAME: S1 under autoplay every missed vblank (>20 ms) is logged, to place the dig start's slow frames
        // Under autoplay the whole frame interval counts, as slowFrames does: gap = time spent before t0.
        if (!clean && (frame < 5 || ((ts - (autoplayOn ? lastFrame : t0)) > (autoplayOn ? 20000u : 40000u) && slowLines < 300))) {
            // K19: where a slow frame went. gl = time inside the backend's GL calls (bind / state+uniforms / draw /
            // clear); parts = Minor::Draw's world, menu, fader, flush; sections = drawGame's lit .. gui.
            slowLines++;
            const xna::VitaGpuStats& vs = xna::VitaStats();
            const double* dp = game.lastDrawPartMs;
            const double* sc = game.lastSectionMs;
            const double* lm = game.lastLitMs;
            logf_("x360 frame %llu ms audio=%.1f update=%.1f draw=%.1f swap=%.1f | gl bind=%.1f setup=%.1f "
                  "draw=%.1f clear=%.1f batches=%u max=%.1f slow=%u new_combos=%u | parts world=%.1f menu=%.1f "
                  "fader=%.1f flush=%.1f | lit=%.1f dirt=%.1f lamp=%.1f scene=%.1f gui=%.1f state=%s | "
                  "litpass rt_clear=%.1f full=%.1f mask=%.1f rt_flush=%.1f bb_clear=%.1f comp=%.1f gpu_tail=%.1f | "
                  "audio_beat avg=%.3f max=%.2f gap=%.1f",
                  frame, (ta - t0) / 1000.0, (tu - ta) / 1000.0, contentOk ? (t1 - tu) / 1000.0 : 0.0,
                  (ts - t1) / 1000.0, vs.bindMs, vs.setupMs, vs.drawMs, vs.clearMs, vs.batches, vs.maxBatchMs,
                  vs.slowBatches, vs.newCombos, dp[0], dp[1], dp[2], dp[3], sc[0], sc[1], sc[2], sc[3], sc[4],
                  x360::gameStateName(game.getGameState()), lm[0], lm[1], lm[2], lm[3], lm[4], lm[5], gpuTailMs,
                  beatAudioMs / (beatFrames + 1), beatAudioMax, (t0 - lastFrame) / 1000.0);
        }
        double work = (t1 - t0) / 1000.0;
        beatWorkMs += work;
        if (work > beatMaxMs) beatMaxMs = work;
        unsigned long long now = sceKernelGetProcessTimeWide();
        if (clean && cleanN < sizeof cleanMs / sizeof cleanMs[0]) cleanMs[cleanN++] = (now - lastFrame) / 1000.0f;
        if (now - lastFrame > 20000) slowFrames++;  // a frame longer than 20 ms = a missed vblank (caught up by steps)
        lastFrame = now;
        if (planOpen) planStats.addFrame(now, work, contentOk ? (t1 - tu) / 1000.0 : 0.0, shotUs);
        if (autoplayOn && !clean &&
            apStats.addFrame(now, work, contentOk ? (t1 - tu) / 1000.0 : 0.0, backend.batches - b0, backend.quads - q0)) {
            const x360::Player* p = game.player.get();
            char tail[200];
            snprintf(tail, sizeof tail, "depth=%d open_tiles=%d script_frame=%d state=%s",
                     p ? (int)(p->position.Y / 48.0f) - x360::earthTop : 0,
                     game.world ? x360::countOpenTiles(*game.world) : 0, autoplay.scriptFrames(),
                     x360::gameStateName(game.getGameState()));
            logf_("%s", apStats.line(tail).c_str());
        }
        // FW: perf scene tracking + sweep step (mixed with game logic)
        if (perfSkip > 0) { perfSkip--; perf.Pause(); } else perf.Frame(now);  // after a rung change the previous rung's GPU backlog must not be scored
        if (contentOk) {
            const x360::GameState st = game.getGameState();
            const x360::Player* pp = game.player.get();
            char key[64];
            snprintf(key, sizeof key, "%s%s", x360::gameStateName(st),
                     st == x360::GameState::GameLoop ? ((pp && (int)(pp->position.Y / 48.0f) - x360::earthTop > 0) ? "/mine" : "/surface") : "");
            if (perfScene != key) {
                perfFlush("scene end");
                perfScene = key;
                adv.Unlock();
                perf.Pause();
                perf.Reset();
            } else if (qSweep && frame % 30 == 0) {
                const int before = adv.level;
                const xna::QualityAdvice a = adv.Advise(perf.Stats());
                if (a != xna::QualityAdvice::Hold) {
                    char why[48];
                    snprintf(why, sizeof why, "sweep %s -> q=%d", a == xna::QualityAdvice::Up ? "up" : "down", adv.level);
                    perf.WriteSummary(perfPath, (std::string("build=rel2 scene=") + perfScene + " q=" + std::to_string(before) + " " + why).c_str());
                    game.setQuality(adv.level);
                    perfSkip = 20;
                    perf.Pause();
                    perf.Reset();
                    logf_("quality: %s scene=%s settled=%d", why, perfScene.c_str(), (int)adv.settled());
                }
            }
        }
        frame++;
        beatFrames++;
        if (now - lastBeat >= 1000000) {
            const x360::Player* p = game.player.get();
            if (verboseLog) logf_("heartbeat %u frames=%llu fps=%u work_ms avg=%.2f max=%.2f slow=%u state=%s pos=%.1f,%.1f depth=%d "
                  "money=%d items=%d oil=%d parts=%d boulders=%d batches=%u quads=%u music=%s demo=%d "
                  "audio_ms avg=%.3f max=%.2f log_ms max=%.1f log_pend=%u log_drop=%u gpu_tail avg=%.2f max=%.2f "
                  "lit_wait max=%.1f steps=%u max_steps=%u slowly=%d",
                  ++beats, frame, beatFrames, beatFrames ? beatWorkMs / beatFrames : 0.0, beatMaxMs, slowFrames,
                  x360::gameStateName(game.getGameState()), p ? p->position.X : 0.0f, p ? p->position.Y : 0.0f,
                  p ? (int)(p->position.Y / 48.0f) - x360::earthTop : 0, p ? p->getMoney() : 0,
                  p ? p->getItemCount() : 0, p ? p->getLanternOilAmount() : 0, game.partSys.count(),
                  game.world ? (int)game.world->getBoulders().size() : 0, backend.batches / (beatFrames ? beatFrames : 1),
                  backend.quads / (beatFrames ? beatFrames : 1), game.currentTrack().c_str(), (int)backend.demo,
                  beatFrames ? beatAudioMs / beatFrames : 0.0, beatAudioMax, g_logWriteUsMax / 1000.0,
                  g_logRing.pending(), g_logRing.dropped, beatFrames ? beatGpuTail / beatFrames : 0.0, beatGpuTailMax,
                  beatLitClearMax, beatSteps, beatMaxSteps, (int)fixedStep.isRunningSlowly);
            beatSteps = beatMaxSteps = 0;
            g_logWriteUsMax = 0;
            beatGpuTail = beatGpuTailMax = beatLitClearMax = 0;
            beatAudioMs = 0; beatAudioMax = 0;
            beatFrames = 0; beatWorkMs = 0; beatMaxMs = 0; slowFrames = 0; backend.batches = 0; backend.quads = 0;
            lastBeat = now;
        }
    }
    game.joinSave();  // FW: the exit and relaunch below skip destructors: finish a pending save write first
    x360::flushOptions();
    if (planMode) {  // GAME: DP1: the last scene ends with the loop
        planEndScene();
        plan_log(x360::dense_plan::planEndLine());
        if (g_planLog) { fclose(g_planLog); g_planLog = nullptr; }
    }
    if (clean && cleanN > 0) {  // one summary line for the whole run
        std::vector<float> v(cleanMs, cleanMs + cleanN);
        std::sort(v.begin(), v.end());
        double sum = 0; unsigned h17 = 0, h33 = 0;
        for (float m : v) { sum += m; if (m > 16.8f) h17++; if (m > 33.4f) h33++; }
        logf_("x360 clean fps=%.2f p99=%.2f worst=%.2f hitch17=%u hitch33=%u frames=%u", 1000.0 * v.size() / sum,
              v[(size_t)((v.size() - 1) * 0.99)], v.back(), h17, h33, cleanN);
        for (unsigned i = 0; i < cleanN; i++)  // where the >33 ms frames are, printed only at exit
            if (cleanMs[i] > 33.4f) logf_("x360 clean spike frame=%u ms=%.2f", i, cleanMs[i]);
        // FW: worst frame per script mark; under = worst of the frames that are not over 33.4 ms
        for (size_t k = 0; k < cleanMarks.size(); k++) {
            const unsigned a = cleanMarks[k].first, b = k + 1 < cleanMarks.size() ? cleanMarks[k + 1].first : cleanN;
            if (b <= a) continue;
            std::vector<float> s(cleanMs + a, cleanMs + b);
            std::sort(s.begin(), s.end());
            float under = 0; unsigned o17 = 0, o33 = 0; double t = 0;
            for (float m : s) { t += m; if (m > 33.4f) o33++; else under = m; if (m > 17.5f) o17++; }
            logf_("x360 clean scene frames=%u fps=%.2f p99=%.2f worst=%.2f under=%.2f over17.5=%u over33.4=%u name=%s", b - a,
                  1000.0 * s.size() / t, s[(size_t)((s.size() - 1) * 0.99)], s.back(), under, o17, o33,
                  cleanMarks[k].second.c_str());
        }
    }
    perfFlush("exit");
    backend.SetVibration(0, 0.0f, 0.0f);  // a pad must not keep rumbling after the game quits
    xna::SetBackend(nullptr);
    if (audioRc == 0) audio_shutdown();
    shot_close();
    logf_("x360 shot: %u written, last %.1f ms rc=0x%x", g_shotCount, g_shotLastUs / 1000.0, g_shotLastRc);
    poll_stop();
    if (g_switchToPc) logf_("switch to pc: relaunching %s", mdd_xgc::self_path());
    log_close();
    if (g_switchToPc) {  // GAME: L1k relaunch as the PC game; on failure the choice is saved: ask for a restart
        const int rc = x360_relaunch_self();
        if (FILE* f = fopen(LOG_PATH("vita.log"), "a")) { fprintf(f, "switch to pc: relaunch FAILED rc=0x%08x\n", rc); fclose(f); }
        for (int i = 0; i < 300; i++) draw_boot_screen("Please restart the game", "The PC version starts next time", -1.0f);
    }
    mdd_xgc::return_to_menu();  // FW: collection only
    sceKernelExitProcess(0);  // as main.cpp: leave vitaGL to the OS
    return 0;
}

#else  // host builds: the 360 game runs only through its tests there

bool x360_selected(void) { return false; }
const char* x360_select_reason(void) { return "host build"; }
const char* x360_launch_param(void) { return ""; }
int x360_select_migrated(void) { return 0; }
int x360_relaunch_self(void) { return -1; }
int main360(void) { return 0; }

#endif

// Link padding (vita-elf-create fails with "segment 1 overlaps" when the code segment ends exactly where data starts; see VITA_PROFILE.md).
extern "C" const unsigned char g_mdd_link_pad[18492] __attribute__((used)) = {1};
