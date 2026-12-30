// FW: vitaGL draw backend + pause loop for the shared Guide (xgc/guide, copied unchanged from xna-games-collection).
#include "mdd_guide.h"
#include "../collection.h"
#include <vitaGL.h>
#include <psp2/ctrl.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" {
#include "guide/guide.h"
}

namespace {
const int W = 960, H = 544;
int g_leave = mdd_guide::NONE;

int tex_new(const void* px, int w, int h) {
    GLuint t = 0; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return (int)t;
}
// XTX1: "XTX1", w, h, format (1 = A8, else RGBA8).
int tex_load(void*, const char* path, int* w, int* h) {
    static int tex, tw, th;   // one asset (the font); guide_init asks again on reload
    if (!tex) {
        FILE* f = fopen(path, "rb"); unsigned char hd[16]; unsigned W_, H_, fmt;
        if (!f) return 0;
        if (fread(hd, 1, 16, f) != 16 || memcmp(hd, "XTX1", 4)) { fclose(f); return 0; }
        memcpy(&W_, hd + 4, 4); memcpy(&H_, hd + 8, 4); memcpy(&fmt, hd + 12, 4);
        const size_t n = (size_t)W_ * H_, in = fmt == 1 ? n : n * 4;
        unsigned char* px = (unsigned char*)malloc(n * 4);
        if (px && fread(px + n * 4 - in, 1, in, f) == in) {
            if (fmt == 1) for (size_t i = 0; i < n; i++) { unsigned char a = px[n * 3 + i]; unsigned v = 0x00ffffffu | ((unsigned)a << 24); memcpy(px + i * 4, &v, 4); }
            tex = tex_new(px, (int)W_, (int)H_); tw = (int)W_; th = (int)H_;
        }
        free(px); fclose(f);
    }
    *w = tw; *h = th; return tex;
}
void draw_quad(void*, int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, const uint32_t c[4], int flags) {
    const float p[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    float uv[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
    if (flags & 1) { const float r[8] = {u1, v0, u1, v1, u0, v0, u0, v1}; memcpy(uv, r, sizeof uv); }
    if (tex) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, (GLuint)tex); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glTexCoordPointer(2, GL_FLOAT, 0, uv); }
    else { glDisable(GL_TEXTURE_2D); glDisableClientState(GL_TEXTURE_COORD_ARRAY); }
    glVertexPointer(2, GL_FLOAT, 0, p); glColorPointer(4, GL_UNSIGNED_BYTE, 0, c);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
void clip(void*, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) { glDisable(GL_SCISSOR_TEST); return; }
    glEnable(GL_SCISSOR_TEST); glScissor(x, H - y - h, w, h);
}
int no_backdrop(void*) { return 0; }   // the frozen frame is drawn by pause() itself
void flush(void*) {}

int env_clock(void*, int* h, int* m, int* d, int* mo) {
    SceDateTime t; if (sceRtcGetCurrentClockLocalTime(&t) < 0) return 0;
    *h = t.hour; *m = t.minute; *d = t.day; *mo = t.month; return 1;
}
int env_battery(void*, int* pct, int* charging) {
    const int p = scePowerGetBatteryLifePercent(); if (p < 0) return 0;
    *pct = p; *charging = scePowerIsBatteryCharging() ? 1 : 0; return 1;
}
const char* env_profile(void*) {   // name= of the collection's active profile
    static char name[64];
    FILE* f = fopen("ux0:data/xcc/profile_active.txt", "r");
    char line[128];
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "name=", 5)) { snprintf(name, sizeof name, "%s", line + 5); name[strcspn(name, "\r\n")] = 0; }
    if (f) fclose(f);
    return name[0] ? name : nullptr;
}
const char* env_title(void*) { return "Miner Dig Deep"; }   // GAME: shown in the Guide
int env_can(void*, int act) { return act == GA_DASHBOARD || act == GA_TURN_OFF || act == GA_SETTING || act == GA_LAUNCH; }
void env_action(void*, int act, int arg) {
    // FW: GUIDE-QUICKLAUNCH: the collection loader reads this file at start and launches that game
    if (act == GA_LAUNCH) {
        const char* nm = guide_cfg_game_name(arg);
        FILE* f = (nm && *nm) ? fopen("ux0:data/xcc/quicklaunch.txt", "wb") : nullptr;
        if (f) { fprintf(f, "%s\n", nm); fclose(f); g_leave = mdd_guide::HOME; }
        return;
    }
    if (act == GA_DASHBOARD) g_leave = mdd_guide::HOME;
    if (act == GA_TURN_OFF) g_leave = mdd_guide::TURN_OFF;
    if (act == GA_SETTING) guide_write_cfg(mdd_xgc::log_path("guide.cfg").c_str(), "Miner Dig Deep");
}

