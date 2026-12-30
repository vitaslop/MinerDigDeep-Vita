// FW: achievements. Unlock notification, chime and achievement list drawn straight through Backend (see achievements_ui.h).
#include <xna/achievements_ui.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <map>
#include <thread>
#include <vector>
#include <xna/ach_skin.h>
#include <xna/achievements_port.h>
#include <xna/backend.h>
#include <xna/collection_features.h>
#include <xna/gamepad.h>

namespace xna {
namespace {

struct AtlasRect { int x, y, w, h; };
struct Glyph { int cp, x, y, w, h, xo, yo, adv; };
struct Font { int line; const Glyph* glyphs; int count; };
#include "achievements_font.inc"

enum { SPR_WHITE, SPR_DISC, SPR_TROPHY, SPR_LOCK };
enum { F_SMALL, F_MEDIUM, F_TITLE };

// Notification timeline, seconds: circle appears, bar opens, holds, bar closes, circle leaves.
const float kGrow = 0.25f, kOpen = 0.30f, kHold = 4.5f, kClose = 0.30f, kLeave = 0.25f;
const float kLife = kGrow + kOpen + kHold + kClose + kLeave;
const float kPopH = 56.0f, kPopMaxW = 600.0f;
// The circle turns over between the orb and the trophy (ACHIEVEMENTS-360-LOOK: reported order, timings not measured).
const float kFlipEvery = 1.5f, kFlip = 0.2f;
const int kRows = 5;
const float kRepeatDelay = 0.4f, kRepeatEvery = 0.1f;
const char* const kChime = "xnafw_achievement";

uint32_t Rgba(int r, int g, int b, float a) {
    int ai = (int)(a * 255.0f + 0.5f);
    ai = ai < 0 ? 0 : (ai > 255 ? 255 : ai);
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)ai << 24);
}

class Ui : public SystemOverlay {
public:
    AchievementsUIOptions opt;
    NotificationPosition pos = NotificationPosition::BottomCenter;
    bool enabled = false;

    // notification
    bool popup = false;
    float age = 0;
    Achievement current;
    // custom notifications (Notify): current.Name = line, current.IconPath = icon; title replaces "Achievement unlocked"
    struct Note { std::string title, line, icon; };
    std::deque<Note> notes;
    bool isNote = false;
    std::string noteTitle;

    // list
    bool list = false, releasing = false;
    int selected = 0, first = 0;
    int64_t dateOf = 0;
    std::string dateText;
    uint32_t drawMicros = 0;  // CPU cost of the last Draw
    bool warm = false;        // FW: ACH-PREWARM pending
    float held = 0;
    int heldDir = 0;
    PadState prev;
    AchievementCollection items;

    // GPU
    uint32_t atlas = 0;
    std::map<std::string, uint32_t> icons;  // path -> texture, 0 = failed
    std::vector<std::string> preload;       // FW: PreloadIcon paths given while disabled, loaded at Enable
    std::vector<Vertex> quads;
    uint32_t quadTex = 0;

    // FW: ACH-ORIGINAL-SKIN. The worker owns skin / skinError / job* until workerDone; it is started only when a skin folder is wanted.
    enum SkinState { kNoSkin, kSkinLoading, kSkinUpload, kSkinReady };
    int skinState = kNoSkin;
    AchSkin skin;
    std::string skinDir, skinError;
    std::vector<uint32_t> sheets;
    std::vector<AchSkinQuad> skinQuads;
    bool skinPopup = false;  // the popup on screen is drawn by the skin
    bool skinSound = false;  // kChime holds the skin's sound: it wins over opt.soundName
    bool waiting = false;    // current is chosen, its icon is still being decoded
    bool iconJob = false;
    std::string jobPath;
    int jobW = 0, jobH = 0;
    std::vector<uint8_t> jobPixels;
    AchSkinFields popupFields;
    double listAge = 0;
    std::map<int64_t, std::string> dates;
    std::thread worker;
    std::atomic<bool> workerDone{false};

    ~Ui() override { if (worker.joinable()) worker.join(); }

    bool SkinBusy() const { return skinState == kSkinLoading || skinState == kSkinUpload; }
    bool SkinHas(AchSkin::Scene s) const { return skinState == kSkinReady && skin.Has(s); }
    int Rows() const { return SkinHas(AchSkin::List) ? std::max(1, skin.RowCount()) : kRows; }
    int Columns() const { return SkinHas(AchSkin::List) ? skin.Columns() : 1; }

    void LoadSkin(const std::string& dir) {
        skinDir = dir;
        skinError.clear();
        skinState = kSkinLoading;
        workerDone = false;
        worker = std::thread([this] {
            skin.Load(skinDir, &skinError);
            workerDone = true;
        });
    }

    void FreeSkin() {
        if (worker.joinable()) worker.join();
        for (size_t i = 0; i < sheets.size(); i++) GetBackend()->DestroyTexture(sheets[i]);
        std::vector<uint32_t>().swap(sheets);
        std::vector<uint8_t>().swap(jobPixels);
        dates.clear();
        skin.Clear();
        skinState = kNoSkin;
        skinPopup = skinSound = iconJob = false;
    }

