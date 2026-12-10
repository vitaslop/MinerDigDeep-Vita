// Menu screens and popups, ported from decomp/MainAssembly (PauseScreen, OptionsScreen, ControlsScreen, InfoScreen,
// ShopScreen, InventoryScreen, Granite/SelectSaveScreen, Granite/NewMineScreen, EndGameScreen, PopupConfirmation,
// PopupInformation(Args), Granite/HelpPopup). Behaviour follows the C#; layouts follow the ui/*.prefab sizes loosely
// (canvas units; the Vita canvas is 670 x 380 units).
#include "ui_screens.h"
#include "ui_hud.h"
#include "ui_core.h"
#include "../input.h"   // L2l bindings
#include <algorithm>
#include <map>
#include <math.h>
#include <stdio.h>

namespace mdd_ui {

namespace {

const uint32_t COL_TITLE = 0xffefefef, COL_LIGHT = 0xffefefef, COL_TEXT_DARK = 0xff262626, COL_HINT = 0xffffffff, COL_CURRENT_SAVE = 0xff1667cc;
// GAME: H9d InventoryScreen ItemEquippedColour {0.087, 0.406, 0.802} (was a guessed green)
const uint32_t COL_EQUIPPED = 0xff1667cc;
// GAME: H9e back buttons of the prefabs: "GUI icon back" at the left, flat under the pad on the outline screens
Widget back_button(const Ui& ui, const Rect& r, int action, bool flat) {
    Widget b = make_button(ui, r, ui.tr("UI back button"), action, ui.assets.find_sprite("GUI icon back"));
    b.flatOnPad = flat;
    return b;
}

Rect centred(const Ui& ui, float w, float h) {
    w = std::min(w, ui.cs.unitsW - 8);
    h = std::min(h, ui.cs.unitsH - 8);
    return Rect((ui.cs.unitsW - w) * 0.5f, (ui.cs.unitsH - h) * 0.5f, w, h);
}

int add_panel(Ui& ui, Screen* s, const Rect& r, const char* sprite = "GUI panel", float mul = 8.0f) {
    Widget w;
    w.kind = WK_IMAGE;
    w.r = r;
    w.sprite = ui.assets.find_sprite(sprite);
    w.ppuMul = mul;
    return s->add(w);
}

float text_height(const Ui& ui, const std::string& t, float size, float width) {
    TextStyle st;
    st.size = size;
    st.maxWidth = width;
    TextLayout L;
    layout_text(ui.fonts, t, st, &L);
    return L.height;
}

// TMP auto size: the largest size in [lo, hi] (0.5 steps) whose single line fits `width`
float fit_size(const Ui& ui, const std::string& t, float hi, float lo, float width) {
    for (float sz = hi; sz > lo; sz -= 0.5f) {
        TextStyle st;
        st.size = sz;
        st.wrap = false;
        TextLayout L;
        layout_text(ui.fonts, t, st, &L);
        if (L.width <= width) return sz;
    }
    return lo;
}

// Input hints row (the prefabs' "UI input control" + verb label): gamepad face sprite + text.
struct Hint { const char* sprite; std::string text; };
int add_hints(Ui& ui, Screen* s, float y, const std::vector<Hint>& hs) {
    float x = 8, first = -1;
    for (size_t i = 0; i < hs.size(); i++) {
        if (hs[i].text.empty()) continue;
        Widget ic;
        ic.r = Rect(x, y, 18, 18);
        ic.sprite = ui.assets.find_sprite(hs[i].sprite);
        int idx = s->add(ic);
        if (first < 0) first = (float)idx;
        TextStyle st;
        st.size = 12;
        TextLayout L;
        layout_text(ui.fonts, hs[i].text, st, &L);
        s->add(make_label(Rect(x + 21, y - 2, L.width + 4, 22), hs[i].text, 12, COL_HINT, ALIGN_LEFT));
        x += 21 + L.width + 18;
    }
    return (int)first;
}
float hint_y(const Ui& ui) { return ui.cs.unitsH - 24; }
// FW: turn a hint (icon widget `icon` + its label) into a visible button a finger can press; widget indices unchanged
void tappable_hint(const Ui& ui, Screen* s, int icon, int cmd) {
    Widget& b = s->w[icon];
    const Widget& l = s->w[icon + 1];
    b.icon = b.sprite;
    b.iconR = Rect(5, 5, 18, 18);
    b.sprite = ui.assets.find_sprite("GUI button");
    b.ppuMul = 4.0f;
    b.tint = TAP_TINT;
    b.r = Rect(b.r.x - 5, b.r.y - 5, l.r.x + l.r.w - b.r.x + 10, 28);
    b.tapCmd = cmd;
}

// FW: input glyph (UIInputControlDisplay): gamepad sprite, turned for stick directions, localized label on it
TextPart glyph_label(const Ui& ui, int button, const Rect& icon) {
    TextPart t;
    const char* key = hud_button_label_key(button);
    if (!key) return t;
    t.text = ui.tr(key);
    // GAME: H6 fit inside the drawn key box (about 0.85 of the icon): three CJK characters ran over the neighbours
    t.style.size = hud_button_label_size(ui, button, t.text, icon.w * 0.85f);
    t.style.color = 0xff1f1f1f;
    t.style.align = ALIGN_CENTER;
    t.style.wrap = false;
    t.r = Rect(icon.x - 8, icon.y, icon.w + 16, icon.h);
    return t;
}
void set_glyph(const Ui& ui, Widget& w, int button, const Rect& icon) {   // FW: glyph as a widget's icon
    w.icon = ui.assets.find_sprite(hud_button_sprite(button));
    w.iconR = icon;
    w.iconRot = hud_button_rotation(button);
    if (hud_button_label_key(button)) w.texts.push_back(glyph_label(ui, button, icon));
}

std::string item_name_key(const Ui& ui, const UiItem& it, const std::string** desc = 0) {
    if (it.type == IT_RESOURCE) {
        if (it.resource >= 0 && it.resource < (int)ui.assets.resources.size()) return ui.assets.resources[it.resource].name;
        return std::string();
    }
    int level = ui.model->uses_level(it.type) ? it.level : ui.model->uses_variation(it.type) ? it.variation : 0;
    const ItemPresentation* p = ui.assets.find_item(it.type, level);
    if (desc) *desc = p ? &p->desc : 0;
    return p ? p->name : std::string();
}
int item_icon(const Ui& ui, const UiItem& it) {
    if (it.type == IT_RESOURCE)
        return it.resource >= 0 && it.resource < (int)ui.assets.resources.size() ? ui.assets.resources[it.resource].icon : -1;
    int level = ui.model->uses_level(it.type) ? it.level : ui.model->uses_variation(it.type) ? it.variation : 0;
    const ItemPresentation* p = ui.assets.find_item(it.type, level);
    return p ? p->icon : -1;
}
std::string item_title(const Ui& ui, const UiItem& it) {
    std::string k = item_name_key(ui, it);
    if (k.empty()) {  // ShopScreen: "Missing presentation: {type} level:{level}"
        char b[64];
        snprintf(b, sizeof b, "Missing presentation: %d level:%d", it.type, it.level);
        return b;
    }
    return ui.tr(k.c_str());
}

// ======================= popups =======================
class PopupConfirmation : public Screen {
public:
    PopupConfirmation(const std::string& t, std::function<void()> yes, std::function<void()> no)
        : Screen("PopupConfirmation"), text_(t), yes_(yes), no_(no) {}
    bool is_overlay() const override { return true; }
    // GAME: H9a a tap on the question itself is not "No" (w[0] is the panel)
    bool touch_is_outside(float ux, float uy) const override { return w.empty() || !w[0].r.contains(ux, uy); }
    void build(Ui& ui) override {
        float w = 380, th = text_height(ui, text_, 14, w - 40);
        Rect p = centred(ui, w, th + 80);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x + 20, p.y + 16, p.w - 40, th + 4), text_, 14, COL_LIGHT, ALIGN_CENTER));
        std::vector<Hint> h;
        Hint a = {"GUI gamepad south", ui.tr("popup confirmation accept input")};
        Hint b = {"GUI gamepad east", ui.tr("popup confirmation reject input")};
        h.push_back(a);
        h.push_back(b);
        const int first = (int)this->w.size();
        hints(ui, p, h);
        tappable_hint(ui, this, first, TAP_SUBMIT);   // GAME: H9a the prefab's Confirm / Cancel buttons
        tappable_hint(ui, this, first + 2, TAP_EXIT);
        const char* icons[2] = {"GUI yes", "GUI no"};
        answer_icons(ui, p, first, icons, 2);
        focus = -1;  // SetSelected(null): Cross is OnSubmit
    }
    // GAME: H9e popup_confirmation.prefab: Confirm / Cancel carry a "GUI yes" / "GUI no" image at their left.
    // Widens each tappable hint (icon at k, label at k + 1) to the left, then centres the row in the panel again.
    void answer_icons(Ui& ui, const Rect& p, int first, const char* const* icons, int n) {
        const float gap = 24;
        float shift = 0;
        for (int j = 0; j < n; j++) {
            Widget& b = w[first + 2 * j];
            Widget& l = w[first + 2 * j + 1];
            shift += gap;
            b.r.x += shift - gap; b.r.w += gap; b.iconR.x += gap;
            l.r.x += shift;
        }
        const float x0 = w[first].r.x, x1 = w[first + 2 * n - 2].r.x + w[first + 2 * n - 2].r.w;
        const float dx = p.x + (p.w - (x1 - x0)) * 0.5f - x0;
        for (int j = 0; j < 2 * n; j++) w[first + j].r.x += dx;
        for (int j = 0; j < n; j++) {
            const Widget& b = w[first + 2 * j];
            Widget im;
            im.icon = ui.assets.find_sprite(icons[j]);
            im.r = Rect(b.r.x + 3, b.r.y + 3, gap - 2, b.r.h - 6);
            im.iconR = Rect(0, 0, im.r.w, im.r.h);
            add(im);
        }
    }
    void hints(Ui& ui, const Rect& p, const std::vector<Hint>& h) {
        size_t first = w.size();
        add_hints(ui, this, p.y + p.h - 34, h);
        float maxx = 0;
        for (size_t i = first; i < w.size(); i++) maxx = std::max(maxx, w[i].r.x + w[i].r.w);
        float shift = p.x + (p.w - (maxx - 8)) * 0.5f - 8;  // centre the row in the panel
        for (size_t i = first; i < w.size(); i++) w[i].r.x += shift;
    }
    void on_submit(Ui& ui) override { std::function<void()> f = yes_; ui.close_overlay(this); if (f) f(); }
    void on_exit(Ui& ui) override { std::function<void()> f = no_; ui.close_overlay(this); if (f) f(); }
