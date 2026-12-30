// Xbox 360 style Guide: state machine, open chord, panes, boxes, keyboard, guide.cfg and the three era looks.
// Every number that sets the look or timing is in the LOOKS table and the K_* constants below. Sources per value:
// [g] research/360/guide.md, [b] blades.md, [n] nxe_kinect.md 2b/3, [m] metro.md, GUESS = not found in the research.
#include "guide.h"
#include "guide_font.h"
#include "font360.h"
#define F360_TEX 1000   // guide_vita2d.c: the current 360 pack's texture
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define HX(h, a) ((uint32_t)((((h) >> 16) & 255) | ((h) & 0xff00) | (((h) & 255) << 16)) | ((uint32_t)(a) << 24))
#define K_CHORD_WINDOW 0.080   // second chord button within 80 ms / 5 frames (guide_arch.md 4)
#define K_HOLD_CHORD   0.50    // GCOMBO_HOLD: both held this long (GUESS)
#define K_HOLD_SELECT  0.60    // GCOMBO_SELECT_HOLD (guide_arch.md 4)
#define K_REPEAT_FIRST 0.40    // d-pad auto repeat (GUESS)
#define K_REPEAT_NEXT  0.10
#define K_STICK        0.55    // stick deflection that counts as a d-pad press
#define K_MAXITEMS 24
#define K_STACK 4

enum { LAY_BLADE, LAY_NXE, LAY_METRO };
typedef struct {
    const char *name; int lay;
    float dim; double t_open, t_close, t_fade0, t_fade, t_tab;   // backdrop black alpha; seconds
    float x, y, w, h, r, sub_w;                                  // main panel (sub_w: blade width for sub pages)
    uint32_t bg0, bg1, edge, chrome0, chrome1;                   // panel gradient, edge, header chrome gradient
    uint32_t txt, txt_off, txt_sel, txt_head;                    // row, offline row, selected row, header text
    uint32_t sel0, sel1, sel_edge, row0, row1;                   // selection gradient + edge, idle row button (alpha 0 = none)
    float rx, ry, rw, rh, rpitch, rfont; int rvis;               // rows (relative to the panel)
    float clk_r, clk_y, clk_font; uint32_t clk_col;              // clock right edge, baseline (screen)
    float pic_x, pic_y, pic_s, name_font;                        // gamer picture + name (screen)
    float leg_x, leg_y, leg_gap, leg_disc, leg_font; uint32_t leg_col;  // legend: first disc x, centre y
    float slab_w, tab_w; float slab_scale[4];                    // NXE neighbour blades
    float mb_w, mb_font, mb_tfont; uint32_t mb_bg0, mb_bg1, mb_txt, accent;
    int ntabs, home;
} GLook;

static const GLook LOOKS[GERA_COUNT] = {
  {0},
  // BLADES (2005-2008): pop-out blade from the left over a 0.72 dim [g 1.6]; light grey blade #E8E8E8 [g]; gold rows
  // #f9dc6a->#e3b228, focus #fffbe6->#f3d35a, row pitch 30, width 420 / sub 660 (Vita px) [b 85]; 30-frame slide then
  // 14-frame fade (733 ms), close 30 frames [g 1.6]. Dark header chrome, text colours, row text size: GUESS.
  { "Blades", LAY_BLADE, .72f, .733, .50, .50, .233, .17,
    0, 0, 456, 544, 0, 660,
    HX(0xEEEEEE,255), HX(0xD6D6D6,255), HX(0xFFFFFF,200), HX(0x4A4A4A,255), HX(0x1C1C1C,255),
    HX(0x1D1D1D,255), HX(0x8A8A8A,255), HX(0x1D1D1D,255), HX(0xFFFFFF,255),
    HX(0xFFFFFF,235), HX(0xE4E4E4,235), HX(0xFFFFFF,255), HX(0x000000,0), HX(0x000000,0),   // flat rows, white focus (b_guide*.png)
    44, 196, 400, 26, 30, 15, 8,
    445, 52, 17, HX(0xFFFFFF,255),
    54, 104, 52, 18,
    56, 520, 96, 16, 14, HX(0x2A2A2A,255),
    0, 0, {0},
    660, 16, 20, HX(0xEEEEEE,255), HX(0xD6D6D6,255), HX(0x1D1D1D,255), HX(0x5DC43A,255),
    1, 0 },
  // NXE (2008-2010), 1280x720 recreation figures x0.75 [n 2b]: panel (276,150) 408x236, rows pitch 30 from +11, highlight
  // width 355, font 18, gamer picture (462,111) 36, clock right 683 y132, prompt band y396, discs x 283.., side slabs 31
  // wide at scales .96/.93/.90/.87, rotated tab 33; open: dim 230, grow 233, content fade from 233 for 133 ms; close
  // pop 50 + shrink 233 [n 3]; corner radius 5 (7 x .75, [n] card radius). Dim alpha (.55; source says ".88" without
  // unit), panel and green focus colours: GUESS from the UNV description [g 2].
  { "NXE", LAY_NXE, .72f, .366, .283, .233, .133, .17,
    276, 150, 408, 236, 5, 408,
    HX(0x3C4A54,255), HX(0x34444C,255), HX(0x5A6872,255), HX(0x000000,0), HX(0x000000,0),   // guide3: mont_b.jpg panel #33444C
    HX(0xFFFFFF,255), HX(0x8E9AA6,255), HX(0xFFFFFF,255), HX(0xFFFFFF,255),
    HX(0x92D053,255), HX(0x63BD0D,255), HX(0xB8E890,255), HX(0x000000,0), HX(0x000000,0),
    42, 14, 355, 26, 30.4f, 18, 7,                                                              // rows x318-673 from y166 (mont_b.jpg)
    683, 143, 15, HX(0xFFFFFF,255),
    462, 111, 36, 20,
    289, 403, 80, 14, 13, HX(0xFFFFFF,255),
    31, 33, {.96f, .93f, .90f, .87f},
    480, 17, 22, HX(0xF7F7F7,255), HX(0xD8D8D8,255), HX(0x202020,255), HX(0x5DBB0C,255),
    5, 2 },
  // METRO (Dec 2011+): "largely unchanged" from the 2010 guide, flat light panel, green selection, square corners, slide/zoom
  // over a dim ~250 ms: all UNV [g 3]. Accent #008a00 [m 4]. Every number here is a GUESS to be fitted to a capture.
  // METRO (2010 Kinect / MetroV1 light guide, refvid2/SPEC.md 2.2, t6-10.0.jpg): the NXE layout with a white panel
  // x546-1370 y303-777 (/2), slate #4F5C66 spines (chrome0/1 here), 62 px rows (31), flat green selection, the current
  // blade's name above the panel's left edge (274,128), same legend as NXE. Accent #008a00 [m 4]. Timings: NXE's.
  { "Metro", LAY_NXE, .72f, .366, .283, .233, .133, .17,
    273, 151, 412, 237, 0, 412,
    HX(0xEEF1F3,255), HX(0xC8D0CF,255), HX(0xFFFFFF,255), HX(0x4C5A63,255), HX(0x46535B,255),   // guide3: mont_c.jpg panel E7EBEE->C0CBC7, spines #4C5A63
    HX(0x1E1E1E,255), HX(0xA0A0A0,255), HX(0xFFFFFF,255), HX(0x1E1E1E,255),
    HX(0x5FB70D,255), HX(0x5FB70D,255), HX(0x000000,0), HX(0x000000,0), HX(0x000000,0),
    46, 2, 364, 30, 31.6f, 18, 7,                                                               // rows x321-685 from y153, 2 px separators
    685, 144, 15, HX(0xFFFFFF,255),
    462, 111, 36, 20,
    281, 404, 80, 14, 13, HX(0xFFFFFF,255),
    31, 33, {.96f, .93f, .90f, .87f},
    480, 17, 22, HX(0xFFFFFF,255), HX(0xF0F0F0,255), HX(0x1E1E1E,255), HX(0x008A00,255),
    5, 2 },
};
// 360 button discs, fill / ring / letter (recreation measured from 9199) [n 2c]
static const uint32_t BTN_FILL[4] = { HX(0x5DBB0C,255), HX(0xD41010,255), HX(0x1468E0,255), HX(0xFFE000,255) };
static const uint32_t BTN_RING[4] = { HX(0x2A6A06,255), HX(0x8A0C10,255), HX(0x0F428F,255), HX(0xA08000,255) };
static const uint32_t BTN_TEXT[4] = { HX(0x0F3000,255), HX(0x3A0004,255), HX(0x04204F,255), HX(0x4A3800,255) };
static const uint32_t VITA_SYM[4] = { HX(0x8CB4E6,255), HX(0xF07070,255), HX(0xE08CC8,255), HX(0x5CC8A0,255) };  // cross circle square triangle
enum { LB_A, LB_B, LB_X, LB_Y };

// ---- text (all player-visible strings) -------------------------------------------------------------------------
enum { IK_ACT, IK_BOX, IK_SUB_SETTINGS, IK_SUB_PERSONAL, IK_SUB_GAMES, IK_RECENT, IK_PROFILE, IK_BANNER, IK_TURN_OFF, IK_OPTION, IK_SYS /* IK_ACT when the host has it, else the LIVE box */, IK_SUB_PREF, IK_MUSIC /* "Select Music" with the transport buttons, two row slots */ };
enum { BX_LIVE, BX_ACH, BX_MUSIC, BX_DOWNLOADS, BX_PROFILE, BX_HOME, BX_OFF, BX_NOGAMES, BX_AWARDS, BX_VIDEO, BX_MUSICLIB, BX_WMC, BX_TRAY, BX_FAMILY, BX_PARTY, BX_CHAT, BX_ACCOUNT, BX_PLAYERS };
static const char *const BOX_TEXT[][2] = {
    { "Xbox LIVE", "Xbox LIVE is not available on this system." },
    { "Achievements", "No achievements are recorded on this system." },
    { "Select Music", "Music playback is not available on this system." },
    { "Active Downloads", "Your active downloads will be listed here." },              // empty-list text [g 1.4]
    { "", "This is an offline profile. It is not signed in to Xbox LIVE." },
    { "Xbox Home", "This will exit your current session. Any unsaved progress will be lost." },  // opening words [g 1.5]
    { "Turn Off", "Are you sure you want to close the XNA Games Collection?" },
    { "Quick Launch", "No games have been played yet." },
    { "Awards", "No avatar awards are recorded on this system." },
    { "Video Library", "Video playback is not available on this system." },
    { "Music Library", "Music playback is not available on this system." },
    { "Windows Media Center", "Windows Media Center is not available on this system." },
    { "Open Tray", "This system has no disc tray." },
    { "Family Settings", "Family Settings are not available on this system." },
    // guide3: rows the Vita has no counterpart for get a plausible offline answer instead of a greyed dead row
    { "Party", "You are not in a party. Party members you invite will appear here." },
    { "Chat & IM", "You have no active chat sessions." },
    { "Account Management", "This profile is stored on this system. Its gamertag, picture and motto can be changed under Settings > Profile." },
    { "Players", "Players you meet in games will appear here." } };
typedef struct { const char *label; int kind, arg; } ITpl;
// Blades rows from the video frames b_guide.png (offline) / b_guide_game.png: gamer card, list rows, the music box ("Select
// Music" under the transport buttons) and the banner button. Players / Private Chat are online-only and left out like offline.
// Newest video (refvid2/SPEC.md 2.3, t5-13.0.jpg): card, "Community" box with three buttons Messages / Friends / Players
// (left/right between them), "Chat and IM", "Personal Settings", transport + "Select Music", banner.
static const ITpl T_BLADE[] = { {"", IK_PROFILE, 0}, {"Messages", IK_SYS, GA_MESSAGES}, {"Friends", IK_SYS, GA_FRIENDS},
    {"Players", IK_BOX, BX_PLAYERS}, {"Chat and IM", IK_BOX, BX_CHAT}, {"Personal Settings", IK_SUB_PERSONAL, 0}, {"Select Music", IK_BOX, BX_MUSIC}, {"", IK_BANNER, 0}, {0} };
static const ITpl T_PERSONAL[] = { {"Themes", IK_ACT, GA_THEMES}, {"Guide Settings", IK_SUB_SETTINGS, 0}, {"Turn Off", IK_TURN_OFF, 0}, {0} };
// refvid2/SPEC.md 2.1 (slate NXE) and 2.2 (light 2010 guide); the Marketplace tab is kept from research [g 2]
static const ITpl T_NXE[5][8] = {
    { {"Game Marketplace", IK_BOX, BX_LIVE}, {"Video Marketplace", IK_BOX, BX_LIVE}, {"Active Downloads", IK_SYS, GA_DOWNLOADS}, {"Redeem Code", IK_BOX, BX_LIVE}, {0} },
    { {"Achievements", IK_SYS, GA_ACHIEVE}, {"Awards", IK_BOX, BX_AWARDS}, {"My Games", IK_ACT, GA_LIBRARY}, {"Active Downloads", IK_SYS, GA_DOWNLOADS}, {0} },
    { {"Xbox Dashboard", IK_ACT, GA_DASHBOARD}, {"Quick Launch", IK_SUB_GAMES, 0}, {"Friends", IK_SYS, GA_FRIENDS}, {"Party", IK_BOX, BX_PARTY}, {"Messages", IK_SYS, GA_MESSAGES}, {"Chat & IM", IK_BOX, BX_CHAT}, {"Open Tray", IK_BOX, BX_TRAY}, {0} },
    { {"Video Library", IK_BOX, BX_VIDEO}, {"Music Library", IK_BOX, BX_MUSICLIB}, {"Picture Library", IK_ACT, GA_PICTURES}, {"Windows Media Center", IK_BOX, BX_WMC}, {"Select Music", IK_MUSIC, BX_MUSIC}, {0} },
    { {"Profile", IK_ACT, GA_PROFILE}, {"Preferences", IK_SUB_PREF, 0}, {"Family Settings", IK_BOX, BX_FAMILY}, {"System Settings", IK_ACT, GA_SETTINGS}, {"Account Management", IK_BOX, BX_ACCOUNT}, {"Turn Off Console", IK_TURN_OFF, 0}, {0} } };
static const ITpl T_LIGHT_GAMES[] = { {"Achievements", IK_SYS, GA_ACHIEVE}, {"Awards", IK_BOX, BX_AWARDS}, {"Quick Launch", IK_SUB_GAMES, 0}, {"Game Library", IK_ACT, GA_LIBRARY}, {0} };
static const ITpl T_PREF[] = { {"Themes", IK_ACT, GA_THEMES}, {"Guide Settings", IK_SUB_SETTINGS, 0}, {0} };
static const char *const NXE_TABS[5] = { "Marketplace", "Games", 0 /* profile name */, "Media", "Settings" };   // [g 2]
static const ITpl T_METRO[4][8] = {
    { {"", IK_RECENT, 4}, {"Achievements", IK_SYS, GA_ACHIEVE}, {"Active Downloads", IK_BOX, BX_DOWNLOADS}, {"Redeem Code", IK_BOX, BX_LIVE}, {0} },
    { {"Xbox Dashboard", IK_ACT, GA_DASHBOARD}, {"Quick Launch", IK_SUB_GAMES, 0}, {"Friends", IK_SYS, GA_FRIENDS}, {"Party", IK_BOX, BX_PARTY}, {"Messages", IK_SYS, GA_MESSAGES}, {"Chat & IM", IK_BOX, BX_CHAT}, {"Open Tray", IK_BOX, BX_TRAY}, {0} },   // SPEC 2.1 / 2.2
    { {"Picture Library", IK_ACT, GA_PICTURES}, {"Select Music", IK_BOX, BX_MUSIC}, {0} },
    { {"Themes", IK_ACT, GA_THEMES}, {"Guide Settings", IK_SUB_SETTINGS, 0}, {"System Settings", IK_ACT, GA_SETTINGS}, {"Turn Off Console", IK_TURN_OFF, 0}, {0} } };
static const char *const METRO_TABS[4] = { "Games & Apps", 0, "Media", "Settings" };   // [g 3]; tab text case GUESS
static const char *const OPT_NAME[GS_COUNT] = { "Open the Guide with", "Guide style", "Button legend", "Confirm button" };
static const char *const OPT_VAL[GS_COUNT][4] = { { "Start + Select", "Hold Start + Select", "Hold Select", "L + R + Select" },
    { "Automatic", "Blades (2005)", "NXE (2008)", "Metro (2011)" }, { "Xbox 360", "PS Vita" }, { "Cross", "Circle" } };
