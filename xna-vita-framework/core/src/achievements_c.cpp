// FW: achievements (plain C route + CPU popup). See achievements_c.h.
#include <xna/achievements_c.h>
#include <xna/achievements.h>
#include <xna/achievements_port.h>
#include <xna/ach_skin.h>
#include <xna/collection_features.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace {

struct AtlasRect { int x, y, w, h; };
struct Glyph { int cp, x, y, w, h, xo, yo, adv; };
struct Font { int line; const Glyph* glyphs; int count; };
#include "achievements_font.inc"

const float kLife = 5.0f, kFade = 0.25f;                             // the still picture (xna_ach_popup_motion(0))
const float kGrow = 0.20f, kOpen = 0.30f, kMotionLife = 4.0f;        // FW: ACH-POPUP-MOTION (built-in look)
const int kW = 460, kH = 66;

// FW: achievements. The next popup is drawn on a worker: atlas, px, size, place, life, serial and skin are its own until Join().
struct Popup {
    std::vector<unsigned char> atlas, px;
    float age = 0;
    bool showing = false, pending = false;
    bool allowed = false;  // FW: COLLECTION-FEATURE-GATE: false = unlocks are only saved
    int width = 0, height = kH, x = 0, y = 0, serial = 0;
    float life = kLife;
    // FW: ACH-ORIGINAL-SKIN
    xna::AchSkin skin;
    std::string skinDir, skinError;
    bool loading = false;  // the worker reads the skin folder; popups wait for it
    void (*log)(const char*) = nullptr;
    std::thread worker;
    std::string key;   // FW: GUIDE-ACH-JUMP
    // FW: ACH-POPUP-MOTION. motion = the setting; moving is fixed for the popup being shown; full = its finished picture
    bool motion = true, moving = false;
    std::vector<unsigned char> full;
    int fullWidth = 0, fullX = 0, step = 0;
    std::atomic<bool> ready{false};
    void Join() { if (worker.joinable()) worker.join(); }
    ~Popup() { Join(); }  // exit without xna_ach_close
} g;

void LoadAtlas() {
    if (!g.atlas.empty()) return;
    g.atlas.reserve((size_t)kAtlasW * kAtlasH);
    for (size_t i = 0; i + 1 < sizeof kAtlasRle; i += 2) g.atlas.insert(g.atlas.end(), kAtlasRle[i], kAtlasRle[i + 1]);
    g.atlas.resize((size_t)kAtlasW * kAtlasH, 0);
}

void Blend(int x, int y, int r, int gr, int b, float a) {
    if (x < 0 || y < 0 || x >= g.width || y >= g.height || a <= 0) return;
    unsigned char* p = &g.px[(size_t)(y * g.width + x) * 4];
    const float under = p[3] / 255.0f, out = a + under * (1 - a);
    const int src[3] = {r, gr, b};
    for (int i = 0; i < 3; i++) p[i] = (unsigned char)((src[i] * a + p[i] * under * (1 - a)) / out + 0.5f);
    p[3] = (unsigned char)(out * 255 + 0.5f);
}

void Sprite(const AtlasRect& s, int x, int y, int w, int h, int r, int gr, int b, float a) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            const int u = s.x + i * s.w / w, v = s.y + j * s.h / h;
            Blend(x + i, y + j, r, gr, b, a * g.atlas[(size_t)(v * kAtlasW + u)] / 255.0f);
        }
}

int NextCp(const std::string& s, size_t* i) {
    const unsigned char c = (unsigned char)s[(*i)++];
    if (c < 0x80) return c;
    int cp = c >= 0xF0 ? c & 7 : c >= 0xE0 ? c & 15 : c & 31;
    for (int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; n && *i < s.size(); n--) cp = (cp << 6) | ((unsigned char)s[(*i)++] & 63);
    return cp;
}

const Glyph* Find(const Font& f, int cp) {
    for (int i = 0; i < f.count; i++)
        if (f.glyphs[i].cp == cp) return &f.glyphs[i];
    return cp == '?' ? nullptr : Find(f, '?');
}

int Width(int font, const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        const Glyph* gl = Find(kFonts[font], NextCp(s, &i));
        if (gl) w += gl->adv;
    }
    return w;
}