private:
    std::string text_;
    std::function<void()> yes_, no_;
};

class PopupInformation : public PopupConfirmation {
public:
    PopupInformation(const std::string& t, std::function<void()> close)
        : PopupConfirmation(t, close, close), t_(t) { name_ = "PopupInformation"; }
    void build(Ui& ui) override {
        float w = 400, th = text_height(ui, t_, 14, w - 40);
        Rect p = centred(ui, w, th + 80);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x + 20, p.y + 16, p.w - 40, th + 4), t_, 14, COL_LIGHT, ALIGN_CENTER));
        std::vector<Hint> h;
        Hint a = {"GUI gamepad south", ui.tr("popup continue/accept button")};
        h.push_back(a);
        const int first = (int)this->w.size();
        hints(ui, p, h);
        tappable_hint(ui, this, first, TAP_SUBMIT);
        focus = -1;
    }
    bool touch_is_outside(float, float) const override { return true; }   // only one answer: any tap continues
private:
    std::string t_;
};

// ======================= Pause =======================
class PauseScreen : public Screen {
public:
    PauseScreen() : Screen("PauseScreen") {}
    enum { RESUME = 1, CHANGE_SAVE, OPTIONS, INFO, EXIT, PLAY360 };
    void build(Ui& ui) override {
        // GAME: L1k6 6th row "360 version" (PC pause menu only, below Exit); panel grows 260 -> 304 to hold 6 x 44
        Rect p = centred(ui, 260, 304);  // pause.prefab Panel 260x260 (5 rows), buttons 227.49 x 40
        add_panel(ui, this, p);
        struct B { const char* key; const char* icon; int act; } bs[] = {
            {"UI pause resume", "GUI icons resume", RESUME}, {"UI pause select mine", "GUI icons storage", CHANGE_SAVE},
            {"UI pause options", "GUI icons settings", OPTIONS}, {"UI pause info", "GUI icons info", INFO},
            {"UI pause exit", "GUI icons exit", EXIT}, {nullptr, "GUI icons resume", PLAY360}};
        float y = p.y + (p.h - 6 * 44) * 0.5f;
        int first = -1;
        for (int i = 0; i < 6; i++) {
            int k = add(make_button(ui, Rect(p.x + (p.w - 227.49f) * 0.5f, y + i * 44, 227.49f, 40),
                                    bs[i].key ? ui.tr(bs[i].key) : std::string(port_text(PT_360_VERSION, ui.str.locale)), bs[i].act,
                                    ui.assets.find_sprite(bs[i].icon)));
            if (first < 0) first = k;
        }
        std::vector<Hint> h;
        Hint a = {"GUI gamepad south", ui.tr("UI button enter")};
        Hint b = {"GUI gamepad east", ui.tr("UI back button")};
        h.push_back(a);
        h.push_back(b);
        add_hints(ui, this, hint_y(ui), h);
        focus = first;   // SetSelected(FindFirstEnabledSelectable())
    }
    void on_click(Ui& ui, int i) override {
        switch (w[i].action) {
        case RESUME: ui.open_game(); break;
        case CHANGE_SAVE: ui.open(make_select_save_screen()); break;
        case OPTIONS: ui.open(make_options_screen()); break;
        case INFO: ui.open(make_info_screen()); break;
        case PLAY360: ui.model->req360 = true; break;   // main loop shows the confirm popup (same as Triangle)
        case EXIT: {
            UiModel* m = ui.model;
            ui.confirm(ui.tr("popup confirm exit"), [m]() { m->quit(); });
            break;
        }
        }
    }
    void on_exit(Ui& ui) override { ui.open_game(); }
    // GAME: H7 PauseScreen.TryToOpenVC: every button but Exit is ignored while IsInputBlocked
    bool click_waits_for_fade(int i) const override { return w[i].action != EXIT && w[i].action != PLAY360; }
};

// ======================= Options =======================
class OptionsScreen : public Screen {
public:
    // GAME: H9e options.prefab UISelectionOutline Speed 0.15
    OptionsScreen() : Screen("OptionsScreen") { outlineSpeed = 0.15f; }
    enum { MUSIC = 1, SOUND, DEADZONE, FLASHES, SCALE, CHANGE_CONTROLS, BACK };
    int deadzoneW = -1, hintToggle = -1, hintSlider = -1, hintButton = -1;
    float rowLeft = 0;
    // GAME: H9e the outline frames a whole slider/toggle row (label + control), like the prefab's row objects
    Rect outline_rect(int i) const override {
        Rect r = Screen::outline_rect(i);
        if (i >= 0 && i < (int)w.size() && (w[i].kind == WK_SLIDER || w[i].kind == WK_TOGGLE)) {
            float right = r.x + r.w;
            r.x = rowLeft - 3;
            r.w = right - r.x;
        }
        return r;
    }
    float deadzoneEdit = -1;   // slider value not stored yet (stored on Back), kept across a display-size relayout
    void build(Ui& ui) override {
        Rect p = centred(ui, 460, 340);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x, p.y + 10, p.w, 26), ui.tr("UI pause options"), 18, COL_TITLE, ALIGN_CENTER));
        float y = p.y + 44, lx = p.x + 24, lw = 190, cx = p.x + 224, cw = p.w - 248;
        rowLeft = lx;
        UiModel* m = ui.model;
        float mx = canvas_max_content_scale(960, 544, ui.dpi);
        struct Row { const char* key; WidgetKind k; int act; float v, vmin, vmax; bool whole; };
        // ScreenScale slider: value = (content - 1) / (max - 1) * maxValue (OptionsScreen.ViewPrepared)
        float scaleV = mx != 1.0f ? (m->content_scale() - 1.0f) / (mx - 1.0f) * 3.0f : 0.0f;
        Row rows[] = {
            {"UI options music volume", WK_SLIDER, MUSIC, m->music_volume() * 10.0f, 0, 10, true},
            {"UI options audio volume", WK_SLIDER, SOUND, m->sound_volume() * 10.0f, 0, 10, true},
            {"UI options stick input minimum", WK_SLIDER, DEADZONE, deadzoneEdit >= 0 ? deadzoneEdit : m->stick_deadzone(), 0, 1, false},
            {"UI options reduce shaking", WK_TOGGLE, FLASHES, 0, 0, 1, false},
            {"UI options display size", WK_SLIDER, SCALE, std::max(0.0f, std::min(3.0f, scaleV)), 0, 3, true},
        };
        int first = -1;
        for (int i = 0; i < 5; i++) {
            add(make_label(Rect(lx, y, lw, 30), ui.tr(rows[i].key), 14, COL_LIGHT, ALIGN_LEFT));
            Widget c;
            c.kind = rows[i].k;
            c.r = Rect(cx, y, cw, 30);
            c.selectable = true;
            c.action = rows[i].act;
            c.value = rows[i].v;
            c.vmin = rows[i].vmin;
            c.vmax = rows[i].vmax;
            c.whole = rows[i].whole;
            c.on = rows[i].act == FLASHES && m->reduce_flashes();
            int k = add(c);
            if (rows[i].act == DEADZONE) deadzoneW = k;
            if (first < 0) first = k;
            y += 38;
        }
        // "Display in a window" toggle is not shown: the Vita has no window mode.
        add(make_button(ui, Rect(p.x + (p.w - 227.49f) * 0.5f, y + 4, 227.49f, 36), ui.tr("UI options change controls"), CHANGE_CONTROLS));
        add(back_button(ui, Rect(p.x + (p.w - 227.49f) * 0.5f, y + 46, 227.49f, 36), BACK, true));
        // input labels: toggle / slider / button variants (OnChangeSelection)
        std::vector<Hint> h1(1), h2(1), h3(1);
        h1[0].sprite = "GUI gamepad south"; h1[0].text = ui.tr("UI options toggle input");
        h2[0].sprite = "GUI gamepad dpad right"; h2[0].text = ui.tr("UI options change slider input");
        h3[0].sprite = "GUI gamepad south"; h3[0].text = ui.tr("UI button enter");
        size_t a = w.size(); add_hints(ui, this, hint_y(ui), h1); hintToggle = (int)a;
        a = w.size(); add_hints(ui, this, hint_y(ui), h2); hintSlider = (int)a;
        a = w.size(); add_hints(ui, this, hint_y(ui), h3); hintButton = (int)a;
        focus = first;
    }
    void show_hint(int which) {
        int g[3] = {hintToggle, hintSlider, hintButton};
        for (int k = 0; k < 3; k++)
            if (g[k] >= 0) { w[g[k]].visible = k == which; w[g[k] + 1].visible = k == which; }
    }
    void on_selection(Ui&, int i) override {
        if (i < 0) return;
        show_hint(w[i].kind == WK_TOGGLE ? 0 : w[i].kind == WK_BUTTON ? 2 : 1);
    }
    void on_value(Ui& ui, int i) override {
        UiModel* m = ui.model;
        Widget& c = w[i];
        switch (c.action) {
        case MUSIC: m->set_music_volume(c.value / c.vmax); break;
        case SOUND: m->set_sound_volume(c.value / c.vmax); m->play_sound(SND_SOUND_TEST); break;
        case FLASHES: m->set_reduce_flashes(c.on); break;
        case SCALE: {
            float mx = canvas_max_content_scale(960, 544, ui.dpi);
            m->set_content_scale(1.0f + c.value / c.vmax * (mx - 1.0f));
            if (deadzoneW >= 0) deadzoneEdit = w[deadzoneW].value;
            ui.relayout();
            break;
        }
        default: break;   // deadzone is stored on Back (Inputs.SetDeadzoneMin)
        }
    }
    void on_click(Ui& ui, int i) override {
        if (w[i].action == CHANGE_CONTROLS) ui.open(make_change_controls_screen());  // L2l: PC rebinding screen
        else if (w[i].action == BACK) on_exit(ui);
    }
    void on_exit(Ui& ui) override {
        if (deadzoneW >= 0) ui.model->set_stick_deadzone(w[deadzoneW].value);
        ui.open(make_pause_screen());
    }
};

