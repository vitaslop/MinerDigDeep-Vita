// FW: devmenu (origin: new, card FW-DEVMENU). See <xna/devmenu.h>.
#include <xna/devmenu.h>
#include <xna/gamepad.h>
#include <xna/sprite_batch.h>
#include <xna/texture.h>
#include <cstdio>
#include <cstring>
#include "../../shared/xna_kernels/devcfg_text.h"

namespace xna {

namespace {

struct Entry {
    char name[40];
    char label[48];   // natural name for display; empty = show the key
    int minV, defV, maxV, step;
    int* ptr;
    DevMenuSetter set;
    void* user;
    int cur;
    float* fptr;      // float row: min/def/max/step/value are units of 10^-dec
    int dec;
    DevMenuAction act;
    int page;
    bool dirty;       // changed in the menu since the last save
};

const int kMaxEntries = 96;
Entry g_e[kMaxEntries];
int g_n = 0;
bool g_on = false, g_open = false, g_hold = false, g_chordPrev = false;
int g_sel = 0, g_scrW = 960, g_scrH = 544;
DevMenuLogFn g_log = nullptr;
bool g_prev[8] = {false, false, false, false, false, false, false, false};  // up down left right L R cross triangle
bool g_showKeys = false;
struct Pending { char key[40]; char label[48]; };
Pending g_pend[64];
int g_npend = 0;
int g_rep[4] = {0, 0, 0, 0};
Texture2D* g_tex = nullptr;
SpriteBatch* g_sb = nullptr;

const int kMaxPages = 16;
char g_pages[kMaxPages][24] = {{0}};   // page 0 = "" = rows registered before any DevMenuSetPage
int g_npages = 1, g_page = 0;
bool g_persist = false;
DevMenuLoadFn g_load = nullptr;
DevMenuSaveFn g_save = nullptr;
struct Num { char s[24]; };

void LogRow(const char* pre, const char* name, const char* sep, const char* text) {
    if (!g_log) return;
    char b[160];
    std::snprintf(b, sizeof b, "%s%s%s%s", pre, name, sep, text);
    g_log(b);
}

int Clamp(const Entry& e, int v) { return v < e.minV ? e.minV : v > e.maxV ? e.maxV : v; }
int Cur(const Entry& e) { return e.fptr ? xk::DevCfgFromFloat(*e.fptr, e.dec) : e.ptr ? *e.ptr : e.cur; }
Num Fmt(const Entry& e, int v) { Num n; xk::DevCfgFormat(v, e.dec, n.s, sizeof n.s); return n; }

void Store(Entry& e, int v) {
    v = Clamp(e, v);
    if (e.fptr) *e.fptr = xk::DevCfgToFloat(v, e.dec);
    else if (e.ptr) *e.ptr = v;
    else { e.cur = v; if (e.set) e.set(e.user, v); }
}

void Change(Entry& e, int v) {
    v = Clamp(e, v);
    if (v == Cur(e)) return;
    Store(e, v);
    e.dirty = true;
    LogRow("cfg: ", e.name, "=", Fmt(e, v).s);
}

// A saved value replaces the row's current one, through the same pointer / setter a menu change uses.
void ApplySaved(Entry& e) {
    if (!g_persist || !g_load || e.act || e.dirty || !xk::DevCfgKeyOk(e.name)) return;
    char t[32];
    int v = 0;
    if (!g_load(e.name, t, (int)sizeof t) || !xk::DevCfgParse(t, e.dec, &v)) return;
    v = Clamp(e, v);
    if (v == Cur(e)) return;
    Store(e, v);
    LogRow("devmenu: saved ", e.name, "=", Fmt(e, v).s);
}

void SaveDirty() {
    if (!g_persist || !g_save) return;
    static Num val[kMaxEntries];
    static const char* keys[kMaxEntries];
    static const char* vals[kMaxEntries];
    int n = 0;
    for (int i = 0; i < g_n; i++) {
        const Entry& e = g_e[i];
        if (!e.dirty || e.act || !xk::DevCfgKeyOk(e.name)) continue;
        val[n] = Fmt(e, Cur(e));
        keys[n] = e.name; vals[n] = val[n].s;
        n++;
    }
    if (n == 0) return;
    const bool ok = g_save(keys, vals, n);
    if (ok) for (int i = 0; i < g_n; i++) g_e[i].dirty = false;
    char c[16];
    std::snprintf(c, sizeof c, "%d", n);
    LogRow(ok ? "devmenu: saved " : "devmenu: SAVE FAILED, ", c, " changed rows", "");
}

bool Paged() {
    for (int i = 1; i < g_n; i++) if (g_e[i].page != g_e[0].page) return true;
    return false;
}

// Next row on the selected row's page (every row when there is one page).
int Step(int from, int dir) {
    int i = from;
    do i = (i + g_n + dir) % g_n; while (g_e[i].page != g_e[from].page);
    return i;
}

const char* PageTitle(int page) { return g_pages[page][0] ? g_pages[page] : "GENERAL"; }

void JumpPage(int dir) {
    for (int k = 1; k < g_npages; k++) {
        const int q = (g_e[g_sel].page + g_npages + dir * k) % g_npages;
        for (int i = 0; i < g_n; i++)
            if (g_e[i].page == q) { g_sel = i; LogRow("devmenu: page ", PageTitle(q), "", ""); return; }
    }
}

Entry* Add(const char* name, int minV, int defV, int maxV, int step) {
    if (!name || !*name) return nullptr;
    int at = -1;
    for (int i = 0; i < g_n; i++) if (!std::strcmp(g_e[i].name, name)) { at = i; break; }
    if (at < 0) { if (g_n >= kMaxEntries) return nullptr; at = g_n++; g_e[at].dirty = false; }   // a replaced row keeps an unsaved change
    Entry& e = g_e[at];
    std::snprintf(e.name, sizeof e.name, "%s", name);
    if (maxV < minV) maxV = minV;
    e.minV = minV; e.maxV = maxV; e.defV = defV < minV ? minV : defV > maxV ? maxV : defV;
    e.step = step < 1 ? 1 : step;
    e.ptr = nullptr; e.set = nullptr; e.user = nullptr; e.cur = e.defV;
    e.fptr = nullptr; e.dec = 0; e.act = nullptr; e.page = g_page;
    e.label[0] = 0;
    for (int i = 0; i < g_npend; i++)
        if (!std::strcmp(g_pend[i].key, name)) { std::snprintf(e.label, sizeof e.label, "%s", g_pend[i].label); break; }
    return &e;
}

void SetLabel(Entry& e, const char* label) { std::snprintf(e.label, sizeof e.label, "%s", label ? label : ""); }
const char* Shown(const Entry& e) { return e.label[0] ? e.label : e.name; }

// Classic 5x7 font, ASCII 32..95 (lowercase is drawn as uppercase). 5 columns per glyph, bit 0 = top row.
const unsigned char kFont[64][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x56,0x20,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x2A,0x1C,0x7F,0x1C,0x2A},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x00,0x60,0x60,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x72,0x49,0x49,0x49,0x46},{0x21,0x41,0x49,0x4D,0x33},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x31},{0x41,0x21,0x11,0x09,0x07},
    {0x36,0x49,0x49,0x49,0x36},{0x46,0x49,0x49,0x29,0x1E},{0x00,0x00,0x14,0x00,0x00},{0x00,0x40,0x34,0x00,0x00},
    {0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x59,0x09,0x06},
    {0x3E,0x41,0x5D,0x59,0x4E},{0x7C,0x12,0x11,0x12,0x7C},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x41,0x3E},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x41,0x51,0x73},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x1C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x26,0x49,0x49,0x49,0x32},
    {0x03,0x01,0x7F,0x01,0x03},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x00,0x7F,0x41,0x41},
    {0x02,0x04,0x08,0x10,0x20},{0x41,0x41,0x7F,0x00,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
};