void Text(int font, const std::string& s, int x, int y, int maxX) {
    for (size_t i = 0; i < s.size();) {
        const Glyph* gl = Find(kFonts[font], NextCp(s, &i));
        if (!gl) continue;
        if (x + gl->adv > maxX) break;
        const AtlasRect r = {gl->x, gl->y, gl->w, gl->h};
        if (gl->w > 0 && gl->h > 0) Sprite(r, x + gl->xo, y + gl->yo, gl->w, gl->h, 255, 255, 255, 1);
        x += gl->adv;
    }
}

void StartMotion();

void Render(const xna::Achievement& a) {
    LoadAtlas();
    const std::string title = "Achievement unlocked";
    const std::string line = std::to_string(a.GamerScore) + "G - " + a.Name;
    g.width = std::min(kW, kH + 24 + std::max(Width(0, title), Width(1, line)));
    g.height = kH;
    g.x = (960 - g.width) / 2;
    g.y = 544 - kH - 40;
    g.life = kLife;
    g.px.assign((size_t)g.width * kH * 4, 0);
    const float rad = kH / 2.0f;
    for (int y = 0; y < kH; y++)  // dark pill with soft ends
        for (int x = 0; x < g.width; x++) {
            const float cx = std::min(std::max(x + 0.5f, rad), g.width - rad), dx = x + 0.5f - cx, dy = y + 0.5f - rad;
            const float cover = std::min(1.0f, std::max(0.0f, rad - std::sqrt(dx * dx + dy * dy)));
            Blend(x, y, 40, 40, 40, 0.94f * cover);
        }
    Sprite(kSprites[1], 5, 5, kH - 10, kH - 10, 96, 168, 40, 1);        // disc
    Sprite(kSprites[2], 13, 13, kH - 26, kH - 26, 255, 255, 255, 1);    // trophy
    Text(0, title, kH + 6, 7, g.width - 12);
    Text(1, line, kH + 6, 32, g.width - 12);
    if (g.motion) g.life = kMotionLife;
    StartMotion();
}

// FW: ACH-POPUP-MOTION. The finished picture at this age: a disc grows, opens into the bar, closes and shrinks away.
void PillFrame(float age) {
    const float near = std::min(age, g.life - age), rad = g.height / 2.0f;
    const float grow = std::max(0.0f, std::min(1.0f, near / kGrow)), open = std::max(0.0f, std::min(1.0f, (near - kGrow) / kOpen));
    const int disc = std::min(g.height, g.fullWidth);
    const int cw = disc + (int)((g.fullWidth - disc) * open * (2 - open) + 0.5f), step = (int)(grow * 64 + 0.5f);
    if (cw == g.width && step == g.step) return;
    g.width = cw;
    g.step = step;
    g.x = g.fullX + (g.fullWidth - cw) / 2;
    g.px.assign((size_t)cw * (size_t)g.height * 4, 0);
    const float s = step / 64.0f;  // below 1 only while it is still a disc
    for (int y = 0; step && y < g.height; y++)
        for (int x = 0; x < cw; x++) {
            const int sx = (int)std::floor((x + 0.5f - rad) / s + rad), sy = (int)std::floor((y + 0.5f - rad) / s + rad);
            if (sx < 0 || sy < 0 || sx >= cw || sy >= g.height) continue;
            float cover = 1;
            if (cw < g.fullWidth && sx + 0.5f > cw - rad) {  // round off the cut end; the rest is as drawn
                const float dx = sx + 0.5f - (cw - rad), dy = sy + 0.5f - rad;
                cover = std::min(1.0f, std::max(0.0f, rad - std::sqrt(dx * dx + dy * dy)));
            }
            const unsigned char* from = &g.full[((size_t)sy * (size_t)g.fullWidth + (size_t)sx) * 4];
            unsigned char* to = &g.px[((size_t)y * (size_t)cw + (size_t)x) * 4];
            std::memcpy(to, from, 3);
            to[3] = (unsigned char)(from[3] * cover + 0.5f);
        }
    g.serial++;
}