// ======================= Controls (display) =======================
class ControlsScreen : public Screen {
public:
    explicit ControlsScreen(ControlsBack b) : Screen("ControlsScreen"), back_(b) {}
    void build(Ui& ui) override {
        Rect p = centred(ui, 520, 330);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x, p.y + 10, p.w, 26), ui.tr("UI controls title"), 18, COL_TITLE, ALIGN_CENTER));
        // GAME: H6 the gamepad rows of controls.prefab in its order, each glyph showing the current binding
        // (the left stick always moves, so "move" keeps it).
        struct R { std::string name; int act, act2; } rows[] = {
            {ui.tr("UI controls move"), -1, -1},
            {ui.tr("UI controls jump"), ACT_JUMP, -1},
            {ui.tr("UI controls dig"), ACT_DIG, -1},
            {ui.tr("UI controls use selected item"), ACT_USE, -1},
            {ui.tr("UI controls change dig item"), ACT_SWAP_DIG, -1},
            {ui.tr("UI controls toggle item"), ACT_TOGGLE_ITEM, -1},
            {ui.tr("UI controls change item"), ACT_ITEM_NEXT, ACT_ITEM_PREV},
            {ui.tr("UI controls pause"), ACT_PAUSE, -1},
            {ui.tr("HUD request rescue input"), ACT_RETURN, -1},
            {ui.tr("HUD inventory input"), ACT_INVENTORY, -1},
        };
        float y = p.y + 40;
        for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
            const int acts[2] = {rows[i].act, rows[i].act2};
            for (int j = 0; j < 2; j++) {
                if (j == 1 && acts[1] < 0) break;
                const int b = acts[j] < 0 ? (int)HB_LSTICK : hud_button_for_action(acts[j]);
                Widget ic;
                ic.r = Rect(p.x + 60 + j * 48, y, 26, 26);
                set_glyph(ui, ic, b, Rect(0, 0, 26, 26));
                add(ic);
            }
            add(make_label(Rect(p.x + 170, y, p.w - 190, 26), rows[i].name, 14, COL_LIGHT, ALIGN_LEFT));
            y += 28;
        }
        std::vector<Hint> h(1);
        h[0].sprite = "GUI gamepad east";
        h[0].text = ui.tr("UI back button");
        tappable_hint(ui, this, add_hints(ui, this, hint_y(ui), h), TAP_EXIT);
        focus = -1;
    }
    void on_exit(Ui& ui) override {
        if (back_ == CONTROLS_BACK_OPTIONS) ui.open(make_options_screen());   // ChangeControlsScreen -> Options
        else ui.open(make_info_screen());                                       // ControlsScreen -> Info
    }
private:
    ControlsBack back_;
};


// ======================= Change controls (L2l, PC game rebinding) =======================
// ChangeControlsScreen: the original's 15 gameplay actions in its order, press-to-bind (select a row, press a Vita button
// or push a stick). The original gamepad map is the default. Duplicates are allowed like the C# (Unity's interactive
// rebind does not block them). Bindings are saved on every change to the PC options file (input.h bindings_set_path),
// never to the 360 options. The original resets with F5; here a button opens the same confirmation.
class ChangeControlsScreen : public Screen {
public:
    // GAME: H9e change_controls.prefab UISelectionOutline Speed 0.1
    ChangeControlsScreen() : Screen("ChangeControlsScreen") { outlineSpeed = 0.1f; }
    enum { RESET = 100, BACK = 101, PER_COLUMN = 8 };
    void build(Ui& ui) override {
        static const struct { int act; const char* key; } rows[ACT_COUNT] = {
            {ACT_UP, "UI change controls move up"}, {ACT_DOWN, "UI change controls move down"},
            {ACT_LEFT, "UI change controls move left"}, {ACT_RIGHT, "UI change controls move right"},
            {ACT_JUMP, "UI controls jump"}, {ACT_DIG, "UI controls dig"}, {ACT_USE, "UI controls use selected item"},
            {ACT_INTERACT, "UI change controls interact"}, {ACT_INVENTORY, "UI change controls open inventory"},
            {ACT_RETURN, "UI change controls request rescue"}, {ACT_SWAP_DIG, "UI controls change dig item"},
            {ACT_ITEM_NEXT, "UI change controls next item"}, {ACT_ITEM_PREV, "UI change controls previous item"},
            {ACT_TOGGLE_ITEM, "UI controls toggle item"}, {ACT_PAUSE, "UI controls pause"}};
        Rect p = centred(ui, 600, 312);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x, p.y + 8, p.w, 26), ui.tr("UI options change controls"), 18, COL_TITLE, ALIGN_CENTER));
        const float cw = (p.w - 48) * 0.5f;
        for (int n = 0; n < ACT_COUNT; n++) {
            const int act = rows[n].act;
            const bool waiting = capturing_ == act;
            float x = p.x + 18 + (n / PER_COLUMN) * (cw + 12), y = p.y + 38 + (n % PER_COLUMN) * 29;
            Widget b = make_button(ui, Rect(x, y, cw, 28), ui.tr(waiting ? "UI change controls waiting for input" : rows[n].key), act);
            const float room = waiting ? cw - 24 : cw - 58;
            if (!b.texts.empty()) {
                TextPart& t = b.texts[0];
                t.style.size = 12;
                t.style.align = waiting ? ALIGN_CENTER : ALIGN_LEFT;
                t.r = Rect(12, 0, room, 28);
                TextStyle st = t.style;
                TextLayout L;
                layout_text(ui.fonts, t.text, st, &L);
                if (L.width > room) t.style.size = 12 * room / L.width;
            }
            if (!waiting) set_glyph(ui, b, hud_button_for_action(act), Rect(cw - 36, 2, 24, 24));
            add(b);
        }
        float y = p.y + 38 + PER_COLUMN * 29 + 2;
        add(make_button(ui, Rect(p.x + p.w * 0.5f - 250, y, 300, 30), ui.tr("popup reset controls to default confirm"), RESET));
        add(back_button(ui, Rect(p.x + p.w * 0.5f + 70, y, 180, 30), BACK, true));
        std::vector<Hint> h(1);
        h[0].sprite = "GUI gamepad south";
        h[0].text = ui.tr("UI change controls change selected");
        add_hints(ui, this, hint_y(ui), h);
        focus = focus_ >= 0 && focus_ < (int)w.size() ? focus_ : first_selectable();
    }
    void rebuild(Ui& ui, int f) { focus_ = f; w.clear(); scrolls.clear(); build(ui); }
    void on_click(Ui& ui, int i) override {
        int a = w[i].action;
        if (a == BACK) { on_exit(ui); return; }
        if (a == RESET) {   // ViewControllerManager: ConfirmWithPopup -> Inputs.ResetToDefaults
            capturing_ = -1;
            rebuild(ui, i);
            Ui* u = &ui;
            ui.confirm(ui.tr("popup reset controls to default confirm"), [this, u, i]() {
                bindings_default(input_bindings());
                bindings_persist();
                rebuild(*u, i);
            });
            return;
        }
        capturing_ = a;
        rebuild(ui, i);
    }
    bool on_raw_input(Ui& ui, uint32_t raw) override {
        if (capturing_ < 0) return false;
        for (uint32_t bit = 1; bit; bit <<= 1) {
            if ((raw & bit) && bindings_valid_button(bit)) {
                input_bindings().pad[capturing_] = bit;
                bindings_persist();
                int f = focus;
                capturing_ = -1;
                rebuild(ui, f);
                break;
            }
        }
        return true;   // consumed: the press never reaches submit/cancel
    }
    void on_exit(Ui& ui) override {
        if (capturing_ >= 0) { capturing_ = -1; rebuild(ui, focus); return; }  // Back while waiting: cancel the capture
        bindings_persist();
        ui.open(make_options_screen());
    }