const int kAtlasW = 128, kAtlasH = 64, kCell = 8, kSolid = 64;  // cell kSolid = a solid block (rect fill)

void EnsureAssets() {
    if (g_tex) return;
    static unsigned char px[kAtlasW * kAtlasH * 4];
    std::memset(px, 0, sizeof px);
    for (int g = 0; g <= kSolid; g++) {
        const int ox = (g % 16) * kCell, oy = (g / 16) * kCell;
        for (int y = 0; y < 7; y++)
            for (int x = 0; x < 5; x++) {
                const bool on = g == kSolid ? true : ((kFont[g][x] >> y) & 1) != 0;
                if (!on) continue;
                unsigned char* p = px + (((oy + y) * kAtlasW) + ox + x) * 4;
                p[0] = p[1] = p[2] = p[3] = 255;
            }
    }
    g_tex = new Texture2D(kAtlasW, kAtlasH, px);
    g_sb = new SpriteBatch();
}

void Rect(int x, int y, int w, int h, Color c) {
    const Rectangle src(kSolid % 16 * kCell + 1, kSolid / 16 * kCell + 1, 3, 5);
    g_sb->Draw(g_tex, Rectangle(x, y, w, h), &src, c);
}

int Text(int x, int y, const char* s, Color c, int scale) {
    for (; *s; s++, x += 6 * scale) {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 95 || ch == 32) continue;
        const int g = ch - 32;
        const Rectangle src(g % 16 * kCell, g / 16 * kCell, 5, 7);
        g_sb->Draw(g_tex, Rectangle(x, y, 5 * scale, 7 * scale), &src, c);
    }
    return x;
}