static const int OPT_N[GS_COUNT] = { GCOMBO_COUNT, GERA_COUNT, 2, 2 };
static const char *const ERA_KEY[GERA_COUNT] = { "auto", "blades", "nxe", "metro" };
static const char *const COMBO_KEY[GCOMBO_COUNT] = { "press", "hold", "select_hold", "lr_select" };
// On-screen keyboard, the 360's own layout (ports_work/agents/guide2/REFS.md): 3 side buttons each side, 10 x 4 keys,
// Backspace / Space bars, and on the Symbols / Accents pages a 10-key row below the bars. NXE (and Blades: no Blades
// capture, NXE used) = QWERTY, refvid2/SPEC.md 2.5 t8-39.0.jpg + kb_nxe_520.5/521.5.png; Metro = alphabetical,
// windowsreport chrome_1UHSpwb7lw.png ("Change Gamertag"). Grid: kb_r 0-3 keys, 4 bars, 5 extra row; kb_c 0 = left
// side buttons, 1-10 keys, 11 = right side buttons. LT (left middle) = Symbols, RT = Accents; again = Alphabet.
enum { KP_ALPHA, KP_SYM, KP_ACC };
static const char *const KB_PAGE[3] = { "Alphabet", "Symbols", "Accents" };
static const char *const KB_ALPHA[2][2][4] = {   // [metro][caps]
    { { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_@." }, { "1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM_@." } },
    { { "abcdefg123", "hijklmn456", "opqrstu789", "vwxyz-@_0." }, { "ABCDEFG123", "HIJKLMN456", "OPQRSTU789", "VWXYZ-@_0." } } };
static const char *const KB_SYM[5] = { "1234567890", ",;:'\"!?\xC2\xA1\xC2\xBF%", "[]{}`$\xC2\xA3\xC2\xAB\xC2\xBB#", "<>()\xE2\x82\xAC\xC2\xA5\xC2\xA2~^\\", "|=*/+-@_&." };
static const char *const KB_ACC[2][5] = {   // [caps]; the upper-case page was not captured: plain case mapping (GUESS)
    { "1234567890", "àáâãäåñèéê", "ëþçýìíîïùú", "ûòóôõðø×œæ", "ßÿºª.üµš_ö" },
    { "1234567890", "ÀÁÂÃÄÅÑÈÉÊ", "ËÞÇÝÌÍÎÏÙÚ", "ÛÒÓÔÕÐØ×ŒÆ", "ßŸºª.ÜµŠ_Ö" } };

// ---- state ----------------------------------------------------------------------------------------------------
typedef struct GItem_ { char label[64]; int kind, arg; } GItem;
static int community(const GItem *it) { return (it->kind == IK_SYS && (it->arg == GA_MESSAGES || it->arg == GA_FRIENDS)) || (it->kind == IK_BOX && it->arg == BX_PLAYERS); }
typedef struct { char title[64]; GItem it[K_MAXITEMS]; int n, sel, top, kind; } GPane;
typedef struct { char name[64]; int installed, recent; } GGame;
static struct {
    GuideDraw d; GuideEnv e; int have_d; char asset[128]; int font_tex; int font_tried;
    GuideSettings s; int dash_era; char cfg_profile[64], cfg_title[64]; GGame games[64]; int ngames;
    int state; double t_state, now; int tab, prev_tab; double t_tab; int tab_dir;
    GPane tabs[6]; int ntabs; GPane stack[K_STACK]; int depth;
    // chord
    uint32_t prev, held_back, passed, mask_after, tap_out, game_out; double t_first, t_both; int win, latched;
    double rep_t; uint32_t rep_dir;
    // modal
    int modal; /* 0, 1 = box, 2 = keyboard */ int modal_only; double t_modal;
    char mb_title[128], mb_text[512], mb_btn[3][64]; int mb_n, mb_sel, mb_icon; void (*mb_done)(void *, int); void *mb_tok;
    char kb_title[128], kb_desc[256], kb_text[256]; int kb_len, kb_caret, kb_pw, kb_r, kb_c, kb_mode, kb_caps, kb_selused; void (*kb_done)(void *, const char *); void *kb_tok;
} G;

// ---- drawing primitives with one global transform (centre, scale, offset, alpha) ----------------------------------
static struct { float cx, cy, s, ox, oy, a; } T = { 480, 272, 1, 0, 0, 1 };
static void tr_reset(void) { T.cx = 480; T.cy = 272; T.s = 1; T.ox = T.oy = 0; T.a = 1; }
static uint32_t ca(uint32_t c, float a) { float al = (float)(c >> 24) * a; if (al > 255) al = 255; if (al < 0) al = 0; return (c & 0xffffffu) | ((uint32_t)(al + .5f) << 24); }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float ease_out(float t) { t = clampf(t, 0, 1); return 1 - (1 - t) * (1 - t) * (1 - t); }
static float ease_in(float t) { t = clampf(t, 0, 1); return t * t * t; }
static void Q(int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, int fl) {
    uint32_t c[4] = { ca(c0, T.a), ca(c1, T.a), ca(c2, T.a), ca(c3, T.a) };
    if (!((c[0] | c[1] | c[2] | c[3]) >> 24) || w <= 0 || h <= 0) return;
    G.d.draw_quad(G.d.ctx, tex, T.cx + (x - T.cx) * T.s + T.ox, T.cy + (y - T.cy) * T.s + T.oy, w * T.s, h * T.s, u0, v0, u1, v1, c, fl);
}
static void rect(float x, float y, float w, float h, uint32_t c) { Q(0, x, y, w, h, 0, 0, 0, 0, c, c, c, c, 0); }
static void vgrad(float x, float y, float w, float h, uint32_t a, uint32_t b) { Q(0, x, y, w, h, 0, 0, 0, 0, a, a, b, b, 0); }
static void hgrad(float x, float y, float w, float h, uint32_t a, uint32_t b) { Q(0, x, y, w, h, 0, 0, 0, 0, a, b, a, b, 0); }
static void icon(int ix, int iy, int is, float x, float y, float w, float h, uint32_t c) {
    if (!G.font_tex) { rect(x, y, w, h, c); return; }
    Q(G.font_tex, x, y, w, h, (float)ix / GF_ATLAS_W, (float)iy / GF_ATLAS_H, (float)(ix + is) / GF_ATLAS_W, (float)(iy + is) / GF_ATLAS_H, c, c, c, c, 0);
}
#define ICON(n, x, y, w, h, c) icon(GI_##n##_X, GI_##n##_Y, GI_##n##_S, x, y, w, h, c)
static void disc(float cx, float cy, float r, uint32_t c) { ICON(DISC, cx - r, cy - r, 2 * r, 2 * r, c); }
// rounded rectangle with a vertical gradient: quarter discs from the atlas for the corners
static void rrect(float x, float y, float w, float h, float r, uint32_t a, uint32_t b) {
    if (r < 1 || !G.font_tex) { vgrad(x, y, w, h, a, b); return; }
    float t = r / h; uint32_t ma = a, mb = b;   // colours at y+r and y+h-r (approximate by end colours)
    vgrad(x, y + r, w, h - 2 * r, ma, mb); rect(x + r, y, w - 2 * r, r, a); rect(x + r, y + h - r, w - 2 * r, r, b); (void)t;
    float u0 = (float)GI_DISC_X / GF_ATLAS_W, v0 = (float)GI_DISC_Y / GF_ATLAS_H, hu = (float)GI_DISC_S / 2 / GF_ATLAS_W, hv = (float)GI_DISC_S / 2 / GF_ATLAS_H;
    Q(G.font_tex, x, y, r, r, u0, v0, u0 + hu, v0 + hv, a, a, a, a, 0);
    Q(G.font_tex, x + w - r, y, r, r, u0 + hu, v0, u0 + 2 * hu, v0 + hv, a, a, a, a, 0);
    Q(G.font_tex, x, y + h - r, r, r, u0, v0 + hv, u0 + hu, v0 + 2 * hv, b, b, b, b, 0);
    Q(G.font_tex, x + w - r, y + h - r, r, r, u0 + hu, v0 + hv, u0 + 2 * hu, v0 + 2 * hv, b, b, b, b, 0);
}
static void frame(float x, float y, float w, float h, float t, uint32_t c) { rect(x, y, w, t, c); rect(x, y + h - t, w, t, c); rect(x, y + t, t, h - 2 * t, c); rect(x + w - t, y + t, t, h - 2 * t, c); }
static void shadow(float x, float y, float w, float h, float spread, uint32_t c) {
    // 64px blurred square: inner 32 opaque; stretch so the opaque part covers the rect
    float k = spread; ICON(SHADOW, x - k, y - k, w + 2 * k, h + 2 * k, c);
}
static int fsel(float size, int bold) { return bold ? 2 : size > 26 ? 1 : 0; }
static int utf8(const char **p) {   // next UTF-8 code point (1-3 byte forms; anything malformed -> '?')
    const unsigned char *s = (const unsigned char *)*p; unsigned c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (s[0] & 0xC0) == 0x80) { c = ((c & 31) << 6) | (s[0] & 63); s++; }
    else if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) { c = ((c & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63); s += 2; }
    else if (c >= 0x80) { while ((*s & 0xC0) == 0x80) s++; c = '?'; }
    *p = (const char *)s; return (int)c;
}
static const GGlyph *glyph(int f, const char **p) {   // ASCII table, then the extra keyboard glyphs (GF_XCP, sorted), else '?'
    int c = utf8(p);
    if (c >= 32 && c <= 126) return &GF_GLYPH[f][c - 32];
    for (int lo = 0, hi = GF_XN - 1; lo <= hi;) { int m = (lo + hi) / 2; if (GF_XCP[m] == c) return &GF_XGLYPH[f][m]; if (GF_XCP[m] < c) lo = m + 1; else hi = m - 1; }
    return &GF_GLYPH[f]['?' - 32];
}
static const Font360 *font_for(const char *s) { const Font360 *F = ui_font360 ? ui_font360() : 0; return F && f360_covers(F, s) ? F : 0; }
#define NEXTG(F, f, s) ((F) ? f360_glyph(F, f, f360_utf8(&(s))) : glyph(f, &(s)))
#define FSEL(F, size, bold) ((F) ? f360_face(F, size, bold) : fsel(size, bold))
#define FPX(F, f) ((F) ? (F)->px[f] : GF_PX[f])
#define FTEX(F) ((F) ? F360_TEX : G.font_tex)
#define FW(F) ((F) ? (F)->W : GF_ATLAS_W)
#define FH(F) ((F) ? (F)->H : GF_ATLAS_H)
extern const char *vn_map(const char *s) __attribute__((weak));   // the launcher's "Vita titles" (vita_names.c); other hosts do not link it
static const char *named(const char *s) { return vn_map ? vn_map(s) : s; }
static float text_w(const char *s, float size, int bold) {
    s = named(s);
    const Font360 *F = font_for(s); int f = FSEL(F, size, bold); float k = size / FPX(F, f), w = 0;
    while (*s) w += NEXTG(F, f, s)->adv * k;
    return w;
}
// align: 0 left, 1 centre, 2 right; y = baseline; flags 1 = vertical (rotated 90 ccw, reads bottom to top, x = baseline)
static float text(const char *s, float x, float y, float size, uint32_t c, int align, int bold) {
    s = named(s);
    const Font360 *F = font_for(s); int f = FSEL(F, size, bold); float k = size / FPX(F, f), w = text_w(s, size, bold);
    if (!G.font_tex) return w;
    if (align == 1) x -= w / 2; else if (align == 2) x -= w;
    while (*s) {
        const GGlyph *g = NEXTG(F, f, s);
        if (g->w) Q(FTEX(F), x + g->xo * k, y + g->yo * k, g->w * k, g->h * k, (float)g->x / FW(F), (float)g->y / FH(F),
                    (float)(g->x + g->w) / FW(F), (float)(g->y + g->h) / FH(F), c, c, c, c, 0);
        x += g->adv * k;
    }
    return w;
}
static void text_vert(const char *s, float x, float y, float size, uint32_t c) {   // baseline at x, text runs upward from y
    const Font360 *F = font_for(s); int f = FSEL(F, size, 0); float k = size / FPX(F, f);
    if (!G.font_tex) return;
    while (*s) {
        const GGlyph *g = NEXTG(F, f, s);
        // glyph box rotated ccw: width along -y, height along +x mirrored: screen rect (x + yo*k .. , y - (xo+w)*k ..)
        if (g->w) Q(FTEX(F), x + g->yo * k, y - (g->xo + g->w) * k, g->h * k, g->w * k, (float)g->x / FW(F), (float)g->y / FH(F),
                    (float)(g->x + g->w) / FW(F), (float)(g->y + g->h) / FH(F), c, c, c, c, 1);
        y -= g->adv * k;
    }
}
// vertical text reading top to bottom (rotated 90 cw): baseline at x, glyph tops to the right, text runs down from y.
// Drawn as the ccw flag with swapped texture corners (ccw + 180 = cw).
static void text_vert_cw(const char *s, float x, float y, float size, uint32_t c) {
    const Font360 *F = font_for(s); int f = FSEL(F, size, 0); float k = size / FPX(F, f);
    if (!G.font_tex) return;
    while (*s) {
        const GGlyph *g = NEXTG(F, f, s);
        if (g->w) Q(FTEX(F), x - (g->yo + g->h) * k, y + g->xo * k, g->h * k, g->w * k, (float)(g->x + g->w) / FW(F), (float)(g->y + g->h) / FH(F),
                    (float)g->x / FW(F), (float)g->y / FH(F), c, c, c, c, 1);
        y += g->adv * k;
    }
}
// word wrap into lines of max width; returns line count; lines stored as offsets
static int wrap(const char *s, float maxw, float size, int starts[16], int lens[16]) {
    int n = 0, i = 0, L = (int)strlen(s);
    while (i < L && n < 16) {
        int best = -1, j = i; char buf[512];
        while (j <= L) {
            if (j == L || s[j] == ' ' || s[j] == '\n') {
                int len = j - i; if (len > 511) len = 511; memcpy(buf, s + i, len); buf[len] = 0;
                if (text_w(buf, size, 0) <= maxw || best < 0) best = j; else break;
                if (j == L || s[j] == '\n') break;
            }
            j++;
        }
        starts[n] = i; lens[n] = best - i; n++; i = best;
        while (i < L && (s[i] == ' ' || s[i] == '\n')) i++;
    }
    return n;
}

// ---- data ------------------------------------------------------------------------------------------------------
static const GLook *LK(void) { int e = G.s.era == GERA_AUTO ? G.dash_era : G.s.era; if (e <= GERA_AUTO || e >= GERA_COUNT) e = GERA_METRO; return &LOOKS[e]; }
static int can(int act) { return act == GA_SETTING || (G.e.can && G.e.can(G.e.ctx, act)); }
static const char *profile(void) { const char *p = G.e.profile ? G.e.profile(G.e.ctx) : 0; return p && *p ? p : G.cfg_profile[0] ? G.cfg_profile : "Player 1"; }
static const char *title(void) { const char *t = G.e.title ? G.e.title(G.e.ctx) : 0; return t && *t ? t : G.cfg_title[0] ? G.cfg_title : 0; }
static int game_count(void) { return G.e.game_count ? G.e.game_count(G.e.ctx) : G.ngames; }
static const char *game_name(int i, int *inst, int *rec) {
    if (G.e.game_count) { *inst = *rec = 0; return G.e.game_name ? G.e.game_name(G.e.ctx, i, inst, rec) : 0; }
    *inst = G.games[i].installed; *rec = G.games[i].recent; return G.games[i].name;
}
const char *guide_cfg_game_name(int i) { return i >= 0 && i < G.ngames ? G.games[i].name : 0; }   // FW: GUIDE-QUICKLAUNCH
static void add(GPane *p, const char *label, int kind, int arg) {
    if (p->n >= K_MAXITEMS) return;
    snprintf(p->it[p->n].label, sizeof p->it[0].label, "%s", label); p->it[p->n].kind = kind; p->it[p->n].arg = arg; p->n++;
}
static int item_ok(const ITpl *t) {   // hide what the host cannot do here (never shown as if it worked)
    if (t->kind == IK_ACT) return can(t->arg);
    if (t->kind == IK_TURN_OFF) return can(GA_TURN_OFF);
    if (t->kind == IK_BANNER) return title() != 0 || LK()->lay == LAY_BLADE;   // Blades: dashboard shows the "XBOX 360" button
    return 1;
}
static void add_recent(GPane *p, int max) {   // most recently played first, then nothing else (truthful)
    int n = game_count();
    for (int r = 1; r <= 64 && max > 0; r++)
        for (int i = 0; i < n; i++) { int in, rc; const char *nm = game_name(i, &in, &rc); if (nm && rc == r) { add(p, nm, IK_RECENT, i); max--; break; } }
}
static void fill(GPane *p, const ITpl *t) {
    for (; t->label; t++) if (item_ok(t)) {
        if (t->kind == IK_RECENT) { if (can(GA_LAUNCH)) add_recent(p, t->arg); }
        else add(p, t->kind == IK_BANNER ? (title() ? title() : "XBOX 360") : t->label, t->kind, t->arg);
    }
}
static void build_tabs(void) {
    const GLook *L = LK(); memset(G.tabs, 0, sizeof G.tabs); G.ntabs = L->ntabs;
    for (int i = 0; i < L->ntabs; i++) {
        GPane *p = &G.tabs[i];
        if (L->lay == LAY_BLADE) { snprintf(p->title, sizeof p->title, "Xbox Guide"); fill(p, T_BLADE); }
        else if (L->lay == LAY_NXE) { snprintf(p->title, sizeof p->title, "%s", NXE_TABS[i] ? NXE_TABS[i] : profile()); fill(p, i == 1 && (L->chrome0 >> 24) ? T_LIGHT_GAMES : T_NXE[i]); }
        else { snprintf(p->title, sizeof p->title, "%s", METRO_TABS[i] ? METRO_TABS[i] : profile()); fill(p, T_METRO[i]); }
    }
    if (G.tab >= G.ntabs) G.tab = L->home;
}
static void push(int kind) {
    if (G.depth >= K_STACK) return;
    GPane *p = &G.stack[G.depth]; memset(p, 0, sizeof *p); p->kind = kind;
    if (kind == IK_SUB_SETTINGS) { snprintf(p->title, sizeof p->title, "Guide Settings"); for (int i = 0; i < GS_COUNT; i++) add(p, OPT_NAME[i], IK_OPTION, i); }
    else if (kind == IK_SUB_PERSONAL) { snprintf(p->title, sizeof p->title, "Personal Settings"); fill(p, T_PERSONAL); }
    else if (kind == IK_SUB_PREF) { snprintf(p->title, sizeof p->title, "Preferences"); fill(p, T_PREF); }
    else { snprintf(p->title, sizeof p->title, "Quick Launch"); add_recent(p, K_MAXITEMS); }
    G.depth++;
}
static GPane *cur(void) { return G.depth ? &G.stack[G.depth - 1] : &G.tabs[G.tab]; }
static int set_val(int gs, int v) {
    int n = OPT_N[gs]; v = ((v % n) + n) % n;
    switch (gs) { case GS_COMBO: G.s.combo = v; break; case GS_ERA: G.s.era = v; break; case GS_LEGEND: G.s.legend = v; break; default: G.s.swap = v; }
    return v;
}
static int get_val(int gs) { return gs == GS_COMBO ? G.s.combo : gs == GS_ERA ? G.s.era : gs == GS_LEGEND ? G.s.legend : G.s.swap; }

// ---- cfg -------------------------------------------------------------------------------------------------------
static int key_index(const char *v, const char *const *keys, int n) { for (int i = 0; i < n; i++) if (!strcmp(v, keys[i])) return i; return -1; }
// FW: guide (origin: FW-GUIDE-ACH-OVERLAY) in-game achievement list data (modal 3). Files: <dir>/lists/<id>.json (list), <dir>/<id>.ach
// ("key<TAB>unix time" per earned), awards: <dir>/<id>.avr (avatar module save, "u<TAB>key<TAB>time") + optional <dir>/lists/<id>.awards.tsv (key<TAB>name<TAB>description).
typedef struct { char key[48], name[64], desc[160], icon[96]; int score, earned, secret, itex; long t; } AchItem;   // FW: icon = path relative to the list JSON, itex = icon texture (0 = generic tile)
static char ach_icon_dir[256]; static int ach_icon_used;
#define ACH_MAX 128
static AchItem ach_it[ACH_MAX]; static int ach_n, ach_sel, ach_top, ach_awards, ach_gs_earned, ach_gs_total, ach_mode;
static char ach_cfg_dir[160], ach_cfg_id[64], ach_cfg_list[160];
static char ach_look_cfg[64], ach_look_dir[160];   // guide.cfg look_theme / look_dir (shared look override)
void guide_set_ach_overlay(int mode) { ach_mode = mode >= GACH_AUTO && mode <= GACH_FORCE ? mode : GACH_AUTO; }

int guide_read_cfg(const char *path) {
    FILE *f = path ? fopen(path, "rb") : 0; char line[256];
    if (!f) return -1;
    G.ngames = 0;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *v; size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!eq || line[0] == '#') continue;
        *eq = 0; v = eq + 1; int k;
        if (!strcmp(line, "era") && (k = key_index(v, ERA_KEY, GERA_COUNT)) >= 0) G.s.era = k;
        else if (!strcmp(line, "dash_era") && (k = key_index(v, ERA_KEY, GERA_COUNT)) >= 0) G.dash_era = k;
        else if (!strcmp(line, "combo") && (k = key_index(v, COMBO_KEY, GCOMBO_COUNT)) >= 0) G.s.combo = k;
        else if (!strcmp(line, "legend")) G.s.legend = !strcmp(v, "vita");
        else if (!strcmp(line, "swap")) G.s.swap = atoi(v) != 0;
        else if (!strcmp(line, "profile")) snprintf(G.cfg_profile, sizeof G.cfg_profile, "%s", v);
        else if (!strcmp(line, "ach_dir")) snprintf(ach_cfg_dir, sizeof ach_cfg_dir, "%s", v);
        else if (!strcmp(line, "ach_id")) snprintf(ach_cfg_id, sizeof ach_cfg_id, "%s", v);
        else if (!strcmp(line, "ach_list")) snprintf(ach_cfg_list, sizeof ach_cfg_list, "%s", v);
        else if (!strcmp(line, "look_theme")) snprintf(ach_look_cfg, sizeof ach_look_cfg, "%s", v);
        else if (!strcmp(line, "look_dir")) snprintf(ach_look_dir, sizeof ach_look_dir, "%s", v);
        else if (!strcmp(line, "ach_overlay")) guide_set_ach_overlay(!strcmp(v, "off") ? GACH_OFF : !strcmp(v, "force") ? GACH_FORCE : GACH_AUTO);
        else if (!strcmp(line, "title")) snprintf(G.cfg_title, sizeof G.cfg_title, "%s", v);
        else if (!strcmp(line, "game") && G.ngames < 64) {   // game=<recent>|<installed>|<name>
            GGame *g = &G.games[G.ngames]; char *a = strchr(v, '|'), *b = a ? strchr(a + 1, '|') : 0;
            if (!b) continue;
            g->recent = atoi(v); g->installed = atoi(a + 1); snprintf(g->name, sizeof g->name, "%s", b + 1); G.ngames++;
        }
    }
    fclose(f); return 0;
}
int guide_write_cfg(const char *path, const char *ttl) {
    FILE *f = path ? fopen(path, "wb") : 0;
    if (!f) return -1;
    fprintf(f, "# Xbox Guide settings (loader/guide/guide.c)\nera=%s\ndash_era=%s\ncombo=%s\nlegend=%s\nswap=%d\nprofile=%s\n",
            ERA_KEY[G.s.era], ERA_KEY[G.dash_era], COMBO_KEY[G.s.combo], G.s.legend ? "vita" : "xbox", G.s.swap, profile());
    if (ttl && *ttl) fprintf(f, "title=%s\n", ttl);
    // FW: guide: keep the loader's ach_* / look keys (a settings rewrite used to drop them)
    if (ach_cfg_dir[0]) fprintf(f, "ach_dir=%s\n", ach_cfg_dir);
    if (ach_cfg_id[0]) fprintf(f, "ach_id=%s\n", ach_cfg_id);
    if (ach_cfg_list[0]) fprintf(f, "ach_list=%s\n", ach_cfg_list);
    if (ach_look_cfg[0]) fprintf(f, "look_theme=%s\n", ach_look_cfg);
    if (ach_look_dir[0]) fprintf(f, "look_dir=%s\n", ach_look_dir);
    for (int i = 0, n = game_count(); i < n; i++) { int in, rc; const char *nm = game_name(i, &in, &rc); if (nm) fprintf(f, "game=%d|%d|%s\n", rc, in, nm); }
    return fclose(f) ? -1 : 0;
}