private:
    int capturing_ = -1, focus_ = -1;
};
// ======================= Info =======================
class InfoScreen : public Screen {
public:
    InfoScreen() : Screen("InfoScreen") {}
    enum { CONTROLS = 1, CREDITS, LEGAL, PRIVACY, BACK };
    int page = 0, savedFocus = -1;   // GAME: H9f info.prefab Text starts empty until a page is chosen
    void build(Ui& ui) override {
        Rect p = centred(ui, 600, 350);
        add_panel(ui, this, p);
        struct B { const char* key; int act; } bs[] = {
            {"UI controls title", CONTROLS}, {"UI credits title", CREDITS}, {"UI legal title", LEGAL},
            {"UI privacy policy title", PRIVACY}, {"UI back button", BACK}};
        int first = -1;
        for (int i = 0; i < 5; i++) {
            const Rect br(p.x + 16, p.y + 20 + i * 46, 150, 40);
            int k = add(bs[i].act == BACK ? back_button(ui, br, BACK, false) : make_button(ui, br, ui.tr(bs[i].key), bs[i].act));
            if (first < 0) first = k;
        }
        std::string t;
        if (page == CREDITS)
            t = "<size=130%><b>" + ui.tr("UI credits title") + "</b></size><size=30%>\r\n\r\n</size>James Ribaux\r\nWill Ribaux\r\nReeve Chow\r\nSarah Chow\r\n";
        else if (page == LEGAL)
            t = "<size=130%><b>" + ui.tr("UI legal title") + "</b></size><size=30%>\r\n\r\n</size>Copyright \xC2\xA9 James Ribaux 2020\r\n\r\n\r\n" + ui.assets.legal;
        else if (page == PRIVACY)
            t = ui.tr("Privacy policy text");
        ScrollRegion sr;
        sr.view = Rect(p.x + 186, p.y + 18, p.w - 204, p.h - 36);
        sr.free = true;
        Widget tx = make_label(Rect(0, 0, sr.view.w, 10), t, 12, COL_LIGHT, ALIGN_LEFT, 0);
        tx.r.h = text_height(ui, t, 12, sr.view.w) + 8;
        tx.texts[0].r.h = tx.r.h;
        sr.contentH = tx.r.h;
        scrolls.push_back(sr);
        tx.scroll = 0;
        add(tx);
        std::vector<Hint> h(2);
        h[0].sprite = "GUI gamepad south"; h[0].text = ui.tr("UI button enter");
        h[1].sprite = "GUI gamepad east"; h[1].text = ui.tr("UI back button");
        add_hints(ui, this, hint_y(ui), h);
        focus = savedFocus >= 0 ? savedFocus : first;
    }
    void on_click(Ui& ui, int i) override {
        int a = w[i].action;
        savedFocus = i;
        if (a == CONTROLS) { ui.open(make_controls_screen(CONTROLS_BACK_INFO)); return; }
        if (a == BACK) { on_exit(ui); return; }
        page = a;
        scrolls.clear();
        ui.rebuild(this);
        if (!scrolls.empty()) scrolls[0].offset = 0;
    }
    void on_exit(Ui& ui) override { ui.open(make_pause_screen()); }
};

// ======================= Shop =======================
class ShopScreen : public Screen {
public:
    // GAME: H9e shop_menu.prefab UISelectionOutline Speed 0.2
    ShopScreen() : Screen("ShopScreen") { outlineSpeed = 0.2f; }
    int selectedIndex = 0, factoryW = -1, factoryItem = -1;
    bool isSelectionShop = true;
    std::vector<UiShopItem> shopItems;
    std::vector<UiItem> playerItems;     // filtered like CreateShopItems
    std::vector<UiItem> sellItem;        // singleItem per player row (count 0 = not sellable)
    std::vector<int> shopW, playerW;
    int verbIcon = -1, verbText = -1;