// Test hook: <log dir>/guide_test holding "close" or "home" opens the Guide after 600 frames, saves guide_shot.bmp, then does that.
int g_test;   // 0 off, 1 close, 2 home
void shot() {
    unsigned char* px = (unsigned char*)malloc(W * H * 4); if (!px) return;
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE* f = fopen(mdd_xgc::log_path("guide_shot.bmp").c_str(), "wb");
    if (f) {
        unsigned char hd[54] = {'B', 'M'}; const unsigned size = 54 + W * H * 4, off = 54, ih = 40, w = W, h = H; const unsigned short pl = 1, bpp = 32;
        memcpy(hd + 2, &size, 4); memcpy(hd + 10, &off, 4); memcpy(hd + 14, &ih, 4); memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); memcpy(hd + 26, &pl, 2); memcpy(hd + 28, &bpp, 2);
        for (int i = 0; i < W * H; i++) { unsigned char t = px[i * 4]; px[i * 4] = px[i * 4 + 2]; px[i * 4 + 2] = t; }
        fwrite(hd, 1, 54, f); fwrite(px, 1, W * H * 4, f); fclose(f);
    }
    free(px);
}
void note(const char* what) {
    FILE* f = fopen(mdd_xgc::log_path("guide.log").c_str(), "a");
    if (f) { fprintf(f, "%s\n", what); fclose(f); }
}

void init() {
    GuideDraw d = {nullptr, tex_load, draw_quad, clip, no_backdrop, flush};
    GuideEnv e; memset(&e, 0, sizeof e);
    e.clock = env_clock; e.battery = env_battery; e.profile = env_profile; e.title = env_title; e.can = env_can; e.action = env_action;
    guide_init(&d, &e, "app0:guide", mdd_xgc::log_path("guide.cfg").c_str());
    FILE* f = fopen(mdd_xgc::log_path("guide_test").c_str(), "r");
    char s[16] = ""; if (f) { if (fgets(s, sizeof s, f)) g_test = !strncmp(s, "home", 4) ? 2 : 1; fclose(f); }
}

double now_s() { return sceKernelGetProcessTimeWide() / 1e6; }

// Feed the pad to the Guide. L+R held is the game's own version-switch combo, so the Guide does not see Start/Select then.
void feed() {
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    uint32_t b = pad.buttons;
    if (!guide_visible() && (b & SCE_CTRL_LTRIGGER) && (b & SCE_CTRL_RTRIGGER)) b &= ~(uint32_t)(SCE_CTRL_START | SCE_CTRL_SELECT);
    const uint32_t g = (b & 0xF0F9u) | ((b & SCE_CTRL_LTRIGGER) ? GB_L : 0) | ((b & SCE_CTRL_RTRIGGER) ? GB_R : 0);
    guide_input(g, (pad.lx - 128) / 127.0f, (pad.ly - 128) / 127.0f, now_s());
}