    // Render thread, once per frame while a skin is wanted: takes over what the worker finished, at most one texture a frame.
    void SkinStep() {
        if (iconJob && workerDone) {
            worker.join();
            iconJob = false;
            icons[jobPath] = jobPixels.empty() ? 0 : GetBackend()->CreateTexture(jobW, jobH, jobPixels.data());
            std::vector<uint8_t>().swap(jobPixels);
        }
        if (skinState == kSkinLoading && workerDone) {
            worker.join();
            if (!skinError.empty()) {
                GetBackend()->LogLine(("achievements: skin " + skinDir + " not used: " + skinError).c_str());
                FreeSkin();
                return;
            }
            GetBackend()->LogLine(("achievements: skin " + skinDir + (skin.Notes().empty() ? "" : ", ignored: " + skin.Notes())).c_str());
            skinState = kSkinUpload;
        }
        if (skinState != kSkinUpload) return;
        if ((int)sheets.size() < skin.SheetCount()) {
            const AchSkinPicture& p = skin.Sheet((int)sheets.size());
            const uint32_t t = GetBackend()->CreateTexture(p.w, p.h, p.rgba.data());
            if (!t) {
                GetBackend()->LogLine(("achievements: skin " + skinDir + " not used: no texture memory").c_str());
                FreeSkin();
                return;
            }
            sheets.push_back(t);
            if (opt.prewarm) {
                quadTex = t;
                Quad(t, 0, 0, 1, 1, 0, 0, 1, 1, Rgba(0, 0, 0, 0));
                Flush();
            }
            return;
        }
        skin.DropPixels();
        if (opt.sound && !skin.Sound().empty()) {
            GetBackend()->RegisterSfx(kChime, skin.Sound().data(), skin.Sound().size() / (size_t)skin.SoundChannels(), skin.SoundChannels(), skin.SoundRate());
            skinSound = true;
        }
        skin.DropSound();
        Date(0);  // the Vita's first lookup takes ~11 ms
        skinState = kSkinReady;
        if (list) Clamp();  // opened in the built-in look: other rows now
    }

    // Decodes the icon of the popup about to start away from the frame. false = nothing to wait for.
    bool StartIcon() {
        if (!SkinHas(AchSkin::Popup) || !skin.UsesIcon() || current.IconPath.empty() || icons.count(current.IconPath)) return false;
        jobPath = current.IconPath;
        iconJob = true;
        workerDone = false;
        worker = std::thread([this] {
            if (!GetBackend()->DecodeImage(jobPath, &jobW, &jobH, &jobPixels) || jobW < 1 || jobH < 1) jobPixels.clear();
            workerDone = true;
        });
        return true;
    }

    float PopupLife() const { return skinPopup ? skin.PopupSeconds() : kLife; }

    static void Totals(const AchievementCollection& all, AchSkinFields* f) {
        int earned = 0, score = 0, total = 0;
        for (const Achievement& a : all) {
            total += a.GamerScore;
            if (!a.IsEarned) continue;
            earned++;
            score += a.GamerScore;
        }
        f->SetTotals(earned, all.Count(), score, total);
    }

    void FillPopup() {
        AchSkinFields& f = popupFields;
        f = AchSkinFields();
        if (Achievements::IsInitialized()) Totals(Achievements::List(), &f);
        f.name = current.Name;
        if (!isNote) {
            f.score = std::to_string(current.GamerScore);
            f.date = Date(current.EarnedDateTime);
        }
        f.description = current.Description;
        f.title = PopupTitle();
        f.line = PopupLine(current);
        f.state = AchSkinFields::Normal;
    }

    void FillRow(const Achievement& a, AchSkinFields* f) {
        const bool secret = Hidden(a);
        f->state = secret ? AchSkinFields::Secret : a.IsEarned ? AchSkinFields::Normal : AchSkinFields::Locked;
        f->name = secret ? "Secret Achievement" : a.Name;
        f->description = secret ? "Continue playing to unlock this secret achievement."
                                : (a.IsEarned || a.HowToEarn.empty() ? a.Description : a.HowToEarn);
        if (!secret) f->score = std::to_string(a.GamerScore);
        if (!a.IsEarned) return;
        std::map<int64_t, std::string>::iterator it = dates.find(a.EarnedDateTime);
        if (it == dates.end()) it = dates.insert(std::make_pair(a.EarnedDateTime, Date(a.EarnedDateTime))).first;
        f->date = it->second;
    }

    // icon(row) = the picture of that list row; row -1 = the popup's, or the selected entry's.
    template <class IconOf> void DrawSkin(const IconOf& icon) {
        for (const AchSkinQuad& q : skinQuads) {
            const uint32_t t = q.sheet >= 0 ? sheets[(size_t)q.sheet] : icon(q.row);
            if (!t) continue;
            if (t != quadTex) {
                Flush();
                quadTex = t;
            }
            const Vertex v[4] = {{q.x[0], q.y[0], q.u0, q.v0, q.rgba}, {q.x[1], q.y[1], q.u1, q.v0, q.rgba},
                                 {q.x[2], q.y[2], q.u1, q.v1, q.rgba}, {q.x[3], q.y[3], q.u0, q.v1, q.rgba}};
            quads.insert(quads.end(), v, v + 4);
        }
    }