// FW: ACH-ORIGINAL-SKIN. One quad of the skin into the bitmap, filtered as the GPU would (bilinear, clamped).
void SkinQuad(const xna::AchSkinQuad& q, size_t* budget) {
    const xna::AchSkinPicture& p = g.skin.Sheet(q.sheet);
    const float ox = q.x[0] - g.x, oy = q.y[0] - g.y, ax = q.x[1] - q.x[0], ay = q.y[1] - q.y[0], bx = q.x[3] - q.x[0], by = q.y[3] - q.y[0];
    const float det = ax * by - bx * ay;
    if (std::fabs(det) < 0.001f) return;
    const float x0 = std::min(ox, ox + ax) + std::min(0.0f, bx), x1 = std::max(ox, ox + ax) + std::max(0.0f, bx);
    const float y0 = std::min(oy, oy + ay) + std::min(0.0f, by), y1 = std::max(oy, oy + ay) + std::max(0.0f, by);
    const int fromX = (int)std::max(0.0f, x0), toX = (int)std::min((float)g.width, x1 + 1);
    const int fromY = (int)std::max(0.0f, y0), toY = (int)std::min((float)g.height, y1 + 1);
    if (fromX >= toX || fromY >= toY) return;
    const size_t area = (size_t)(toX - fromX) * (size_t)(toY - fromY);
    if (area > *budget) return;  // a skin that covers the screen hundreds of times must not keep the worker busy for minutes
    *budget -= area;
    const float tint[4] = {(q.rgba & 255) / 255.0f, (q.rgba >> 8 & 255) / 255.0f, (q.rgba >> 16 & 255) / 255.0f, (q.rgba >> 24) / 255.0f};
    for (int y = fromY; y < toY; y++)
        for (int x = fromX; x < toX; x++) {
            const float dx = x + 0.5f - ox, dy = y + 0.5f - oy;
            const float s = (dx * by - dy * bx) / det, t = (dy * ax - dx * ay) / det;
            if (!(s >= 0 && s < 1 && t >= 0 && t < 1)) continue;
            const float u = std::min(std::max((q.u0 + (q.u1 - q.u0) * s) * p.w - 0.5f, 0.0f), (float)(p.w - 1));
            const float v = std::min(std::max((q.v0 + (q.v1 - q.v0) * t) * p.h - 0.5f, 0.0f), (float)(p.h - 1));
            const int u0 = (int)u, v0 = (int)v, u1 = std::min(u0 + 1, p.w - 1), v1 = std::min(v0 + 1, p.h - 1);
            const float fu = u - u0, fv = v - v0;
            float c[4];
            for (int i = 0; i < 4; i++) {
                const auto at = [&p, i](int tx, int ty) { return (float)p.rgba[((size_t)ty * (size_t)p.w + (size_t)tx) * 4 + (size_t)i]; };
                c[i] = ((at(u0, v0) * (1 - fu) + at(u1, v0) * fu) * (1 - fv) + (at(u0, v1) * (1 - fu) + at(u1, v1) * fu) * fv) * tint[i];
            }
            Blend(x, y, (int)(c[0] + 0.5f), (int)(c[1] + 0.5f), (int)(c[2] + 0.5f), std::min(1.0f, c[3] / 255.0f));
        }
}

// FW: ACH-POPUP-MOTION. The picture just drawn is shown as it is, or becomes the source of the animation.
void StartMotion() {
    g.moving = g.motion;
    if (!g.moving) { g.serial++; return; }
    g.full.swap(g.px);
    g.fullWidth = g.width;
    g.fullX = g.x;
    g.width = 0;
    PillFrame(0);
}