void SetOpen(bool open) {
    g_open = open;
    if (open) { GamePad::SetCaptured(true); g_hold = false; if (g_sel >= g_n) g_sel = 0; }
    else g_hold = true;  // stay captured until the chord buttons are up, so the chord's D-pad Down does not reach the game
    if (g_log) g_log(open ? "devmenu: open" : "devmenu: closed");
    if (!open) SaveDirty();
}

// Edge + repeat: returns true when the button fires this frame.
bool Fire(bool now, int idx, int* rep) {
    const bool was = g_prev[idx];
    g_prev[idx] = now;
    if (!now) { if (rep) *rep = 0; return false; }
    if (!was) { if (rep) *rep = 0; return true; }
    if (!rep) return false;
    ++*rep;
    return *rep >= 20 && (*rep - 20) % 4 == 0;
}

}  // namespace

void DevMenuRegister(const char* name, int minV, int defV, int maxV, int step, int* value, const char* label) {
    Entry* e = Add(name, minV, defV, maxV, step);
    if (e && value) e->ptr = value;
    if (e && label && *label) SetLabel(*e, label);
    if (e) ApplySaved(*e);
}

void DevMenuRegister(const char* name, float minV, float defV, float maxV, float step, float* value, int decimals, const char* label) {
    const int dec = xk::DevCfgClampDecimals(decimals);
    Entry* e = Add(name, xk::DevCfgFromFloat(minV, dec), xk::DevCfgFromFloat(defV, dec), xk::DevCfgFromFloat(maxV, dec), xk::DevCfgFromFloat(step, dec));
    if (!e) return;
    e->fptr = value; e->dec = dec;
    if (label && *label) SetLabel(*e, label);
    ApplySaved(*e);
}

void DevMenuRegisterAction(const char* name, DevMenuAction fn, void* user, const char* label) {
    Entry* e = fn ? Add(name, 0, 0, 0, 1) : nullptr;
    if (!e) return;
    e->act = fn; e->user = user;
    if (label && *label) SetLabel(*e, label);
}

void DevMenuSetPage(const char* name) {
    if (!name) name = "";
    char t[sizeof g_pages[0]];
    std::snprintf(t, sizeof t, "%s", name);
    for (int i = 0; i < g_npages; i++) if (!std::strcmp(g_pages[i], t)) { g_page = i; return; }
    if (g_npages >= kMaxPages) return;   // full: rows go on the current page
    std::memcpy(g_pages[g_npages], t, sizeof t);
    g_page = g_npages++;
}
const char* DevMenuPage() { return g_sel < g_n ? g_pages[g_e[g_sel].page] : ""; }

static void ApplyAllSaved() { for (int i = 0; i < g_n; i++) ApplySaved(g_e[i]); }
void DevMenuSetPersist(bool on) { g_persist = on; ApplyAllSaved(); }
bool DevMenuPersist() { return g_persist; }
void DevMenuSetStore(DevMenuLoadFn load, DevMenuSaveFn save) { g_load = load; g_save = save; ApplyAllSaved(); }

void DevMenuRegister(const char* name, int minV, int defV, int maxV, int step, DevMenuSetter set, void* user, int current, const char* label) {
    Entry* e = Add(name, minV, defV, maxV, step);
    if (!e) return;
    e->set = set; e->user = user;
    e->cur = Clamp(*e, current);
    if (label && *label) SetLabel(*e, label);
    ApplySaved(*e);
}