    void BuildPopup(std::vector<AchSkinQuad>* out) const {
        out->clear();
        skin.Build(AchSkin::Popup, age, (float)GetBackend()->BackBufferWidth(), (float)GetBackend()->BackBufferHeight(), (int)pos, popupFields,
                   nullptr, 0, -1, out);
    }

    void DrawSkinList() {
        const int n = items.Count(), shown = std::max(0, std::min(Rows() * Columns(), n - first));
        AchSkinFields head;
        Totals(items, &head);
        head.title = Achievements::Config().titleName;
        if (n > 0) FillRow(items[selected], &head);
        std::vector<AchSkinFields> rows((size_t)shown);
        if (n < 1) head.state |= AchSkinFields::Empty;
        if (first > 0) head.state |= AchSkinFields::Above;
        if (first + shown < n) head.state |= AchSkinFields::Below;
        // A grid shows many pictures at once: one is decoded per frame, the others follow. A plain list decodes as it always did.
        const bool grid = Columns() > 1;
        bool spent = false;
        for (int r = 0; r < shown; r++) {
            const Achievement& a = items[first + r];
            FillRow(a, &rows[(size_t)r]);
            if (!a.IsEarned || !skin.UsesIcon()) continue;
            const std::map<std::string, uint32_t>::const_iterator it = icons.find(a.IconPath);
            if (grid && !spent && !a.IconPath.empty() && it == icons.end()) {
                spent = true;
                if (Icon(a.IconPath)) continue;
            } else if (!a.IconPath.empty() && (it == icons.end() || it->second)) {
                continue;
            }
            rows[(size_t)r].state |= AchSkinFields::NoPicture;
        }
        skinQuads.clear();
        skin.Build(AchSkin::List, listAge, (float)GetBackend()->BackBufferWidth(), (float)GetBackend()->BackBufferHeight(), 0, head, rows.data(), shown,
                   selected - first, &skinQuads);
        DrawSkin([&](int row) -> uint32_t {
            const int i = row < 0 ? selected : first + row;
            if (i >= n || !items[i].IsEarned) return 0;
            return !grid || icons.count(items[i].IconPath) ? Icon(items[i].IconPath) : 0;
        });
    }

    void Update(double seconds) override {
        Achievements::Update();
        if (list && !Achievements::IsInitialized()) Close();  // shut down while open: give the pad back
        const float dt = (float)seconds;
        if (popup) {
            age += dt;
            if (age >= PopupLife()) { popup = false; xna_ach_popup_key_set(nullptr); }
        }
        bool next = false;
        if (SkinBusy()) {
            // popups wait: the first one must not show the old look
        } else if (waiting) {
            next = !iconJob;
        } else if (!popup && Achievements::PopUnlocked(&current)) {
            next = true;
            isNote = false;
        } else if (!popup && !notes.empty()) {
            current = Achievement();
            current.Name = notes.front().line;
            current.IconPath = notes.front().icon;
            noteTitle = notes.front().title;
            notes.pop_front();
            next = isNote = true;
        }
        if (next) next = !(waiting = StartIcon());
        if (next) {
            popup = true;
            xna_ach_popup_key_set(isNote ? nullptr : current.Key.c_str());
            age = 0;
            skinPopup = SkinHas(AchSkin::Popup);
            if (skinPopup) FillPopup();
            if (opt.sound) GetBackend()->PlaySfx(opt.soundName.empty() || skinSound ? kChime : opt.soundName, 1.0f, 0.0f, 0.0f, false);
            if (list) Refresh();
        }
        if (list) listAge += seconds;
        if (list) Navigate(dt);
        else if (releasing && !AnyButton(GamePad::GetRawState().s)) {
            releasing = false;
            GamePad::SetCaptured(false);
        }
    }

    bool Blocking() const override { return list; }

    static bool AnyButton(const PadState& p) {
        return p.A || p.B || p.X || p.Y || p.Back || p.Start || p.LB || p.RB || p.Up || p.Down || p.Left || p.Right;
    }

    void Refresh() {
        items = Achievements::List();
        Clamp();
    }

    void Open() {
        if (list || !Achievements::IsInitialized()) return;
        list = true;
        releasing = false;
        selected = first = 0;
        heldDir = 0;
        listAge = 0;
        prev = GamePad::GetRawState().s;  // the button that opened the list must be pressed again
        GamePad::SetCaptured(true);
        Refresh();
    }

    void Close() {
        if (!list) return;
        list = false;
        releasing = true;  // the closing press must not reach the game
    }

    void Step(int dx, int dy, int pages) { AchSkin::Move(Columns(), Rows(), items.Count(), dx, dy, pages, &selected, &first); }
    void Clamp() { Step(0, 0, 0); }