    void build(Ui& ui) override {
        UiModel* m = ui.model;
        Rect p = centred(ui, 640, 360);
        add_panel(ui, this, p);
        // UpdatePlayerMoney (UIBinderShop)
        std::vector<FmtArg> a;
        a.push_back(fmt_str("player_money", fetch_money(m->money())));
        a.push_back(fmt_str("bag_space_x_of_total", fetch_x_of_total(m->bag_space_used(), m->bag_capacity())));
        a.push_back(fmt_str("light_fuel_percent", fetch_percent((int)floorf(m->light_fuel_per_capacity() * 100.0f))));
        add(make_label(Rect(p.x + 16, p.y + 8, 200, 22), ui.fmt("shop player money", a), 14, COL_LIGHT, ALIGN_LEFT));
        add(make_label(Rect(p.x + 220, p.y + 8, 200, 22), ui.fmt("shop player bag space", a), 14, COL_LIGHT, ALIGN_LEFT));
        add(make_label(Rect(p.x + 424, p.y + 8, 200, 22), ui.fmt("shop player light fuel", a), 14, COL_LIGHT, ALIGN_LEFT));
        float colW = (p.w - 48) * 0.5f;
        Rect lv(p.x + 16, p.y + 60, colW, p.h - 76), rv(p.x + 32 + colW, p.y + 60, colW, p.h - 76);
        add(make_label(Rect(lv.x, p.y + 34, colW, 22), ui.tr("UI shop seller items title"), 16, COL_TITLE, ALIGN_CENTER));
        add(make_label(Rect(rv.x, p.y + 34, colW, 22), ui.tr("UI shop player items title"), 16, COL_TITLE, ALIGN_CENTER));
        ScrollRegion sl, sp;
        sl.view = lv;
        sp.view = rv;
        scrolls.push_back(sl);
        scrolls.push_back(sp);

        int selection = -1, lastItemElement = -1;
        shopW.clear();
        playerW.clear();
        m->shop_items(shopItems);
        for (size_t n = 0; n < shopItems.size(); n++) {
            const UiShopItem& si = shopItems[n];
            Widget b = row(ui, card_rect((int)n), si.item, (int)n);
            std::string price;
            uint32_t pc = COL_LIGHT;
            if (si.item.type == IT_PARACHUTE) {
                price = ui.tr("shop purchase price one ox coin");
                if (1 > m->count_item_by_type(IT_LNY2021_COIN)) pc = COL_PRICE_NOT_MET;
            } else if (!si.priceResources.empty()) {
                price = si.value > m->money() ? "<color=#E25966>" + fetch_money(si.value) + "</color>" : fetch_money(si.value);
                for (size_t k = 0; k < si.priceResources.size(); k++) {
                    const UiPriceResource& pr = si.priceResources[k];
                    bool notMet = pr.count > m->count_unused_resources(pr.resource);
                    std::string nm = pr.resource < (int)ui.assets.resources.size() ? ui.tr(ui.assets.resources[pr.resource].name.c_str()) : "";
                    price += "\n" + std::string(notMet ? "<color=#E25966>" : "") + nm + " " + fetch_count(pr.count) + (notMet ? "</color>" : "");
                }
            } else {
                price = fetch_money(si.value);
                if (si.value > m->money()) pc = COL_PRICE_NOT_MET;
            }
            set_price(b, price, pc);
            if (!si.priceResources.empty()) {
                int mn = -1;
                for (size_t k = 0; k < si.priceResources.size(); k++) {
                    int v = m->count_unused_resources(si.priceResources[k].resource) / si.priceResources[k].count;
                    if (mn < 0 || v < mn) mn = v;
                }
                set_amount(b, fetch_count(mn < 0 ? 0 : mn));
            }
            b.scroll = 0;
            int k = add(b);
            shopW.push_back(k);
            if (isSelectionShop && selectedIndex == (int)n) selection = k;
            lastItemElement = k;
        }
        scrolls[0].contentH = ((shopItems.size() + kCols - 1) / kCols) * 86.0f;
        if (isSelectionShop && selection < 0 && lastItemElement >= 0) {
            selection = lastItemElement;
            selectedIndex = (int)shopItems.size() - 1;
        }
        std::vector<UiItem> all;
        m->items(all);
        playerItems.clear();
        sellItem.clear();
        int num = 0;
        for (size_t n = 0; n < all.size(); n++) {
            const UiItem& it = all[n];
            if (it.type == IT_RESOURCE || it.type == IT_DRILL_FUEL || it.type == IT_LIGHT_FUEL) continue;
            Widget b = row(ui, card_rect(num), it, num);
            if (m->is_blueprint(it.type)) set_amount(b, fetch_x_of_total(it.count, 5));
            else if (m->is_stack(it.type)) {
                if (it.type == IT_HAMMER) { int hc, hh; m->hammer_amount(it.count, &hc, &hh); set_amount(b, fetch_count(hc)); }
                else set_amount(b, fetch_count(it.count));
            }
            UiItem single = it;
            single.count = 0;
            // GAME: H9c ShopItemElementDrillFuel/Bag/LightFuel prefabs: a fill bar in place of the price
            const bool barCard = it.type == IT_DRILL_FUEL_CAPACITY || it.type == IT_BAG || it.type == IT_LIGHT;
            if (m->can_be_sold(it.type) && it.count > 0) {
                single.count = it.type == IT_HAMMER ? std::min(3, it.count) : 1;
                int v = 0;
                m->sell_money_value(it, &v);
                if (!barCard) set_price(b, fetch_money((long long)v * single.count), COL_LIGHT);
            }
            b.scroll = 1;
            b.arg = 1000 + num;
            int k = add(b);
            if (barCard) add_bar(ui, b.r, it.type);
            playerW.push_back(k);
            playerItems.push_back(it);
            sellItem.push_back(single);
            if (!isSelectionShop && selectedIndex == num) selection = k;
            lastItemElement = k;
            num++;
        }
        scrolls[1].contentH = ((num + kCols - 1) / kCols) * 86.0f;
        if (!isSelectionShop && selection < 0) {
            selection = lastItemElement;
            selectedIndex = num - 1;
        }
        // GAME: H9c RedeemResourceInfo ("The factory has:", hard-coded English in ShopScreen.cs); shown beside a
        // selected shop item that has price resources (the shipped shop never has any)
        {
            Widget f = make_label(Rect(0, 0, 157.5f, 54.59f), "", 11, COL_LIGHT, ALIGN_LEFT);
            f.sprite = ui.assets.find_sprite("GUI minor panel");
            f.ppuMul = 4.0f;
            if (!f.texts.empty()) { f.texts[0].r = Rect(8, 0, f.r.w - 16, f.r.h - 16); f.texts[0].style.wrap = false; f.texts[0].valign = 0; f.texts[0].r.y = 6; }
            f.visible = false;
            factoryW = add(f);
            factoryItem = -1;
        }
        std::vector<Hint> h(3);
        h[0].sprite = "GUI gamepad south"; h[0].text = ui.tr("UI shop purchase input");
        h[1].sprite = "GUI gamepad north"; h[1].text = ui.tr("UI more information input");
        h[2].sprite = "GUI gamepad east"; h[2].text = ui.tr("UI back button");
        size_t hv = w.size();
        add_hints(ui, this, hint_y(ui), h);
        verbIcon = (int)hv;
        verbText = (int)hv + 1;
        tappable_hint(ui, this, (int)hv + 2, TAP_MORE);   // GAME: H9a touch: "more info", then the item
        tappable_hint(ui, this, (int)hv + 4, TAP_EXIT);
        focus = selection >= 0 ? selection : first_selectable();
    }
    static const int kCols = 3;
    static Rect card_rect(int n) { return Rect((float)(n % kCols) * 96, (float)(n / kCols) * 86, 92, 82); }
    Widget row(Ui& ui, const Rect& r, const UiItem& it, int idx) {
        Widget b;
        b.kind = WK_BUTTON;
        b.r = r;
        b.sprite = ui.assets.find_sprite("GUI button panel");
        b.ppuMul = 6.0f;
        b.bgR = Rect(6, 0, r.w - 12, 48);
        b.selectable = true;
        b.selectSound = true;   // GAME: H9b shop_menu*.prefab SelectionAudio
        b.arg = idx;
        b.icon = item_icon(ui, it);
        b.iconR = Rect(12, 4, r.w - 24, 40);
        TextPart t;
        t.text = item_title(ui, it);
        t.style.size = 10.7f;
        t.style.color = COL_LIGHT;
        t.style.align = ALIGN_CENTER;
        t.style.wrap = false;
        t.r = Rect(0, 49, r.w, 15);
        b.texts.push_back(t);
        return b;
    }
    void set_price(Widget& b, const std::string& s, uint32_t c) {
        TextPart t;
        t.text = s;
        t.style.size = 11;
        t.style.color = c;
        t.style.align = ALIGN_CENTER;
        t.style.wrap = false;
        t.r = Rect(0, 64, b.r.w, 16);
        b.texts.push_back(t);
    }
    void set_amount(Widget& b, const std::string& s) {
        TextPart t;
        t.text = s;
        t.style.size = 12;
        t.style.color = COL_TEXT_DARK;   // prefab: 0.95 with an outline material; dark reads better on the light panel
        t.style.align = ALIGN_RIGHT;
        t.style.wrap = false;
        t.r = Rect(6, 30, b.r.w - 16, 16);
        t.valign = 2;
        b.texts.push_back(t);
    }
    // GAME: H9c UIShopDrillFuelBar / UIShopStorageBar / UIShopLightFuelBar: dark minor-panel bar, two fills (outer, inner)
    void add_bar(Ui& ui, const Rect& card, uint8_t type) {
        UiModel* m = ui.model;
        float frac = 0;
        uint32_t outer = 0, inner = 0;
        if (type == IT_DRILL_FUEL_CAPACITY) {
            frac = m->drill_fuel_capacity() > 0 ? (float)m->drill_fuel() / m->drill_fuel_capacity() : 0;
            outer = 0xd2273016; inner = 0xd2588507;
        } else if (type == IT_BAG) {
            frac = m->bag_capacity() > 0 ? (float)m->bag_space_used() / m->bag_capacity() : 0;
            outer = 0xff937b00; inner = 0xffd9b600;
        } else {
            frac = m->light_fuel_per_capacity();
            outer = 0xff0a4279; inner = 0xff127adf;
        }
        frac = std::max(0.0f, std::min(1.0f, frac));
        Widget bar;
        bar.kind = WK_IMAGE;
        bar.r = Rect(card.x + 3, card.y + 66, 86, 9.4f);
        bar.sprite = ui.assets.find_sprite("GUI minor panel");
        bar.tint = 0x6b000000;
        bar.ppuMul = 4.0f;
        bar.scroll = 1;
        add(bar);
        Widget f;
        f.kind = WK_IMAGE;
        f.scroll = 1;
        f.r = Rect(bar.r.x + 1, bar.r.y + 1, (bar.r.w - 2) * frac, bar.r.h - 2);
        f.fill = outer;
        if (f.r.w > 0) add(f);
        f.r = Rect(f.r.x + 1, f.r.y + 1, std::max(0.0f, f.r.w - 2), std::max(0.0f, f.r.h - 2));
        f.fill = inner;
        if (f.r.w > 0) add(f);
    }
    // RedeemResourceInfo position = the selected item's position (kept on it while the list scrolls)
    void place_factory() {
        if (factoryW < 0 || factoryItem < 0 || factoryItem >= (int)w.size()) return;
        const Rect it = screen_rect(factoryItem);
        Widget& f = w[factoryW];
        f.r.x = it.cx() - f.r.w * 0.5f;
        f.r.y = it.cy() + 38.65f;
    }
    void on_tick(Ui&, float) override { if (factoryW >= 0 && w[factoryW].visible) place_factory(); }
    int shop_index(int wi) const { for (size_t i = 0; i < shopW.size(); i++) if (shopW[i] == wi) return (int)i; return -1; }
    int player_index(int wi) const { for (size_t i = 0; i < playerW.size(); i++) if (playerW[i] == wi) return (int)i; return -1; }
    void on_selection(Ui& ui, int i) override {
        if (verbText < 0 || i < 0) return;
        int s = shop_index(i), pl = player_index(i);
        if (s >= 0) {
            selectedIndex = s;
            isSelectionShop = true;
            w[verbText].texts[0].text = ui.tr("UI shop purchase input");
            w[verbIcon].visible = w[verbText].visible = true;
            if (factoryW >= 0) {
                const UiShopItem& si = shopItems[s];
                std::string t = "The factory has:";
                for (size_t k = 0; k < si.priceResources.size(); k++) {
                    const UiPriceResource& pr = si.priceResources[k];
                    std::string nm = pr.resource < (int)ui.assets.resources.size() ? ui.tr(ui.assets.resources[pr.resource].name.c_str()) : "";
                    t += "\n" + nm + " " + fetch_count(ui.model->count_unused_resources(pr.resource));
                }
                w[factoryW].texts[0].text = t;
                w[factoryW].visible = !si.priceResources.empty();
                factoryItem = i;
                place_factory();
            }
        } else if (pl >= 0) {
            selectedIndex = pl;
            isSelectionShop = false;
            bool sellable = ui.model->can_be_sold(playerItems[pl].type);
            w[verbText].texts[0].text = ui.tr("UI shop sell input");
            w[verbIcon].visible = w[verbText].visible = sellable;
        }
    }
    void on_click(Ui& ui, int i) override {
        int s = shop_index(i), pl = player_index(i);
        if (s >= 0) purchase(ui, shopItems[s]);
        else if (pl >= 0 && sellItem[pl].count > 0) sell(ui, sellItem[pl]);
    }
    // ShopScreen.PurchaseItem
    void purchase(Ui& ui, const UiShopItem& si) {
        UiModel* m = ui.model;
        if (m->money() < si.value) return;
        for (size_t k = 0; k < si.priceResources.size(); k++)
            if (m->count_unused_resources(si.priceResources[k].resource) < si.priceResources[k].count) return;
        if ((si.item.type == IT_PARACHUTE && m->count_item_by_type(IT_LNY2021_COIN) == 0) ||
            m->bag_space_remaining() < m->item_space_used(si.item))
            return;
        if (si.item.type == IT_LIGHT_FUEL && m->light_fuel() >= m->light_fuel_capacity()) { m->play_sound(SND_CANCEL); return; }
        if (si.item.type == IT_DRILL_FUEL && m->drill_fuel() >= m->drill_fuel_capacity()) { m->play_sound(SND_CANCEL); return; }
        UiShopItem copy = si;
        m->shop_purchase(copy);
        m->play_sound(SND_PURCHASE);
        ui.rebuild(this);
        on_selection(ui, focus);
    }
    void sell(Ui& ui, const UiItem& item) {
        UiItem copy = item;
        ui.model->shop_sell(copy);
        ui.model->play_sound(SND_SELL_ITEM);
        ui.rebuild(this);
        on_selection(ui, focus);
    }
    void on_more_info(Ui& ui) override {
        int s = shop_index(focus), pl = player_index(focus);
        std::vector<FmtArg> a;
        if (s >= 0) {
            const UiShopItem& si = shopItems[s];
            const std::string* desc = 0;
            std::string nk = item_name_key(ui, si.item, &desc);
            a.push_back(fmt_str("item_name", ui.tr(nk.c_str())));
            a.push_back(fmt_str("item_description", desc ? ui.tr(desc->c_str()) : std::string()));
            a.push_back(fmt_str("price", fetch_money(si.value)));
            ui.information(ui.fmt("UI shop buy item more info", a));
        } else if (pl >= 0) {
            const UiItem& it = playerItems[pl];
            const std::string* desc = 0;
            std::string nk = item_name_key(ui, it, &desc);
            std::string sp;
            int v;
            if (ui.model->sell_money_value(it, &v)) sp = fetch_money(v);
            a.push_back(fmt_str("item_name", ui.tr(nk.c_str())));
            a.push_back(fmt_str("item_description", desc ? ui.tr(desc->c_str()) : std::string()));
            a.push_back(fmt_str("sell_price", sp));
            a.push_back(fmt_bool("has_price", !sp.empty()));
            ui.information(ui.fmt("UI shop sell item more info", a));
        }
    }
    void on_exit(Ui& ui) override { ui.open_game(); }
};

