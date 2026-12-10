// Retained-mode UI core: widgets, screens (the original's VCs), ScreenStack, overlays (popups), focus navigation,
// and a draw list of screen-space quads that a backend (ui_gl.cpp) renders. No GL here: host-testable.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include "ui_layout.h"
#include "ui_text.h"
#include "ui_model.h"

namespace mdd_ui {

// ---------- pack data ----------
struct UiSprite { std::string name; int atlas, x, y, w, h; float ppu; float border[4]; };
struct ItemPresentation { int type, level; int icon; std::string name, desc; };
struct ResourcePresentation { int icon; std::string name; };
struct UiAssets {
    std::vector<UiSprite> sprites;
    std::vector<std::string> atlasFiles;   // sprite atlases (atlas_N.png)
    std::vector<int> atlasW, atlasH;
    std::vector<ItemPresentation> items;
    std::vector<ResourcePresentation> resources;  // by Resources value
    std::string legal;
    int find_sprite(const std::string& name) const;
    const ItemPresentation* find_item(int type, int level) const;   // ItemPresentationList.Find
    bool load(const std::string& packDir, std::string* err);        // sprites.json + ui.json + ui_legal.txt
};

// ---------- draw list ----------
enum { TEX_WHITE = -1, TEX_FONT_BASE = 1000 };   // tex >= TEX_FONT_BASE: font atlas (tex - base), SDF
struct DrawQuad {
    int tex;                       // sprite atlas index, TEX_WHITE, or TEX_FONT_BASE + font
    float x0, y0, x1, y1;          // screen px, y down
    float u0, v0, u1, v1;          // 0..1, v down (PNG row order)
    uint32_t color;                // 0xAARRGGBB
    int clip;                      // index into DrawList::clips or -1
};
// FW: UI quad rotation about a screen-px point, degrees counterclockwise (Unity Image z rotation)
struct DrawRot { int quad; float deg, px, py; };
struct DrawList {
    std::vector<DrawQuad> quads;
    std::vector<Rect> clips;       // screen px
    std::vector<DrawRot> rots;     // sorted by quad index
    void clear() { quads.clear(); clips.clear(); rots.clear(); }
    void rotate_last(float deg, float px, float py) {
        if (quads.empty() || deg == 0) return;
        DrawRot r = {(int)quads.size() - 1, deg, px, py};
        rots.push_back(r);
    }
};
// FW: corner of a quad turned by a DrawRot (screen y down)
void rotate_point(const DrawRot& r, float* x, float* y);
// FW: CanvasGroup alpha over the quads added since `from`
void fade_quads(DrawList& out, size_t from, float alpha);

// ---------- widgets ----------
enum WidgetKind { WK_IMAGE, WK_LABEL, WK_BUTTON, WK_SLIDER, WK_TOGGLE };
// FW: what a finger tap on a non-selectable control does (the pad button it stands for; MORE arms the next item tap)
enum TapCmd { TAP_NONE = 0, TAP_SUBMIT, TAP_EXIT, TAP_MORE };
const uint32_t TAP_TINT = 0xff8a8a8a, TAP_ARMED_TINT = 0xff2f9a3f;   // dim, so white glyphs and text stay readable
struct TextPart {
    std::string text;
    TextStyle style;
    Rect r;              // relative to the widget rect origin
    int valign = 1;      // 0 top, 1 middle, 2 bottom
};
struct Widget {
    WidgetKind kind = WK_IMAGE;
    Rect r;                          // canvas units (inside a scroll region: content coordinates)
    int sprite = -1;                 // background (sliced when the sprite has a border)
    Rect bgR;                        // relative background rect; w = 0 = the whole widget
    float ppuMul = 1.0f;             // Image.pixelsPerUnitMultiplier
    uint32_t tint = 0xffffffff;
    int icon = -1;
    Rect iconR;                      // relative; icon keeps its aspect inside
    uint32_t iconTint = 0xffffffff;
    float iconRot = 0;               // degrees counterclockwise about the icon centre
    std::vector<TextPart> texts;
    bool selectable = false, interactable = true, visible = true;
    int action = 0, arg = 0;         // screen-defined
    float value = 0, vmin = 0, vmax = 1;
    bool whole = false, on = false;
    int scroll = -1;                 // scroll region index or -1
    int tapCmd = TAP_NONE;           // FW: touch-only control; the pad never focuses it
    bool selectSound = false;        // GAME: H9b the prefab carries SelectionAudio (shop items only)
    // FW: drawn scaled about its centre (RectTransform.localScale); r, the touch target and the outline stay unscaled
    float scale = 1.0f;
    bool focusTint = true;           // FW: false = Button selectedColor white (focus does not darken the background)
    bool flatOnPad = false;          // FW: H9e UIButtonController: background hidden once the pad is used (touch target kept)
    uint32_t fill = 0;               // FW: solid rect under the sprite (Image without a sprite); 0 = none
};
// free = scrolled by the right stick / L,R (UIScrollViewInput) rather than by following the selection.
struct ScrollRegion { Rect view; float contentH = 0, offset = 0; bool free = false; };

class Ui;

// One VC of the original. Screens rebuild their widgets in build(); handlers receive widget indexes.
class Screen {
public:
    explicit Screen(const char* name) : name_(name) {}
    virtual ~Screen() {}
    const std::string& name() const { return name_; }
    virtual void build(Ui& ui) = 0;
    virtual void on_click(Ui&, int /*widget*/) {}
    virtual void on_selection(Ui&, int /*widget*/) {}
    virtual void on_value(Ui&, int /*widget*/) {}
    virtual void on_exit(Ui&) {}          // VC.OnInputExit (Circle)
    virtual void on_more_info(Ui&) {}     // VC.OnMoreInformation (Triangle)
    virtual void on_submit(Ui&) {}        // VC.OnSubmit (Cross with nothing selected)
    virtual void on_tick(Ui&, float /*dt*/) {}                    // per-frame animation
    virtual bool click_waits_for_fade(int /*widget*/) const { return false; }   // handler checks IsInputBlocked
    virtual bool is_overlay() const { return false; }
    virtual bool on_raw_input(Ui&, uint32_t /*rawPressed*/) { return false; }  // L2l: true = consumed (press-to-bind)