// ---- API -------------------------------------------------------------------------------------------------------
void guide_init(const GuideDraw *d, const GuideEnv *e, const char *assetDir, const char *cfgPath) {
    memset(&G, 0, sizeof G);
    if (d) { G.d = *d; G.have_d = d->draw_quad != 0; }
    if (e) G.e = *e;
    snprintf(G.asset, sizeof G.asset, "%s", assetDir ? assetDir : "");
    G.dash_era = GERA_METRO;
    guide_read_cfg(cfgPath);
}
const GuideSettings *guide_settings(void) { return &G.s; }
void guide_set(int gs, int v) { if (gs >= 0 && gs < GS_COUNT) { set_val(gs, v); if (G.state != GUIDE_CLOSED) build_tabs(); } }
void guide_set_dash_era(int e) { if (e > GERA_AUTO && e < GERA_COUNT) G.dash_era = e; }
int guide_state(void) { return G.state; }
int guide_visible(void) { return G.state != GUIDE_CLOSED || G.modal; }
uint32_t guide_game_buttons(void) { return G.game_out; }
void guide_open(int tab) {
    if (G.state == GUIDE_OPEN || G.state == GUIDE_OPENING) return;
    const GLook *L = LK();
    if (!G.font_tried && G.have_d && G.d.tex_load) { char p[192]; int w, h; snprintf(p, sizeof p, "%s/font.xtx", G.asset); G.font_tex = G.d.tex_load(G.d.ctx, p, &w, &h); G.font_tried = 1; }
    G.tab = tab >= 0 && tab < L->ntabs ? tab : L->home; G.depth = 0; G.t_tab = -10;
    build_tabs();
    G.state = GUIDE_OPENING; G.t_state = G.now; G.modal_only = 0;
    if (G.e.action) G.e.action(G.e.ctx, GA_OPENED, 0);
}
void guide_close(void) {
    if (G.state == GUIDE_OPENING || G.state == GUIDE_OPEN) {
        double el = G.now - G.t_state, to = LK()->t_open, tc = LK()->t_close;
        G.state = GUIDE_CLOSING;   // closing mid-open: start the close at the matching point
        G.t_state = G.state == GUIDE_CLOSING && el < to ? G.now - tc * (1 - el / to) : G.now;
        G.mask_after = G.prev;
    }
}
static void step(double now) {
    if (now > G.now) G.now = now;
    const GLook *L = LK();
    if (G.state == GUIDE_OPENING && G.now - G.t_state >= L->t_open) G.state = GUIDE_OPEN;
    if (G.state == GUIDE_CLOSING && G.now - G.t_state >= L->t_close) { G.state = GUIDE_CLOSED; G.depth = 0; if (G.e.action) G.e.action(G.e.ctx, GA_CLOSED, 0); }
}
static int ensure_font(void) {
    if (!G.font_tried && G.have_d && G.d.tex_load) { char p[192]; int w, h; snprintf(p, sizeof p, "%s/font.xtx", G.asset); G.font_tex = G.d.tex_load(G.d.ctx, p, &w, &h); G.font_tried = 1; }
    return G.font_tex;
}
int guide_message_box(const char *ttl, const char *txt, const char *const *btn, int n, int focus, int ic, void (*done)(void *, int), void *tok) {
    if (G.modal) return 0;
    ensure_font();
    snprintf(G.mb_title, sizeof G.mb_title, "%s", ttl ? ttl : ""); snprintf(G.mb_text, sizeof G.mb_text, "%s", txt ? txt : "");
    if (n < 1 || !btn) { n = 1; snprintf(G.mb_btn[0], 64, "OK"); } else { if (n > 3) n = 3; for (int i = 0; i < n; i++) snprintf(G.mb_btn[i], 64, "%s", btn[i] ? btn[i] : ""); }
    G.mb_n = n; G.mb_sel = focus >= 0 && focus < n ? focus : 0; G.mb_icon = ic; G.mb_done = done; G.mb_tok = tok;
    G.modal = 1; G.t_modal = G.now; G.modal_only = G.state == GUIDE_CLOSED;
    return 1;
}
int guide_keyboard(const char *ttl, const char *desc, const char *def, int pw, void (*done)(void *, const char *), void *tok) {
    if (G.modal) return 0;
    ensure_font();
    snprintf(G.kb_title, sizeof G.kb_title, "%s", ttl ? ttl : ""); snprintf(G.kb_desc, sizeof G.kb_desc, "%s", desc ? desc : "");
    snprintf(G.kb_text, sizeof G.kb_text, "%s", def ? def : ""); G.kb_len = G.kb_caret = (int)strlen(G.kb_text);
    if (G.kb_len == 255) {   // default cut at 255 bytes: drop a split UTF-8 character
        int s = G.kb_len; while (s > 0 && (G.kb_text[s - 1] & 0xC0) == 0x80) s--;
        unsigned char lead = s > 0 ? (unsigned char)G.kb_text[s - 1] : 0; int need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (s > 0 && s - 1 + need > G.kb_len) { G.kb_len = s - 1; G.kb_text[G.kb_len] = 0; }
    }
    G.kb_caret = G.kb_len;
    const GLook *L = LK(); int metro = L->lay == LAY_NXE && (L->chrome0 >> 24);
    G.kb_pw = pw; G.kb_r = metro ? 0 : 1; G.kb_c = 1; G.kb_mode = KP_ALPHA; G.kb_caps = 0; G.kb_done = done; G.kb_tok = tok;   // focus 'a' / 'q' (GUESS)
    G.modal = 2; G.t_modal = G.now; G.modal_only = G.state == GUIDE_CLOSED;
    return 1;
}