// ======================= Inventory =======================
class InventoryScreen : public Screen {
public:
    // GAME: H9e inventory.prefab UISelectionOutline Speed 0.1, sized to the cell
    InventoryScreen() : Screen("InventoryScreen") { outlineSpeed = 0.1f; }
    Rect outline_rect(int i) const override { return screen_rect(i); }
    // GAME: H9d UIInventoryViewInterface.Update: scale moves 0.15 per 0.2 s towards 1 (selected) or 0.85
    void on_tick(Ui&, float dt) override {
        const float step = dt * 0.15f / 0.2f;
        for (std::map<int, UiItem>::const_iterator c = cells.begin(); c != cells.end(); ++c) {
            if (c->first >= (int)w.size()) continue;
            float& sc = w[c->first].scale;
            const float t = c->first == focus ? 1.0f : 0.85f;
            sc = sc < t ? std::min(t, sc + step) : std::max(t, sc - step);
        }
    }
    std::map<int, UiItem> cells;   // widget index -> item
    int alreadyEquipped = -1, submitIcon = -1, submitText = -1;
    bool is_equipped(UiModel* m, const UiItem& id) {
        if (m->is_for_digging(id.type)) { uint8_t t; return m->current_dig_item(&t) && t == id.type; }
        if (m->is_usable(id.type)) { UiItem c; return m->current_item(&c) && c.same_id(id); }
        return false;
    }
    void build(Ui& ui) override {
        UiModel* m = ui.model;
        cells.clear();
        Rect p = centred(ui, 600, 330);
        add_panel(ui, this, p);
        ScrollRegion sr;
        sr.view = Rect(p.x + 14, p.y + 14, p.w - 28, p.h - 28);
        scrolls.push_back(sr);
        std::vector<UiItem> all;
        m->items(all);
        float y = 0;
        // GAME: H9d inventory.prefab item template 104 x 80 in a 0-spacing grid, drawn at scale 0.85 (1.0 when selected)
        const float cellW = 104, cellH = 80;
        int perRow = std::max(1, (int)(sr.view.w / cellW));
        const char* cats[4] = {"UI inventory category digging", "UI inventory category usable",
                               "UI inventory category resources", "UI inventory category other"};
        for (int c = 0; c < 4; c++) {
            std::vector<UiItem> sel;
            for (size_t i = 0; i < all.size(); i++) {
                const UiItem& it = all[i];
                bool in = c == 0 ? m->is_for_digging(it.type) : c == 1 ? m->is_usable(it.type) : c == 2 ? it.type == IT_RESOURCE
                        : (it.type != IT_RESOURCE && !m->is_for_digging(it.type) && !m->is_usable(it.type));
                if (in) sel.push_back(it);
            }
            if (sel.empty()) continue;   // Destroy(categoryPanel)
            Widget t = make_label(Rect(0, y, sr.view.w, 20), ui.tr(cats[c]), 14, COL_TITLE, ALIGN_LEFT);
            t.scroll = 0;
            add(t);
            y += 22;
            int col = 0;
            for (size_t i = 0; i < sel.size(); i++) {
                const UiItem& it = sel[i];
                if (it.type == IT_DRILL_FUEL || it.type == IT_LIGHT_FUEL) continue;
                Widget b;
                b.kind = WK_BUTTON;
                b.r = Rect(col * cellW, y, cellW, cellH);
                b.sprite = ui.assets.find_sprite("GUI button panel");
                b.ppuMul = 6.0f;
                b.selectable = true;
                b.scroll = 0;
                b.scale = 0.85f;
                b.focusTint = false;   // InventoryScreen.cs: the focused equipped cell keeps ItemEquippedColour
                b.icon = item_icon(ui, it);
                b.iconR = Rect(4, 4, 96, 50);   // ItemImage
                // prefab text is 0.95 white with the "LiberationSans SDF - Outline" material; the port has no text
                // outline, so dark text like the shop amounts (readable on the light button panel)
                TextPart amt;   // ItemAmount: top right
                amt.style.size = 14;
                amt.style.color = COL_TEXT_DARK;
                amt.style.align = ALIGN_RIGHT;
                amt.style.wrap = false;
                amt.r = Rect(4, 3.5f, 96, 17);
                if (it.type == IT_RESOURCE) amt.text = fetch_count(it.count);
                else if (m->is_blueprint(it.type)) amt.text = fetch_x_of_total(it.count, 5);
                else if (m->is_stack(it.type)) {
                    if (it.type == IT_HAMMER) { int hc, hh; m->hammer_amount(it.count, &hc, &hh); amt.text = fetch_count(hc); }
                    else amt.text = fetch_count(it.count);
                }
                if (!amt.text.empty()) b.texts.push_back(amt);
                TextPart nm;   // ItemText: name under the icon (auto size 10..14)
                nm.text = item_title(ui, it);
                nm.style.color = COL_TEXT_DARK;
                nm.style.align = ALIGN_CENTER;
                nm.style.wrap = false;
                nm.style.size = fit_size(ui, nm.text, 14, 10, 96);
                nm.r = Rect(4, 54, 96, 20);
                nm.valign = 2;
                b.texts.push_back(nm);
                if (it.type != IT_RESOURCE && is_equipped(m, it)) b.tint = COL_EQUIPPED;  // ItemEquippedColour
                cells[add(b)] = it;
                if (++col >= perRow) { col = 0; y += cellH; }
            }
            if (col) y += cellH;
            y += 4;
        }
        scrolls[0].contentH = y;
        std::vector<Hint> h(3);
        h[0].sprite = "GUI gamepad south"; h[0].text = ui.tr("UI inventory equip input");
        h[1].sprite = "GUI gamepad north"; h[1].text = ui.tr("UI more information input");
        h[2].sprite = "GUI gamepad east"; h[2].text = ui.tr("UI back button");
        size_t hv = w.size();
        add_hints(ui, this, hint_y(ui), h);
        submitIcon = (int)hv;
        submitText = (int)hv + 1;
        tappable_hint(ui, this, (int)hv + 2, TAP_MORE);   // GAME: H9h touch: "more info", then the item
        tappable_hint(ui, this, (int)hv + 4, TAP_EXIT);   // GAME: H9a inventory.prefab back button
        alreadyEquipped = add(make_label(Rect(p.x + p.w - 260, p.y + p.h + 2, 250, 18), ui.tr("UI inventory already equipped"), 12, COL_HINT, ALIGN_RIGHT));
        w[alreadyEquipped].visible = false;
        focus = first_selectable();
    }
    const UiItem* cell_item(int i) const {
        std::map<int, UiItem>::const_iterator it = cells.find(i);
        return it == cells.end() ? 0 : &it->second;
    }
    void on_selection(Ui& ui, int i) override {
        const UiItem* it = cell_item(i);
        if (!it) return;
        UiModel* m = ui.model;
        w[alreadyEquipped].visible = false;
        bool submit = false;
        if (it->type != IT_RESOURCE && (m->is_usable(it->type) || m->is_for_digging(it->type))) {
            if (is_equipped(m, *it)) w[alreadyEquipped].visible = true;
            else submit = true;
        }
        w[submitIcon].visible = w[submitText].visible = submit;
    }
    void on_click(Ui& ui, int i) override {
        const UiItem* it = cell_item(i);
        if (!it) return;
        UiModel* m = ui.model;
        if (it->type != IT_RESOURCE && (m->is_usable(it->type) || m->is_for_digging(it->type)) && !is_equipped(m, *it)) {
            UiItem sel = *it;
            m->select_item(sel);
            on_exit(ui);
        }
    }
    void on_more_info(Ui& ui) override {
        const UiItem* it = cell_item(focus);
        if (!it) return;
        std::vector<FmtArg> a;
        if (it->type == IT_RESOURCE) {
            a.push_back(fmt_str("resource_name", item_title(ui, *it)));
            a.push_back(fmt_str("value", fetch_money(ui.model->resource_value(it->resource))));
            ui.information(ui.fmt("UI inventory resource more info", a));
        } else {
            const std::string* desc = 0;
            std::string nk = item_name_key(ui, *it, &desc);
            a.push_back(fmt_str("item_name", ui.tr(nk.c_str())));
            a.push_back(fmt_str("item_description", desc ? ui.tr(desc->c_str()) : std::string()));
            ui.information(ui.fmt("UI inventory item more info", a));
        }
    }
    void on_exit(Ui& ui) override { ui.open_game(); }
};