    void Navigate(float dt) {
        const PadState p = GamePad::GetRawState().s;
        if ((p.B && !prev.B) || (p.Back && !prev.Back)) {
            prev = p;
            Close();
            return;
        }
        int dir = 0;  // up -1, down 1, left -2, right 2
        const float sx = p.LeftStick.X, sy = p.LeftStick.Y;
        if (Columns() > 1 && (p.Left || p.Right || (!p.Up && !p.Down && std::fabs(sx) > 0.5f && std::fabs(sx) > std::fabs(sy)))) dir = p.Left || (!p.Right && sx < 0) ? -2 : 2;
        else if (p.Up || sy > 0.5f) dir = -1;
        else if (p.Down || sy < -0.5f) dir = 1;
        bool step = false;
        if (dir != heldDir) {
            heldDir = dir;
            held = 0;
            step = true;
        } else if (dir) {
            held += dt;
            if (held >= kRepeatDelay) {
                held -= kRepeatEvery;
                step = true;
            }
        }
        Step(step ? dir / 2 : 0, step ? dir % 2 : 0, (p.RB && !prev.RB) - (p.LB && !prev.LB));
        prev = p;
    }

    // ---- drawing ----
    void Flush() {
        if (quads.empty()) return;
        BatchInfo info;
        info.texture = quadTex;
        info.blend = BlendMode::Alpha;
        SubmitQuads(info, quads.data(), (int)quads.size() / 4);
        FlushDraws();
        quads.clear();
    }

    void Quad(uint32_t tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t c) {
        if (tex != quadTex) {
            Flush();
            quadTex = tex;
        }
        const Vertex q[4] = {{x, y, u0, v0, c}, {x + w, y, u1, v0, c}, {x + w, y + h, u1, v1, c}, {x, y + h, u0, v1, c}};
        quads.insert(quads.end(), q, q + 4);
    }

    void Sprite(int s, float x, float y, float w, float h, uint32_t c) {
        const AtlasRect& r = kSprites[s];
        Quad(atlas, x, y, w, h, (float)r.x / kAtlasW, (float)r.y / kAtlasH, (float)(r.x + r.w) / kAtlasW, (float)(r.y + r.h) / kAtlasH, c);
    }

    void Rect(float x, float y, float w, float h, uint32_t c) {
        const AtlasRect& r = kSprites[SPR_WHITE];
        const float u = (r.x + r.w * 0.5f) / kAtlasW, v = (r.y + r.h * 0.5f) / kAtlasH;
        Quad(atlas, x, y, w, h, u, v, u, v, c);
    }

    // A bar with round ends; w == h is a circle.
    void Pill(float x, float y, float w, float h, uint32_t c) {
        const AtlasRect& r = kSprites[SPR_DISC];
        const float u0 = (float)r.x / kAtlasW, u1 = (float)(r.x + r.w) / kAtlasW, um = (u0 + u1) * 0.5f;
        const float v0 = (float)r.y / kAtlasH, v1 = (float)(r.y + r.h) / kAtlasH;
        const float half = h * 0.5f;
        Quad(atlas, x, y, half, h, u0, v0, um, v1, c);
        if (w > h) Rect(x + half, y, w - h, h, c);
        Quad(atlas, x + w - half, y, half, h, um, v0, u1, v1, c);
    }

    static int NextCp(const std::string& s, size_t* i) {
        const unsigned char c = (unsigned char)s[(*i)++];
        if (c < 0x80) return c;
        int n = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
        if (!n) return '?';
        int cp = c & (0x3F >> n);
        while (n--) {
            if (*i >= s.size() || ((unsigned char)s[*i] & 0xC0) != 0x80) return '?';
            cp = (cp << 6) | ((unsigned char)s[(*i)++] & 0x3F);
        }
        return cp;
    }

    static const Glyph* Find(int font, int cp) {
        const Font& f = kFonts[font];
        if (cp >= 32 && cp - 32 < f.count && f.glyphs[cp - 32].cp == cp) return &f.glyphs[cp - 32];  // ASCII sits in order
        for (int i = 0; i < f.count; i++)
            if (f.glyphs[i].cp == cp) return &f.glyphs[i];
        return cp == '?' ? nullptr : Find(font, '?');
    }

    static float Width(int font, const std::string& s) {
        float w = 0;
        for (size_t i = 0; i < s.size();) {
            const Glyph* g = Find(font, NextCp(s, &i));
            if (g) w += (float)g->adv;
        }
        return w;
    }

    // Cut to maxW with an ellipsis.
    static std::string Fit(int font, const std::string& s, float maxW) {
        if (Width(font, s) <= maxW) return s;
        const std::string dots = "\xE2\x80\xA6";
        // one pass: re-measuring the whole prefix per character cost long names several ms a frame on the Vita
        float w = Width(font, dots);
        size_t end = 0;
        for (size_t i = 0; i < s.size();) {
            const Glyph* g = Find(font, NextCp(s, &i));
            if (g) w += (float)g->adv;
            if (w > maxW) break;
            end = i;
        }
        return s.substr(0, end) + dots;
    }

    static std::vector<std::string> Wrap(int font, const std::string& s, float maxW, int maxLines) {
        std::vector<std::string> lines;
        std::string line;
        size_t i = 0;
        while (i < s.size()) {
            size_t e = s.find(' ', i);
            if (e == std::string::npos) e = s.size();
            const std::string word = s.substr(i, e - i);
            const std::string joined = line.empty() ? word : line + " " + word;
            if (!line.empty() && Width(font, joined) > maxW) {
                if ((int)lines.size() == maxLines - 1) {
                    lines.push_back(Fit(font, line + " " + s.substr(i), maxW));
                    return lines;
                }
                lines.push_back(line);
                line = word;
            } else {
                line = joined;
            }
            i = e + 1;
        }
        if (!line.empty()) lines.push_back(Fit(font, line, maxW));
        return lines;
    }

