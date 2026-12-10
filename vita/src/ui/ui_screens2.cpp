// Card L2f: splash, loading fade, TutorialCleanupScreen, LunarNewYearIntroPopup, PopupStatistics (see ui_screens2.h).
// Layouts follow splash.unity / world.unity / Resources/ui/{tutorial_cleanup,lunar_new_year_intro,popup_statistics}.prefab
// (RectTransforms converted to the y-down canvas like ui_hud.cpp); behaviour follows the C# line by line.
#include "ui_screens2.h"
#include "ui.h"
#include <algorithm>
#include <math.h>
#include <stdio.h>

namespace mdd_ui {

namespace {

uint32_t rgba(float r, float g, float b, float a) {
    auto c = [](float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return (uint32_t)(v * 255.0f + 0.5f); };
    return (c(a) << 24) | (c(r) << 16) | (c(g) << 8) | c(b);
}
uint32_t mul_a(uint32_t c, float a) {
    float base = ((c >> 24) & 255) / 255.0f * a;
    base = base < 0 ? 0 : base > 1 ? 1 : base;
    return (c & 0x00ffffffu) | ((uint32_t)(base * 255.0f + 0.5f) << 24);
}
float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// FW: Unity AnimationCurve segment (cubic Hermite between two keys; slopes per second)
float hermite(float t, float t0, float v0, float m0, float t1, float v1, float m1) {
    float dt = t1 - t0, s = (t - t0) / dt, s2 = s * s, s3 = s2 * s;
    return (2 * s3 - 3 * s2 + 1) * v0 + (s3 - 2 * s2 + s) * dt * m0 + (-2 * s3 + 3 * s2) * v1 + (s3 - s2) * dt * m1;
}
struct Key { float t, v, in, out; };
// Clamped evaluation (WrapMode.Once / ClampForever) of a key list.
float eval_keys(const Key* k, int n, float t) {
    if (t <= k[0].t) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int i = 0;
    while (i + 1 < n && t > k[i + 1].t) i++;
    return hermite(t, k[i].t, k[i].v, k[i].out, k[i + 1].t, k[i + 1].v, k[i + 1].in);
}

float text_h(const Ui& ui, const std::string& s, float size, float maxW) {
    TextStyle st; st.size = size; st.maxWidth = maxW;
    TextLayout L; layout_text(ui.fonts, s, st, &L);
    return L.height;
}
float text_w(const Ui& ui, const std::string& s, float size) {
    TextStyle st; st.size = size; st.wrap = false;
    TextLayout L; layout_text(ui.fonts, s, st, &L);
    return L.width;
}
void text(Ui& ui, DrawList& out, const std::string& s, const Rect& box, float size, uint32_t col, int align, int valign) {
    TextPart t;
    t.text = s; t.style.size = size; t.style.color = col; t.style.align = align; t.style.wrap = false;
    t.valign = valign;
    ui.draw_text(out, t, box, -1);
}
// Image without slicing, optional preserveAspect (the gamepad/splash sprites carry borders meant for other uses).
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

// LoadingScreen / splash FadeBlackOverlay colour (0.0943, 0.0886, 0.0886).
const float FADE_R = 0.09433961f, FADE_G = 0.088554636f, FADE_B = 0.088554636f;
const uint32_t COL_LIGHT = 0xffefefef;   // TMP 0.936
const uint32_t COL_BUTTON_TEXT = 0xffe2e2e2;   // 0.8868

// Spinner rect (RectTransform anchored at the canvas centre, pivot (0.5, 0.34765)); (ax, ay) y up.
Rect pivot_rect(float cx, float cy, float ax, float ay, float w, float h, float px, float py) {
    float x = cx + ax - px * w, top = cy - ay - (1 - py) * h;
    return Rect(x, top, w, h);
}

// loading_spinner_spin.anim (m_LoopTime 1, 2.3333 s), Euler z keys
float spin_angle(float t) {
    static const Key k[] = {{0, -291.4022f, 0, 0}, {0.33333334f, -381.55942f, -252.07501f, -252.07498f},
                            {0.6666667f, -459.45218f, 0, 0}, {1, -433.19437f, 141.79222f, 141.79222f},
                            {2, -291.4022f, 0, 0}, {2.3333333f, -291.4022f, 0, 0}};
    return eval_keys(k, 6, fmodf(t, 2.3333333f));
}
// GAME: H7 a LoadingSpinner image: rect by its RectTransform, turned by the clip about the pivot (cx+ax, cy-ay)
void spinner(Ui& ui, DrawList& out, float cx, float cy, float ay, float size, uint32_t tint, float t) {
    const size_t n = out.quads.size();
    plain(ui, out, ui.assets.find_sprite("loading spinner"), pivot_rect(cx, cy, 0, ay, size, size, 0.5f, 0.34765f), tint, true);
    if (out.quads.size() > n) out.rotate_last(spin_angle(t), cx * ui.cs.pxPerUnit, (cy - ay) * ui.cs.pxPerUnit);
}

}  // namespace

// ======================= LoadingScreen =======================
void LoadingFade::update(float dt, bool sessionReady) {
    if (!sessionReady) return;   // GameController.Session == null
    float num = dt > 0.1f ? 0.1f : dt;
    load_ -= num / 0.2f;
    if (load_ < 0) load_ = 0;
    if (dest_ < fade_) {
        fade_ -= num / 0.5f;
        if (fade_ < dest_) fade_ = dest_;
    } else if (dest_ > fade_) {
        fade_ += num / 0.5f;
        if (fade_ > dest_) fade_ = dest_;
    }
    spinT_ += dt;
}
float LoadingFade::under_alpha() const {
    float num = clamp01(fade_) * 0.66f, a = 1 - num;
    return 1 - a * a;
}
bool LoadingFade::under_active() const { return clamp01(fade_) * 0.66f >= 0.003921569f; }
float LoadingFade::over_alpha() const { float a = 1 - clamp01(load_); return 1 - a * a; }
bool LoadingFade::over_active() const { return clamp01(load_) >= 0.003921569f; }
float LoadingFade::spinner_alpha() const { float a = over_alpha(); return a * a; }
float LoadingFade::spinner_angle() const { return spin_angle(spinT_); }
void LoadingFade::draw_under(Ui& ui, DrawList& out) const {
    if (!under_active()) return;
    const float W = ui.cs.unitsW, H = ui.cs.unitsH;
    ui.draw_rect(out, Rect(-2, -2, W + 4, H + 4), rgba(FADE_R, FADE_G, FADE_B, under_alpha()), -1);
    // LoadingSpinnerUnderUI: 80 x 80 at (0, -47.34), grey 0.604, alpha untouched by the code
    spinner(ui, out, W * 0.5f, H * 0.5f, -47.34f, 80, rgba(0.6037736f, 0.6037736f, 0.6037736f, 1), spinT_);
}
void LoadingFade::draw_over(Ui& ui, DrawList& out) const {
    if (!over_active()) return;
    const float W = ui.cs.unitsW, H = ui.cs.unitsH;
    ui.draw_rect(out, Rect(-2, -2, W + 4, H + 4), rgba(FADE_R, FADE_G, FADE_B, over_alpha()), -1);
    if (load_ >= 0.003921569f)   // LoadingSpinnerOverlay 50 x 50, (0.305, 0.292, 0.292)
        spinner(ui, out, W * 0.5f, H * 0.5f, -47.34f, 50, rgba(0.305f, 0.29229167f, 0.29229167f, spinner_alpha()), spinT_);
}

// ======================= Splash =======================
void Splash::start(const std::string& version) {
    started_ = true; loaded_ = false; phase_ = LOADING; t_ = 0; frames_ = 0; fadeFrames_ = 0; version_ = version;
}

void Splash::update(uint32_t pressed, float dt) {
    if (!started_ || phase_ == DONE) return;
    t_ += dt > 0.1f ? 0.1f : dt;
    frames_++;
    if (phase_ == LOADING && loaded_) phase_ = READY;   // _sceneLoad.progress >= 0.9: spinner off, prompt on
    if (phase_ == READY) {
        if (pressed & BTN_START) { phase_ = ACCEPTED; fadeFrames_ = 0; }   // UI.BeginGame
        return;
    }
    if (phase_ == ACCEPTED) {
        // allowSceneActivation: progress 0.9 -> 1 and the 30-frame average starts to climb; the world scene
        // replaces the splash one frame later (its LoadingScreen starts black).
        if (++fadeFrames_ >= 2) phase_ = DONE;
    }
}

float Splash::fade_alpha() const {
    if (phase_ != ACCEPTED) return 0;
    float num = 0.9f + 0.1f * std::min(fadeFrames_, 30) / 30.0f;   // ring-buffer average of 1.0s replacing 0.9s
    return (num - 0.9f) / 0.100000024f;
}

void Splash::draw(Ui& ui, DrawList& out) const {
    if (!started_) return;
    const float W = ui.cs.unitsW, H = ui.cs.unitsH;
    // CanvasScaler: ScaleWithScreenSize, ref 1024x768, match height (splash.unity:1741) -> canvas height is always 768
    // units. 583.9867 is only the stale serialized editor rect (zoomed the scene ~1.3x); switch_title_zoom = old look.
    static int oldZoom = -1;
    if (oldZoom < 0) { FILE* zf = fopen("ux0:data/MinerDigDeepVita/switch_title_zoom", "rb"); oldZoom = zf ? 1 : 0; if (zf) fclose(zf); }
    const float k = H / (oldZoom ? 583.9867f : 768.0f);
    const float cx = W * 0.5f, cy = H * 0.5f;
    const Rect full(0, 0, W, H);
    const float t = t_;
    // Background (white tinted, +4) and Back (stretch, scale 1.02 x 1.01 -> 1 over 1.4667 s, splash_intro)
    ui.draw_rect(out, Rect(-2 * k, -2 * k, W + 4 * k, H + 4 * k), rgba(0.09447313f, 0.09912336f, 0.103773594f, 1), -1);
    {
        static const Key bx[] = {{0, 1.02f, 0, 0}, {1.4666667f, 1, 0, 0}};
        static const Key by[] = {{0, 1.01f, 0, 0}, {1.4666667f, 1, 0, 0}};
        float sx = eval_keys(bx, 2, t), sy = eval_keys(by, 2, t);
        plain(ui, out, ui.assets.find_sprite("mdd background"), Rect(cx - W * sx * 0.5f, cy - H * sy * 0.5f, W * sx, H * sy),
              0xffffffff, false);
    }
    // character (preserveAspect in the full rect, 29 down), gems (preserveAspect), vignette (alpha 0.686)
    // These two sprites are tight-trimmed in the pack (2028x1340 / 1248x870 of an untrimmed 2048x1448): Unity fits the
    // untrimmed rect (preserveAspect) and draws the trimmed part at its offset (sprite offset = pivot shift: trimmed centre = untrimmed centre - offset, y up).
    auto trimmed = [&](const char* nm, Rect r, float offx, float offy, float pivx) {
        int sid = ui.assets.find_sprite(nm);
        if (sid < 0 || sid >= (int)ui.assets.sprites.size()) return;
        const UiSprite& sp = ui.assets.sprites[sid];
        if (sp.w >= 2048) { offx = offy = 0; }   // untrimmed variant
        float sc = std::min(r.w / 2048.0f, r.h / 1448.0f);
        // preserveAspect shrinks around the RectTransform pivot: gems pivot x 0 (left), character x 1 (right)
        float rcx = r.x + (r.w - 2048.0f * sc) * pivx + 1024.0f * sc - offx * sc, rcy = r.y + r.h * 0.5f + offy * sc;
        plain(ui, out, sid, Rect(rcx - sp.w * sc * 0.5f, rcy - sp.h * sc * 0.5f, sp.w * sc, sp.h * sc), 0xffffffff, false);
    };
    trimmed("mdd character", Rect(0, 29 * k, W, H), -10.038015f, 54.03808f, 1.0f);
    trimmed("mdd gems", full, 400.0381f, 289.03806f, 0.0f);
    plain(ui, out, ui.assets.find_sprite("vignette"), full, rgba(1, 1, 1, 0.6862745f), false);
    {   // title image: centre (-138.81, y), 643.4 x 348.1, preserveAspect; y 228.6 -> 149, scale 1.15 -> 1, alpha 0 -> 1
        static const Key ty[] = {{0, 228.6f, 0, 0}, {1.4666667f, 149, -6.369756e-06f, 0}};
        static const Key sx[] = {{0, 1.15f, 0, -0.26116368f}, {1.4666667f, 1, 0, 0}};
        static const Key sy[] = {{0, 1.15f, 0, -0.26376966f}, {1.4666667f, 1, 0, 0}};
        static const Key ta[] = {{0, 0, 0, 0}, {1.2666667f, 1, 0, 0}};
        // Title scale factor around its centre.
        const float kTitleFit = 1.0f;  // original size
        float y = eval_keys(ty, 2, t), w = 643.4f * k * kTitleFit * eval_keys(sx, 2, t), h = 348.1f * k * kTitleFit * eval_keys(sy, 2, t);
        plain(ui, out, ui.assets.find_sprite("splash title"), Rect(cx - 138.81f * k - w * 0.5f, cy - y * k - h * 0.5f, w, h),
              rgba(1, 1, 1, eval_keys(ta, 2, t)), true);
    }
    const uint32_t foot = rgba(0.8962264f, 0.8962264f, 0.8962264f, 1);
    text(ui, out, "Copyright \xc2\xa9 James Ribaux 2020", Rect(12 * k, H - (12 + 25.2f) * k, 334.3f * k, 25.2f * k), 14 * k,
         foot, ALIGN_LEFT, 2);
    {
        std::vector<FmtArg> a; a.push_back(fmt_str("version", version_));
        text(ui, out, ui.fmt("version label", a), Rect(W - (12 + 425.5f) * k, H - (12 + 25.2f) * k, 425.5f * k, 25.2f * k),
             14 * k, foot, ALIGN_RIGHT, 2);
    }
    if (phase_ == READY) {   // accept start panel: "Press [START] to begin." (HorizontalLayoutGroup, spacing 10)
        std::string l = ui.tr("splash press to begin left"), r = ui.tr("splash press to begin right");
        float lw = text_w(ui, l, 22 * k), rw = text_w(ui, r, 22 * k), icon = 40 * k, pad = 10 * k, sp = 10 * k;
        float pw = pad * 2 + lw + sp + icon + sp + rw, ph = 70 * k;
        Rect p(cx - pw * 0.5f, cy + 71.48f * k - ph * 0.5f, pw, ph);
        ui.draw_sprite(out, ui.assets.find_sprite("GUI minor panel"), p, rgba(1, 1, 1, 0.392f), 3.5f, -1);
        const uint32_t tc = rgba(0.9056604f, 0.9056604f, 0.9056604f, 1);
        float x = p.x + pad;
        text(ui, out, l, Rect(x, p.y, lw + 1, ph), 22 * k, tc, ALIGN_LEFT, 1);
        x += lw + sp;
        Rect ir(x, p.cy() - icon * 0.5f, icon, icon);
        plain(ui, out, ui.assets.find_sprite("GUI gamepad button"), ir, 0xffffffff, true);   // Vita START
        text(ui, out, "START", Rect(ir.x - 4 * k, ir.y, ir.w + 8 * k, ir.h), 8 * k, rgba(0.1226f, 0.1226f, 0.1226f, 1),
             ALIGN_CENTER, 1);
        x += icon + sp;
        text(ui, out, r, Rect(x, p.y, rw + 1, ph), 22 * k, tc, ALIGN_LEFT, 1);
    }
    if (phase_ == LOADING)   // FadeBlackOverlay/LoadingSpinner (_loadingSpinner): 120 x 120 at (0, -92.5), grey 0.604
        spinner(ui, out, cx, cy, -92.5f * k, 120 * k, rgba(0.6037736f, 0.6037736f, 0.6037736f, 1), t_);
    if (phase_ == ACCEPTED)
        ui.draw_rect(out, Rect(-2, -2, W + 4, H + 4), rgba(FADE_R, FADE_G, FADE_B, fade_alpha()), -1);
}

// ======================= shared builders =======================
namespace {

Widget image(const Ui& ui, const Rect& r, const char* sprite, uint32_t tint, float mul) {
    Widget w;
    w.kind = WK_IMAGE; w.r = r; w.sprite = ui.assets.find_sprite(sprite); w.tint = tint; w.ppuMul = mul;
    return w;
}
Widget label(const Rect& r, const std::string& s, float size, uint32_t col, int align, int valign) {
    Widget w = make_label(r, s, size, col, align, valign);
    return w;
}
// "continue button" of the dialogs: GUI button (8 px inset top/bottom), "Continue" text and the confirm key icon
// (Vita Cross for the PC "Enter"). Not selectable: the screens SetSelected(null) and take Cross as OnSubmit.
// FW: an invisible touch-only control over a drawn button; a finger does OnSubmit, the pad look and focus are unchanged
void add_continue_button(Ui& ui, Screen* s, float cx, float cy, float w, float alpha) {
    Rect b(cx - w * 0.5f, cy - 20, w, 40);
    s->add(image(ui, Rect(b.x, b.y + 4, b.w, b.h - 8), "GUI button", mul_a(0xffffffff, alpha), 8.0f));
    Rect icon(b.x + b.w - 20.4f - 12.905f, b.y + 4, 25.81f, 32);
    s->add(image(ui, icon, "GUI gamepad south", mul_a(0xffffffff, alpha), 1.0f));
    s->add(label(Rect(b.x + 6, b.y, icon.x - 4 - (b.x + 6), b.h), ui.tr("popup continue/accept button"), 14,
                 mul_a(COL_BUTTON_TEXT, alpha), ALIGN_RIGHT, 1));
    Widget finger;   // GAME: H9h (the original button is not interactable: keyboard / pad only)
    finger.r = b;
    finger.tapCmd = TAP_SUBMIT;
    s->add(finger);
}

// tutorial_cleanup.prefab / lunar_new_year_intro.prefab: Panel at the bottom centre (centre 125.4 up), inner panel
// with the moley head and the speech, continue button at 76.75 from the bottom. Panel height = preferred.
void build_moley_dialog(Ui& ui, Screen* s, const std::string& speech, float minPanelH, float buttonAlpha) {
    const float W = ui.cs.unitsW, H = ui.cs.unitsH;
    const float pw = 386.7f, innerW = pw - 27, textW = innerW - 64.19f;
    float th = text_h(ui, speech, 14, textW);
    float innerH = std::max(minPanelH - 60.60856f, th + 12), ph = innerH + 60.60856f;
    float pcy = std::max(H - 125.4f, ph * 0.5f + 4);
    Rect p(W * 0.5f - pw * 0.5f, pcy - ph * 0.5f, pw, ph);
    s->add(image(ui, p, "GUI panel", 0xffffffff, 8.0f));
    Rect in(W * 0.5f - 0.15f - innerW * 0.5f, pcy - 21.85f - innerH * 0.5f, innerW, innerH);
    s->add(image(ui, in, "GUI minor panel", rgba(1, 1, 1, 0.392f), 8.0f));
    Widget head = image(ui, Rect(in.x + 26.3f - 19.444f, in.cy() - 21.111f, 38.88889f, 42.222225f), "", 0, 1);
    head.sprite = -1;
    head.icon = ui.assets.find_sprite("moley head");
    head.iconR = Rect(0, 0, 38.88889f, 42.222225f);
    head.iconTint = rgba(0.965f, 0.965f, 0.965f, 1);
    s->add(head);
    s->add(label(Rect(in.x + 57.975f, in.y, textW, innerH), speech, 14, COL_LIGHT, ALIGN_LEFT, 1));
    add_continue_button(ui, s, W * 0.5f, std::max(H - 76.75f, p.y + p.h - 24), 114.15f, buttonAlpha);
    s->focus = -1;   // SetSelected(null)
}

float dist(float ax, float ay, float bx, float by) { return sqrtf((ax - bx) * (ax - bx) + (ay - by) * (ay - by)); }
float smoothstep01(float t) { t = clamp01(t); return -2 * t * t * t + 3 * t * t; }   // Mathf.SmoothStep(0, 1, t)

// ======================= TutorialCleanupScreen =======================
class TutorialCleanupScreen : public Screen {
public:
    explicit TutorialCleanupScreen(const TutorialCleanupHost& h) : Screen("TutorialCleanupScreen"), h_(h) {}
    void build(Ui& ui) override {
        build_moley_dialog(ui, this, ui.tr(second_ ? "tutorial clear rocks 2" : "tutorial clear rocks 1"), 157.7f,
                           buttonAlpha_);
    }
    void on_submit(Ui& ui) override {
        buttonAlpha_ = 0.1f;
        if (!started_) {
            started_ = true;
            second_ = true;   // routine(): runs to its first yield inside StartCoroutine
            if (h_.create_tutorial_light) h_.create_tutorial_light();
            if (h_.camera_override) h_.camera_override(true, 7.5f, 722.0f);
            st_ = CAM_TO_STONES;
            run(ui);
        }
        ui.rebuild(this);
    }
    void on_exit(Ui& ui) override { skip(ui); }   // OnInputExit -> Skip
    void tick(Ui& ui, float dt) {
        if (!started_ || skipped_ || st_ == FINISHED) return;
        now_ += dt;
        run(ui);
    }
    bool skipped() const { return skipped_; }
private:
    enum State { IDLE, CAM_TO_STONES, WAIT_A, WAIT_B, CAM_BACK, WAIT_C, FINISHED };
    void skip(Ui& ui) {
        skipped_ = true;
        if (h_.camera_override) h_.camera_override(false, 0, 0);
        if (h_.clear_tutorial_light) h_.clear_tutorial_light();
        if (h_.clear_tutorial_stones) h_.clear_tutorial_stones();
        ui.open_game();
    }
    void cam(float* x, float* y) { *x = *y = 0; if (h_.camera_position) h_.camera_position(x, y); }
    // The coroutine from its current point to the next yield.
    void run(Ui& ui) {
        for (;;) {
            float cx, cy;
            switch (st_) {
            case CAM_TO_STONES:
                cam(&cx, &cy);
                if (dist(cx, cy, 7.5f, 722.0f) > 2.0f) return;   // yield return null
                st_ = WAIT_A; until_ = now_ + 0.5f; return;       // WaitForSeconds(0.5)
            case WAIT_A:
                if (now_ < until_) return;
                if (h_.clear_tutorial_stones) h_.clear_tutorial_stones();
                st_ = WAIT_B; until_ = now_ + 1.5f; return;
            case WAIT_B:
                if (now_ < until_) return;
                if (h_.camera_override) h_.camera_override(false, 0, 0);
                start_ = now_;
                if (h_.start_tutorial_light_shrink) h_.start_tutorial_light_shrink();
                st_ = CAM_BACK;
                continue;
            case CAM_BACK: {
                float px = 0, py = 0;
                cam(&cx, &cy);
                if (h_.character_position) h_.character_position(&px, &py);
                if (dist(cx, cy, px, py) > 2.0f) {
                    float num2 = smoothstep01((now_ - start_) / 2.0f);
                    if (h_.tutorial_light) h_.tutorial_light(num2 * 3.0f, clamp01(1.0f - num2));
                    return;
                }
                if (h_.clear_tutorial_light) h_.clear_tutorial_light();
                st_ = WAIT_C; until_ = now_ + 0.2f; return;
            }
            case WAIT_C:
                if (now_ < until_) return;
                st_ = FINISHED;
                ui.open_game();
                return;
            default: return;
            }
        }
    }
    TutorialCleanupHost h_;
    bool started_ = false, skipped_ = false, second_ = false;
    float buttonAlpha_ = 1.0f, now_ = 0, until_ = 0, start_ = 0;
    State st_ = IDLE;
};

// ======================= LunarNewYearIntroPopup =======================
class LunarNewYearIntroPopup : public Screen {
public:
    LunarNewYearIntroPopup() : Screen("LunarNewYearIntroPopup") {}
    void build(Ui& ui) override { build_moley_dialog(ui, this, ui.tr("Lunar new year shop keeper speech"), 222.5f, 1.0f); }
    void on_submit(Ui& ui) override { ui.open_game(); }
    void on_exit(Ui& ui) override { ui.open_game(); }
};

// ======================= PopupStatistics =======================
class PopupStatistics : public Screen {
public:
    explicit PopupStatistics(const UiStatistics& s) : Screen("PopupStatistics"), s_(s) {}
    bool is_overlay() const override { return true; }
    void build(Ui& ui) override {
        std::string labels, values;
        statistics_columns(ui, s_, &labels, &values);
        // Panel 400 x 300 centred; title 17 at the top; scroll view (GUI sub panel) inset 8, 17.07 up, 90.13 shorter
        Rect p((ui.cs.unitsW - 400) * 0.5f, (ui.cs.unitsH - 300) * 0.5f, 400, 300);
        if (p.y < 2) p.y = 2;
        add(image(ui, p, "GUI panel", 0xffffffff, 8.0f));
        float tth = text_h(ui, ui.tr("UI statistics title"), 17, 345.5f);
        add(label(Rect(p.x + 27.25f, p.y + 6.24197f, 345.5f, tth), ui.tr("UI statistics title"), 17, COL_LIGHT, ALIGN_CENTER, 0));
        Rect sv(p.x + 8, p.y + (300 - 209.87f) * 0.5f - 17.07f, 384, 209.87f);
        add(image(ui, sv, "GUI sub panel", 0xffffffff, 8.0f));
        ScrollRegion sr;
        sr.view = Rect(sv.x, sv.y, sv.w - 20, sv.h);   // Scrollbar Vertical takes 20 on the right
        sr.free = true;                                  // right stick / L R (UIScrollViewInput)
        float lh = text_h(ui, labels, 14, 150), vh = text_h(ui, values, 14, 150);
        float ch = std::max(lh, vh) + 4;
        sr.contentH = ch;
        scrolls.push_back(sr);
        // Content: HorizontalLayoutGroup spacing 6, upper centre: labels (right aligned) | values (left aligned)
        Widget l = label(Rect(30.5f, 0, 150, ch), labels, 14, COL_LIGHT, ALIGN_RIGHT, 0);
        l.scroll = 0; add(l);
        Widget v = label(Rect(186.5f, 0, 150, ch), values, 14, COL_LIGHT, ALIGN_LEFT, 0);
        v.scroll = 0; add(v);
        if (ch > sr.view.h) {   // scrollbar handle (GUI sub panel look, 0.783 grey)
            float hh = std::max(20.0f, sr.view.h * sr.view.h / ch);
            add(image(ui, Rect(sv.x + sv.w - 20, sv.y, 20, hh), "GUI sub panel", rgba(0.783f, 0.783f, 0.783f, 1), 8.0f));
        }
        add_continue_button(ui, this, p.cx(), p.y + p.h - 32.3f, 146.25f, 1.0f);
        focus = -1;   // SetSelected(null) (and again on every selection change)
    }
    void on_selection(Ui& ui, int) override { ui.set_focus(this, -1, false); }
    void on_submit(Ui& ui) override { ui.close_overlay(this); }
    void on_exit(Ui& ui) override { ui.close_overlay(this); }
private:
    UiStatistics s_;
};

LoadingFade g_loading;
Splash g_splash;

}  // namespace

LoadingFade& ui_loading() { return g_loading; }
Splash& ui_splash() { return g_splash; }

Screen* make_tutorial_cleanup_screen(const TutorialCleanupHost& host) { return new TutorialCleanupScreen(host); }
void ui_open_tutorial_cleanup(const TutorialCleanupHost& host) { ui_instance().open(make_tutorial_cleanup_screen(host)); }
bool ui_tutorial_cleanup_tick(float dt) {
    Ui& ui = ui_instance();
    Screen* s = ui.screen.get();
    if (!s || s->name() != "TutorialCleanupScreen") return false;
    static_cast<TutorialCleanupScreen*>(s)->tick(ui, dt);   // the name is unique to the class (no RTTI on the Vita)
    return true;
}

Screen* make_lunar_new_year_intro_popup() { return new LunarNewYearIntroPopup(); }
bool lunar_new_year_intro_gate(bool featureOn, const std::function<bool()>& getAndSet) {
    if (!featureOn) return false;   // PendingFeatures.LunarNewYear2021
    return getAndSet ? !getAndSet() : false;
}
void ui_open_lunar_new_year_intro() { ui_instance().open(make_lunar_new_year_intro_popup()); }

void statistics_columns(const Ui& ui, const UiStatistics& s, std::string* labels, std::string* values) {
    std::string i = ui.tr("UI statistics label play time") + "\n";
    i += ui.tr("UI statistics label game mode") + "\n";
    i += ui.tr("UI statistics label money earned") + "\n\n";
    i += ui.tr("UI statistics label resources sold") + "\n";
    std::string v, dur;
    if (fetch_time_duration(ui.str, s.totalPlayTimeTicks, &dur)) v += dur;
    v += "\n";
    const char* mode = s.mineType == MINE_CHALLENGING ? "game mode name challenging"
                     : s.mineType == MINE_PEACEFUL ? "game mode name peaceful" : "game mode name classic";   // Original, Xmas2020
    v += ui.tr(mode) + "\n";
    v += fetch_money(s.totalMoneyEarned) + "\n\n";
    v += "\n";
    for (size_t r = 0; r < s.resourceSoldCounts.size(); r++) {
        int count = s.resourceSoldCounts[r];
        if (count <= 0) continue;
        std::string nm = r < ui.assets.resources.size() ? ui.tr(ui.assets.resources[r].name.c_str()) : std::string();
        i += nm + "\n";
        v += fetch_count(count) + "\n";
    }
    *labels = i;
    *values = v;
}
Screen* make_popup_statistics(const UiStatistics& s) { return new PopupStatistics(s); }
void ui_show_statistics(const UiStatistics& s) { ui_instance().push_overlay(make_popup_statistics(s)); }

// GL entry points: canvas DrawLists drawn by ui_gl.cpp's backend.
void ui_draw_loading_under() {
    if (!g_loading.under_active()) return;
    static DrawList dl; dl.clear();
    g_loading.draw_under(ui_instance(), dl);
    ui_draw_list(dl);
}
void ui_draw_loading_over() {
    if (!g_loading.over_active()) return;
    static DrawList dl; dl.clear();
    g_loading.draw_over(ui_instance(), dl);
    ui_draw_list(dl);
}
void ui_draw_splash() {
    static DrawList dl; dl.clear();
    g_splash.draw(ui_instance(), dl);
    ui_draw_list(dl);
}

} // namespace mdd_ui
