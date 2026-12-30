// Xbox 360 style Guide overlay, shared by the loader and (later) the XNA game runtime. Pure C99, no Vita headers.
// Architecture: research/360/guide_arch.md section 5. Looks: research/360/guide.md, blades.md, nxe_kinect.md, metro.md.
// The host supplies a draw backend (guide_vita2d.c, hostmock/guide_mock.c, later ports/common/guide_xna.cpp) and an
// environment with truthful data only (clock, battery, profile name, games). Nothing online is ever shown as available.
#pragma once
#include <stdint.h>

// Buttons use the SceCtrl bit values so the host can pass SceCtrlData.buttons unchanged.
enum { GB_SELECT = 0x1, GB_START = 0x8, GB_UP = 0x10, GB_RIGHT = 0x20, GB_DOWN = 0x40, GB_LEFT = 0x80,
       GB_L = 0x100, GB_R = 0x200, GB_TRIANGLE = 0x1000, GB_CIRCLE = 0x2000, GB_CROSS = 0x4000, GB_SQUARE = 0x8000 };

typedef struct GuideDraw {
    void *ctx;
    int  (*tex_load)(void *ctx, const char *path, int *w, int *h);  // XTX1 file (A8 or RGBA8) -> texture id (0 = failed)
    // tex 0 = solid colour; c[4] = corner colours TL, TR, BL, BR (RGBA8 like vita2d: r in the low byte);
    // flags & 1: texture rotated 90 deg counter-clockwise (used for the vertical NXE blade labels)
    void (*draw_quad)(void *ctx, int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, const uint32_t c[4], int flags);
    void (*clip)(void *ctx, int x, int y, int w, int h);           // w = 0: clipping off
    int  (*backdrop)(void *ctx);                                    // frozen 960x544 copy of the frame, or 0 (live screen stays)
    void (*flush)(void *ctx);
    // FW: optional (NULL = no per-achievement icons, generic tile stays). icon_load: PNG/image file -> texture id (0 = failed, no
    // sharing with tex_load ids); icon_free_all: releases every id icon_load returned (called when the achievements overlay closes).
    int  (*icon_load)(void *ctx, const char *path, int *w, int *h);
    void (*icon_free_all)(void *ctx);
} GuideDraw;

// Actions the Guide asks the host to do (GuideEnv.action), and asks whether they exist here (GuideEnv.can).
enum { GA_NONE, GA_DASHBOARD /* leave the game, back to the collection's dashboard */, GA_LAUNCH /* arg = game index */,
       GA_LIBRARY, GA_THEMES, GA_PICTURES, GA_SETTINGS, GA_TURN_OFF /* exit the app */, GA_SETTING /* arg = GS_* changed */,
       GA_OPENED, GA_CLOSED, GA_FRIENDS, GA_MESSAGES, GA_PARTY /* friends/messages: the loader opens its Community popup (guide_glue.c); party not offered */, GA_ACHIEVE, GA_DOWNLOADS /* the store's Active Downloads */, GA_PROFILE /* Settings > Profile */,
       GA_SIGN_OUT /* X Sign Out: the host's profile chooser (sign in as someone else) */, GA_COUNT };

// FW: GUIDE-QUICKLAUNCH: name of game i from guide.cfg (what GA_LAUNCH's arg indexes when the host gives no game_count); NULL = out of range
const char *guide_cfg_game_name(int i);

typedef struct GuideEnv {
    void *ctx;                                                      // every member may be NULL
    int  (*clock)(void *ctx, int *h, int *m, int *d, int *mo);      // 1 = valid
    int  (*battery)(void *ctx, int *pct, int *charging);            // 1 = valid (0 on PS TV)
    int  (*game_count)(void *ctx);                                  // NULL: games from guide.cfg
    const char *(*game_name)(void *ctx, int i, int *installed, int *recent);  // recent: 1 = most recent, 2 = next ... 0 = never
    const char *(*profile)(void *ctx);                              // offline profile name; NULL: guide.cfg, else "Player 1"
    const char *(*title)(void *ctx);                                // running game's name; NULL = we are the dashboard
    int  (*can)(void *ctx, int act);                                // NULL = nothing but GA_SETTING is available
    void (*action)(void *ctx, int act, int arg);
    int  (*clock24)(void *ctx);                                     // NULL or 0: "12:34 PM", 1: "12:34"
    int  (*gamerscore)(void *ctx);                                  // NULL or < 0: not shown (Blades gamer card)
    // appended 2026-12-04 (guide3); hosts that zero-initialise GuideEnv need no change
    int  (*badge)(void *ctx, int act);                              // count beside GA_FRIENDS / GA_MESSAGES / GA_PARTY rows, < 0 = none
    int  (*gamerpic)(void *ctx, float x, float y, float s, float a);// draws the profile's picture now (screen px); 1 = drawn, 0 = Guide draws its tile
    const char *(*motto)(void *ctx);                                // profile motto, NULL or empty = none
    // appended 2026-12-18 (FW-GUIDE-ACH-OVERLAY): where the in-game achievement list reads from; NULL = guide.cfg ach_dir / ach_id
    const char *(*ach_dir)(void *ctx);                              // active profile's achievements folder; NULL/empty = ux0:data/xnafw_profile
    const char *(*ach_title)(void *ctx);                            // title id (file base name of <dir>/<id>.ach, lists/<id>.json)
} GuideEnv;