    void Text(int font, const std::string& s, float x, float y, uint32_t c) {
        float px = std::floor(x + 0.5f);
        const float py = std::floor(y + 0.5f);
        for (size_t i = 0; i < s.size();) {
            const Glyph* g = Find(font, NextCp(s, &i));
            if (!g) continue;
            if (g->w)
                Quad(atlas, px + g->xo, py + g->yo, (float)g->w, (float)g->h, (float)g->x / kAtlasW, (float)g->y / kAtlasH,
                     (float)(g->x + g->w) / kAtlasW, (float)(g->y + g->h) / kAtlasH, c);
            px += (float)g->adv;
        }
    }

    void EnsureAtlas() {
        if (atlas) return;
        std::vector<uint8_t> rgba((size_t)kAtlasW * kAtlasH * 4, 255);
        size_t px = 0;
        for (size_t i = 0; i + 1 < sizeof(kAtlasRle); i += 2)
            for (int n = 0; n < kAtlasRle[i] && px < (size_t)kAtlasW * kAtlasH; n++) rgba[px++ * 4 + 3] = kAtlasRle[i + 1];
        atlas = GetBackend()->CreateTexture(kAtlasW, kAtlasH, rgba.data());
    }

    uint32_t Icon(const std::string& path) {
        if (path.empty()) return 0;
        std::map<std::string, uint32_t>::iterator it = icons.find(path);
        if (it != icons.end()) return it->second;
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
        uint32_t t = 0;
        if (GetBackend()->DecodeImage(path, &w, &h, &rgba) && w > 0 && h > 0) t = GetBackend()->CreateTexture(w, h, rgba.data());
        icons[path] = t;
        return t;
    }

    void Free() {
        if (atlas) GetBackend()->DestroyTexture(atlas);
        atlas = 0;
        for (std::map<std::string, uint32_t>::iterator it = icons.begin(); it != icons.end(); ++it)
            if (it->second) GetBackend()->DestroyTexture(it->second);
        icons.clear();
    }

    static std::string PopupLine(const Achievement& a) {
        if (a.GamerScore <= 0) return a.Name;
        return std::to_string(a.GamerScore) + "G - " + a.Name;
    }

    std::string PopupTitle() const { return isNote ? noteTitle : std::string("Achievement unlocked"); }

    // Which side of the circle faces the player at the current age, and how wide it is while turning (1 = flat on).
    void PopupFace(bool* orb, float* width) const {
        const float t = age - kGrow;
        const int turns = t < 0 ? 0 : 1 + (int)(t / kFlipEvery);
        *orb = (turns & 1) == 0;
        *width = 1;
        const int turnAt = (int)(t / kFlipEvery + 0.5f);
        float d = t - (float)turnAt * kFlipEvery;
        if (d < 0) d = -d;
        if (age >= 0.1f && turnAt >= 0 && d < kFlip * 0.5f) *width = d / (kFlip * 0.5f);
    }

    // One quarter of a disc: 0 top left (player one), 1 top right, 2 bottom left, 3 bottom right.
    void Quarter(int q, float cx, float cy, float r, uint32_t c) {
        const AtlasRect& s = kSprites[SPR_DISC];
        const float u0 = (float)s.x / kAtlasW, u1 = (float)(s.x + s.w) / kAtlasW, um = (u0 + u1) * 0.5f;
        const float v0 = (float)s.y / kAtlasH, v1 = (float)(s.y + s.h) / kAtlasH, vm = (v0 + v1) * 0.5f;
        const bool right = q & 1, low = q & 2;
        Quad(atlas, right ? cx : cx - r, low ? cy : cy - r, r, r, right ? um : u0, low ? vm : v0, right ? u1 : um, low ? v1 : vm, c);
    }

    // Popup bounds and parts at the current age.
    void PopupShape(float* x, float* y, float* w, float* scale, float* textAlpha) const {
        const float sw = (float)GetBackend()->BackBufferWidth(), sh = (float)GetBackend()->BackBufferHeight();
        float textW = Width(F_SMALL, PopupTitle());
        const float lineW = Width(F_MEDIUM, PopupLine(current));
        if (lineW > textW) textW = lineW;
        float full = kPopH + 12.0f + textW + 24.0f;
        if (full > kPopMaxW) full = kPopMaxW;
        float open = 0;
        *scale = 1;
        *textAlpha = 0;
        float t = age;
        if (t < kGrow) {
            const float k = t / kGrow;
            *scale = k < 0.75f ? k / 0.75f * 1.15f : 1.15f - (k - 0.75f) / 0.25f * 0.15f;  // slight overshoot
        } else if ((t -= kGrow) < kOpen) {
            open = t / kOpen;
        } else if ((t -= kOpen) < kHold) {
            open = 1;
            *textAlpha = t < 0.2f ? t / 0.2f : (kHold - t < 0.2f ? (kHold - t) / 0.2f : 1.0f);
        } else if ((t -= kHold) < kClose) {
            open = 1 - t / kClose;
        } else {
            t -= kClose;
            *scale = t < kLeave ? 1 - t / kLeave : 0;
        }
        const float eased = open * open * (3 - 2 * open);
        *w = kPopH + (full - kPopH) * eased;
        const float mx = 60, my = 44;
        const int p = (int)pos;
        const bool left = p == 1 || p == 4 || p == 7, right = p == 2 || p == 5 || p == 8;
        const bool top = p >= 6, middle = p >= 3 && p <= 5;
        *x = left ? mx : right ? sw - mx - *w : (sw - *w) * 0.5f;
        *y = top ? my : middle ? (sh - kPopH) * 0.5f : sh - my - kPopH;
    }

