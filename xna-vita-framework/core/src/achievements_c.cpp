// FW: achievements (plain C route + CPU popup). See achievements_c.h.
#include <xna/achievements_c.h>
#include <xna/achievements.h>
#include <xna/achievements_port.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

struct AtlasRect { int x, y, w, h; };
struct Glyph { int cp, x, y, w, h, xo, yo, adv; };
struct Font { int line; const Glyph* glyphs; int count; };
#include "achievements_font.inc"

const float kLife = 5.0f, kFade = 0.25f;
const int kW = 460, kH = 66;

// FW: achievements. The next popup is drawn on a worker: atlas, px, width and serial are its own until Join().
struct Popup {
    std::vector<unsigned char> atlas, px;
    float age = 0;
    bool showing = false, pending = false;
    int width = 0, serial = 0;
    std::thread worker;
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
    if (x < 0 || y < 0 || x >= g.width || y >= kH || a <= 0) return;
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

void Render(const xna::Achievement& a) {
    LoadAtlas();
    const std::string title = "Achievement unlocked";
    const std::string line = std::to_string(a.GamerScore) + "G - " + a.Name;
    g.width = std::min(kW, kH + 24 + std::max(Width(0, title), Width(1, line)));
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
    g.serial++;
}

}  // namespace

extern "C" {

int xna_ach_open(const xna_ach_setup* s) {
    using xna::Achievements;
    g.Join();
    g.showing = g.pending = false;
    if (!s || !s->title_id) return 0;
    const bool test = s->test || s->test_reset;
    xna::AchievementConfig c;
    c.titleId = s->title_id;
    c.titleName = s->title_name ? s->title_name : s->title_id;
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
    LoadAtlas();  // here, not at the first unlock (512x512, held until close)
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
    g.showing = g.pending = false;
    std::vector<unsigned char>().swap(g.atlas);
    std::vector<unsigned char>().swap(g.px);
    xna::Achievements::Shutdown();
}
int xna_ach_unlock(const char* k) { return k && xna::Achievements::Unlock(k); }
int xna_ach_is_unlocked(const char* k) { return k && xna::Achievements::IsUnlocked(k); }
int xna_ach_add_progress(const char* k, int n) { return k && xna::Achievements::AddProgress(k, n); }
int xna_ach_set_progress(const char* k, int v) { return k && xna::Achievements::SetProgress(k, v); }
int xna_ach_progress(const char* k) { return k ? xna::Achievements::Progress(k) : 0; }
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
    xna::Achievements::Update();
    if (g.showing && (g.age += dt) >= kLife) g.showing = false;
    xna::Achievement a;
    if (!g.showing && !g.pending && xna::Achievements::PopUnlocked(&a)) {
        g.Join();
        g.ready = false;
        g.pending = true;
        g.worker = std::thread([a] {
            Render(a);
            g.ready = true;
        });
    } else if (g.pending && g.ready) {
        g.Join();
        g.pending = false;
        g.age = 0;
        g.showing = true;
    }
    if (!g.showing) return nullptr;
    if (w) *w = g.width;
    if (h) *h = kH;
    if (x) *x = (960 - g.width) / 2;
    if (y) *y = 544 - kH - 40;
    if (alpha) *alpha = std::max(0.0f, std::min(1.0f, std::min(g.age / kFade, (kLife - g.age) / kFade)));
    if (serial) *serial = g.serial;
    return g.px.data();
}

}  // extern "C"