// ======================= SelectSave =======================
class SelectSaveScreen : public Screen {
public:
    SelectSaveScreen() : Screen("SelectSaveScreen") {}
    std::vector<UiSaveDesc> saves;
    std::vector<int> saveW;   // widget per save
    int newW = -1, deleteHint = -1;
    bool hasLast = false;
    uint32_t lastSelected = 0;
    static const char* mode_key(int mt) {
        switch (mt) {
        case MINE_PEACEFUL: return "game mode name peaceful";
        case MINE_CHALLENGING: return "game mode name challenging";
        default: return "game mode name classic";   // Original, Xmas2020
        }
    }
    void build(Ui& ui) override {
        UiModel* m = ui.model;
        Rect p = centred(ui, 640, 360);
        add_panel(ui, this, p);
        float x0 = p.x + 16, cw = p.w - 32;
        float cols[5] = {0, 0.2f, 0.42f, 0.64f, 0.82f};
        const char* heads[5] = {0, "UI select mine column game mode", "UI select mine column last played date",
                                "UI select mine column play time total", "UI select mine column money earned total"};
        for (int c = 1; c < 5; c++)
            add(make_label(Rect(x0 + cols[c] * cw, p.y + 10, cw * 0.2f, 20), ui.tr(heads[c]), 11, COL_TITLE, ALIGN_LEFT));
        ScrollRegion sr;
        sr.view = Rect(x0, p.y + 34, cw, p.h - 50);
        scrolls.push_back(sr);
        m->saves(saves);
        saveW.clear();
        uint32_t cur = 0;
        bool hasCur = m->current_save(&cur);
        float y = 0;
        for (size_t i = 0; i < saves.size(); i++) {
            const UiSaveDesc& d = saves[i];
            bool flag = hasCur && cur == d.id;
            std::vector<FmtArg> a;
            a.push_back(fmt_num("mine_number", d.id));
            a.push_back(fmt_bool("is_being_played", flag));
            a.push_back(fmt_str("date", fetch_date(d.lastPlayedUtcTicks)));
            std::string dur;
            a.push_back(fmt_str("total_play_time", fetch_time_duration(ui.str, d.totalPlayTimeTicks, &dur) ? dur : std::string()));
            a.push_back(fmt_str("money", fetch_money(d.totalMoneyEarned)));
            Widget b;
            b.kind = WK_BUTTON;
            b.r = Rect(0, y, cw, 36);
            b.sprite = ui.assets.find_sprite("GUI button panel");
            b.ppuMul = 6.0f;
            b.selectable = true;
            b.scroll = 0;
            b.arg = (int)i;
            if (flag) {
                b.tint = COL_CURRENT_SAVE;
                if (!hasLast) { hasLast = true; lastSelected = d.id; }
            }
            const char* keys[5] = {"UI select mine name", mode_key(d.mineType), "UI select save last played",
                                   "UI select save duration", "UI select save money"};
            for (int c = 0; c < 5; c++) {
                TextPart t;
                t.text = ui.fmt(keys[c], a);
                t.style.size = 13;
                t.style.color = flag ? COL_WHITE : COL_LIGHT;
                t.style.wrap = false;
                t.r = Rect(cols[c] * cw + 10, 0, cw * (c + 1 < 5 ? cols[c + 1] - cols[c] : 1 - cols[c]) - 12, 36);
                b.texts.push_back(t);
            }
            saveW.push_back(add(b));
            y += 40;
        }
        Widget nb = make_button(ui, Rect(0, y, cw, 36), ui.tr("UI select mine start new"), 1);
        nb.scroll = 0;
        newW = add(nb);
        y += 40;
        scrolls[0].contentH = y;
        std::vector<Hint> h(3);
        h[0].sprite = "GUI gamepad south"; h[0].text = ui.tr("UI select mine input");
        h[1].sprite = "GUI gamepad east"; h[1].text = ui.tr("UI back button");
        h[2].sprite = "GUI gamepad north"; h[2].text = ui.tr("UI select mine remove mine input");
        size_t hv = w.size();
        add_hints(ui, this, hint_y(ui), h);
        deleteHint = (int)hv + 4;   // third hint: icon + label
        tappable_hint(ui, this, (int)hv + 2, TAP_EXIT);   // GAME: H9a select_save.prefab back button
        tappable_hint(ui, this, deleteHint, TAP_MORE);    // GAME: H9a touch: "remove mine", then the save
        // selection: the last selected save, else the nearest following id (CalculateSaveIDScore)
        int sel = -1;
        if (hasLast) {
            for (size_t i = 0; i < saves.size(); i++) if (saves[i].id == lastSelected) sel = saveW[i];
            if (sel < 0) {
                int best = -1;
                for (size_t i = 0; i < saves.size(); i++) {
                    uint32_t id = saves[i].id;
                    int score = id >= lastSelected ? (int)(id - lastSelected) : (int)(9999 - id);
                    if (best < 0 || score < best) { best = score; sel = saveW[i]; }
                }
            }
        }
        focus = sel >= 0 ? sel : first_selectable();
    }
    int save_of(int wi) const { for (size_t i = 0; i < saveW.size(); i++) if (saveW[i] == wi) return (int)i; return -1; }
    bool deletable(Ui& ui, int si) const {
        uint32_t cur;
        return si >= 0 && (!ui.model->current_save(&cur) || cur != saves[si].id);
    }
    void on_selection(Ui& ui, int i) override {
        if (deleteHint < 0 || deleteHint >= (int)w.size()) return;
        bool on = deletable(ui, save_of(i));
        // GAME: H9a a finger cannot focus a save without loading it, so for touch the control shows if any save can go
        if (ui.touch_mode())
            for (size_t k = 0; k < saves.size(); k++) on = on || deletable(ui, (int)k);
        w[deleteHint].visible = w[deleteHint + 1].visible = on;
    }
    void on_touch_mode(Ui& ui) override { on_selection(ui, focus); }
    void on_click(Ui& ui, int i) override {
        if (i == newW) { ui.open(make_new_mine_screen(true)); return; }
        int si = save_of(i);
        if (si < 0) return;
        uint32_t cur;
        if (ui.model->current_save(&cur) && cur == saves[si].id) return;   // current save: no listener
        if (ui.model->load_save(saves[si].id)) ui.open_game();
    }
    void on_more_info(Ui& ui) override {
        int si = save_of(focus);
        if (!deletable(ui, si)) return;
        uint32_t id = saves[si].id;
        hasLast = true;
        lastSelected = id;
        std::vector<FmtArg> a(1, fmt_num("mine_number", id));
        Ui* u = &ui;
        SelectSaveScreen* self = this;
        ui.confirm(ui.fmt("popup remove selected mine confirmation", a), [u, self, id, a]() {
            u->model->delete_save(id);
            u->information(u->fmt("popup mine remove completed", a), [u, self]() {
                if (u->screen.get() == self) { u->rebuild(self); self->on_selection(*u, self->focus); }   // CreateMineList
            });
        });
    }
    void on_exit(Ui& ui) override {
        uint32_t cur;
        if (ui.model->current_save(&cur)) ui.open(make_pause_screen());   // GAME: S2 no game yet (load failed): stay
    }
};