    void DrawPopup() {
        if (skinPopup) {
            BuildPopup(&skinQuads);
            DrawSkin([&](int) -> uint32_t { return Icon(current.IconPath); });
            return;
        }
        float x, y, w, scale, ta;
        PopupShape(&x, &y, &w, &scale, &ta);
        if (scale <= 0) return;
        const float h = kPopH * scale;
        const float cy = y + kPopH * 0.5f;
        const float cx = w > kPopH ? x + kPopH * 0.5f : x + w * 0.5f;
        if (w > kPopH) Pill(x, y, w, kPopH, Rgba(38, 40, 43, 0.94f));
        // ring of light: all four quarters flash as it appears, player one's stays lit
        Pill(cx - h * 0.5f, cy - h * 0.5f, h, h, Rgba(77, 77, 77, 1));
        const float flash = 1 - age / (kGrow + kOpen);
        if (flash > 0)
            for (int q = 1; q < 4; q++) Quarter(q, cx, cy, h * 0.47f, Rgba(117, 170, 30, flash));
        Quarter(0, cx, cy, h * 0.47f, Rgba(117, 170, 30, 1));
        Pill(cx - h * 0.37f, cy - h * 0.37f, h * 0.74f, h * 0.74f, Rgba(26, 26, 26, 1));
        bool orb;
        float turn;
        PopupFace(&orb, &turn);
        const float fw = h * 0.62f * turn;
        const uint32_t icon = isNote ? Icon(current.IconPath) : 0;  // achievements keep the trophy (unchanged)
        if (orb) {  // our own orb: green ball with a highlight
            Sprite(SPR_DISC, cx - fw * 0.5f, cy - h * 0.31f, fw, h * 0.62f, Rgba(86, 160, 36, 1));
            Sprite(SPR_DISC, cx - fw * 0.30f, cy - h * 0.25f, fw * 0.45f, h * 0.22f, Rgba(220, 245, 200, 0.75f));
        } else if (icon) {
            Quad(icon, cx - fw * 0.5f, cy - h * 0.31f, fw, h * 0.62f, 0, 0, 1, 1, Rgba(255, 255, 255, 1));
        } else {
            Sprite(SPR_TROPHY, cx - fw * 0.5f, cy - h * 0.31f, fw, h * 0.62f, Rgba(255, 255, 255, 1));
        }
        if (ta > 0) {
            const float tx = x + kPopH + 12, room = w - kPopH - 12 - 20;
            Text(F_SMALL, Fit(F_SMALL, PopupTitle(), room), tx, y + 7, Rgba(255, 255, 255, ta));
            Text(F_MEDIUM, Fit(F_MEDIUM, PopupLine(current), room), tx, y + 27, Rgba(255, 255, 255, ta));
        }
    }

    void Tile(const Achievement& a, float x, float y, float s) {
        const uint32_t t = a.IsEarned ? Icon(a.IconPath) : 0;
        if (t) {
            Quad(t, x, y, s, s, 0, 0, 1, 1, Rgba(255, 255, 255, 1));
            return;
        }
        Rect(x, y, s, s, a.IsEarned ? Rgba(86, 160, 36, 1) : Rgba(84, 87, 92, 1));
        Sprite(a.IsEarned ? SPR_TROPHY : SPR_LOCK, x + s * 0.08f, y + s * 0.08f, s * 0.84f, s * 0.84f,
               a.IsEarned ? Rgba(255, 255, 255, 1) : Rgba(190, 193, 198, 1));
    }

    static bool Hidden(const Achievement& a) { return !a.IsEarned && !a.DisplayBeforeEarned; }