// The skin's popup drawn at its still moment. false = the skin shows nothing at that moment: use the built-in look.
bool RenderSkin(const xna::Achievement& a, xna::AchSkinFields f) {
    f.name = a.Name;
    f.score = std::to_string(a.GamerScore);
    f.description = a.Description;
    f.title = "Achievement unlocked";
    f.line = f.score + "G - " + a.Name;
    f.state = xna::AchSkinFields::Normal;
    const time_t t = (time_t)a.EarnedDateTime;
    struct tm v;
    char date[48] = "";
    if (localtime_r(&t, &v)) std::snprintf(date, sizeof date, "%d/%d/%04d", v.tm_mon + 1, v.tm_mday, v.tm_year + 1900);
    f.date = date;
    std::vector<xna::AchSkinQuad> quads;
    g.skin.Build(xna::AchSkin::Popup, g.skin.StillSeconds(), 960, 544, 0, f, nullptr, 0, -1, &quads);
    quads.erase(std::remove_if(quads.begin(), quads.end(), [](const xna::AchSkinQuad& q) { return q.sheet < 0; }), quads.end());  // no picture decoder here
    float x, y, w, h;
    if (!xna::AchSkin::Bounds(quads, &x, &y, &w, &h)) return false;
    const int x0 = (int)std::floor(std::min(std::max(x, 0.0f), 960.0f)), x1 = (int)std::ceil(std::min(std::max(x + w, 0.0f), 960.0f));
    const int y0 = (int)std::floor(std::min(std::max(y, 0.0f), 544.0f)), y1 = (int)std::ceil(std::min(std::max(y + h, 0.0f), 544.0f));
    if (x1 <= x0 || y1 <= y0) return false;
    g.x = x0;
    g.y = y0;
    g.width = x1 - x0;
    g.height = y1 - y0;
    g.life = g.skin.PopupSeconds();
    g.px.assign((size_t)g.width * (size_t)g.height * 4, 0);
    size_t budget = (size_t)32 << 20;
    for (const xna::AchSkinQuad& q : quads) SkinQuad(q, &budget);
    StartMotion();
    return true;
}

}  // namespace