// The game's state that the overlay touches, put back afterwards (backends may cache their bindings).
struct GlState {
    GLint prog = 0, unit = 0, tex = 0, vbo = 0, ibo = 0, vp[4] = {0, 0, W, H}, src = 0, dst = 0;
    GLboolean blend, depth, scissor, cull, tex2d, stencil;
    GlState() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_ACTIVE_TEXTURE, &unit); glActiveTexture(GL_TEXTURE0); glClientActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex); glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &vbo); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ibo);
        glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_BLEND_SRC_RGB, &src); glGetIntegerv(GL_BLEND_DST_RGB, &dst);
        blend = glIsEnabled(GL_BLEND); depth = glIsEnabled(GL_DEPTH_TEST); scissor = glIsEnabled(GL_SCISSOR_TEST);
        cull = glIsEnabled(GL_CULL_FACE); tex2d = glIsEnabled(GL_TEXTURE_2D); stencil = glIsEnabled(GL_STENCIL_TEST);
    }
    void overlay() {
        glUseProgram(0); glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glViewport(0, 0, W, H); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrthof(0, W, H, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
    }
    ~GlState() {
        glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
        auto set = [](GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); };
        set(GL_BLEND, blend); set(GL_DEPTH_TEST, depth); set(GL_SCISSOR_TEST, scissor); set(GL_CULL_FACE, cull); set(GL_TEXTURE_2D, tex2d); set(GL_STENCIL_TEST, stencil);
        glBlendFunc((GLenum)src, (GLenum)dst); glViewport(vp[0], vp[1], vp[2], vp[3]);
        glBindTexture(GL_TEXTURE_2D, (GLuint)tex); glBindBuffer(GL_ARRAY_BUFFER, (GLuint)vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)ibo);
        glUseProgram((GLuint)prog); glActiveTexture((GLenum)unit);
    }
};

void pause_loop() {
    unsigned char* px = (unsigned char*)malloc(W * H * 4);   // the finished game frame becomes the backdrop
    if (px) glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    GlState st;
    int back = px ? tex_new(px, W, H) : 0;
    free(px);
    const uint32_t white[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
    note("guide: open");
    for (int n = 0; guide_visible() && g_leave == mdd_guide::NONE; n++) {
        feed();
        st.overlay();
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        if (back) draw_quad(nullptr, back, 0, 0, W, H, 0, 1, 1, 0, white, 0);
        guide_draw(now_s());
        glDisable(GL_SCISSOR_TEST);
        if (g_test && n == 90) shot();
        if (g_test && n == 150) { if (g_test == 2) g_leave = mdd_guide::HOME; else guide_close(); g_test = 0; }
        vglSwapBuffers(GL_FALSE);
    }
    if (back) { GLuint t = (GLuint)back; glDeleteTextures(1, &t); }
    // The closing press must not reach the game.
    SceCtrlData pad;
    for (int n = 0; n < 120 && sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 && (pad.buttons & 0xF3F9u); n++) sceKernelDelayThread(16000);
    note(g_leave ? "guide: leave" : "guide: closed");
}
}  // namespace

namespace {
bool g_fed = false;   // input() already fed the Guide this frame
void ensure_init() { static bool ready = (init(), true); (void)ready; }
}  // namespace

namespace mdd_guide {
bool input(uint32_t* buttons) {
    if (!mdd_xgc::in_collection()) return false;
    ensure_init();
    feed();
    g_fed = true;
    uint32_t b = guide_game_buttons();
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    // L+R combos are the game's own: feed() hides their Start/Select from the Guide, so pass them straight through.
    if (!guide_visible() && (pad.buttons & SCE_CTRL_LTRIGGER) && (pad.buttons & SCE_CTRL_RTRIGGER))
        b |= pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT);
    *buttons = b;
    return true;
}
int frame(unsigned long long* pausedUs) {
    *pausedUs = 0;
    if (!mdd_xgc::in_collection()) return NONE;   // standalone behaves exactly as before
    ensure_init();
    static int frames;
    if (g_test && ++frames == 600) guide_open(-1);
    if (!g_fed) feed();
    g_fed = false;
    if (guide_visible()) {
        const unsigned long long t = sceKernelGetProcessTimeWide();
        pause_loop();
        *pausedUs = sceKernelGetProcessTimeWide() - t;
    }
    return g_leave;
}
}  // namespace mdd_guide
