// In-game HUD (card G10); see ui_hud.h. Rects are HUD.prefab RectTransforms converted to the y-down canvas
// (670 x 380 units on the Vita): left = x - pivotX * w, top = -y - (1 - pivotY) * h for top-left anchors.
#include "ui_hud.h"
#include "../input.h"
#include "../game/player_anim.h"
#include <math.h>
#include <stdio.h>
#include <algorithm>

namespace mdd_ui {

namespace {
const uint32_t COL_HUD_TEXT = 0xfff5f1f0;    // (0.962, 0.944, 0.940)
const uint32_t COL_HINT_TEXT = 0xffefefef;   // 0.936
const uint32_t COL_KEY_TEXT = 0xff1f1f1f;    // 0.1226
const float SIGN_LEN = 1.8333334f;

uint32_t rgba(float r, float g, float b, float a) {
    auto c = [](float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return (uint32_t)(v * 255.0f + 0.5f); };
    return (c(a) << 24) | (c(r) << 16) | (c(g) << 8) | c(b);
}
uint32_t with_alpha(uint32_t c, float a) {
    float base = ((c >> 24) & 255) / 255.0f * a;
    return (c & 0x00ffffffu) | ((uint32_t)(std::max(0.0f, std::min(1.0f, base)) * 255.0f + 0.5f) << 24);
}

// Image without slicing (the gamepad sprites carry a meaningless 80 px border in the pack), optional preserveAspect.
void plain(Ui& ui, DrawList& out, int sid, Rect r, uint32_t tint, bool keepAspect) {
    if (sid < 0 || sid >= (int)ui.assets.sprites.size()) return;
    const UiSprite& sp = ui.assets.sprites[sid];
    if (keepAspect && sp.w > 0 && sp.h > 0) {
        float sc = std::min(r.w / sp.w, r.h / sp.h), w = sp.w * sc, h = sp.h * sc;
        r = Rect(r.x + (r.w - w) * 0.5f, r.y + (r.h - h) * 0.5f, w, h);
    }
    float aw = (float)ui.assets.atlasW[sp.atlas], ah = (float)ui.assets.atlasH[sp.atlas], k = ui.cs.pxPerUnit;
    DrawQuad q = {sp.atlas, r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k,
                  sp.x / aw, sp.y / ah, (sp.x + sp.w) / aw, (sp.y + sp.h) / ah, tint, -1};
    out.quads.push_back(q);
}

// Image.Type.Tiled along x (the fuel bar notches): tiles of the sprite's canvas size, the last one cropped.
void tiled_x(Ui& ui, DrawList& out, int sid, const Rect& r, uint32_t tint, float ppuMul) {
    if (sid < 0 || sid >= (int)ui.assets.sprites.size()) return;
    const UiSprite& sp = ui.assets.sprites[sid];
    float tw = sp.w * 75.0f / sp.ppu / ppuMul;
    if (tw <= 0.01f) return;
    float aw = (float)ui.assets.atlasW[sp.atlas], ah = (float)ui.assets.atlasH[sp.atlas], k = ui.cs.pxPerUnit;
    for (float x = r.x; x < r.x + r.w - 0.01f; x += tw) {
        float w = std::min(tw, r.x + r.w - x);
        DrawQuad q = {sp.atlas, x * k, r.y * k, (x + w) * k, (r.y + r.h) * k,
                      sp.x / aw, sp.y / ah, (sp.x + sp.w * (w / tw)) / aw, (sp.y + sp.h) / ah, tint, -1};
        out.quads.push_back(q);
    }
}

float text_w(const Ui& ui, const std::string& s, float size) {
    TextStyle st; st.size = size; st.wrap = false;
    TextLayout L; layout_text(ui.fonts, s, st, &L);
    return L.width;
}
float text_h(const Ui& ui, const std::string& s, float size, float maxW) {
    TextStyle st; st.size = size; st.maxWidth = maxW;
    TextLayout L; layout_text(ui.fonts, s, st, &L);
    return L.height;
}
void text(Ui& ui, DrawList& out, const std::string& s, const Rect& box, float size, uint32_t col, int align,
          bool wrap = false) {
    TextPart t;
    t.text = s; t.style.size = size; t.style.color = col; t.style.align = align; t.style.wrap = wrap;
    t.valign = 1;
    ui.draw_text(out, t, box, -1);
}

// "UI input control": the key sprite in a 19.71 x 32 rect (preserveAspect) with its label for L/R/SELECT/START.
const float KEY_W = 19.71f;
void key_icon(Ui& ui, DrawList& out, int button, float x, float cy, float alpha) {
    Rect r(x, cy - 16, KEY_W, 32);
    const size_t before = out.quads.size();
    plain(ui, out, ui.assets.find_sprite(hud_button_sprite(button)), r, with_alpha(0xffffffff, alpha), true);
    if (out.quads.size() > before)
        out.rotate_last(hud_button_rotation(button), (r.x + r.w * 0.5f) * ui.cs.pxPerUnit, cy * ui.cs.pxPerUnit);
    if (const char* key = hud_button_label_key(button)) {
        const std::string lab = ui.tr(key);
        text(ui, out, lab, Rect(r.x - 8, r.y + 5, r.w + 16, 22), hud_button_label_size(ui, button, lab, r.w + 16),
             with_alpha(COL_KEY_TEXT, alpha), ALIGN_CENTER);
    }
}

// Hint panel (HorizontalLayoutGroup pad 4/4, spacing 4, ContentSizeFitter preferred width): elements left to right.
struct Elem { int kind; std::string s; int button; };   // 0 label, 1 key, 2 space (12), 3 small label ("+")
float elem_w(const Ui& ui, const Elem& e) {
    return e.kind == 1 ? KEY_W : e.kind == 2 ? 12.0f : text_w(ui, e.s, 14);
}
float panel_w(const Ui& ui, const std::vector<Elem>& el) {
    float w = 8;
    for (size_t i = 0; i < el.size(); i++) w += elem_w(ui, el[i]) + (i ? 4 : 0);
    return w;
}
// (px, py) = pivot position in canvas units (y down), pivot (pvx, pvy) with y up like Unity.
void hint_panel(Ui& ui, DrawList& out, const std::vector<Elem>& el, float px, float py, float pvx, float pvy, float h,
                float panelAlpha, float alpha) {
    float w = panel_w(ui, el);
    Rect r(px - pvx * w, py - (1 - pvy) * h, w, h);
    ui.draw_sprite(out, ui.assets.find_sprite("GUI minor panel"), r, rgba(1, 1, 1, panelAlpha * alpha), 8.0f, -1);
    float x = r.x + 4, cy = r.y + h * 0.5f;
    for (size_t i = 0; i < el.size(); i++) {
        float ew = elem_w(ui, el[i]);
        if (el[i].kind == 0 || el[i].kind == 3)
            text(ui, out, el[i].s, Rect(x, cy - 8.175f, ew + 1, 16.35f), 14, with_alpha(COL_HINT_TEXT, alpha), ALIGN_LEFT);
        else if (el[i].kind == 1) key_icon(ui, out, el[i].button, x, cy, alpha);
        x += ew + 4;
    }
}
int shown_button(const HudHint& h) { return h.action >= 0 ? hud_button_for_action(h.action) : h.button; }
std::vector<Elem> label_key(const std::string& s, int button) {
    std::vector<Elem> v;
    v.push_back(Elem{0, s, 0});
    if (button != HB_NONE) v.push_back(Elem{1, "", button});
    return v;
}

float smoothstep(float a, float b, float t) {   // Mathf.SmoothStep
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    t = -2 * t * t * t + 3 * t * t;
    return b * t + a * (1 - t);
}

// HUD clip channel value (sign_display / sellsummary_show) at time t; def when the clip has no such curve.
float ui_clip(int clip, int chan, float t, float def) {
    const mdd_anim::Clip& c = mdd_anim::kClips[clip];
    for (int i = 0; i < c.curveCount; i++) {
        const mdd_anim::Curve& cv = mdd_anim::kCurves[c.firstCurve + i];
        if (cv.chan == chan) return mdd_anim::eval_curve(cv, t);
    }
    return def;
}
}  // namespace

const char* hud_button_sprite(int b) {
    switch (b) {
    case HB_SQUARE: return "GUI gamepad west";
    case HB_CROSS: return "GUI gamepad south";
    case HB_CIRCLE: return "GUI gamepad east";
    case HB_TRIANGLE: return "GUI gamepad north";
    case HB_L: case HB_R: return "GUI gamepad bumper";
    case HB_SELECT: case HB_START: return "GUI gamepad button";
    case HB_DPAD_UP: return "GUI gamepad dpad up";
    case HB_DPAD_DOWN: return "GUI gamepad dpad down";
    case HB_DPAD_LEFT: return "GUI gamepad dpad left";
    case HB_DPAD_RIGHT: return "GUI gamepad dpad right";
    case HB_LSTICK: return "GUI gamepad thumbstick";
    case HB_LS_UP: case HB_LS_DOWN: case HB_LS_LEFT: case HB_LS_RIGHT:
    case HB_RS_UP: case HB_RS_DOWN: case HB_RS_LEFT: case HB_RS_RIGHT: return "GUI gamepad thumbstick direction";
    default: return "GUI key";
    }
}

int hud_button_for_mask(uint32_t m) {
    // SCE_CTRL_* values (see input.cpp) and the PAD_* stick bits
    static const struct { uint32_t m; int b; } t[] = {
        {0x1, HB_SELECT}, {0x8, HB_START}, {0x10, HB_DPAD_UP}, {0x20, HB_DPAD_RIGHT}, {0x40, HB_DPAD_DOWN},
        {0x80, HB_DPAD_LEFT}, {0x100, HB_L}, {0x200, HB_R}, {0x1000, HB_TRIANGLE}, {0x2000, HB_CIRCLE},
        {0x4000, HB_CROSS}, {0x8000, HB_SQUARE}, {PAD_LS_UP, HB_LS_UP}, {PAD_LS_DOWN, HB_LS_DOWN},
        {PAD_LS_LEFT, HB_LS_LEFT}, {PAD_LS_RIGHT, HB_LS_RIGHT}, {PAD_RS_UP, HB_RS_UP}, {PAD_RS_DOWN, HB_RS_DOWN},
        {PAD_RS_LEFT, HB_RS_LEFT}, {PAD_RS_RIGHT, HB_RS_RIGHT}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (t[i].m == m) return t[i].b;
    return HB_NONE;
}

int hud_button_for_action(int act) {
    return act >= 0 && act < ACT_COUNT ? hud_button_for_mask(input_bindings().pad[act]) : HB_NONE;
}

const char* hud_button_label_key(int b) {
    switch (b) {
    case HB_L: return "input gamepad left shoulder";
    case HB_R: return "input gamepad right shoulder";
    case HB_SELECT: return "input gamepad select button";
    case HB_START: return "input gamepad start button";
    case HB_LSTICK: case HB_LS_UP: case HB_LS_DOWN: case HB_LS_LEFT: case HB_LS_RIGHT: return "input gamepad left stick";
    case HB_RS_UP: case HB_RS_DOWN: case HB_RS_LEFT: case HB_RS_RIGHT: return "input gamepad right stick";
    default: return 0;
    }
}

float hud_button_rotation(int b) {
    switch (b) {
    case HB_LS_RIGHT: case HB_RS_RIGHT: return -90.0f;
    case HB_LS_LEFT: case HB_RS_LEFT: return 90.0f;
    case HB_LS_DOWN: case HB_RS_DOWN: return 180.0f;
    default: return 0.0f;
    }
}

float hud_button_label_size(const Ui& ui, int b, const std::string& label, float maxW) {
    float size = b == HB_SELECT || b == HB_START ? 6.0f : 11.0f;
    const float w = text_w(ui, label, size);
    return w > maxW ? size * maxW / w : size;
}

int hud_item_icon(const Ui& ui, const HudItem& it) {
    if (!it.valid) return -1;
    int level = 0;
    if (ui.model) level = ui.model->uses_level((uint8_t)it.type) ? it.level
                        : ui.model->uses_variation((uint8_t)it.type) ? it.variation : 0;
    const ItemPresentation* p = ui.assets.find_item(it.type, level);
    return p ? p->icon : -1;
}

void Hud::reset() {
    queue_.clear(); signCooldown_ = 0; signT_ = -1; sellT_ = -1; useT_ = -1;
    hintAlpha_ = 1; hintLastLoc_ = -1;
}

void Hud::show_sign(int sprite, const std::string& t, bool urgent) {
    if (urgent) clear_signs();
    if (queue_.size() < 8) queue_.push_back(Sign{sprite, t});
}

void Hud::clear_signs() { queue_.clear(); signCooldown_ = 0; }

void Hud::show_sell_summary(const std::string& t) { sell_ = t; sellT_ = 0; }

void Hud::update(const HudFrame& f, float dt) {
    f_ = f;
    if (dt <= 0) return;   // paused: animators and coroutines hold
    time_ += dt;
    // HUDSignViewInterface.Update: one queued sign every 0.5 s, (re)starting sign_display
    signCooldown_ = std::max(0.0f, signCooldown_ - dt);
    if (signT_ >= 0) signT_ += dt;
    if (!queue_.empty() && signCooldown_ <= 0) {
        signCooldown_ = 0.5f;
        cur_ = queue_.front();
        queue_.erase(queue_.begin());
        signT_ = 0;
    }
    if (sellT_ >= 0) { sellT_ += dt; if (sellT_ > mdd_anim::kClips[mdd_anim::CLIP_SELLSUMMARY_SHOW].length) sellT_ = -1; }
    // use item slide: 0 none, 0.5 available but put away, 1 in hand; 0.1 s per unit
    float target = !f.use.valid ? 0.0f : f.useEnabled ? 1.0f : 0.5f;
    if (useT_ < 0) useT_ = target;
    if (useT_ < target) useT_ = std::min(target, useT_ + dt / 0.1f);
    else useT_ = std::max(target, useT_ - dt / 0.1f);
    // HUDControlHint.SetWorldLocation: fade in over 0.2 s when it moves > 0.1 world units (~4 px) or becomes world
    const HudHint& h = f.hint1;
    if (h.visible && h.loc == HL_WORLD) {
        float d = sqrtf((h.x - hintLastX_) * (h.x - hintLastX_) + (h.y - hintLastY_) * (h.y - hintLastY_));
        if (hintLastLoc_ != HL_WORLD || d > 4.0f) hintAlpha_ = 0.0078431f;
        hintLastX_ = h.x; hintLastY_ = h.y;
    }
    hintLastLoc_ = h.visible ? h.loc : -1;
    if (hintAlpha_ < 1) hintAlpha_ = std::min(1.0f, hintAlpha_ + dt / 0.2f);
}

void Hud::draw(Ui& ui, DrawList& out) const {
    if (ui.fonts.fonts.empty()) return;
    const HudFrame& f = f_;
    const float W = ui.cs.unitsW, H = ui.cs.unitsH, k = ui.cs.pxPerUnit;
    int minor = ui.assets.find_sprite("GUI minor panel"), fill = ui.assets.find_sprite("GUI bar fill");

    // ---- bag and digging panel (top-left, pos 4.85,-3.30, 101.68 x 111.86, black 0.376) ----
    const float px = 4.8500977f, py = 3.3049316f;
    ui.draw_sprite(out, minor, Rect(px, py, 101.68f, 111.86f), rgba(0, 0, 0, 0.3764706f), 8.0f, -1);
    plain(ui, out, hud_item_icon(ui, f.bag), Rect(px + 3.15f, py + 3.145f, 40, 40), 0xffffffff, true);
    {
        float s = 1;   // bag full pulse (AudioSettings.dspTime % 4 <= 1)
        float t4 = fmodf(time_, 4.0f);
        if (f.bagCap > 0 && f.bagUsed == f.bagCap && t4 <= 1)
            s = t4 < 0.3f ? 1 + powf(t4 / 0.3f, 2) * 0.3f : 1 + powf(1 - (t4 - 0.3f) / 0.7f, 2) * 0.3f;
        float cx = px + 73.4f, cy = py + 19.945f;   // pivot (0.5, 0.66) of the 44.8 x 20 box
        Rect box(cx - 22.4f * s, cy - 0.34f * 20 * s, 44.8f * s, 20 * s);
        text(ui, out, fetch_x_of_total(f.bagUsed, f.bagCap), box, 14 * s, COL_HUD_TEXT, ALIGN_CENTER);
    }
    plain(ui, out, hud_item_icon(ui, f.dig), Rect(px + 3.15f, py + 47.305f, 40, 40), 0xffffffff, true);
    {   // dig panel: HorizontalLayoutGroup spacing 2, middle centre, in 56.23 x 40 at (45.45, -67.3) pivot (0, 0.5)
        bool drill = f.dig.valid && f.dig.type == 2;   // ITEM_DRILL
        float ws[3] = {f.digIsStack ? 26.4f : 0.0f, !f.aboveGround ? KEY_W : 0.0f, drill ? 30.8f : 0.0f};
        float total = 0; int n = 0;
        for (int i = 0; i < 3; i++) if (ws[i] > 0) { total += ws[i]; n++; }
        if (n > 1) total += 2.0f * (n - 1);
        float x = px + 45.45f + (56.23081f - total) * 0.5f, cy = py + 67.30503f;
        if (ws[0] > 0) {
            text(ui, out, fetch_count(f.digCount), Rect(x, cy - 13.2f, 26.4f, 20), 14, COL_HUD_TEXT, ALIGN_RIGHT);
            x += ws[0] + 2;
        }
        if (ws[1] > 0) { key_icon(ui, out, hud_button_for_action(ACT_DIG), x, cy, 1); x += ws[1] + 2; }
        if (ws[2] > 0) plain(ui, out, hud_item_icon(ui, f.drillTank), Rect(x + 15.4f - 20, cy - 20 + 1, 40, 40), 0xffffffff, true);
    }
    text(ui, out, ui.tr("HUD player depth label"), Rect(px + 3.15f, py + 111.28f - 14.93f, 53.42f, 14.93f), 13.35f,
         COL_HUD_TEXT, ALIGN_RIGHT);
    {
        char b[16]; snprintf(b, sizeof b, "%d", f.depth < 0 ? 0 : f.depth);
        text(ui, out, b, Rect(px + 58.52f, py + 111.28f - 14.93f, 37.27f, 14.93f), 14, COL_HUD_TEXT, ALIGN_CENTER);
    }

    // ---- sign (centre -195.2, y animated; sign_display scale / group alpha / panel alpha) ----
    if (sign_visible()) {
        using namespace mdd_anim;
        float t = signT_;
        float sx = ui_clip(CLIP_SIGN_DISPLAY, CH_SX, t, 1), sy = ui_clip(CLIP_SIGN_DISPLAY, CH_SY, t, 1);
        float ga = ui_clip(CLIP_SIGN_DISPLAY, 6, t, 1), ia = ui_clip(CLIP_SIGN_DISPLAY, 8, t, 0.6431373f);
        float ay = ui_clip(CLIP_SIGN_DISPLAY, 7, t, -27.6f);
        float cx = W * 0.5f - 195.2f, cy = H * 0.5f - ay, w = 115.33f * sx, h = 85.51f * sy;
        if (ga > 0.003f) {
            ui.draw_sprite(out, minor, Rect(cx - w * 0.5f, cy - h * 0.5f, w, h), rgba(1, 1, 1, ia * ga), 8.0f, -1);
            plain(ui, out, cur_.sprite, Rect(cx - 52.56f * sx, cy - (8.5f + 29.585f) * sy, 105.12f * sx, 59.17f * sy),
                  rgba(1, 1, 1, ga), true);
            if (!cur_.text.empty())
                text(ui, out, cur_.text, Rect(cx - w * 0.5f + 5.105f * sx, cy + h * 0.5f - (5.32f + 16.35f) * sy,
                     105.12f * sx, 16.35f * sy), 14 * sy, with_alpha(COL_HINT_TEXT, ga), ALIGN_CENTER);
        }
    }

    // ---- control hint 1 (context / tutorial) ----
    if (f.hint1.visible) {
        float hx = 74.35986f, hy = H - 4, a = 1;
        if (f.hint1.loc == HL_SCREEN) { hx = f.hint1.x * W; hy = (1 - f.hint1.y) * H; }
        else if (f.hint1.loc == HL_WORLD) { hx = f.hint1.x / k; hy = f.hint1.y / k; a = hintAlpha_; }
        hint_panel(ui, out, label_key(ui.tr(f.hint1.key.c_str()), shown_button(f.hint1)), hx, hy, 0.5f, 0, 32, 0.6431373f, a);
    }
    // ---- control hint 2: Inventory (bottom-right) ----
    hint_panel(ui, out, label_key(ui.tr("HUD inventory input"), hud_button_for_action(ACT_INVENTORY)), W - 6, H - 6, 1, 0, 33, 0.6431373f, 1);

    // ---- sell summary (right middle, slides in) ----
    if (sellT_ >= 0 && ui_clip(mdd_anim::CLIP_SELLSUMMARY_SHOW, 10, sellT_, 1) > 0.5f) {
        float ax = ui_clip(mdd_anim::CLIP_SELLSUMMARY_SHOW, 9, sellT_, -77.6f);
        float th = text_h(ui, sell_, 14, 195.02f);
        float h = std::max(50.54f, th + 16);
        float cx = W + ax, cy = H * 0.5f + 0.47f;
        Rect r(cx - 109.09f, cy - h * 0.5f, 218.18f, h);
        ui.draw_sprite(out, ui.assets.find_sprite("GUI panel"), r, 0xffffffff, 8.0f, -1);
        TextPart t; t.text = sell_; t.style.size = 14; t.style.color = COL_HINT_TEXT; t.style.align = ALIGN_LEFT;
        t.style.wrap = true; t.valign = 0;
        ui.draw_text(out, t, Rect(r.x + 12, r.y + 8, 195.02f, th + 2), -1);
    }

    // ---- tutorial "jump and climb" (HUDMultiBall at the world point, pivot bottom-left) ----
    if (f.multiBall) {
        std::vector<Elem> el;
        el.push_back(Elem{0, ui.tr("HUD tutorial jump and climb"), 0});
        el.push_back(Elem{2, "", 0});
        if (f.multiBallUp) { el.push_back(Elem{1, "", HB_DPAD_UP}); el.push_back(Elem{3, "+", 0}); }
        el.push_back(Elem{1, "", HB_DPAD_LEFT});
        el.push_back(Elem{2, "", 0});
        el.push_back(Elem{1, "", HB_CROSS});
        hint_panel(ui, out, el, f.multiBallX / k, f.multiBallY / k, 0, 0, 32, 0.6431373f, 1);
    }

    // ---- usable item (top-right, slides by SmoothStep(35, -31)) ----
    if (f.use.valid || useT_ > 0) {
        float bx = W + smoothstep(35, -31, useT_), by = 30.54004f;
        Rect bg(bx - 28.07f, by - 27.245f, 56.14f, 54.49f);
        ui.draw_sprite(out, ui.assets.find_sprite("GUI button"), bg, rgba(0, 0, 0, 0.3764706f), 8.0f, -1);
        float g = useT_ * 0.7f + 0.3f, a = useT_ * 0.5f + 0.5f;
        plain(ui, out, hud_item_icon(ui, f.use), Rect(bg.x + bg.w - 27.6f - 20, bg.y + 27.31491f - 20, 40, 40),
              rgba(g, g, g, a), true);
    }
    // ---- control hint 3: put away / take out (R) ----
    if (f.hint3.visible) {
        float hx = W - (f.useEnabled ? 3.0f : 30.0f), hy = f.useEnabled ? 61.0f : 3.0f;
        hint_panel(ui, out, label_key(ui.tr(f.hint3.key.c_str()), shown_button(f.hint3)), hx, hy, 1, 1, 33, 0.33333334f, 1);
    }
    // ---- stuck in mine help (ReturnToSurface) ----
    if (f.rescue)
        hint_panel(ui, out, label_key(ui.tr("HUD request rescue input"), hud_button_for_action(ACT_RETURN)), W - 6, H - 43.2f, 1, 0, 33, 0.6431373f, 1);
    // ---- lift remaining depth ----
    if (f.liftRemaining != 0) {
        std::vector<FmtArg> a; a.push_back(fmt_num("depth", f.liftRemaining));
        hint_panel(ui, out, label_key(ui.fmt("HUD lift remaining depth", a), HB_NONE), 5, H - 4, 0, 0, 32, 0.6431373f, 1);
    }

    // ---- drill fuel bar (dig item = drill) ----
    if (f.dig.valid && f.dig.type == 2) {
        float cap0 = (float)(f.drillFuelCapLevel0 > 0 ? f.drillFuelCapLevel0 : 1);
        float wCap = f.drillFuelCap * 30.0f / cap0, wFuel = f.drillFuel * 30.0f / cap0;
        Rect back(109.48f, 61.05493f, 8 + wCap, 18.010574f);
        ui.draw_sprite(out, minor, back, rgba(0, 0, 0, 0.41960785f), 8.0f, -1);
        if (wFuel > 0.01f) {
            Rect fo(back.x + 4, back.y + 4, wFuel, back.h - 8);
            ui.draw_sprite(out, fill, fo, rgba(0.22614178f, 0.333f, 0.037276108f, 1), 4.0f, -1);
            ui.draw_sprite(out, fill, Rect(fo.x + 1, fo.y + 1, std::max(0.0f, fo.w - 2), fo.h - 2),
                           rgba(0.37476036f, 0.553f, 0.05941323f, 0.92941177f), 5.08f, -1);
        }
        tiled_x(ui, out, ui.assets.find_sprite("GUI bar notch"), Rect(back.x + 3.5f, back.y + back.h * 0.5f - 3.46f,
                back.w - 7, 7.23f), rgba(0.9150943f, 0.9150943f, 0.9150943f, 0.8235294f), 3.22f);
    }
    // ---- hammer health (dig item = hammer): 3 cells, green while i < health ----
    if (f.dig.valid && f.dig.type == 18) {   // ITEM_HAMMER
        Rect back(135.09f - 25.608673f, 70.06f - 10.802029f, 51.217346f, 21.604057f);
        ui.draw_sprite(out, minor, back, rgba(0, 0, 0, 0.48235294f), 8.0f, -1);
        const float cx[3] = {4.6f, 19.425f, 34.4f};
        for (int i = 0; i < 3; i++) {
            Rect c(back.x + cx[i], back.y + 5.2356f, 11.575726f, 11.1328335f);
            ui.draw_sprite(out, fill, c, rgba(0.26415092f, 0.26415092f, 0.26415092f, 1), 4.0f, -1);
            if (i < f.hammerHealth)
                ui.draw_sprite(out, fill, Rect(c.x + 1, c.y + 1, c.w - 2, c.h - 2),
                               rgba(0.06787233f, 0.638f, 0.115382925f, 0.92941177f), 5.08f, -1);
        }
    }
}

} // namespace mdd_ui