extern "C" {

void xna_ach_popup_motion(int on) { g.motion = on != 0; }

int xna_ach_open(const xna_ach_setup* s) {
    using xna::Achievements;
    g.Join();
    g.showing = g.pending = false;
    xna_ach_popup_key_set(nullptr);
    if (!s || !s->title_id) return 0;
    if (s->collection_features) xna_collection_features_set(s->collection_features > 0);
    g.allowed = xna_collection_features() != 0;
    if (s->log && xna_collection_features_say()) s->log((std::string("collection features: ") + xna_collection_features_why()).c_str());
    const bool test = s->test || s->test_reset;
    xna::AchievementConfig c;
    c.titleId = s->title_id;
    c.titleName = s->title_name ? s->title_name : s->title_id;
    c.popups = g.allowed;
    if (s->log) { void (*log)(const char*) = s->log; c.log = [log](const char* l) { log(l); }; }
    if (s->profile_dir) c.profileDir = s->profile_dir;
    else if (!test && s->collection_id) {
        // only inside the collection: a standalone VPK of the same build keeps the shared folder
        const std::string self = std::string(s->app_dir ? s->app_dir : "app0:") + s->collection_id + ".self";
        if (FILE* f = std::fopen(self.c_str(), "rb")) {
            std::fclose(f);
            c.profileDir = xna::CollectionAchievementsDir(s->collection_root ? s->collection_root : "ux0:data/xcc");
        }
    }
    if (test) c.profileDir = (c.profileDir.empty() ? xna::DefaultProfileDir() : c.profileDir) + "_test";
    if (!Achievements::InitializeFromFile(c, s->list_file ? s->list_file : "app0:achievements.json")) {
        if (s->log) s->log(("achievements: off (" + Achievements::LastError() + ")").c_str());
        return 0;
    }
    if (g.allowed) LoadAtlas();  // here, not at the first unlock (512x512, held until close)
    g.log = s->log;
    g.loading = false;
    g.skin.Clear();
    g.skinDir.clear();
    if (g.allowed) g.skinDir = xna::AchSkin::Folder(s->skin_dir ? s->skin_dir : "", s->collection_root ? s->collection_root : "ux0:data/xcc");
    if (!g.skinDir.empty()) {
        g.ready = false;
        g.loading = true;
        g.worker = std::thread([] {
            g.skinError.clear();
            g.skin.Load(g.skinDir, &g.skinError, true);  // this library draws no list
            g.skin.DropSound();  // the game plays its own
            g.ready = true;
        });
    }
    if (s->test_reset) Achievements::ResetEarned();
    Achievements::WriteDashboardFiles();
    if (s->log) {
        int earned = 0, total = 0;
        xna_ach_counts(&earned, &total, nullptr);
        s->log(("achievements: " + std::to_string(earned) + " of " + std::to_string(total) + " earned" + (test ? " (TEST)" : "")).c_str());
    }
    return 1;
}

void xna_ach_close(void) {
    g.Join();
    g.showing = g.pending = g.loading = false;
    xna_ach_popup_key_set(nullptr);
    g.skin.Clear();
    std::vector<unsigned char>().swap(g.atlas);
    std::vector<unsigned char>().swap(g.px);
    xna::Achievements::Shutdown();
}
int xna_ach_unlock(const char* k) { return k && xna::Achievements::Unlock(k); }
int xna_ach_is_unlocked(const char* k) { return k && xna::Achievements::IsUnlocked(k); }
int xna_ach_add_progress(const char* k, int n) { return k && xna::Achievements::AddProgress(k, n); }
int xna_ach_set_progress(const char* k, int v) { return k && xna::Achievements::SetProgress(k, v); }
int xna_ach_progress(const char* k) { return k ? xna::Achievements::Progress(k) : 0; }
int xna_ach_visible(void) { return xna_collection_features(); }
void xna_ach_flush(void) { if (xna::Achievements::IsInitialized()) xna::Achievements::Flush(); }

int xna_collection_profile_dir(const char* root, char* out, int size) {
    const std::string a = xna::CollectionAchievementsDir(root ? root : "ux0:data/xcc");
    const size_t n = a.empty() ? 0 : a.size() - std::strlen("/achievements");
    if (!n || !out || (size_t)size <= n) return 0;
    std::memcpy(out, a.data(), n);
    out[n] = 0;
    return 1;
}

void xna_ach_counts(int* earned, int* total, int* score) {
    int e = 0, t = 0, sc = 0;
    if (xna::Achievements::IsInitialized())
        for (const xna::Achievement& a : xna::Achievements::List()) {
            t++;
            if (a.IsEarned) { e++; sc += a.GamerScore; }
        }
    if (earned) *earned = e;
    if (total) *total = t;
    if (score) *score = sc;
}

const unsigned char* xna_ach_popup(float dt, int* w, int* h, int* x, int* y, float* alpha, int* serial) {
    if (!xna::Achievements::IsInitialized()) return nullptr;
    xna::Achievements::Update();  // also writes counters, so before the gate
    if (!g.allowed) return nullptr;
    if (g.loading) {
        if (!g.ready) return nullptr;
        g.Join();
        g.loading = false;
        if (g.log) {
            if (!g.skinError.empty()) g.log(("achievements: skin " + g.skinDir + " not used: " + g.skinError).c_str());
            else g.log(("achievements: skin " + g.skinDir + (g.skin.Notes().empty() ? "" : ", ignored: " + g.skin.Notes())).c_str());
        }
    }
    if (g.showing && (g.age += dt) >= g.life) { g.showing = false; xna_ach_popup_key_set(nullptr); }
    xna::Achievement a;
    if (!g.showing && !g.pending && xna::Achievements::PopUnlocked(&a)) {
        g.Join();
        g.ready = false;
        g.pending = true;
        g.key = a.Key;
        if (g.skin.Has(xna::AchSkin::Popup)) {
            xna::AchSkinFields f;
            int earned = 0, total = 0, score = 0, all = 0;
            for (const xna::Achievement& i : xna::Achievements::List()) {
                total++;
                all += i.GamerScore;
                if (i.IsEarned) { earned++; score += i.GamerScore; }
            }
            f.SetTotals(earned, total, score, all);
            g.worker = std::thread([a, f] {
                if (!RenderSkin(a, f)) Render(a);
                g.ready = true;
            });
        } else {
            g.worker = std::thread([a] {
                Render(a);
                g.ready = true;
            });
        }
    } else if (g.pending && g.ready) {
        g.Join();
        g.pending = false;
        g.age = 0;
        g.showing = true;
        xna_ach_popup_key_set(g.key.c_str());
    }
    if (!g.showing) return nullptr;
    if (g.moving) PillFrame(g.age);   // FW: ACH-POPUP-MOTION
    if (w) *w = g.width;
    if (h) *h = g.height;
    if (x) *x = g.x;
    if (y) *y = g.y;
    if (alpha) *alpha = g.moving ? 1.0f : std::max(0.0f, std::min(1.0f, std::min(g.age / kFade, (g.life - g.age) / kFade)));
    if (serial) *serial = g.serial;
    return g.px.data();
}

}  // extern "C"