    virtual bool touch_back_outside() const { return is_overlay(); }  // L2n: tap on empty space = on_exit
    // FW: a popup can keep taps on its own panel from counting as "outside" (canvas units)
    virtual bool touch_is_outside(float /*ux*/, float /*uy*/) const { return true; }
    virtual void on_touch_mode(Ui&) {}   // FW: the last input changed between finger and pad
    bool moreArmed = false;              // FW: TAP_MORE was tapped: the next item tap is on_more_info
    // FW: H9e UISelectionOutline: Lerp factor per 0.016 s fixed step towards the focus; 0 = the screen has no outline
    float outlineSpeed = 0;
    virtual Rect outline_rect(int i) const;   // target in screen canvas units (default: the widget + 3 each side)
    Rect outline;                        // current (gliding) outline, valid when outlineOn
    bool outlineOn = false;
    float outlineAcc = 0;

    std::vector<Widget> w;
    std::vector<ScrollRegion> scrolls;
    int focus = -1;
    int add(const Widget& x) { w.push_back(x); return (int)w.size() - 1; }
    int first_selectable() const;         // FindFirstEnabledSelectable
    Rect screen_rect(int i) const;        // widget rect with scroll applied
protected:
    std::string name_;
};

// ScreenStack.cs, 1:1.
class ScreenStack {
public:
    int count() const { return (int)s_.size(); }
    void open(const std::string& name, int* movement);
    const std::string& peek() const { return s_.back(); }
private:
    std::vector<std::string> s_;
};

struct UiInput {
    uint32_t down = 0, pressed = 0;   // BTN_* of vita/src/input.h
    uint32_t rawPressed = 0;           // L2l: raw Vita buttons newly held (press-to-bind)
    float lx = 0, ly = 0, ry = 0;      // sticks, y down positive
    bool touch = false;                // L2n: front touch finger down (PC menus only)
    float tx = 0, ty = 0;              // L2n: touch position in screen px (960x544)
};

class Ui {
public:
    UiModel* model = 0;
    std::string packDir;
    UiAssets assets;
    FontSet fonts;
    Strings str;
    CanvasScale cs;
    float dpi = VITA_DPI;
    ScreenStack stack;
    int lastMovement = 0;
    std::unique_ptr<Screen> screen;                    // null = GameScreen (no menu, the game runs)
    std::vector<std::unique_ptr<Screen> > overlays;    // popups over the screen

    bool init_assets(const std::string& packDir, const char* locale, std::string* err);
    void set_screen_size(float w, float h) { screenW_ = w; screenH_ = h; relayout(); }
    void relayout();