// ---- input -----------------------------------------------------------------------------------------------------
static uint32_t chord_mask(void) { return G.s.combo == GCOMBO_SELECT_HOLD ? GB_SELECT : G.s.combo == GCOMBO_LR_SELECT ? (GB_L | GB_R | GB_SELECT) : (GB_START | GB_SELECT); }
static int chord(uint32_t btn) {   // closed state: returns 1 when the open chord completes; fills held_back / passed / tap_out
    uint32_t m = chord_mask(), down = btn & m, newp = btn & ~G.prev & m;
    if (G.latched) { if (!down) G.latched = 0; G.held_back = down; return 0; }
    G.passed &= down;                                            // released buttons stop passing
    if (G.s.combo == GCOMBO_SELECT_HOLD) {
        if (newp) { G.win = 1; G.t_first = G.now; }
        if (G.win) {
            if (!down) { G.win = 0; G.tap_out |= GB_SELECT; G.held_back = 0; return 0; }   // short press: one late frame
            if (G.now - G.t_first >= K_HOLD_SELECT) { G.win = 0; G.latched = 1; G.held_back = down; return 1; }
            G.held_back = down; return 0;
        }
        G.held_back = 0; return 0;
    }
    if (newp && !G.win && !(down & ~newp & ~G.held_back)) { G.win = 1; G.t_first = G.now; G.t_both = -1; }   // nothing else of the chord already passed
    else if (newp && !G.win) G.passed |= newp;                   // other chord button already with the game: not a chord
    if (G.win) {
        if (down == m) {
            if (G.s.combo != GCOMBO_HOLD) { G.win = 0; G.latched = 1; G.held_back = down; return 1; }
            if (G.t_both < 0) G.t_both = G.now;
            if (G.now - G.t_both >= K_HOLD_CHORD) { G.win = 0; G.latched = 1; G.held_back = down; return 1; }
            G.held_back = down; return 0;
        }
        if (G.t_both >= 0) {                                     // HOLD: let go early, swallow (the user meant the chord)
            if (!down) G.win = 0; else { G.win = 0; G.latched = 1; } G.held_back = down; return 0;
        }
        if (G.now - G.t_first > K_CHORD_WINDOW) { G.win = 0; G.passed |= down; G.held_back = 0; return 0; }   // deliver late
        if ((G.held_back & ~down)) { G.tap_out |= G.held_back & ~down; }   // tapped and released inside the window
        if (!down) { G.win = 0; G.held_back = 0; return 0; }
        G.held_back = down; return 0;
    }
    G.held_back = 0; return 0;
}
static void close_with_mask(uint32_t btn) { guide_close(); G.mask_after = btn; }
static void box_done(int r) { void (*d)(void *, int) = G.mb_done; void *t = G.mb_tok; G.modal = 0; if (d) d(t, r); }
static void kb_finish(int ok) { void (*d)(void *, const char *) = G.kb_done; void *t = G.kb_tok; G.modal = 0; if (d) d(t, ok ? G.kb_text : 0); }
static int pc_act[3];   // guide3: the gamer card box's buttons -> GA_* (0 = Back)
static void internal_box(void *tok, int r) {   // tok = BX_* of the Guide's own boxes
    int bx = (int)(intptr_t)tok;
    if (bx == BX_PROFILE) { if (r >= 0 && r < 3 && pc_act[r] && G.e.action) { guide_close(); G.e.action(G.e.ctx, pc_act[r], 0); } return; }
    if (r != 0) return;                                          // "Yes" is button 0
    if (bx == BX_HOME && G.e.action) { guide_close(); G.e.action(G.e.ctx, GA_DASHBOARD, 0); }
    if (bx == BX_OFF && G.e.action) { guide_close(); G.e.action(G.e.ctx, GA_TURN_OFF, 0); }
}
static void show_box(int bx) {
    static const char *const ok[] = { "OK" }, *const yn[] = { "Yes", "No" };
    const char *t = bx == BX_PROFILE ? profile() : BOX_TEXT[bx][0];
    if (bx == BX_PROFILE) {   // guide3 (PROFILE-MORE): own gamer card: picture, motto, Gamerscore; View Profile / Sign Out / Back
        char txt[256]; const char *mo = G.e.motto ? G.e.motto(G.e.ctx) : 0; int gs = G.e.gamerscore ? G.e.gamerscore(G.e.ctx) : -1, n = 0;
        snprintf(txt, sizeof txt, "%s%s%s%s", mo && *mo ? "\"" : "", mo && *mo ? mo : "", mo && *mo ? "\"\n" : "", gs >= 0 ? "" : BOX_TEXT[BX_PROFILE][1]);
        if (gs >= 0) { size_t l = strlen(txt); snprintf(txt + l, sizeof txt - l, "Gamerscore %d\nStatus Offline", gs); }
        const char *b[3];
        if (can(GA_PROFILE)) { b[n] = "View Profile"; pc_act[n++] = GA_PROFILE; }
        if (can(GA_SIGN_OUT)) { b[n] = "Sign Out"; pc_act[n++] = GA_SIGN_OUT; }
        b[n] = "Back"; pc_act[n++] = 0;
        guide_message_box(t, txt, b, n, 0, 4, internal_box, (void *)(intptr_t)bx);
        return;
    }
    if (bx == BX_HOME || bx == BX_OFF) guide_message_box(t, BOX_TEXT[bx][1], yn, 2, 1, 2, internal_box, (void *)(intptr_t)bx);   // focus No [g 1.5]
    else guide_message_box(t, BOX_TEXT[bx][1], ok, 1, 0, bx == BX_PROFILE ? 0 : 3, internal_box, (void *)(intptr_t)bx);
}
// ---- FW: guide (origin: FW-GUIDE-ACH-OVERLAY) achievement / awards list ----------------------------------------------
static char *ach_slurp(const char *path, long *len) {
    FILE *f = fopen(path, "rb"); char *b; long n;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 262144 || !(b = (char *)malloc((size_t)n + 1))) { fclose(f); return 0; }
    n = (long)fread(b, 1, (size_t)n, f); fclose(f); b[n] = 0; *len = n; return b;
}
static const char *ach_find(const char *s, const char *e, const char *key) {   // value start after `"key" :` inside [s,e), or NULL
    size_t kl = strlen(key);
    for (const char *p = s; p + kl + 2 < e; p++) {
        if (*p != '"' || (p > s && p[-1] == '\\') || strncmp(p + 1, key, kl) || p[kl + 1] != '"') continue;
        const char *q = p + kl + 2; while (q < e && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q < e && *q == ':') { q++; while (q < e && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++; return q; }
    }
    return 0;
}
static void ach_jstr(const char *s, const char *e, const char *key, char *out, int cap) {
    const char *p = ach_find(s, e, key); int n = 0; out[0] = 0;
    if (!p || *p != '"') return;
    for (p++; p < e && *p != '"' && n < cap - 4; p++) {
        if (*p == '\\' && p + 1 < e) {
            p++;
            if (*p == 'n') out[n++] = ' ';
            else if (*p == 'u' && p + 4 < e) {
                unsigned u = (unsigned)strtoul((char[5]){ p[1], p[2], p[3], p[4], 0 }, 0, 16); p += 4;
                if (u < 0x80) out[n++] = (char)u;
                else if (u < 0x800) { out[n++] = (char)(0xC0 | (u >> 6)); out[n++] = (char)(0x80 | (u & 63)); }
                else { out[n++] = (char)(0xE0 | (u >> 12)); out[n++] = (char)(0x80 | ((u >> 6) & 63)); out[n++] = (char)(0x80 | (u & 63)); }
            } else out[n++] = *p;
        } else out[n++] = *p;
    }
    out[n] = 0;
}
static void ach_path(char *out, size_t cap, const char *sub, const char *id, const char *ext) {
    // FW: a non-empty host-supplied ach_dir wins over a (possibly stale, LiveArea bubble) guide.cfg ach_dir; cfg is the fallback
 const char *hd = G.e.ach_dir ? G.e.ach_dir(G.e.ctx) : 0;
 const char *d = (hd && hd[0]) ? hd : ach_cfg_dir[0] ? ach_cfg_dir : 0;
    if (!d || !*d) d = "ux0:data/xnafw_profile";
    snprintf(out, cap, "%s/%s%s%s", d, sub, id, ext);
}
static const char *ach_id(void) { if (ach_cfg_id[0]) return ach_cfg_id; { const char *i = G.e.ach_title ? G.e.ach_title(G.e.ctx) : 0; return i && *i ? i : ach_cfg_id; } }   // guide.cfg ach_id overrides the host
static void ach_sort(void) {   // earned first (newest first), then locked, then secret (the 360 order)
    for (int i = 1; i < ach_n; i++) {
        AchItem x = ach_it[i]; int j = i;
        #define ACH_RANK(a) ((a).earned ? 0 : (a).secret ? 2 : 1)
        while (j > 0 && (ACH_RANK(ach_it[j - 1]) > ACH_RANK(x) || (ACH_RANK(ach_it[j - 1]) == ACH_RANK(x) && x.earned && ach_it[j - 1].t < x.t))) { ach_it[j] = ach_it[j - 1]; j--; }
        ach_it[j] = x;
    }
}
// FW: guide (origin: FW-GUIDE-ACH-OVERLAY) shared look override: <look_dir>/<theme>.ach.spec (+ .ach.xtx sprite sheet), docs/GUIDE_ACH_LOOK.md.
// Read once per open (bounded 2 KiB, no per-frame work); any missing/invalid part leaves the built-in value.
typedef struct { int on, rows, tex; float px, py, pw, ph, row_h, fs; int has_tile[2]; float tile[2][4]; uint32_t bg0, bg1, txt, acc; int has_bg0, has_bg1, has_txt, has_acc; float tw, th; } AchLook;
static AchLook ach_look; static char ach_look_tex_path[256]; static int ach_look_tex_id, ach_look_tex_w, ach_look_tex_h;
static int look_rgb(const char *v, uint32_t *out) {
    char *e; unsigned long x; if (strlen(v) < 6) return 0;
    x = strtoul(v, &e, 16); if (e != v + 6 || (*e && *e != '\r' && *e != '\n')) return 0; *out = (uint32_t)x; return 1;
}
static void ach_look_load(void) {
    char path[256], buf[2049], *l; FILE *f; size_t n; AchLook k; const char *dir = ach_look_dir[0] ? ach_look_dir : "ux0:data/xcc/shared/look";
    memset(&k, 0, sizeof k); k.rows = 5; k.px = 120; k.py = 52; k.pw = 720; k.ph = 440; k.row_h = 64; k.fs = 1; ach_look = k;
    snprintf(path, sizeof path, "%s/%s.ach.spec", dir, ach_look_cfg[0] ? ach_look_cfg : "default");
    f = fopen(path, "rb"); if (!f) return;
    n = fread(buf, 1, 2048, f); fclose(f); buf[n] = 0;
    for (l = strtok(buf, "\n"); l; l = strtok(0, "\n")) {
        char *eq = strchr(l, '='), *v; float a, b, c, d; if (!eq || l[0] == '#') continue;
        *eq = 0; v = eq + 1;
        if (!strcmp(l, "panel") && sscanf(v, "%f,%f,%f,%f", &a, &b, &c, &d) == 4 && c >= 300 && d >= 160 && a >= 0 && b >= 0 && a + c <= 960 && b + d <= 544) { k.px = a; k.py = b; k.pw = c; k.ph = d; }
        else if (!strcmp(l, "row_h") && sscanf(v, "%f", &a) == 1 && a >= 24 && a <= 120) k.row_h = a;
        else if (!strcmp(l, "rows") && sscanf(v, "%f", &a) == 1 && a >= 1 && a <= 12) k.rows = (int)a;
        else if (!strcmp(l, "font_scale") && sscanf(v, "%f", &a) == 1 && a >= 0.5f && a <= 2) k.fs = a;
        else if ((!strcmp(l, "earned_tile") || !strcmp(l, "locked_tile")) && sscanf(v, "%f,%f,%f,%f", &a, &b, &c, &d) == 4 && a >= 0 && b >= 0 && c > 0 && d > 0) {
            int i = l[0] == 'l'; k.has_tile[i] = 1; k.tile[i][0] = a; k.tile[i][1] = b; k.tile[i][2] = c; k.tile[i][3] = d;
        }
        else if (!strcmp(l, "bg_top")) k.has_bg0 = look_rgb(v, &k.bg0);
        else if (!strcmp(l, "bg_bottom")) k.has_bg1 = look_rgb(v, &k.bg1);
        else if (!strcmp(l, "text")) k.has_txt = look_rgb(v, &k.txt);
        else if (!strcmp(l, "accent")) k.has_acc = look_rgb(v, &k.acc);
    }
    if (86 + k.rows * k.row_h + 44 > k.ph) return;   // rows do not fit the panel: whole file ignored, built-in look
    if ((k.has_tile[0] || k.has_tile[1]) && G.have_d && G.d.tex_load) {
        snprintf(path, sizeof path, "%s/%s.ach.xtx", dir, ach_look_cfg[0] ? ach_look_cfg : "default");
        if (strcmp(path, ach_look_tex_path)) { snprintf(ach_look_tex_path, sizeof ach_look_tex_path, "%s", path); ach_look_tex_id = G.d.tex_load(G.d.ctx, path, &ach_look_tex_w, &ach_look_tex_h); }
        k.tex = ach_look_tex_id; k.tw = (float)ach_look_tex_w; k.th = (float)ach_look_tex_h;
        if (k.tex <= 0 || k.tw <= 0 || k.th <= 0) { k.tex = 0; k.has_tile[0] = k.has_tile[1] = 0; }
    } else k.has_tile[0] = k.has_tile[1] = 0;
    k.on = 1; ach_look = k;
}
static int ach_rows(void) { return ach_look.on ? ach_look.rows : 5; }
static int ach_load(int awards) {
    const char *id = ach_id(); char path[256], *b; long n; const char *e;
    ach_n = ach_gs_earned = ach_gs_total = 0;
    if (!id || !*id) return 0;
    if (!awards) {
        ach_path(path, sizeof path, "lists/", id, ".json"); b = ach_slurp(path, &n);
        if (!b) { snprintf(path, sizeof path, "%s", ach_cfg_list[0] ? ach_cfg_list : "app0:achievements.json"); b = ach_slurp(path, &n); }
        if (!b) return 0;
        { char *sl = strrchr(path, '/'); size_t dl = sl ? (size_t)(sl - path) : 0; if (dl >= sizeof ach_icon_dir) dl = 0; memcpy(ach_icon_dir, path, dl); ach_icon_dir[dl] = 0; }
        e = b + n;
        const char *p = ach_find(b, e, "achievements");
        while (p && p < e && ach_n < ACH_MAX) {
            const char *o = strchr(p, '{'); if (!o || o >= e) break;
            const char *c = o + 1; int instr = 0;
            for (; c < e && (instr || *c != '}'); c++) { if (*c == '"' && c[-1] != '\\') instr = !instr; }
            AchItem *a = &ach_it[ach_n]; memset(a, 0, sizeof *a);
            ach_jstr(o, c, "key", a->key, sizeof a->key); ach_jstr(o, c, "name", a->name, sizeof a->name); ach_jstr(o, c, "description", a->desc, sizeof a->desc); ach_jstr(o, c, "icon", a->icon, sizeof a->icon);
            const char *v = ach_find(o, c, "gamerScore"); a->score = v ? atoi(v) : 0;
            v = ach_find(o, c, "displayBeforeEarned"); a->secret = v && !strncmp(v, "false", 5);
            if (a->key[0]) { if (!a->name[0]) { char kk[48]; memcpy(kk, a->key, sizeof kk); snprintf(a->name, sizeof a->name, "%s", kk); } ach_n++; }
            p = c + 1;
        }
        free(b);
        ach_path(path, sizeof path, "", id, ".ach"); b = ach_slurp(path, &n);
        if (b) {
            for (char *l = strtok(b, "\n"); l; l = strtok(0, "\n")) {
                char *t = strchr(l, '\t'); long tm = 0; if (t) { *t = 0; tm = atol(t + 1); }
                for (int i = 0; i < ach_n; i++) if (!strcmp(ach_it[i].key, l)) { ach_it[i].earned = 1; ach_it[i].t = tm; }
            }
            free(b);
        }
    } else {
        ach_path(path, sizeof path, "lists/", id, ".awards.tsv"); b = ach_slurp(path, &n);
        if (b) {
            for (char *l = strtok(b, "\n"); l && ach_n < ACH_MAX; l = strtok(0, "\n")) {
                char *t1 = strchr(l, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : 0; size_t L = strlen(l);
                if (L && l[L - 1] == '\r') l[L - 1] = 0;
                if (!t1 || l[0] == '#') continue;
                if (t2) *t2 = 0;
                *t1 = 0; AchItem *a = &ach_it[ach_n]; memset(a, 0, sizeof *a);
                snprintf(a->key, sizeof a->key, "%s", l); snprintf(a->name, sizeof a->name, "%s", t1 + 1);
                if (t2) snprintf(a->desc, sizeof a->desc, "%s", t2 + 1);
                ach_n++;
            }
            free(b);
        }
        ach_path(path, sizeof path, "", id, ".avr"); b = ach_slurp(path, &n);
        if (b) {
            for (char *l = strtok(b, "\n"); l; l = strtok(0, "\n")) {
                if (l[0] != 'u' || l[1] != '\t') continue;
                char *k = l + 2, *t = strchr(k, '\t'); long tm = 0; if (t) { *t = 0; tm = atol(t + 1); }
                int hit = 0;
                for (int i = 0; i < ach_n; i++) if (!strcmp(ach_it[i].key, k)) { ach_it[i].earned = 1; ach_it[i].t = tm; hit = 1; }
                if (!hit && ach_n < ACH_MAX) { AchItem *a = &ach_it[ach_n++]; memset(a, 0, sizeof *a); snprintf(a->key, sizeof a->key, "%s", k); snprintf(a->name, sizeof a->name, "%s", k); a->earned = 1; a->t = tm; }
            }
            free(b);
        }
    }
    for (int i = 0; i < ach_n; i++) { ach_gs_total += ach_it[i].score; if (ach_it[i].earned) ach_gs_earned += ach_it[i].score; }
    ach_sort();
    return ach_n;
}
// FW: per-achievement icons: read once per overlay open (at most 32, 64x64 only, no per-frame IO), freed on close. Any failure = generic tile.
static void ach_icons_free(void) {
    if (ach_icon_used && G.have_d && G.d.icon_free_all) G.d.icon_free_all(G.d.ctx);
    ach_icon_used = 0; for (int i = 0; i < ach_n; i++) ach_it[i].itex = 0;
}
static void ach_icons_load(void) {
    int cnt = 0; ach_icon_used = 0;
    if (ach_awards || !G.have_d || !G.d.icon_load || !G.d.icon_free_all) return;
    for (int i = 0; i < ach_n && cnt < 32; i++) {
        AchItem *a = &ach_it[i]; char p[384]; int w = 0, h = 0, id; a->itex = 0;
        // FW: an "app0:" prefix is accepted as-is (lists/<id>.json carries app0: icon paths); any other ':' , '/' start, '..' or '\' stays rejected
        int app0 = !strncmp(a->icon, "app0:", 5);
        if (!a->icon[0] || a->icon[0] == '/' || strstr(a->icon, "..") || strchr(a->icon + (app0 ? 5 : 0), ':') || strchr(a->icon, '\\') || (app0 && !a->icon[5] )) continue;
        if (app0) snprintf(p, sizeof p, "%s", a->icon);
        else snprintf(p, sizeof p, "%s%s%s", ach_icon_dir, ach_icon_dir[0] ? "/" : "", a->icon);
        cnt++;
        id = G.d.icon_load(G.d.ctx, p, &w, &h); if (id > 0) ach_icon_used = 1;
        if (id > 0 && w == 64 && h == 64) a->itex = id;
    }
}
int guide_show_achievements(int awards) {
    if (G.modal || !ach_load(awards)) return 0;
    ach_awards = awards; ach_sel = ach_top = 0; ach_look_load(); ach_icons_load();
    G.modal = 3; G.t_modal = G.now; G.modal_only = G.state == GUIDE_CLOSED;
    return 1;
}
void guide_test_card(void) { show_box(BX_PROFILE); }   // test plan only
static void activate(GPane *p) {
    if (!p->n) return;
    GItem *it = &p->it[p->sel];
    switch (it->kind) {
    case IK_ACT: if (it->arg == GA_DASHBOARD && title()) { show_box(BX_HOME); break; }   // same confirm as Y [g 1.5]; over the dashboard: straight home
        guide_close(); if (G.e.action) G.e.action(G.e.ctx, it->arg, 0); break;
    case IK_SYS: if (it->arg == GA_ACHIEVE && ach_mode != GACH_OFF && (!can(it->arg) || ach_mode == GACH_FORCE) && guide_show_achievements(0)) break;   // FW: guide overlay
        if (can(it->arg)) { guide_close(); G.e.action(G.e.ctx, it->arg, 0); } else show_box(it->arg == GA_ACHIEVE ? BX_ACH : it->arg == GA_DOWNLOADS ? BX_DOWNLOADS : BX_LIVE); break;
    case IK_RECENT: guide_close(); if (G.e.action) G.e.action(G.e.ctx, GA_LAUNCH, it->arg); break;
    case IK_BOX: case IK_MUSIC: if (it->arg == BX_AWARDS && ach_mode != GACH_OFF && guide_show_achievements(1)) break;   // FW: guide overlay
        show_box(it->arg); break;
    case IK_PROFILE: show_box(BX_PROFILE); break;
    case IK_TURN_OFF: show_box(BX_OFF); break;
    case IK_BANNER: guide_close(); break;                        // back to the game
    case IK_OPTION: { int v = set_val(it->arg, get_val(it->arg) + 1); (void)v; build_tabs(); if (G.e.action) G.e.action(G.e.ctx, GA_SETTING, it->arg); break; }
    case IK_SUB_GAMES: push(IK_SUB_GAMES); if (!cur()->n) { G.depth--; show_box(BX_NOGAMES); } break;
    default: push(it->kind);
    }
}
static void move(GPane *p, int d) {
    if (!p->n) return;
    p->sel = (p->sel + d + p->n) % p->n;
    int vis = LK()->rvis;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + vis) p->top = p->sel - vis + 1;
}
static int kb_metro(void) { const GLook *L = LK(); return L->lay == LAY_NXE && (L->chrome0 >> 24); }
static int kb_nrows(void) { return G.kb_mode == KP_ALPHA ? 5 : 6; }
static int kb_side(int r) { return r <= 1 ? 0 : r <= 3 ? 1 : 2; }   // side button beside a row (both styles)
static const char *kb_rowstr(int r) {
    if (G.kb_mode == KP_SYM) return KB_SYM[r];
    if (G.kb_mode == KP_ACC) return KB_ACC[G.kb_caps][r];
    return r < 4 ? KB_ALPHA[kb_metro()][G.kb_caps][r] : "";
}
static int kb_cell(int r, int c, char out[8]) {   // key r (0-3, 5) column c (1-10): its UTF-8 text; returns bytes
    const char *s = kb_rowstr(r == 5 ? 4 : r);
    for (int i = 1; i < c && *s; i++) utf8(&s);
    const char *e = s; if (*e) utf8(&e);
    int n = (int)(e - s); memcpy(out, s, n); out[n] = 0; return n;
}
static void kb_insert(const char *s, int n) {
    if (n <= 0 || G.kb_len + n > 255) return;
    memmove(G.kb_text + G.kb_caret + n, G.kb_text + G.kb_caret, G.kb_len - G.kb_caret + 1);
    memcpy(G.kb_text + G.kb_caret, s, n); G.kb_caret += n; G.kb_len += n;
}
static void kb_caret_move(int d) {   // by whole UTF-8 characters
    if (d < 0) { if (G.kb_caret > 0) do G.kb_caret--; while (G.kb_caret > 0 && (G.kb_text[G.kb_caret] & 0xC0) == 0x80); }
    else { if (G.kb_caret < G.kb_len) do G.kb_caret++; while (G.kb_caret < G.kb_len && (G.kb_text[G.kb_caret] & 0xC0) == 0x80); }
}
static void kb_backspace(void) {
    int e = G.kb_caret; if (!e) return;
    kb_caret_move(-1); memmove(G.kb_text + G.kb_caret, G.kb_text + e, G.kb_len - e + 1); G.kb_len -= e - G.kb_caret;
}
static void kb_page(int page) { G.kb_mode = G.kb_mode == page ? KP_ALPHA : page; if (G.kb_r >= kb_nrows()) G.kb_r = 4; }   // each control has its own page; again = back to Alphabet
static void kb_key(void) {
    if (G.kb_c == 0 || G.kb_c == 11) {   // side buttons: Left/Cursor, Symbols (LT), Caps | Right/Cursor, Accents (RT), Done
        int s = G.kb_r == 5 ? 2 : kb_side(G.kb_r), right = G.kb_c == 11;
        if (s == 0) kb_caret_move(right ? 1 : -1);
        else if (s == 1) kb_page(right ? KP_ACC : KP_SYM);
        else if (right) kb_finish(1);
        else if (G.kb_mode != KP_SYM) G.kb_caps ^= 1;            // Caps is dimmed on the Symbols page (kb_nxe_521.5.png)
        return;
    }
    if (G.kb_r == 4) { if (G.kb_c <= 5) kb_backspace(); else kb_insert(" ", 1); return; }
    char k[8]; int n = kb_cell(G.kb_r, G.kb_c, k); kb_insert(k, n);
}
static void kb_nav(uint32_t pd) {
    int n = kb_nrows();
    if (pd & (GB_UP | GB_DOWN)) {
        int d = (pd & GB_UP) ? -1 : 1;
        if (G.kb_c == 0 || G.kb_c == 11) {                        // side column: 3 tall buttons
            int s = kb_side(G.kb_r) + d;
            if (s >= 0 && s <= 2) G.kb_r = s * 2;
            else if (n == 6) { G.kb_r = 5; G.kb_c = G.kb_c ? 10 : 1; }
            else G.kb_r = s < 0 ? 4 : 0;
        } else G.kb_r = (G.kb_r + d + n) % n;
    }
    if (pd & (GB_LEFT | GB_RIGHT)) {
        int d = (pd & GB_LEFT) ? -1 : 1, c = G.kb_c;
        if (G.kb_r == 5) c = c + d < 1 ? 10 : c + d > 10 ? 1 : c + d;                       // extra row: keys only
        else if (G.kb_r == 4) c = d > 0 ? (c == 0 ? 1 : c <= 5 ? 6 : c <= 10 ? 11 : 0) : (c == 11 ? 6 : c >= 6 ? 1 : c >= 1 ? 0 : 11);   // side, Backspace, Space, side
        else c = (c + d + 12) % 12;
        G.kb_c = c;
    }
}
static uint32_t dirs(uint32_t btn, float lx, float ly) {
    uint32_t d = btn & (GB_UP | GB_DOWN | GB_LEFT | GB_RIGHT);
    if (ly < -K_STICK) d |= GB_UP;
    if (ly > K_STICK) d |= GB_DOWN;
    if (lx < -K_STICK) d |= GB_LEFT;
    if (lx > K_STICK) d |= GB_RIGHT;
    return d;
}
int guide_input(uint32_t btn, float lx, float ly, double now) {
    step(now);
    uint32_t m = chord_mask(), newp = btn & ~G.prev, A = G.s.swap ? GB_CIRCLE : GB_CROSS, B = G.s.swap ? GB_CROSS : GB_CIRCLE;
    int owns = G.state == GUIDE_OPENING || G.state == GUIDE_OPEN || G.modal;
    G.tap_out = 0;
    if (!owns) {
        if (chord(btn)) { guide_open(-1); G.prev = btn; G.game_out = 0; G.rep_dir = dirs(btn, lx, ly); return 1; }
        G.mask_after &= btn;                                     // held through the close: ignored until released [g 0]
        G.game_out = (btn & ~G.held_back & ~G.mask_after) | G.tap_out;
        G.prev = btn; return 0;
    }
    G.game_out = 0;
    // repeat for directions
    uint32_t d = dirs(btn, lx, ly), pd = 0;
    if (d != G.rep_dir) { pd = d & ~G.rep_dir; G.rep_dir = d; G.rep_t = now + K_REPEAT_FIRST; }
    else if (d && now >= G.rep_t) { pd = d; G.rep_t = now + K_REPEAT_NEXT; }
    if (G.latched && !(btn & m)) G.latched = 0;
    if (G.modal == 1) {
        if (pd & GB_UP) G.mb_sel = (G.mb_sel + G.mb_n - 1) % G.mb_n;
        if (pd & GB_DOWN) G.mb_sel = (G.mb_sel + 1) % G.mb_n;
        if (newp & A) box_done(G.mb_sel); else if (newp & B) box_done(-1);
    } else if (G.modal == 3) {   // FW: guide (origin: FW-GUIDE-ACH-OVERLAY) list: up/down, L/R page, A/B back
        if (pd & GB_UP) { if (ach_sel > 0) ach_sel--; }
        if (pd & GB_DOWN) { if (ach_sel < ach_n - 1) ach_sel++; }
        if (newp & GB_L) ach_sel = ach_sel > ach_rows() ? ach_sel - ach_rows() : 0;
        if (newp & GB_R) ach_sel = ach_sel + ach_rows() < ach_n ? ach_sel + ach_rows() : ach_n - 1;
        if (ach_sel < ach_top) ach_top = ach_sel;
        if (ach_sel > ach_top + ach_rows() - 1) ach_top = ach_sel - ach_rows() + 1;
        if (newp & (A | B)) { G.modal = 0; ach_icons_free(); }
    } else if (G.modal == 2) {
        kb_nav(pd);   // 360 pad: LB/RB cursor, LT/RT pages, L-stick click Caps, X Backspace, Y Space, Start Done, B Back
        // Vita has no triggers or stick click: L/R = LB/RB cursor; Select+L = LT (Symbols), Select+R = RT (Accents);
        // Select tapped alone = Caps (toggled on release so the page chord does not flip it)
        if (newp & GB_SELECT) G.kb_selused = 0;
        if (btn & GB_SELECT) {
            if (newp & GB_L) { kb_page(KP_SYM); G.kb_selused = 1; }
            if (newp & GB_R) { kb_page(KP_ACC); G.kb_selused = 1; }
        } else {
            if (newp & GB_L) kb_caret_move(-1);
            if (newp & GB_R) kb_caret_move(1);
            if ((G.prev & GB_SELECT) && !G.kb_selused && G.kb_mode != KP_SYM) G.kb_caps ^= 1;
        }
        if (newp & A) kb_key();
        else if (newp & GB_SQUARE) kb_backspace();
        else if (newp & GB_TRIANGLE) kb_insert(" ", 1);
        else if (newp & GB_START) kb_finish(1);
        else if (newp & B) kb_finish(0);
    } else if (G.state == GUIDE_OPEN || G.state == GUIDE_OPENING) {
        GPane *p = cur(); const GLook *L = LK();
        if (!G.latched && (btn & m) == m && (newp & m)) { close_with_mask(btn); }
        else if (G.s.combo == GCOMBO_SELECT_HOLD && !G.latched && (newp & GB_SELECT)) { close_with_mask(btn); }
        else if (pd & (GB_UP | GB_DOWN)) {
            int d = (pd & GB_UP) ? -1 : 1;
            if (L->lay == LAY_BLADE && !G.depth && p->n) {   // the Community buttons are one row: up/down steps over the group
                while (community(&p->it[p->sel]) && p->sel + d >= 0 && p->sel + d < p->n && community(&p->it[p->sel + d])) p->sel += d;
                move(p, d);
                while (community(&p->it[p->sel]) && p->sel > 0 && community(&p->it[p->sel - 1])) p->sel--;   // enter on Messages
            } else move(p, d);
        }
        else if ((pd & (GB_LEFT | GB_RIGHT)) && p->n && p->it[p->sel].kind == IK_OPTION) {
            GItem *it = &p->it[p->sel]; set_val(it->arg, get_val(it->arg) + ((pd & GB_LEFT) ? -1 : 1)); build_tabs();
            if (G.e.action) G.e.action(G.e.ctx, GA_SETTING, it->arg);
        } else if ((pd & (GB_LEFT | GB_RIGHT)) && !G.depth && L->lay == LAY_BLADE && p->n && community(&p->it[p->sel])) {
            int ns = p->sel + ((pd & GB_LEFT) ? -1 : 1); if (ns >= 0 && ns < p->n && community(&p->it[ns])) p->sel = ns;
        } else if (((pd & (GB_LEFT | GB_RIGHT)) || (newp & (GB_L | GB_R))) && !G.depth && L->ntabs > 1) {
            int dir = (pd & GB_LEFT) || (newp & GB_L) ? -1 : 1, nt = G.tab + dir;
            if (nt >= 0 && nt < L->ntabs) { G.prev_tab = G.tab; G.tab = nt; G.t_tab = now; G.tab_dir = dir; }
        }
        else if (newp & A) activate(p);
        else if (newp & B) { if (G.depth) G.depth--; else close_with_mask(btn); }
        else if ((newp & GB_TRIANGLE) && title() && can(GA_DASHBOARD)) show_box(BX_HOME);
        else if ((newp & GB_TRIANGLE) && !title() && can(GA_DASHBOARD) && L->lay != LAY_BLADE) { guide_close(); G.e.action(G.e.ctx, GA_DASHBOARD, 0); }   // guide3: over the dashboard Y goes home
        else if ((newp & GB_SQUARE) && can(GA_SIGN_OUT)) { guide_close(); G.e.action(G.e.ctx, GA_SIGN_OUT, 0); }   // guide3: X Sign Out (t5-13.0.jpg, mont_b.jpg)
    }
    G.prev = btn;
    if (G.modal_only && !G.modal) { G.modal_only = 0; G.mask_after = btn; }
    return 1;
}

// ---- drawing ---------------------------------------------------------------------------------------------------
static uint32_t leg_override;   // legend text colour inside boxes (light background)
static void legend(float x, float y, int b, const char *label, const GLook *L) {
    float r = L->leg_disc / 2;
    if (G.s.legend) {   // PS Vita symbols on a dark disc; A=Cross B=Circle X=Square Y=Triangle (swapped confirm honoured)
        int sym = b == LB_A ? (G.s.swap ? 1 : 0) : b == LB_B ? (G.s.swap ? 0 : 1) : b == LB_X ? 2 : 3;
        disc(x, y, r, HX(0x1A1A1A, 255));
        float s = r * 1.7f;
        if (sym == 0) ICON(CROSS, x - s / 2, y - s / 2, s, s, VITA_SYM[0]); else if (sym == 1) ICON(CIRCLE, x - s / 2, y - s / 2, s, s, VITA_SYM[1]);
        else if (sym == 2) ICON(SQUARE, x - s / 2, y - s / 2, s, s, VITA_SYM[2]); else ICON(TRIANGLE, x - s / 2, y - s / 2, s, s, VITA_SYM[3]);
    } else {
        static const char *const let[4] = { "A", "B", "X", "Y" };
        disc(x, y, r, BTN_RING[b]); disc(x, y, r - 1.5f, BTN_FILL[b]);
        text(let[b], x, y + r * .42f, r * 1.25f, BTN_TEXT[b], 1, 1);
    }
    text(label, x + r + 5, y + L->leg_font * .36f, L->leg_font, leg_override ? leg_override : L->leg_col, 0, 0);
}
static void legends(const GLook *L, float x, float y) {
    int sub = G.depth > 0, ingame = title() && can(GA_DASHBOARD);
    // guide3: each prompt follows the previous one's text (mont_b.jpg: A 289, B 361, X 423, Y 513), X Sign Out when the host has it
    const char *bl = sub || L->lay == LAY_NXE ? "Back" : "Close";   // NXE top level: "B Back" (n_guide1.png)
    float r = L->leg_disc / 2, pad = r * 2 + 5 + 9;
    legend(x, y, LB_A, "Select", L); x += pad + text_w("Select", L->leg_font, 0);
    legend(x, y, LB_B, bl, L); x += pad + text_w(bl, L->leg_font, 0);
    if (can(GA_SIGN_OUT)) { legend(x, y, LB_X, "Sign Out", L); x += pad + text_w("Sign Out", L->leg_font, 0); }
    if (ingame || (L->lay == LAY_NXE && can(GA_DASHBOARD))) legend(x, y, LB_Y, L->lay == LAY_METRO ? "Xbox Home" : "Xbox Dashboard", L);   // [b 85] / n_guide1.png / [m 3]
}
static void clock_batt(const GLook *L, float right, float y, uint32_t col) {
    int h, m, d, mo, pct, chg; char s[32]; float x = right; (void)x;
    if (G.e.clock && G.e.clock(G.e.ctx, &h, &m, &d, &mo)) {
        if (G.e.clock24 && G.e.clock24(G.e.ctx)) snprintf(s, sizeof s, "%d:%02d", h, m);
        else snprintf(s, sizeof s, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");   // "12:34 PM" style [g 1.6]
        text(s, x, y, L->clk_font, col, 2, 0);
    }
    // guide3: battery + controller icon placement per look (mont_b.jpg 280-335 y137 / mont_c.jpg above the clock / t5-13.0.jpg band)
    int light = L->lay == LAY_NXE && (L->chrome0 >> 24);
    float bw = 22, bh = 11, bx, by, px;
    if (L->lay == LAY_BLADE) { bx = 97; by = y - bh - 1; px = bx + bw + 18; }
    else if (light) { bx = right - 50; by = y - 31; px = bx - 22; disc(right - 9, by + bh / 2, 6.5f, HX(0x7CC242, 255)); disc(right - 9, by + bh / 2, 4.5f, HX(0x2A3238, 255)); }
    else { bx = L->x + 6; by = y - bh - 1; px = bx + bw + 20; }
    { float cx = px, cy = by + bh / 2 + .5f;   // controller: body + two grips
      rrect(cx - 9, cy - 4.5f, 18, 7, 3.5f, col, col); disc(cx - 6, cy + 2.5f, 3.2f, col); disc(cx + 6, cy + 2.5f, 3.2f, col); }
    if (G.e.battery && G.e.battery(G.e.ctx, &pct, &chg)) {        // 4-level icon [g 1.6]
        int lv = pct >= 88 ? 4 : pct >= 63 ? 3 : pct >= 38 ? 2 : pct >= 13 ? 1 : 0;
        frame(bx, by, bw, bh, 1.5f, col); rect(bx + bw, by + 3, 2.5f, bh - 6, col);
        for (int i = 0; i < lv; i++) rect(bx + 3 + i * 4.4f, by + 3, 3.4f, bh - 6, chg ? HX(0x7CC242, 255) : col);
    }
}
static void gamerpic(float x, float y, float s, uint32_t border) {   // the host's picture (env.gamerpic), else an initial on a tile
    if (G.e.gamerpic && T.a > 0.004f && G.e.gamerpic(G.e.ctx, T.cx + (x - T.cx) * T.s + T.ox, T.cy + (y - T.cy) * T.s + T.oy, s * T.s, T.a)) return;
    const char *p = profile(); char ini[2] = { (char)(p[0] >= 'a' && p[0] <= 'z' ? p[0] - 32 : p[0]), 0 };
    if (border) rect(x - 2, y - 2, s + 4, s + 4, border);
    vgrad(x, y, s, s, HX(0x5A6E8C, 255), HX(0x2E3A4E, 255));
    text(ini, x + s / 2, y + s * .7f, s * .6f, HX(0xFFFFFF, 255), 1, 1);
}
// the six disabled transport buttons (play, previous, stop, next, shuffle, volume: SPEC 2.1 / 2.3); chevron icon, mirrored by swapped u
static void transport(float x, float y, float w, float h, uint32_t k0, uint32_t k1, uint32_t edge, uint32_t c) {
    for (int k = 0; k < 6; k++) { float kw = (w - 5 * 4) / 6, kx = x + k * (kw + 4);
        rrect(kx, y, kw, h, 3, k0, k1); frame(kx, y, kw, h, 1, edge);
        float mx = kx + kw / 2, my = y + h / 2;
        float u0 = (float)GI_CHEVR_X / GF_ATLAS_W, u1 = (float)(GI_CHEVR_X + GI_CHEVR_S) / GF_ATLAS_W, v0 = (float)GI_CHEVR_Y / GF_ATLAS_H, v1 = (float)(GI_CHEVR_Y + GI_CHEVR_S) / GF_ATLAS_H;
        #define CHV(x, y, left) do { if (G.font_tex) Q(G.font_tex, x, y, 12, 12, left ? u1 : u0, v0, left ? u0 : u1, v1, c, c, c, c, 0); } while (0)
        if (k == 0) CHV(mx - 6, my - 6, 0);
        else if (k == 1) { rect(mx - 7, my - 5, 2, 10, c); CHV(mx - 5, my - 6, 1); }
        else if (k == 2) rect(mx - 5, my - 5, 10, 10, c);
        else if (k == 3) { CHV(mx - 7, my - 6, 0); rect(mx + 5, my - 5, 2, 10, c); }
        else if (k == 4) { rect(mx - 8, my - 4, 12, 2, c); rect(mx - 8, my + 2, 12, 2, c); CHV(mx + 1, my - 9, 0); CHV(mx + 1, my - 3, 0); }
        else { rect(mx - 8, my - 3, 4, 6, c); CHV(mx - 6, my - 6, 1); rect(mx + 3, my - 4, 1.5f, 8, c); rect(mx + 6, my - 5, 1.5f, 10, c); }
        #undef CHV
    }
}
// guide3: small row icons drawn from primitives (mont_b.jpg / mont_c.jpg right column, t5-13.0.jpg community buttons)
enum { RI_NONE = -1, RI_PERSON, RI_PARTY, RI_MAIL, RI_CHAT, RI_TRAY, RI_PAD };
static void row_icon(int k, float cx, float cy, uint32_t c, uint32_t bg) {
    if (k == RI_PERSON) { disc(cx, cy - 3.5f, 3.4f, c); rrect(cx - 4.5f, cy + .5f, 9, 6.5f, 3, c, c); }
    else if (k == RI_PARTY) { disc(cx - 4, cy - 3, 2.8f, c); rrect(cx - 7.5f, cy + .5f, 7, 5.5f, 2.5f, c, c); disc(cx + 4, cy - 3, 2.8f, c); rrect(cx + .5f, cy + .5f, 7, 5.5f, 2.5f, c, c);
        disc(cx, cy - 1, 3.2f, c); rrect(cx - 4, cy + 2.5f, 8, 5, 2.5f, c, c); }
    else if (k == RI_MAIL) { rect(cx - 7, cy - 5, 14, 10, c); rect(cx - 5.5f, cy - 3.5f, 11, 1.2f, bg); rect(cx - 3, cy - 2.3f, 6, 1.2f, bg); }
    else if (k == RI_CHAT) { rrect(cx - 7, cy - 5.5f, 14, 9, 4, c, c); rect(cx - 4, cy + 3, 3, 3, c); }
    else if (k == RI_TRAY) { disc(cx, cy, 7, c); disc(cx, cy, 2.2f, bg); }
    else if (k == RI_PAD) { rrect(cx - 8, cy - 4, 16, 8.5f, 4, c, c); disc(cx - 4, cy, 1.6f, bg); disc(cx + 4.5f, cy, 1.6f, bg); }
}
static int item_icon(const GItem *it) {
    if (it->kind == IK_SYS) return it->arg == GA_FRIENDS ? RI_PERSON : it->arg == GA_MESSAGES ? RI_MAIL : RI_NONE;
    if (it->kind == IK_BOX) return it->arg == BX_PARTY ? RI_PARTY : it->arg == BX_CHAT ? RI_CHAT : it->arg == BX_TRAY ? RI_TRAY : it->arg == BX_PLAYERS ? RI_PAD : RI_NONE;
    return RI_NONE;
}
static int item_badge(const GItem *it) {   // count from the host (env.badge); GA_NONE = recently met players
    if (!G.e.badge) return -1;
    if (it->kind == IK_SYS && (it->arg == GA_FRIENDS || it->arg == GA_MESSAGES)) return G.e.badge(G.e.ctx, it->arg);
    if (it->kind == IK_BOX && it->arg == BX_PARTY) return G.e.badge(G.e.ctx, GA_PARTY);
    if (it->kind == IK_BOX && it->arg == BX_PLAYERS) return G.e.badge(G.e.ctx, GA_NONE);
    return -1;
}
static void rows(const GLook *L, GPane *p, float x0, float y0, float w, float fade) {
    float sa = T.a; T.a *= fade;
    if (!p->n) { text(p->kind == IK_SUB_GAMES ? BOX_TEXT[BX_NOGAMES][1] : "", x0 + 12, y0 + L->rh * .7f, L->rfont, L->txt_off, 0, 0); }
    for (int i = p->top; i < p->n && i < p->top + L->rvis; i++) {
        GItem *it = &p->it[i]; float y = y0 + (i - p->top) * L->rpitch; int sel = i == p->sel;
        uint32_t tc = sel ? L->txt_sel : it->kind == IK_BOX && it->arg == BX_LIVE ? L->txt_off : L->txt;
        if (it->kind == IK_PROFILE) continue;                    // drawn as the gamer card (blades)
        if (it->kind == IK_MUSIC) {   // last item, two slots: slate has the transport above the box (SPEC 2.1), light below it (2.2)
            int light = (L->chrome0 >> 24) != 0; float ty = light ? y + L->rpitch : y; y = light ? y : y + L->rpitch;
            transport(x0 + 2, ty + 4, w - 4, L->rh - 8, light ? HX(0xF2F2F2, 255) : HX(0x66747F, 255), light ? HX(0xD2D2D2, 255) : HX(0x4A5662, 255),
                      light ? HX(0xB0B0B0, 255) : HX(0x8492A0, 255), light ? HX(0x9A9A9A, 255) : HX(0xB4BEC8, 255));
            if (!sel) frame(x0, y, w, L->rh, 1, light ? HX(0xB8B8B8, 255) : HX(0x8492A0, 255));
        }
        if (L->row1 >> 24) rrect(x0, y, w, L->rh, 4, sel ? L->sel0 : L->row0, sel ? L->sel1 : L->row1);   // [b 85] buttons r5
        else if (sel) { rrect(x0, y, w, L->rh, L->r, L->sel0, L->sel1); if (L->sel_edge >> 24) rect(x0 + L->r, y, w - 2 * L->r, 1, L->sel_edge); }
        if (sel && L->row1 >> 24) frame(x0, y, w, L->rh, 1.5f, L->sel_edge);
        if (it->kind == IK_BANNER) tc = sel ? L->txt_sel : L->txt;
        text(it->label, x0 + 12, y + L->rh / 2 + L->rfont * .36f, L->rfont, tc, 0, 0);
        if (it->kind == IK_SYS && it->arg == GA_ACHIEVE && G.e.gamerscore) { int gs = G.e.gamerscore(G.e.ctx); char v[16];   // "2985 G" (SPEC 2.1)
            if (gs >= 0) { snprintf(v, sizeof v, "%d G", gs); text(v, x0 + w - 12, y + L->rh / 2 + L->rfont * .36f, L->rfont, tc, 2, 0); } }
        {   // guide3: icon + count at the right (Friends 3 / Party 0 / Messages 0 / Chat & IM / Open Tray, mont_b.jpg, mont_c.jpg)
            int ic = item_icon(it), bd = item_badge(it), light = (L->chrome0 >> 24) != 0; float ry = y + L->rh / 2;
            if (light && it->kind != IK_MUSIC) rect(x0, y + L->rh, w, 1.6f, HX(0xC6CCCC, 255));
            if (ic != RI_NONE) {
                uint32_t icol = sel ? HX(0xFFFFFF, 255) : light ? HX(0x1E1E1E, 255) : HX(0xE8ECEF, 255), ibg = sel ? L->sel1 : light ? L->bg0 : L->bg0;
                row_icon(ic, x0 + w - 19, ry, icol, ibg);
                if (bd >= 0) { char v[12]; snprintf(v, sizeof v, "%d", bd); text(v, x0 + w - 33, ry + L->rfont * .36f, L->rfont, tc, 2, 0); }
            }
        }
        if (it->kind == IK_OPTION) text(OPT_VAL[it->arg][get_val(it->arg)], x0 + w - 12, y + L->rh / 2 + L->rfont * .36f, L->rfont, tc, 2, 0);
        if (it->kind == IK_SUB_SETTINGS || it->kind == IK_SUB_PERSONAL || it->kind == IK_SUB_GAMES || it->kind == IK_SUB_PREF) ICON(CHEVR, x0 + w - 22, y + L->rh / 2 - 7, 14, 14, tc);
    }
    if (p->top + L->rvis < p->n) ICON(CHEVD, x0 + w / 2 - 8, y0 + L->rvis * L->rpitch - 4, 16, 16, L->txt);
    T.a = sa;
}
// Blades, from the video frames b_guide.png / b_guide_game.png (640x480 SD captures; Vita x = (x - 8) * 1.30, y = y * 1.133):
// body 420 wide with a dark top band (battery left, clock right), a curved strip 36 wide on its right edge carrying the
// gamertag top to bottom, gamer card (picture, Gamerscore / Status), flat list rows with thin separators, the music box,
// the banner button, and a two-column footer (Y / X left, "Back B" / "Select A" right aligned).
#define BL_BODY 400
#define BL_MX 90
#define BL_CW 283
static void blade_row(const GLook *L, const char *label, float x, float y, float w, float h, int sel, int chev, int off) {
    if (sel) { rrect(x, y, w, h, 4, HX(0xFFFFFF, 235), HX(0xE4E4E4, 235)); frame(x, y, w, h, 1, HX(0xFFFFFF, 255)); }
    text(label, x + 8, y + h / 2 + L->rfont * .36f, L->rfont, off ? L->txt_off : L->txt, 0, 0);
    if (chev) ICON(CHEVR, x + w - 20, y + h / 2 - 7, 14, 14, L->txt);
}
static void blade_legend_r(float right, float y, int b, const char *label, const GLook *L) {   // "Back (B)": label left of the disc
    float r = L->leg_disc / 2, tw = text_w(label, L->leg_font, 0);
    text(label, right - 2 * r - 5 - tw, y + L->leg_font * .36f, L->leg_font, leg_override ? leg_override : L->leg_col, 0, 0);
    legend(right - r, y, b, "", L);
}
static void blade_footer(const GLook *L, float l, float r) {   // Y Xbox Dashboard (in game) left; Back B, Select A right (t5-13.0.jpg)
    uint32_t keep = leg_override; leg_override = HX(0xFFFFFF, 255);
    if (title() && can(GA_DASHBOARD)) legend(l + 7, 446, LB_Y, "Xbox Dashboard", L);
    if (can(GA_SIGN_OUT)) legend(l + 7, 467, LB_X, "Sign Out", L);   // guide3: t5-13.0.jpg
    blade_legend_r(r, 446, LB_B, "Back", L);
    blade_legend_r(r, 467, LB_A, "Select", L);
    leg_override = keep;
}
static void draw_blade(const GLook *L, float open, float content) {
    float bw = G.depth ? L->sub_w : BL_BODY, x = -(bw + 36) * (1 - open);
    T.ox = x;
    shadow(0, -10, bw + 36, 564, 22, HX(0x000000, 150));
    vgrad(0, 0, bw, 544, L->bg0, L->bg1);
    vgrad(0, 0, bw, 70, HX(0x5E6658, 255), HX(0xC9CDC5, 255)); rect(0, 70, bw, 1, HX(0xFFFFFF, 160));      // t5-13.0.jpg bands
    vgrad(0, 425, bw, 119, HX(0x8A9084, 255), HX(0x4E5448, 255)); rect(0, 425, bw, 1, HX(0xFFFFFF, 120));
    // curved strip: lighter rounded edge with the gamertag (cw) and the ring mark near the top
    rrect(bw - 6, 0, 42, 544, 12, HX(0xF4F4F4, 255), HX(0xC8C8C8, 255)); rect(bw - 6, 0, 3, 544, HX(0x9A9A9A, 255));
    rect(bw + 34, 0, 2, 544, HX(0x7A7A7A, 255));
    float sa = T.a; T.a *= content;
    disc(bw + 15, 107, 8, HX(0x8BD450, 255)); disc(bw + 15, 107, 5.5f, HX(0xEEEEEE, 255));
    text_vert_cw(profile(), bw + 9, 197, 18, HX(0x1D1D1D, 255));
    T.a = sa;
    // battery top left, clock top right of the band
    clock_batt(L, BL_MX + BL_CW - 2, 61, HX(0x202020, 255));
    T.a *= content;
    GPane *p = cur();
    if (G.depth) {
        text(p->title, L->rx, 100, 22, L->txt, 0, 0);
        rows(L, p, L->rx, 112, L->sub_w - 2 * L->rx, 1);
        blade_footer(L, L->rx, L->sub_w - L->rx);
    } else {
        float cx = BL_MX, cy = 79, cw = BL_CW, ch = 63, y; int gs = G.e.gamerscore ? G.e.gamerscore(G.e.ctx) : -1; char v[16];
        int sel = p->n && p->it[p->sel].kind == IK_PROFILE;
        rrect(cx - 1, cy - 1, cw + 2, ch + 2, 7, sel ? HX(0xFFFFFF, 255) : HX(0xFFFFFF, 190), sel ? HX(0xFFFFFF, 255) : HX(0xFFFFFF, 190));
        rrect(cx, cy, cw, ch, 6, sel ? HX(0xFFFFFF, 240) : HX(0xF2F2F2, 200), sel ? HX(0xE6E6E6, 240) : HX(0xDCDCDC, 200));
        gamerpic(cx + 6, cy + 7, ch - 14, HX(0xFFFFFF, 220));
        float tx = cx + ch + 4, r = cx + cw - 8;
        if (gs >= 0) { disc(tx + 7, cy + 18, 7, HX(0x1D1D1D, 255)); text("G", tx + 7, cy + 22.5f, 11, HX(0xFFFFFF, 255), 1, 1);
            text("amerscore", tx + 14, cy + 24, L->rfont, L->txt, 0, 0); snprintf(v, sizeof v, "%d", gs);
            disc(r - 7, cy + 18, 7, HX(0x1D1D1D, 255)); text("G", r - 7, cy + 22.5f, 11, HX(0xFFFFFF, 255), 1, 1); text(v, r - 18, cy + 24, L->rfont, L->txt, 2, 0); }
        else text(profile(), tx, cy + 24, L->rfont, L->txt, 0, 1);
        text("Status", tx, cy + 47, L->rfont, L->txt, 0, 0); text("Offline", r, cy + 47, L->rfont, L->txt, 2, 0);
        y = 150;
        for (int i = 0; i < p->n; i++) {
            GItem *it = &p->it[i]; int s = i == p->sel;
            if (it->kind == IK_PROFILE) continue;
            if (community(it)) {   // SPEC 2.3: header follows the focus ("Community" otherwise) over three icon buttons, y150-203
                if (i == 0 || !community(&p->it[i - 1])) {
                    int f = p->n && community(&p->it[p->sel]);
                    rrect(cx, y, cw, 54, 6, HX(0xFFFFFF, 90), HX(0xFFFFFF, 60)); frame(cx, y, cw, 54, 1, HX(0xFFFFFF, 150));
                    text(f ? p->it[p->sel].label : "Community", cx + 8, y + 17, L->rfont, L->txt, 0, 0);
                }
                int k = 0; while (k < i && community(&p->it[i - k - 1])) k++;
                float bw3 = (cw - 16) / 3, bx = cx + 4 + k * (bw3 + 4), by = y + 23, bh = 26; uint32_t ic = HX(0x3A3A3A, 255);
                rrect(bx, by, bw3, bh, 4, s ? HX(0xEEF9E2, 255) : HX(0xEDEDED, 255), s ? HX(0xBFE39A, 255) : HX(0xC8C8C8, 255));
                frame(bx, by, bw3, bh, s ? 2 : 1, s ? HX(0xFFFFFF, 255) : HX(0xA8A8A8, 255));
                // guide3: icon in the left part, count right aligned (t5-13.0.jpg: envelope 0 / person 2 / controller 5)
                int bd = item_badge(it); float mx = bd >= 0 ? bx + bw3 * .3f : bx + bw3 / 2, my = by + bh / 2;
                row_icon(item_icon(it), mx, my, ic, s ? HX(0xD6EEC0, 255) : HX(0xDADADA, 255));
                if (bd >= 0) { snprintf(v, sizeof v, "%d", bd); text(v, bx + bw3 - 9, my + L->rfont * .36f, L->rfont, L->txt, 2, 0); }
                if (i + 1 >= p->n || !community(&p->it[i + 1])) y += 62;
                continue;
            }
            if (it->kind == IK_BOX && it->arg == BX_MUSIC) {   // music box: disabled transport buttons over "Select Music"
                float by = y + 8, bh = 70;
                rrect(cx, by, cw, bh, 6, HX(0xFFFFFF, 90), HX(0xFFFFFF, 60)); frame(cx, by, cw, bh, 1, HX(0xFFFFFF, 150));
                transport(cx + 6, by + 6, cw - 12, 22, HX(0xE8E8E8, 255), HX(0xC4C4C4, 255), HX(0xA8A8A8, 255), HX(0xA0A0A0, 255));
                rrect(cx + 4, by + 34, cw - 8, 30, 4, HX(0xFFFFFF, 120), HX(0xFFFFFF, 90));
                blade_row(L, it->label, cx + 4, by + 34, cw - 8, 30, s, 0, 0);
                y = by + bh;
            } else if (it->kind == IK_BANNER) {               // banner button: game name in game, else "XBOX 360"
                float by = y + 10, bh = 57;
                rrect(cx, by, cw, bh, 6, s ? HX(0xFFFFFF, 255) : HX(0xFAFAFA, 255), s ? HX(0xE8E8E8, 255) : HX(0xDDDDDD, 255));
                frame(cx, by, cw, bh, s ? 2 : 1, s ? HX(0xFFFFFF, 255) : HX(0xB0B0B0, 255));
                if (title()) text(it->label, cx + cw / 2, by + bh / 2 + 7, 20, L->txt, 1, 0);
                else { float tw = text_w("XBOX 360", 30, 0), lx = cx + (cw - tw - 34) / 2;
                    disc(lx + 13, by + bh / 2, 15, HX(0x8A8A8A, 255)); disc(lx + 13, by + bh / 2, 11, HX(0xB0B0B0, 255));
                    text("X", lx + 13, by + bh / 2 + 8, 22, HX(0x7CC242, 255), 1, 1);
                    text("XBOX", lx + 34, by + bh / 2 + 11, 30, HX(0x7CC242, 255), 0, 0);
                    text("360", lx + 34 + text_w("XBOX ", 30, 0), by + bh / 2 + 11, 30, HX(0x8A8A8A, 255), 0, 0); }
                y = by + bh;
            } else {
                blade_row(L, it->label, cx, y, cw, 30, s, it->kind == IK_SUB_PERSONAL, 0);
                if (item_icon(it) == RI_CHAT) row_icon(RI_CHAT, cx + cw - 20, y + 15, HX(0x8A8A8A, 255), HX(0x8A8A8A, 255));   // speech bubble (t5-13.0.jpg)
                rect(cx + 4, y + 30, cw - 8, 1, HX(0xFFFFFF, 170)); rect(cx + 4, y + 31, cw - 8, 1, HX(0xA0A0A0, 120));
                y += 32;
            }
        }
        blade_footer(L, cx, cx + cw);
    }
    T.a = sa; T.ox = 0;
}
static void draw_nxe(const GLook *L, float sc, float fade, float content) {
    T.s = sc; T.a *= fade;
    // neighbour blades as slabs, both sides, nearest first on top [n 2b]
    for (int side = -1; side <= 1; side += 2)
        for (int k = 4; k >= 1; k--) {   // every other blade is a slab, labelled (n_guide1.png: 1 left, 3 right)
            int t = G.tab + side * k; if (t < 0 || t >= L->ntabs) continue;
            float s = L->slab_scale[k - 1], h = L->h * s, y = L->y + (L->h - h) / 2;
            float x = side < 0 ? L->x - L->slab_w * k - (k == 1 ? 0 : 0) : L->x + L->w + L->slab_w * (k - 1);
            int slate = (L->chrome0 >> 24) != 0;   // Metro: slate spines (SPEC 2.2)
            if (slate) { h = L->h; y = L->y; }    // light guide: full-height spines (mont_c.jpg)
            rrect(x, y, L->slab_w, h, slate ? 0 : 3, slate ? L->chrome0 : HX(0xE8ECEC, 255), slate ? L->chrome1 : HX(0xC4CCCD, 255));
            rect(side < 0 ? x + L->slab_w - 1 : x, y, 1, h, HX(0x000000, 60));
            // guide3: names read top to bottom (cw) near the top: light y+12, slate y+83 (mont_b.jpg / mont_c.jpg / t1-30.1.jpg)
            text_vert_cw(G.tabs[t].title, x + L->slab_w / 2 - 5, slate ? L->y + 12 : L->y + 83, 15, slate ? HX(0xE8ECEF, 255) : HX(0x3A4448, 255));
        }
    shadow(L->x, L->y, L->w, L->h, 12, HX(0x000000, 120));
    rrect(L->x, L->y, L->w, L->h, L->r, L->bg0, L->bg1);
    rect(L->x + L->r, L->y, L->w - 2 * L->r, 1, L->edge);
    // header: gamer picture + blade name above the panel, clock right [n 2b]
    gamerpic(L->pic_x, L->pic_y, L->pic_s, HX(0xFFFFFF, 220));
    {   // current blade name runs vertically in the panel's left strip, near the top (n_guide1.png "Games")
        const char *nm = G.depth ? cur()->title : G.tabs[G.tab].title; float a0 = T.a; T.a *= content;
        // guide3: the panel's own left strip carries the current blade's name, top to bottom (mont_b.jpg x276-308 #2C3941,
        // mont_c.jpg x275-321 #B0B6B6); light: the running title ("ReLive" there) above the panel, a sub page's title instead
        if (L->chrome0 >> 24) {
            vgrad(L->x, L->y, 46, L->h, HX(0xB8BEBE, 255), HX(0xA8B0B0, 255));
            const char *top = G.depth ? cur()->title : title() ? title() : "Xbox Dashboard";
            text(top, L->x + 1, L->y - 17, 17, HX(0xFFFFFF, 255), 0, 0);
            if (!G.depth) text_vert_cw(nm, L->x + 17, L->y + 9, 16, HX(0x2A3236, 255));
        } else {
            rrect(L->x + 2, L->y + 2, 32, L->h - 4, 3, HX(0x2C3941, 255), HX(0x2A3740, 255));
            disc(L->x + 16, L->y + 16, 9, HX(0x8BD450, 255)); disc(L->x + 16, L->y + 16, 7, HX(0x2C3941, 255));   // ring of light (SPEC 2.1: 582,335 / 2)
            text_vert_cw(nm, L->x + 11, L->y + 68, 16, HX(0xC8D0D8, 255));
        }
        T.a = a0;
    }
    clock_batt(L, L->clk_r, L->clk_y, L->clk_col);
    float sa = T.a, ox = 0;
    if (G.now - G.t_tab < L->t_tab) { float t = (float)((G.now - G.t_tab) / L->t_tab); ox = G.tab_dir * 30 * (1 - ease_out(t)); T.a *= ease_out(t); }
    T.a *= content; T.ox = ox * T.s;
    rows(L, cur(), L->x + L->rx, L->y + L->ry, L->rw, 1);
    T.ox = 0; T.a = sa * content;
    legends(L, L->leg_x, L->leg_y);
    T.a = sa;
}
static void draw_metro(const GLook *L, float slide, float fade, float content) {
    T.oy = slide; T.a *= fade;
    rect(L->x, L->y, L->w, L->h, L->bg0);
    // header inside the panel: gamer picture + name, clock right
    gamerpic(L->pic_x, L->pic_y - L->pic_s + 4, L->pic_s, 0);
    text(profile(), L->pic_x + L->pic_s + 10, L->pic_y, L->name_font, L->txt_head, 0, 0);
    clock_batt(L, L->clk_r, L->clk_y - 24, L->clk_col);
    // tab strip: active tab dark, others grey; sub page shows its title instead
    float x = L->x + L->rx, y = L->y + 72, sa = T.a;
    T.a *= content;
    if (G.depth) text(cur()->title, x, y, 22, L->txt, 0, 0);
    else for (int i = 0; i < L->ntabs; i++) { x += text(G.tabs[i].title, x, y, 20, i == G.tab ? L->txt : L->txt_off, 0, i == G.tab) + 24; }
    float ox = 0, ta = 1;
    if (G.now - G.t_tab < L->t_tab) { float t = (float)((G.now - G.t_tab) / L->t_tab); ox = G.tab_dir * 40 * (1 - ease_out(t)); ta = ease_out(t); }
    T.ox = ox; float s2 = T.a; T.a *= ta;
    rows(L, cur(), L->x + L->rx, L->y + L->ry, L->rw, 1);
    T.ox = 0; T.a = s2;
    rect(L->x + L->rx, L->leg_y - 22, L->rw, 1, HX(0xD0D0D0, 255));
    legends(L, L->leg_x, L->leg_y);
    T.a = sa;
}
static void draw_box(const GLook *L, float a) {
    float sa = T.a; T.a = a;
    int st[16], ln[16]; float tw = L->mb_w - (G.mb_icon ? 100 : 60);
    int n = wrap(G.mb_text, tw, L->mb_font, st, ln);
    float lh = L->mb_font * 1.35f, bh = 34, h = 70 + n * lh + 16 + G.mb_n * (bh + 6) + 46;
    float x, y;
    if (L->lay == LAY_BLADE) {   // message blade slides in from the LEFT, silver (update blades: bjQ7jZpo3pU 3:12-3:28, AZYhri2tsM4 2:04)
        float w = L->mb_w, slide = ease_out((float)((G.now - G.t_modal) / .48));
        x = -w * (1 - slide); y = 0; h = 544;
        shadow(x - 20, -10, w + 20, 564, 22, HX(0x000000, 150));
        vgrad(x, 0, w, 544, L->mb_bg0, L->mb_bg1); rect(x + w - 2, 0, 2, 544, HX(0xFFFFFF, 200));
        vgrad(x, 0, w, 72, L->chrome0, L->chrome1);
        x += 30; y = 120;
    } else {
        x = 480 - L->mb_w / 2; y = 272 - h / 2;
        shadow(x, y, L->mb_w, h, 14, HX(0x000000, 140));
        rrect(x, y, L->mb_w, h, L->r, L->mb_bg0, L->mb_bg1);
        x += 30; y += 50;
    }
    float tx = x;
    if (G.mb_icon == 4) { gamerpic(x, y - 4, 48, HX(0xFFFFFF, 230)); tx = x + 62; }   // guide3: gamer card box
    else if (G.mb_icon) {   // 1 error, 2 warning, 3 alert: generic shapes (no Microsoft art)
        uint32_t ic = G.mb_icon == 1 ? HX(0xD41010, 255) : G.mb_icon == 2 ? HX(0xF0B400, 255) : HX(0x1468E0, 255);
        if (G.mb_icon == 2) ICON(WARN, x, y - 4, 36, 36, ic); else disc(x + 18, y + 14, 18, ic);
        text(G.mb_icon == 2 ? "!" : G.mb_icon == 1 ? "x" : "i", x + 18, y + 25, 20, HX(0xFFFFFF, 255), 1, 1);
        tx = x + 50;
    }
    uint32_t tc = L->lay == LAY_BLADE ? L->txt : L->mb_txt;
    text(G.mb_title, tx, y + 12, L->mb_tfont, tc, 0, 0);
    char buf[512];
    for (int i = 0; i < n; i++) { int l = ln[i] > 511 ? 511 : ln[i]; memcpy(buf, G.mb_text + st[i], l); buf[l] = 0; text(buf, tx, y + 44 + i * lh, L->mb_font, tc, 0, 0); }
    float by = y + 44 + n * lh + 10, bw = (L->lay == LAY_BLADE ? L->mb_w - 60 : L->mb_w - 60) - (tx - x);
    for (int i = 0; i < G.mb_n; i++) {
        int sel = i == G.mb_sel; float yy = by + i * (bh + 6);
        if (L->row1 >> 24) { rrect(tx, yy, bw, bh, 4, sel ? L->sel0 : L->row0, sel ? L->sel1 : L->row1); if (sel) frame(tx, yy, bw, bh, 1.5f, L->sel_edge); }
        else { if (sel) rrect(tx, yy, bw, bh, L->r, L->sel0, L->sel1); else frame(tx, yy, bw, bh, 1, HX(0xB0B0B0, 255)); }
        text(G.mb_btn[i], tx + 14, yy + bh / 2 + L->mb_font * .36f, L->mb_font, sel && !(L->row1 >> 24) ? L->txt_sel : tc, 0, 0);
    }
    float ly = L->lay == LAY_BLADE ? 520 : by + G.mb_n * (bh + 6) + 18;
    leg_override = tc;
    legend(tx + 8, ly, LB_A, "Select", L);
    legend(tx + 8 + L->leg_gap, ly, LB_B, "Back", L);
    leg_override = 0;
    T.a = sa;
}
// Keyboard geometry in Vita px. NXE: t8-39.0.jpg / kb_nxe_520.5.png (1920x1080) halved, y +2. Metro: windowsreport
// chrome_1UHSpwb7lw.png scaled by its key pitch (x .941) onto the same key grid (column 1 at x 291, row 0 at y 270.5).
typedef struct {
    float px, py, pw, ph, split;            // panel; Metro: grey upper part ends at split
    float tx, ty, tsz, dx, dy;              // title (above the panel), description
    float fx, fy, fw, fh;                   // edit field
    float ky[4], kh, sy[3], sh[3], sxl, sxr, sw, by, bh, ey, eh, ex, lx, ly;   // keys, side buttons, bars, extra row, legend
} KGeo;
static const KGeo KG[2] = {
    { 156, 71, 645, 392, 0, 182, 60, 17, 196, 102, 185, 193, 591, 32,
      { 270.5f, 301, 331, 362 }, 27, { 270.5f, 325, 379.5f }, { 49.5f, 49.5f, 49.5f }, 185, 675, 101, 393.5f, 35, 435, 26, 295, 172, 478 },
    { 158, 118, 647, 353, 245, 118, 93, 22, 181, 157, 181, 205, 575, 27,   // title x: the capture is cut at the title's left edge
      { 270.5f, 300.6f, 330.7f, 360.8f }, 25, { 268.6f, 330, 390 }, { 57.4f, 56.5f, 57.4f }, 182, 679, 102.6f, 419, 28.5f, 452, 25, 291, 172, 492 } };
#define KB_PITCH 38.3f
#define KB_KW 34.0f
static void kb_btn(float x, float y, float w, float h, int sel, int metro, int side) {   // key face: 1 px edge + flat face, green when focused
    if (sel) { vgrad(x, y, w, h, metro ? HX(0x6CAB09, 255) : HX(0x8CC343, 255), metro ? HX(0x4D8207, 255) : HX(0x64AB0B, 255)); return; }
    rect(x, y, w, h, metro ? HX(0xBEBEBE, 255) : side ? HX(0x4C5A65, 255) : HX(0x4C5862, 255));
    rect(x + 1, y + 1, w - 2, h - 2, metro ? HX(0xEAEAEA, 255) : side ? HX(0x222E37, 255) : HX(0x232F38, 255));
}
static void kb_tag(const char *s, float cx, float cy, float w, float h, uint32_t bg, uint32_t fg) {   // bumper / trigger / button tag
    rrect(cx - w / 2, cy - h / 2, w, h, 3, bg, bg); text(s, cx, cy + h * .3f, h * .72f, fg, 1, 1);
}
static void kb_arrow(float x, float cy, int right, uint32_t c) {   // chevron, mirrored for left
    float s = 12, u0 = (float)GI_CHEVR_X / GF_ATLAS_W, u1 = (float)(GI_CHEVR_X + GI_CHEVR_S) / GF_ATLAS_W;
    float v0 = (float)GI_CHEVR_Y / GF_ATLAS_H, v1 = (float)(GI_CHEVR_Y + GI_CHEVR_S) / GF_ATLAS_H;
    if (!G.font_tex) { rect(x, cy - 3, s, 6, c); return; }
    Q(G.font_tex, x, cy - s / 2, s, s, right ? u0 : u1, v0, right ? u1 : u0, v1, c, c, c, c, 0);
}
static void kb_side_icon(int s, int right, float cx, float cy, uint32_t ic, uint32_t on_ic) {   // L/R and Start follow the legend
    int vita = G.s.legend;
    if (s == 0) {
        const char *t = vita ? (right ? "R" : "L") : right ? "RB" : "LB";
        kb_tag(t, cx + (right ? -6 : 6), cy, 20, 11, ic, on_ic); kb_arrow(right ? cx + 6 : cx - 18, cy, right, ic);
    }
    // pages and Caps are Vita-only combos with no 360 equivalent: both legends name the real buttons (user 12-09)
    else if (s == 1) kb_tag(right ? "SELECT + R" : "SELECT + L", cx, cy, 62, 11, ic, on_ic);
    else if (!right) kb_tag("SELECT", cx, cy, 40, 11, ic, on_ic);
    else if (vita) kb_tag("START", cx, cy, 34, 11, ic, on_ic);
    else { disc(cx, cy, 7, ic); kb_arrow(cx - 5, cy, 1, on_ic); }   // Start button
}
static void draw_keyboard(const GLook *L, float a) {
    float sa = T.a; T.a = a;
    int metro = kb_metro(), extra = G.kb_mode != KP_ALPHA; const KGeo *K = &KG[metro];
    float grow = metro && extra ? 11 : 0;                        // Metro Symbols / Accents pages not captured: room for the extra row (GUESS)
    uint32_t key_t = metro ? HX(0x404040, 255) : HX(0xD0D6DA, 255), off_t = metro ? HX(0xCDCDCD, 255) : HX(0x5E6A73, 255);
    uint32_t ic = metro ? HX(0x2A2A2A, 255) : HX(0x8A959D, 255), on_ic = metro ? HX(0xFFFFFF, 255) : HX(0x222E37, 255), white = HX(0xFFFFFF, 255);
    // header: title above the panel; NXE: gamer picture top centre, clock top right (kb_nxe_520.5.png)
    text(G.kb_title, K->tx, K->ty, K->tsz, white, 0, 0);
    if (!metro) {
        int h, m, d, mo; char s[32]; gamerpic(461, 29, 37, 0);
        if (G.e.clock && G.e.clock(G.e.ctx, &h, &m, &d, &mo)) {
            if (G.e.clock24 && G.e.clock24(G.e.ctx)) snprintf(s, sizeof s, "%d:%02d", h, m); else snprintf(s, sizeof s, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
            text(s, 785, K->ty, 16, white, 2, 0);
        }
    }
    // panel
    float ph = K->ph + grow;
    if (metro) {
        vgrad(K->px, K->py, K->pw, K->split - K->py, HX(0x8C929D, 255), HX(0x6B7176, 255)); rect(K->px, K->py, K->pw, 1, HX(0xDCE2E9, 255));
        vgrad(K->px, K->split, K->pw, K->py + ph - K->split, HX(0xEAEAEA, 255), HX(0xBEBEBE, 255));
    } else {
        shadow(K->px, K->py, K->pw, ph, 10, HX(0x000000, 110));
        vgrad(K->px, K->py, K->pw, ph, HX(0x31424C, 255), HX(0x2B3742, 255)); rect(K->px, K->py, K->pw, 1, HX(0x49525C, 255));
    }
    text(G.kb_desc, K->dx, K->dy, 14, metro ? white : HX(0xA0AEB7, 255), 0, 0);
    // edit field: password shows one * per character [g 5]; caret green, blinking
    float fx = K->fx, fy = K->fy, fw = K->fw, fh = K->fh;
    if (metro) { rect(fx, fy, fw, fh, HX(0xEAEAEA, 255)); rect(fx, fy, fw, 1, HX(0xF9FCFF, 255)); rect(fx, fy + fh, fw, 1, HX(0x5D636A, 255)); }
    else { rect(fx - 1, fy - 1, fw + 2, fh + 2, HX(0x3D464B, 255)); rect(fx, fy, fw, fh, HX(0xF4F6F6, 255)); vgrad(fx, fy, fw, 7, HX(0xABACAF, 255), HX(0xF4F6F6, 255)); }
    char shown[512]; int sn = 0, cpos = 0;
    for (const char *p = G.kb_text; *p && sn < 500;) {
        const char *q = p; utf8(&q);
        if (p - G.kb_text == G.kb_caret) cpos = sn;
        if (G.kb_pw) shown[sn++] = '*'; else { memcpy(shown + sn, p, q - p); sn += (int)(q - p); }
        p = q;
    }
    if (G.kb_caret >= G.kb_len) cpos = sn;
    shown[sn] = 0;
    char pre[512]; memcpy(pre, shown, cpos); pre[cpos] = 0;
    float cw = text_w(pre, 18, 0), off = cw > fw - 20 ? cw - (fw - 20) : 0, base = fy + fh / 2 + 6.5f;
    if (G.d.clip) G.d.clip(G.d.ctx, (int)(fx + 2), (int)fy, (int)(fw - 4), (int)fh);
    text(shown, fx + 7 - off, base, 18, HX(0x1A1A1A, 255), 0, 0);
    if (fmod(G.now, 1.0) < .6) rect(fx + 7 - off + cw, fy + 5, 2, fh - 10, HX(0x64AB0B, 255));
    if (G.d.clip) G.d.clip(G.d.ctx, 0, 0, 0, 0);
    // side buttons: NXE label over the icon, Metro icon over the label
    for (int right = 0; right < 2; right++)
        for (int s = 0; s < 3; s++) {
            float x = right ? K->sxr : K->sxl, y = K->sy[s], h = K->sh[s]; int col = right ? 11 : 0;
            int sel = G.kb_c == col && G.kb_r != 5 && kb_side(G.kb_r) == s, dis = s == 2 && !right && G.kb_mode == KP_SYM;
            const char *lab = s == 0 ? (metro ? "Cursor" : right ? "Right" : "Left") : s == 1 ? KB_PAGE[G.kb_mode == (right ? KP_ACC : KP_SYM) ? KP_ALPHA : right ? KP_ACC : KP_SYM] : right ? "Done" : "Caps";
            kb_btn(x, y, K->sw, h, sel, metro, 1);
            uint32_t tc = sel ? white : dis ? off_t : key_t, icc = sel ? white : dis ? off_t : ic, onc = sel ? (metro ? HX(0x4D8207, 255) : HX(0x64AB0B, 255)) : on_ic;
            if (metro) { kb_side_icon(s, right, x + K->sw / 2, y + 18, icc, onc); text(lab, x + K->sw / 2, y + 47, 15, tc, 1, 0); }
            else { text(lab, x + K->sw / 2, y + 20, 17, tc, 1, 0); kb_side_icon(s, right, x + K->sw / 2, y + 36, icc, onc); }
        }
    // keys (rows 0-3) and the extra row of the Symbols / Accents pages (kb_nxe_520.5/521.5.png)
    for (int r = 0; r < 5; r++) {
        if (r == 4 && !extra) break;
        float y = r < 4 ? K->ky[r] : K->ey + grow, h = r < 4 ? K->kh : K->eh, x0 = r < 4 ? 291 : K->ex;
        for (int c = 1; c <= 10; c++) {
            char k[8]; int rr = r < 4 ? r : 5; kb_cell(rr, c, k); int sel = G.kb_r == rr && G.kb_c == c;
            float x = x0 + (c - 1) * KB_PITCH;
            kb_btn(x, y, KB_KW, h, sel, metro, 0);
            if (k[0]) text(k, x + KB_KW / 2, y + h / 2 + 6, 17, sel ? white : key_t, 1, 0);
        }
    }
    // Backspace (X) and Space (Y) bars
    GLook B = *L; B.leg_disc = 14; B.leg_font = 17;
    for (int i = 0; i < 2; i++) {
        float x = 291 + i * 192, w = 188; int sel = G.kb_r == 4 && G.kb_c >= 1 + i * 5 && G.kb_c <= 5 + i * 5;
        kb_btn(x, K->by, w, K->bh, sel, metro, 0);
        B.leg_col = sel ? white : key_t; legend(x + 15, K->by + K->bh / 2, i ? LB_Y : LB_X, i ? "Space" : "Backspace", &B);
    }
    // legend under the panel: "A Select  B Back" (kb_nxe_520.5.png); Metro's is outside the capture (GUESS: same)
    uint32_t keep = leg_override; leg_override = white;
    legend(K->lx, K->ly + grow, LB_A, "Select", L); legend(K->lx + 70, K->ly + grow, LB_B, "Back", L);
    leg_override = keep;
    T.a = sa;
}
// FW: guide (origin: FW-GUIDE-ACH-OVERLAY) built-in 360-style list, no art files: green "G" tile = earned, grey = locked.
// ach_look (shared look override) may replace panel, row size, colours, font scale and tile art; defaults reproduce the built-in look exactly.
static void draw_ach(const GLook *L, float a) {
    float sa = T.a; T.a = a;
    const AchLook *K = &ach_look;
    const float W = K->pw, H = K->ph, x = K->px, y = K->py, RH = K->row_h, fs = K->fs; const int VIS = K->rows;
    uint32_t tc = K->has_txt ? HX(K->txt, 255) : L->lay == LAY_BLADE ? L->txt : L->mb_txt, dim = (tc & 0x00FFFFFFu) | (150u << 24);
    uint32_t acc = K->has_acc ? K->acc : 0x7CC81E, bg0 = K->has_bg0 ? HX(K->bg0, 255) : L->mb_bg0, bg1 = K->has_bg1 ? HX(K->bg1, 255) : L->mb_bg1;
    float fT = L->mb_tfont * fs, fN = L->mb_font * fs, fS = (L->mb_font - 2) * fs, fD = (L->mb_font - 3) * fs, ts = RH - 16;
    char b[96]; int earned = 0;
    for (int i = 0; i < ach_n; i++) earned += ach_it[i].earned;
    shadow(x, y, W, H, 14, HX(0x000000, 140)); rrect(x, y, W, H, L->r, bg0, bg1);
    text(ach_awards ? "Awards" : "Achievements", x + 28, y + 18, fT, tc, 0, 0);
    if (!ach_awards && ach_gs_total) { snprintf(b, sizeof b, "%d/%d G", ach_gs_earned, ach_gs_total); text(b, x + W - 28, y + 18, fT, tc, 2, 0); }
    snprintf(b, sizeof b, "%d of %d %s", earned, ach_n, ach_awards ? "awards earned" : "achievements unlocked"); text(b, x + 28, y + 50, fS, dim, 0, 0);
    rect(x + 20, y + 78, W - 40, 2, HX(0xFFFFFF, 90));
    float ly = y + 86;
    // FW: clip starts just under the header rule (y+80), not at the first row, so glyph tops of the first title are not cut
    if (G.d.clip) G.d.clip(G.d.ctx, (int)x, (int)(y + 80), (int)W, (int)(ly + RH * VIS - (y + 80)));
    for (int i = ach_top; i < ach_n && i < ach_top + VIS; i++) {
        const AchItem *it = &ach_it[i]; float ry = ly + (i - ach_top) * RH; uint32_t c = it->earned ? tc : dim; int ti = it->earned ? 0 : 1;
        if (i == ach_sel) rect(x + 14, ry, W - 28, RH - 4, HX(acc, 70));
        if (it->itex > 0) Q(it->itex, x + 24, ry + 6, ts, ts, 0, 0, 1, 1, ~0u, ~0u, ~0u, ~0u, 0);   // FW: own icon
        else if (K->has_tile[ti]) { const float *t = K->tile[ti]; Q(K->tex, x + 24, ry + 6, ts, ts, t[0] / K->tw, t[1] / K->th, (t[0] + t[2]) / K->tw, (t[1] + t[3]) / K->th, ~0u, ~0u, ~0u, ~0u, 0); }
        else {
            rrect(x + 24, ry + 6, ts, ts, 6, it->earned ? HX(acc, 255) : HX(0x808080, 255), it->earned ? HX(0x3E7A08, 255) : HX(0x505050, 255));
            text(it->earned ? "G" : "?", x + 24 + ts / 2, ry + 6 + ts * 0.7083f, 24 * fs, HX(0xFFFFFF, 255), 1, 1);
        }
        const char *nm = it->earned || !it->secret ? it->name : "Secret achievement";
        const char *ds = it->earned || !it->secret ? it->desc : "Keep playing to unlock this achievement.";
        float tw = W - 24 - 90 - 90; char ln[160]; int st[16], lens[16];
        text(nm, x + 88, ry + RH * 0.125f, fN, c, 0, 0);
        int n = wrap(ds, tw, fD, st, lens);
        if (n > 0) { int l = lens[0] > 159 ? 159 : lens[0]; memcpy(ln, ds + st[0], (size_t)l); ln[l] = 0; text(ln, x + 88, ry + RH * 0.5f, fD, dim, 0, 0); }
        if (!ach_awards && it->score) { snprintf(b, sizeof b, "%d G", it->score); text(b, x + W - 32, ry + RH * 0.3125f, fN, c, 2, 0); }
    }
    if (G.d.clip) G.d.clip(G.d.ctx, 0, 0, 0, 0);
    if (ach_n > VIS) { float th = RH * VIS, bh = th * VIS / ach_n, by = ly + (th - bh) * ach_top / (ach_n - VIS); rect(x + W - 12, ly, 3, th, HX(0xFFFFFF, 50)); rect(x + W - 12, by, 3, bh, HX(0xFFFFFF, 200)); }
    {   // FW: legend centred in the free band between the last row and the panel bottom (was y+H-34: overlapped the last row's icon)
        float free_h = y + H - (ly + RH * VIS), ldy = y + H - free_h * 0.5f, lr = L->leg_disc * 0.5f;
        if (ldy + lr > y + H - 4) ldy = y + H - 4 - lr;
        legend(x + 28, ldy, LB_B, "Back", L);
    }
    T.a = sa;
}
void guide_draw(double now) {
    step(now);
    if (!G.have_d || (G.state == GUIDE_CLOSED && !G.modal)) return;
    ensure_font();
    const GLook *L = LK(); tr_reset();
    if (G.d.backdrop && G.modal == 2) { int bd = G.d.backdrop(G.d.ctx); if (bd) Q(bd, 0, 0, 960, 544, 0, 0, 1, 1, ~0u, ~0u, ~0u, ~0u, 0); }
    double el = G.now - G.t_state; float open = 1, content = 1, sc = 1, fade = 1, dim = 1;
    if (G.state == GUIDE_OPENING) {
        if (L->lay == LAY_BLADE) { open = ease_out((float)(el / L->t_fade0)); content = (float)((el - L->t_fade0) / L->t_fade); dim = open; }
        else if (L->lay == LAY_NXE) { dim = (float)(el / .230); sc = .85f + .15f * ease_out((float)(el / .233)); fade = ease_out((float)(el / .233)); content = (float)((el - L->t_fade0) / L->t_fade); }
        else { dim = (float)(el / L->t_open); fade = ease_out((float)(el / L->t_open)); content = (float)((el - L->t_fade0) / L->t_fade); open = fade; }
    } else if (G.state == GUIDE_CLOSING) {
        float t = (float)(el / L->t_close);
        if (L->lay == LAY_BLADE) { open = 1 - ease_in(t); content = 1 - t * 3; dim = 1 - t; }
        else if (L->lay == LAY_NXE) { float p = (float)(el / .050); sc = el < .050 ? 1 + .02f * p : 1.02f - .17f * ease_in((float)((el - .050) / .233)); fade = 1 - ease_in((float)((el - .050) / .233)); dim = 1 - (float)(el / .250); content = fade; }
        else { fade = 1 - ease_in(t); dim = 1 - t; content = fade; open = fade; }
    } else if (G.state == GUIDE_CLOSED) { open = content = fade = 0; dim = G.modal ? 1 : 0; }
    open = clampf(open, 0, 1); content = clampf(content, 0, 1); fade = clampf(fade, 0, 1); dim = clampf(dim, 0, 1);
    if (G.modal_only && G.state == GUIDE_CLOSED) dim = clampf((float)((G.now - G.t_modal) / .2), 0, 1);
    rect(0, 0, 960, 544, HX(0x000000, (int)(255 * L->dim * dim)));
    if (G.state != GUIDE_CLOSED) {
        if (L->lay == LAY_BLADE) draw_blade(L, open, content);
        else if (L->lay == LAY_NXE) draw_nxe(L, sc, fade, content);
        else draw_metro(L, 20 * (1 - open), fade, content);
        tr_reset();
    }
    if (G.modal) {
        float a = clampf((float)((G.now - G.t_modal) / .15), 0, 1);
        if (!G.modal_only) rect(0, 0, 960, 544, HX(0x000000, (int)(90 * a)));
        if (G.modal == 1) draw_box(L, a); else if (G.modal == 3) draw_ach(L, a); else draw_keyboard(L, a);
    }
    if (G.d.flush) G.d.flush(G.d.ctx);
}