// FW: guide (origin: FW-GUIDE-ACH-OVERLAY) in-game Achievements / Awards list drawn by the Guide itself. Doc: docs/GUIDE_ACH_LOOK.md
enum { GACH_AUTO /* overlay when the host cannot handle GA_ACHIEVE (default) */, GACH_OFF /* old behaviour: offline box */, GACH_FORCE /* overlay even when the host handles it */ };
void guide_set_ach_overlay(int mode);   // also guide.cfg: ach_overlay=auto|off|force
int  guide_show_achievements(int awards);   // 1 = list shown (own modal, needs guide_draw/guide_input), 0 = no data or a box is up

enum { GUIDE_CLOSED, GUIDE_OPENING, GUIDE_OPEN, GUIDE_CLOSING };
enum { GERA_AUTO, GERA_BLADES, GERA_NXE, GERA_METRO, GERA_COUNT };                       // look (AUTO = follow the dashboard)
enum { GCOMBO_PRESS, GCOMBO_HOLD, GCOMBO_SELECT_HOLD, GCOMBO_LR_SELECT, GCOMBO_COUNT };   // how the Guide opens
enum { GS_COMBO, GS_ERA, GS_LEGEND, GS_SWAP, GS_COUNT };                                 // settings ids (GA_SETTING arg)
typedef struct { int era, combo, legend /* 0 Xbox letters, 1 Vita symbols */, swap /* 1 = Circle confirms */; } GuideSettings;

void guide_init(const GuideDraw *d, const GuideEnv *e, const char *assetDir, const char *cfgPath);  // cfgPath may be NULL
// Call once per frame with the raw pad (before the game/dashboard reads input). Runs the open chord and, while the Guide or
// a box is up, all Guide input. Returns 1 when the Guide owns input this frame: then give the game a neutral pad.
int  guide_input(uint32_t buttons, float lx, float ly, double nowS);
uint32_t guide_game_buttons(void);   // buttons the game may see this frame: chord buttons held back (<= 80 ms) or delivered late
void guide_open(int tab);            // tab < 0 = the era's home tab
void guide_close(void);
int  guide_visible(void);            // incl. open/close animation and boxes
int  guide_state(void);              // GUIDE_*
void guide_draw(double nowS);        // 960x544 screen space; draws nothing while closed
// Modal boxes (XNA Guide.BeginShowMessageBox / BeginShowKeyboardInput). Return 0 if one is already up (XNA throws then).
// done(tok, button index or -1 = cancelled) / done(tok, utf8 text or NULL = cancelled), called from guide_input.
int  guide_message_box(const char *title, const char *text, const char *const *btn, int n, int focus, int icon /*0 none,1 error,2 warning,3 alert*/,
                       void (*done)(void *, int), void *tok);
int  guide_keyboard(const char *title, const char *desc, const char *def, int password, void (*done)(void *, const char *), void *tok);
// Settings and the shared guide.cfg (key=value text). The Guide never writes files by itself: on GA_SETTING the host
// may call guide_write_cfg. The loader writes ux0:data/xcc/<id>/guide.cfg at launch with title = that game's name.
const GuideSettings *guide_settings(void);
void guide_set(int gs, int value);
void guide_set_dash_era(int gera);   // the dashboard's current look, used when era = AUTO
int  guide_write_cfg(const char *path, const char *title);   // 0 = ok
int  guide_read_cfg(const char *path);                        // 0 = ok