    void DrawList() {
        if (SkinHas(AchSkin::List)) {
            DrawSkinList();
            return;
        }
        const float sw = (float)GetBackend()->BackBufferWidth(), sh = (float)GetBackend()->BackBufferHeight();
        const float pw = 760, ph = 456, x = std::floor((sw - pw) * 0.5f), y = std::floor((sh - ph) * 0.5f);
        const uint32_t white = Rgba(255, 255, 255, 1), soft = Rgba(185, 189, 195, 1), green = Rgba(150, 210, 90, 1);
        Rect(0, 0, sw, sh, Rgba(0, 0, 0, 0.62f));
        Rect(x, y, pw, ph, Rgba(32, 34, 37, 0.97f));
        Rect(x, y, pw, 4, Rgba(86, 160, 36, 1));

        const int n = items.Count();
        int earned = 0, score = 0, total = 0;
        for (int i = 0; i < n; i++) {
            const Achievement& a = items[i];
            total += a.GamerScore;
            if (a.IsEarned) {
                earned++;
                score += a.GamerScore;
            }
        }
        Text(F_TITLE, Fit(F_TITLE, Achievements::Config().titleName, pw - 40), x + 20, y + 12, white);
        Text(F_SMALL, std::to_string(earned) + " of " + std::to_string(n) + " achievements", x + 20, y + 43, soft);
        const std::string g = std::to_string(score) + " / " + std::to_string(total) + " G";
        Text(F_MEDIUM, g, x + pw - 20 - Width(F_MEDIUM, g), y + 41, green);

        const float listY = y + 70, rowH = 52;
        for (int r = 0; r < kRows && first + r < n; r++) {
            const Achievement& a = items[first + r];
            const float ry = listY + r * rowH;
            const bool sel = first + r == selected;
            Rect(x + 12, ry + 2, pw - 32, rowH - 4, sel ? Rgba(76, 138, 34, 1) : Rgba(48, 51, 55, 1));
            Tile(a, x + 16, ry + 4, 44);
            Text(F_MEDIUM, Fit(F_MEDIUM, Hidden(a) ? "Secret Achievement" : a.Name, pw - 190), x + 74, ry + 14,
                 a.IsEarned || sel ? white : soft);
            if (!Hidden(a)) {
                const std::string s = std::to_string(a.GamerScore) + " G";
                Text(F_MEDIUM, s, x + pw - 34 - Width(F_MEDIUM, s), ry + 14, a.IsEarned || sel ? white : soft);
            }
        }
        if (n > kRows) {
            const float track = kRows * rowH - 4, th = track * kRows / n;
            Rect(x + pw - 14, listY + 2, 4, track, Rgba(60, 63, 68, 1));
            Rect(x + pw - 14, listY + 2 + (track - th) * first / (n - kRows), 4, th, soft);
        }

        const float dy = listY + kRows * rowH + 6;
        Rect(x + 12, dy, pw - 24, 1, Rgba(80, 83, 88, 1));
        if (n > 0) {
            const Achievement& a = items[selected];
            const std::string name = Hidden(a) ? "Secret Achievement" : a.Name;
            const std::string body = Hidden(a) ? "Continue playing to unlock this secret achievement."
                                               : (a.IsEarned || a.HowToEarn.empty() ? a.Description : a.HowToEarn);
            Text(F_TITLE, Fit(F_TITLE, name, pw - 300), x + 20, dy + 8, white);
            if (a.IsEarned) {
                const std::string when = "Unlocked offline  " + CachedDate(a.EarnedDateTime);
                Text(F_SMALL, when, x + pw - 20 - Width(F_SMALL, when), dy + 13, green);
            }
            const std::vector<std::string> lines = Wrap(F_SMALL, body, pw - 40, 3);
            for (size_t i = 0; i < lines.size(); i++) Text(F_SMALL, lines[i], x + 20, dy + 38 + (float)i * 19, soft);
        } else {
            Text(F_SMALL, "No achievements.", x + 20, dy + 14, soft);
        }
        const std::string back = opt.backLabel + "  Back";
        Text(F_SMALL, back, x + pw - 20 - Width(F_SMALL, back), y + ph - 25, white);
    }

    // formatted once per date (the Vita's first lookup takes ~11 ms, later ones are cheap)
    const std::string& CachedDate(int64_t unixSeconds) {
        if (dateText.empty() || dateOf != unixSeconds) {
            dateOf = unixSeconds;
            dateText = Date(unixSeconds);
        }
        return dateText;
    }

    static std::string Date(int64_t unixSeconds) {
        const std::string platform = GetBackend()->FormatDate(unixSeconds);
        if (!platform.empty()) return platform;
        const time_t t = (time_t)unixSeconds;
        struct tm v;
        if (!localtime_r(&t, &v)) return std::string();
        char b[48];
        snprintf(b, sizeof(b), "%d/%d/%04d", v.tm_mon + 1, v.tm_mday, v.tm_year + 1900);  // US 360 order
        return b;
    }

    void Exiting() override { Achievements::Flush(); }
    void Draw() override {
        drawMicros = 0;
        if (skinState != kNoSkin) SkinStep();
        if (!list && !popup) {
            if (warm) {  // FW: ACH-PREWARM. One alpha-0 pixel, so the driver builds the overlay's shader now, not on the first popup
                warm = false;
                EnsureAtlas();
                quadTex = atlas;
                Rect(0, 0, 1, 1, Rgba(0, 0, 0, 0));
                Flush();
            }
            return;
        }
        warm = false;
        EnsureAtlas();
        const uint64_t t0 = GetBackend()->NowMicros();
        quadTex = atlas;
        if (list) DrawList();
        if (popup) DrawPopup();
        Flush();
        drawMicros = (uint32_t)(GetBackend()->NowMicros() - t0);
    }
};

Ui& U() {
    static Ui u;
    return u;
}