    // VC base operations
    void open(Screen* s);                 // OpenAsync: applied after the current handler returns
    void open_game();                     // OpenAsync(new GameScreen())
    void push_overlay(Screen* s);
    void close_overlay(Screen* s);
    void confirm(const std::string& text, std::function<void()> yes, std::function<void()> no = std::function<void()>());
    void information(const std::string& text, std::function<void()> onClose = std::function<void()>());
    void rebuild(Screen* s);              // rebuild widgets keeping focus index when possible
    bool active() const { return screen || !overlays.empty() || pending_; }
    Screen* top() { return !overlays.empty() ? overlays.back().get() : screen.get(); }
    void set_focus(Screen* s, int i, bool notify = true);

    void update(const UiInput& in, float dt);
    // GAME: H7 ViewControllerManager: 0.2 s CanvasGroup fade-in of a new screen/popup with input blocked, then a
    // 0.2 s debounce on OnSubmit. Off = instant menus (ui_init turns it on).
    bool transitions = false;
    void tick(float dt);                  // advances the fades; also call on frames without a menu
    bool input_blocked() const { return rootFading_ || ovFading_; }
    // GAME: H9b false = the original's menu sounds; true = also click on every button/back and tick on every menu
    bool clickSounds = false;
    bool touch_mode() const { return touchMode_; }   // FW: the last menu input was the finger
    float root_alpha() const { return rootFading_ ? rootA_ : 1.0f; }
    void game_started();                  // GameController: OpenAsync(GameScreen) at session start
    // L2n: front touch. Tap = focus + click/toggle (or a control's TapCmd), press/drag on a slider sets it, drag in a scroll region scrolls,
    // tap on empty space = on_exit when the screen allows it. Never used for gameplay.
    int touch_hit(Screen* s, float px, float py) const;   // widget index under a screen px point, or -1
    void touch_arm(bool fingerDown) { touchDown_ = fingerDown; touchIgnore_ = fingerDown; }  // menu closed: eat a held finger
    void draw(DrawList& out);

    std::string tr(const char* key) const { return str.get(key); }
    std::string fmt(const char* key, const std::vector<FmtArg>& a) const { return smart_format(str.get(key), a); }
    // draw helpers (canvas units -> px)
    void draw_sprite(DrawList& out, int sprite, const Rect& r, uint32_t tint, float ppuMul, int clip);
    void draw_text(DrawList& out, const TextPart& t, const Rect& box, int clip);
    void draw_rect(DrawList& out, const Rect& r, uint32_t color, int clip);

private:
    void apply_pending();
    void touch_update(Screen* s, const UiInput& in);
    void touch_slider(Screen* s, int i, float px);
    void tap_command(Screen* s, int cmd);
    void arm_more(Screen* s, bool on);
    void set_touch_mode(bool on);
    void selection_sound(const Screen* s, int i);
    bool touchMode_ = false;
    bool padSeen_ = false;           // FW: the pad was used since the last finger touch
    bool touchDown_ = false, touchIgnore_ = false, touchDrag_ = false;
    float touchX0_ = 0, touchY0_ = 0, touchLastY_ = 0;
    int touchWidget_ = -1, touchRegion_ = -1;
    Screen* touchScreen_ = 0;
    void nav(Screen* s, NavDir d);
    void activate(Screen* s);
    void slide(Screen* s, int dir);
    void draw_screen(DrawList& out, Screen* s);
    void glide_outline(Screen* s, float dt);
    float screenW_ = 960, screenH_ = 544;
    std::unique_ptr<Screen> pendingScreen_;
    bool pending_ = false;                 // a pending open (null screen = game)
    double clock_ = 0, lastSubmit_ = -1;
    float rootA_ = 1, ovA_ = 1;
    bool rootFading_ = false, ovFading_ = false;
    const Screen* ovFadeScreen_ = 0;
    void start_root_fade();
    std::vector<Screen*> closeOverlays_;
    float repeat_ = 0;
    uint32_t heldDir_ = 0;
};

// Builders shared by the screens.
Widget make_label(const Rect& r, const std::string& text, float size, uint32_t color, int align, int valign = 1);
Widget make_button(const Ui& ui, const Rect& r, const std::string& text, int action, int iconSprite = -1);
// GAME: H9c ShopScreen PurchasePriceNotMet {0.8868, 0.3472, 0.3989} (ToHtmlStringRGB E25966)
const uint32_t COL_TEXT = 0xff262626, COL_WHITE = 0xffffffff, COL_PRICE_NOT_MET = 0xffe25966;
// FW: H9e UISelectionOutline colour at time t (s): Lerp(ColourA, ColourB, cos(t / 0.5) * 0.5 + 0.5)
uint32_t outline_colour(double t);

} // namespace mdd_ui