// ======================= NewMine =======================
class NewMineScreen : public Screen {
public:
    // GAME: H9e new_mine.prefab UISelectionOutline Speed 0.15 (the char mini rides on it)
    explicit NewMineScreen(bool allowExit) : Screen("NewMineScreen"), allowExit_(allowExit) { outlineSpeed = 0.15f; }
    enum { PEACEFUL = 1, ORIGINAL, CHALLENGE, BACK };
    int desc = -1;
    bool started = false;
    void build(Ui& ui) override {
        Rect p = centred(ui, 520, 320);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x, p.y + 12, p.w, 26), ui.tr("UI new mine title"), 18, COL_TITLE, ALIGN_CENTER));
        int peace = add(make_button(ui, Rect(p.x + 30, p.y + 56, 200, 44), ui.tr("game mode name peaceful"), PEACEFUL));
        int orig = add(make_button(ui, Rect(p.x + 30, p.y + 108, 200, 44), ui.tr("game mode name classic"), ORIGINAL));
        int ch = add(make_button(ui, Rect(p.x + 30, p.y + 160, 200, 44), ui.tr("game mode name challenging"), CHALLENGE));
        w[ch].visible = false;   // ChallengeModeButton.SetActive(false)
        int back = add(back_button(ui, Rect(p.x + 30, p.y + p.h - 56, 200, 40), BACK, true));
        w[back].visible = allowExit_;
        desc = add(make_label(Rect(p.x + 250, p.y + 56, p.w - 274, p.h - 80), "", 13, COL_LIGHT, ALIGN_LEFT, 0));
        std::vector<Hint> h(2);
        h[0].sprite = "GUI gamepad south"; h[0].text = ui.tr("UI new mine select mine");
        h[1].sprite = "GUI gamepad east"; h[1].text = allowExit_ ? ui.tr("UI back button") : std::string();
        add_hints(ui, this, hint_y(ui), h);
        (void)peace;
        focus = orig;   // _vi.InitialSelection (assumed: the classic mode button)
        add_mini(ui, p);
    }
    // GAME: H7 new_mine.prefab "UI selection outline/char mini": rides the outline, body tinted by the selected mode
    void add_mini(Ui& ui, const Rect& p) {
        // offsets from the char mini centre (canvas units, y down); z rotation from the prefab quaternions
        static const struct { const char* sprite; float dx, dy, w, h, rot; } part[MINI_PARTS] = {
            {"character mini body", -2.3f, 6.7f, 16.04f, 20.25f, 0},
            {"character mini shoe", -0.9f, 14.2f, 16.5f, 7.5f, 0},
            {"character mini hat", -2.3f, -1.49f, 24, 16.5f, 6.2f},
            {"character mini pickaxe", -15.79f, 0.81f, 23.25f, 25.5f, 34.41f}};
        if (!miniPlaced_) {   // the outline starts mid-panel (0, -2.3) and glides to the selection
            miniPlaced_ = true;
            miniX_ = p.x + p.w * 0.5f - 145.4f; miniY_ = p.y + p.h * 0.5f + 2.3f - 3.18f;
        }
        for (int i = 0; i < MINI_PARTS; i++) {
            Widget m;
            m.kind = WK_IMAGE;
            m.icon = ui.assets.find_sprite(part[i].sprite);
            m.r = Rect(0, 0, part[i].w, part[i].h);
            m.iconR = Rect(0, 0, part[i].w, part[i].h);
            m.iconRot = part[i].rot;
            if (i == 0) m.iconTint = miniTint_;
            miniOff_[i][0] = part[i].dx - part[i].w * 0.5f;
            miniOff_[i][1] = part[i].dy - part[i].h * 0.5f;
            mini_[i] = add(m);
        }
        place_mini();
    }
    void place_mini() {
        for (int i = 0; i < MINI_PARTS; i++) {
            if (mini_[i] < 0 || mini_[i] >= (int)w.size()) continue;
            w[mini_[i]].r.x = miniX_ + miniOff_[i][0];
            w[mini_[i]].r.y = miniY_ + miniOff_[i][1];
        }
    }
    void on_tick(Ui&, float) override {
        if (!outlineOn) return;   // the mini is a child of the outline: 34.1 from its left edge
        miniX_ = outline.x + 34.1f;
        miniY_ = outline.cy() - 3.18f;
        place_mini();
    }
    void on_selection(Ui& ui, int i) override {
        if (i < 0 || desc < 0) return;
        int a = w[i].action;
        const char* k = a == PEACEFUL ? "UI new mine mode description peaceful" : a == ORIGINAL ? "UI new mine mode description classic"
                      : a == CHALLENGE ? "UI new mine mode description challenging" : 0;
        if (k) w[desc].texts[0].text = ui.tr(k);
        // PlatformerCharacter.ColourPeaceful / ColourClassic / ColourChallenging; Back keeps the last one
        if (a == PEACEFUL) miniTint_ = 0xff006a31; else if (a == ORIGINAL) miniTint_ = 0xff1c40a1;
        else if (a == CHALLENGE) miniTint_ = 0xffa10b2b;
        if (mini_[0] >= 0 && mini_[0] < (int)w.size()) w[mini_[0]].iconTint = miniTint_;
    }
    void on_click(Ui& ui, int i) override {
        int a = w[i].action;
        if (a == BACK) { on_exit(ui); return; }
        int type = a == PEACEFUL ? MINE_PEACEFUL : a == ORIGINAL ? MINE_ORIGINAL : MINE_CHALLENGING;
        if (started) return;
        started = true;
        if (ui.model->new_game(type)) ui.open_game();
        else started = false;
    }
    void on_exit(Ui& ui) override { if (allowExit_) ui.open(make_select_save_screen()); }
private:
    bool allowExit_;
    enum { MINI_PARTS = 4 };
    int mini_[MINI_PARTS] = {-1, -1, -1, -1};
    float miniOff_[MINI_PARTS][2] = {};
    float miniX_ = 0, miniY_ = 0;
    bool miniPlaced_ = false;
    uint32_t miniTint_ = 0xffffffff;
};

// ======================= EndGame =======================
class EndGameScreen : public Screen {
public:
    EndGameScreen() : Screen("EndGameScreen") {}
    enum { BACK = 1, NEW_MINE };
    void build(Ui& ui) override {
        std::string t = ui.tr("popup end-game congrats");
        float th = text_height(ui, t, 14, 400);
        Rect p = centred(ui, 440, th + 110);
        add_panel(ui, this, p);
        add(make_label(Rect(p.x + 20, p.y + 16, 400, th + 4), t, 14, COL_LIGHT, ALIGN_CENTER));
        // GAME: H9e end_game prefab icons: "GUI icon back" on maybe later, "GUI icons resume" on new mine
        int a = add(make_button(ui, Rect(p.x + 20, p.y + p.h - 56, 190, 40), ui.tr("popup end-game maybe later"), BACK,
                                ui.assets.find_sprite("GUI icon back")));
        int nb = add(make_button(ui, Rect(p.x + p.w - 210, p.y + p.h - 56, 190, 40), ui.tr("popup end-game new mine"),
                                 NEW_MINE, ui.assets.find_sprite("GUI icons resume")));
        // the icon narrows the label: TMP auto size keeps the long zh text inside the button
        for (int k : {a, nb}) {
            TextPart& t = w[k].texts[0];
            t.style.size = fit_size(ui, t.text, 14, 9, t.r.w);
        }
        focus = a;
    }
    void new_mine(Ui& ui) {
        Ui* u = &ui;
        ui.confirm(ui.tr("popup end game start new mine confirm"), [u]() {
            u->model->end_game_new_mine();
            u->open_game();
        });
    }
    void on_click(Ui& ui, int i) override { if (w[i].action == BACK) on_exit(ui); else new_mine(ui); }
    void on_submit(Ui& ui) override { new_mine(ui); }
    void on_exit(Ui& ui) override { ui.open_game(); }
};

// ======================= Help popup =======================
class HelpPopup : public PopupInformation {
public:
    explicit HelpPopup(const std::string& t) : PopupInformation(t, std::function<void()>()) { name_ = "HelpPopup"; }
};

} // namespace

Screen* make_popup_confirmation(const std::string& t, std::function<void()> yes, std::function<void()> no) {
    return new PopupConfirmation(t, yes, no);
}
Screen* make_popup_information(const std::string& t, std::function<void()> onClose) { return new PopupInformation(t, onClose); }
Screen* make_help_popup(const std::string& text) { return new HelpPopup(text); }
Screen* make_pause_screen() { return new PauseScreen(); }
Screen* make_options_screen() { return new OptionsScreen(); }
Screen* make_controls_screen(ControlsBack b) { return new ControlsScreen(b); }
Screen* make_change_controls_screen() { return new ChangeControlsScreen(); }
Screen* make_info_screen() { return new InfoScreen(); }
Screen* make_shop_screen() { return new ShopScreen(); }
Screen* make_inventory_screen() { return new InventoryScreen(); }
Screen* make_select_save_screen() { return new SelectSaveScreen(); }
Screen* make_new_mine_screen(bool allowExit) { return new NewMineScreen(allowExit); }
Screen* make_end_game_screen() { return new EndGameScreen(); }

} // namespace mdd_ui