// Our own unlock chime: two quick rising bell notes, 48 kHz mono.
std::vector<int16_t> MakeChime() {
    const int rate = 48000;
    std::vector<int16_t> pcm((size_t)(rate * 0.9f));
    const float notes[3][2] = {{784.0f, 0.0f}, {1175.0f, 0.09f}, {1568.0f, 0.18f}};  // Hz, start s
    for (size_t i = 0; i < pcm.size(); i++) {
        const float t = (float)i / rate;
        float v = 0;
        for (int n = 0; n < 3; n++) {
            const float a = t - notes[n][1];
            if (a < 0) continue;
            const float env = (a < 0.008f ? a / 0.008f : 1.0f) * std::exp(-a * 6.0f);
            const float w = 6.2831853f * notes[n][0] * a;
            v += env * (std::sin(w) + 0.3f * std::sin(w * 2.0f) + 0.1f * std::sin(w * 3.01f));
        }
        const float tail = (float)(pcm.size() - i) / (rate * 0.05f);
        if (tail < 1) v *= tail;
        pcm[i] = (int16_t)(v * 0.2f * 32767.0f > 32767.0f ? 32767.0f : v * 0.2f * 32767.0f < -32767.0f ? -32767.0f : v * 0.2f * 32767.0f);
    }
    return pcm;
}

}  // namespace

NotificationPosition Guide::GetNotificationPosition() { return U().pos; }
void Guide::SetNotificationPosition(NotificationPosition p) { U().pos = p; }
bool Guide::IsVisible() { return U().list; }

void Guide::ShowAchievements(PlayerIndex i) {
    if (i != PlayerIndex::One) return;
    if (!U().enabled) AchievementsUI::Enable();
    if (U().enabled) U().Open();
}

void AchievementsUI::Enable(const AchievementsUIOptions& o) {
    const bool show = xna_collection_features() != 0;  // FW: COLLECTION-FEATURE-GATE
    if (xna_collection_features_say()) GetBackend()->LogLine((std::string("collection features: ") + xna_collection_features_why()).c_str());
    if (!show) {
        if (U().enabled) Disable();
        U().preload.clear();
        U().notes.clear();
        return;
    }
    U().FreeSkin();
    U().opt = o;
    U().enabled = true;
    U().warm = o.prewarm;
    SetSystemOverlay(&U());
    U().EnsureAtlas();  // font decode + upload now, not on the first popup frame
    for (size_t i = 0; i < U().preload.size(); i++) U().Icon(U().preload[i]);  // FW: REWARDS-LOAD-HITCH
    U().preload.clear();
    if (o.sound && o.soundName.empty()) {
        const std::vector<int16_t> pcm = MakeChime();
        GetBackend()->RegisterSfx(kChime, pcm.data(), pcm.size(), 1, 48000);
    }
    const std::string skin = AchSkin::Folder(o.skinDir, o.skinRoot);
    if (!skin.empty()) U().LoadSkin(skin);
}

void AchievementsUI::Disable() {
    Ui& u = U();
    if (u.list || u.releasing) GamePad::SetCaptured(false);
    u.list = u.releasing = u.popup = u.enabled = u.isNote = false;
    xna_ach_popup_key_set(nullptr);
    u.notes.clear();
    u.waiting = false;
    u.FreeSkin();
    u.Free();
    if (GetSystemOverlay() == &u) SetSystemOverlay(nullptr);
}

bool AchievementsUI::IsEnabled() { return U().enabled; }

void AchievementsUI::PreloadIcon(const std::string& iconPath) {  // FW: REWARDS-LOAD-HITCH
    if (iconPath.empty() || !xna_collection_features()) return;
    Ui& u = U();
    if (u.enabled) u.Icon(iconPath);
    else if (std::find(u.preload.begin(), u.preload.end(), iconPath) == u.preload.end()) u.preload.push_back(iconPath);
}
void AchievementsUI::Update(double seconds) { if (U().enabled) U().Update(seconds); }
void AchievementsUI::Draw() { if (U().enabled) U().Draw(); }
void AchievementsUI::CloseList() { U().Close(); }

void AchievementsUI::Notify(const std::string& title, const std::string& line, const std::string& iconPath) {
    if (!xna_collection_features()) return;
    Ui& u = U();
    if (u.notes.size() >= 32) u.notes.pop_front();  // a runaway caller must not grow the queue without bound
    Ui::Note n;
    n.title = title;
    n.line = line;
    n.icon = iconPath;
    u.notes.push_back(n);
}

AchievementsUIState AchievementsUI::State() {
    const Ui& u = U();
    AchievementsUIState s;
    s.popup = u.popup;
    s.drawMicros = u.drawMicros;
    s.list = u.list;
    s.selected = u.selected;
    s.firstRow = u.first;
    if (u.popup) {
        float scale, ta;
        s.popupAge = u.age;
        s.popupText = Ui::PopupLine(u.current);
        s.popupTitle = u.PopupTitle();
        if (u.skinPopup) {
            std::vector<AchSkinQuad> q;
            u.BuildPopup(&q);
            AchSkin::Bounds(q, &s.x, &s.y, &s.w, &s.h);
            return s;
        }
        u.PopupFace(&s.orbFace, &s.faceWidth);
        u.PopupShape(&s.x, &s.y, &s.w, &scale, &ta);
        s.h = kPopH;
    }
    return s;
}

}  // namespace xna