void DevMenuSetLabel(const char* key, const char* label) {
    if (!key || !*key) return;
    for (int i = 0; i < g_n; i++) if (!std::strcmp(g_e[i].name, key)) { SetLabel(g_e[i], label); return; }
    for (int i = 0; i < g_npend; i++)
        if (!std::strcmp(g_pend[i].key, key)) { std::snprintf(g_pend[i].label, sizeof g_pend[i].label, "%s", label ? label : ""); return; }
    if (g_npend >= 64) return;
    std::snprintf(g_pend[g_npend].key, sizeof g_pend[g_npend].key, "%s", key);
    std::snprintf(g_pend[g_npend].label, sizeof g_pend[g_npend].label, "%s", label ? label : "");
    g_npend++;
}
const char* DevMenuLabel(int i) { return i >= 0 && i < g_n ? Shown(g_e[i]) : ""; }
void DevMenuSetShowKeys(bool on) { g_showKeys = on; }
bool DevMenuShowKeys() { return g_showKeys; }

void DevMenuClear() { g_n = 0; g_sel = 0; g_npages = 1; g_page = 0; if (g_open) { g_open = false; GamePad::SetCaptured(false); } g_hold = false; }
void DevMenuSetEnabled(bool on) {
    if (!on && (g_open || g_hold)) { if (g_open) SaveDirty(); g_open = false; g_hold = false; GamePad::SetCaptured(false); }
    g_on = on;
}
bool DevMenuEnabled() { return g_on; }
bool DevMenuIsOpen() { return g_open; }
static DevMenuBlockedFn g_blocked = nullptr;   // FW-DEVMENU-GUIDE-GATE: input owner query (null = never blocked)
void DevMenuSetBlocker(DevMenuBlockedFn fn) { g_blocked = fn; }
void DevMenuSetLogSink(DevMenuLogFn fn) { g_log = fn; }
void DevMenuSetScreen(int w, int h) { g_scrW = w; g_scrH = h; }
int DevMenuCount() { return g_n; }
const char* DevMenuName(int i) { return i >= 0 && i < g_n ? g_e[i].name : ""; }
int DevMenuValue(int i) { return i >= 0 && i < g_n ? Cur(g_e[i]) : 0; }
const char* DevMenuValueText(int i) {
    static Num n;
    if (i < 0 || i >= g_n) return "";
    if (g_e[i].act) return "RUN (CROSS)";
    n = Fmt(g_e[i], Cur(g_e[i]));
    return n.s;
}

void DevMenuUpdate() {
    if (!g_on) return;
    const PadState p = GamePad::GetRawState().s;
    const bool chord = p.LB && p.RB && p.Down;  // the one chord for every game (user 12-18, _rules/DEVMENU.md): L + R + D-pad Down
    if (g_blocked && g_blocked()) {   // FW-DEVMENU-GUIDE-GATE: another overlay owns the pad: no toggle, no navigation, pad released
        g_chordPrev = chord;
        g_prev[0] = p.Up; g_prev[1] = p.Down; g_prev[2] = p.Left; g_prev[3] = p.Right; g_prev[4] = p.LB; g_prev[5] = p.RB; g_prev[6] = p.A; g_prev[7] = p.Y;
        if (g_open || g_hold) GamePad::SetCaptured(false);   // re-captured below once the owner lets go
        g_hold = false;
        return;
    }
    const bool toggle = chord && !g_chordPrev;
    g_chordPrev = chord;
    if (toggle) {
        SetOpen(!g_open);
        // swallow this frame's edges so the chord does not navigate
        g_prev[0] = p.Up; g_prev[1] = p.Down; g_prev[2] = p.Left; g_prev[3] = p.Right; g_prev[4] = p.LB; g_prev[5] = p.RB; g_prev[6] = p.A; g_prev[7] = p.Y;
        return;
    }
    if (!g_open) {
        if (g_hold && !p.LB && !p.RB && !p.Down) { g_hold = false; GamePad::SetCaptured(false); }
        return;
    }
    GamePad::SetCaptured(true);  // an overlay may have released it
    const bool up = Fire(p.Up, 0, &g_rep[0]), down = Fire(p.Down, 1, &g_rep[1]);
    const bool left = Fire(p.Left, 2, &g_rep[2]), right = Fire(p.Right, 3, &g_rep[3]);
    const bool l10 = Fire(p.LB, 4, nullptr), r10 = Fire(p.RB, 5, nullptr), cross = Fire(p.A, 6, nullptr);
    if (Fire(p.Y, 7, nullptr)) { g_showKeys = !g_showKeys; if (g_log) g_log(g_showKeys ? "devmenu: showKeys=1" : "devmenu: showKeys=0"); }
    if (chord || g_n == 0) return;
    if (up) g_sel = Step(g_sel, -1);
    if (down) g_sel = Step(g_sel, 1);
    if (Paged()) {   // L/R are the page keys; nothing else on the frame of a switch
        if (l10 || r10) { JumpPage(l10 ? -1 : 1); return; }
    }
    Entry& e = g_e[g_sel];
    if (e.act) {   // fn may re-register or clear rows: nothing of e is touched after the call
        if (!cross) return;
        const DevMenuAction fn = e.act;
        void* const user = e.user;
        LogRow("cfg: action ", e.name, "", "");
        fn(user);
        return;
    }
    int d = 0;
    if (left) d -= e.step;
    if (right) d += e.step;
    if (l10) d -= 10 * e.step;
    if (r10) d += 10 * e.step;
    if (d) Change(e, Cur(e) + d);
    if (cross) Change(e, e.defV);
}

void DevMenuDraw() {
    if (!g_on || !g_open || (g_blocked && g_blocked())) return;
    EnsureAssets();
    const int sc = 2, rowH = 18, pad = 12;
    const int rows = (g_scrH - 2 * pad - 60) / rowH;
    const bool paged = Paged();
    int vis[kMaxEntries], nv = 0, at = 0;   // rows of the selected row's page (all rows when there is one page)
    for (int i = 0; i < g_n; i++) {
        if (g_e[i].page != g_e[g_sel].page) continue;
        if (i == g_sel) at = nv;
        vis[nv++] = i;
    }
    const int shown = nv < rows ? nv : rows;
    int first = at - shown / 2;
    if (first < 0) first = 0;
    if (first > nv - shown) first = nv - shown;
    if (first < 0) first = 0;
    g_sb->Begin();
    Rect(pad, pad, g_scrW - 2 * pad, g_scrH - 2 * pad, Color(0, 0, 0, 215));
    const int xt = Text(pad + 10, pad + 8, paged ? "DEV MENU  UP/DOWN SELECT  LEFT/RIGHT 1  L/R PAGE  CROSS RESET  TRIANGLE KEY NAMES  L+R+DOWN CLOSE"
                                                 : "DEV MENU  UP/DOWN SELECT  LEFT/RIGHT 1  L/R 10  CROSS RESET  TRIANGLE KEY NAMES  L+R+DOWN CLOSE", Color(255, 220, 80), 1);
    if (paged) Text(xt + 18, pad + 8, PageTitle(g_e[g_sel].page), Color(120, 255, 120), 1);
    if (g_n == 0) Text(pad + 10, pad + 40, "NO KEYS REGISTERED", Color(255, 120, 120), sc);
    for (int r = 0; r < shown; r++) {
        const int i = vis[first + r];
        const Entry& e = g_e[i];
        const int y = pad + 30 + r * rowH;
        const bool sel = i == g_sel;
        if (sel) Rect(pad + 4, y - 2, g_scrW - 2 * pad - 8, rowH, Color(40, 70, 140, 255));
        const Color fg = sel ? Color(255, 255, 255) : Color(190, 190, 190);
        char b[128];
        const int xe = Text(pad + 10, y, Shown(e), fg, sc);
        if (g_showKeys && e.label[0] && xe + 8 < pad + 370) Text(xe + 8, y + 4, e.name, Color(120, 150, 200), 1);  // original key beside the row
        Text(pad + 380, y, DevMenuValueText(i), e.act || Cur(e) == e.defV ? fg : Color(120, 255, 120), sc);
        if (e.act) continue;
        std::snprintf(b, sizeof b, "MIN %s  DEF %s  MAX %s", Fmt(e, e.minV).s, Fmt(e, e.defV).s, Fmt(e, e.maxV).s);
        Text(pad + 520, y, b, Color(140, 140, 160), 1);
    }
    g_sb->End();
    FlushDraws();
}

}  // namespace xna
