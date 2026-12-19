// UI core (see ui_core.h).
#include "ui_core.h"
#include "ui_json.h"
#include "ui_screens.h"
#include "../input.h"
#include <stdio.h>
#include <math.h>
#include <algorithm>

namespace mdd_ui {

// ---------- assets ----------
int UiAssets::find_sprite(const std::string& name) const {
    std::vector<UiSprite>::const_iterator it = std::lower_bound(sprites.begin(), sprites.end(), name,
        [](const UiSprite& s, const std::string& n) { return s.name < n; });
    return it != sprites.end() && it->name == name ? (int)(it - sprites.begin()) : -1;
}

const ItemPresentation* UiAssets::find_item(int type, int level) const {
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].type == type && items[i].level == level) return &items[i];
    return 0;
}

bool UiAssets::load(const std::string& dir, std::string* err) {
    JVal sj, uj;
    if (!json_load(dir + "sprites.json", &sj, err)) return false;
    if (!json_load(dir + "ui.json", &uj, err)) return false;
    sprites.clear();
    atlasFiles.clear();
    atlasW.clear();
    atlasH.clear();
    const JVal* at = sj.get("atlases");
    const JVal* sp = sj.get("sprites");
    if (!at || !sp) { if (err) *err = "sprites.json: no atlases/sprites"; return false; }
    for (size_t i = 0; i < at->arr.size(); i++) {
        atlasFiles.push_back(at->arr[i].s("file"));
        atlasW.push_back((int)at->arr[i].n("w"));
        atlasH.push_back((int)at->arr[i].n("h"));
    }
    for (size_t i = 0; i < sp->arr.size(); i++) {
        const JVal& e = sp->arr[i];
        UiSprite s;
        s.name = e.s("name");
        s.atlas = (int)e.n("atlas");
        s.x = (int)e.n("x"); s.y = (int)e.n("y"); s.w = (int)e.n("w"); s.h = (int)e.n("h");
        s.ppu = (float)e.n("ppu", 100);
        const JVal* b = e.get("border");
        for (int k = 0; k < 4; k++) s.border[k] = b && b->arr.size() == 4 ? (float)b->arr[k].num : 0.0f;
        // The gamepad glyph sprites carry a meaningless 80 px border in the pack (Image type Simple in the prefabs);
        // 9-slicing them at 18-22 unit size gives stretched composites, so draw them whole.
        if (s.name.compare(0, 11, "GUI gamepad") == 0) for (int k = 0; k < 4; k++) s.border[k] = 0;
        sprites.push_back(s);
    }
    std::sort(sprites.begin(), sprites.end(), [](const UiSprite& a, const UiSprite& b) { return a.name < b.name; });
    items.clear();
    resources.clear();
    const JVal* it = uj.get("items");
    for (size_t i = 0; it && i < it->arr.size(); i++) {
        const JVal& e = it->arr[i];
        ItemPresentation p;
        p.type = (int)e.n("type");
        p.level = (int)e.n("level");
        p.icon = find_sprite(e.s("icon"));
        p.name = e.s("name");
        p.desc = e.s("desc");
        items.push_back(p);
    }
    const JVal* rs = uj.get("resources");
    for (size_t i = 0; rs && i < rs->arr.size(); i++) {
        const JVal& e = rs->arr[i];
        size_t r = (size_t)e.n("resource");
        if (resources.size() <= r) resources.resize(r + 1);
        resources[r].icon = find_sprite(e.s("icon"));
        resources[r].name = e.s("name");
    }
    legal.clear();
    if (!uj.s("legal").empty()) {
        FILE* f = fopen((dir + uj.s("legal")).c_str(), "rb");
        if (f) {
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) legal.append(buf, n);
            fclose(f);
        }
    }
    return true;
}

// ---------- screens ----------
int Screen::first_selectable() const {
    for (size_t i = 0; i < w.size(); i++) if (w[i].visible && w[i].selectable && w[i].interactable) return (int)i;
    return -1;
}

Rect Screen::screen_rect(int i) const {
    Rect r = w[i].r;
    if (w[i].scroll >= 0) {
        const ScrollRegion& s = scrolls[w[i].scroll];
        r.x += s.view.x;
        r.y += s.view.y - s.offset;
    }
    return r;
}
Rect Screen::outline_rect(int i) const {
    const Rect r = screen_rect(i);
    return Rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6);
}
uint32_t outline_colour(double t) {
    // ColourA {0.087, 0.406, 0.802}, ColourB {0, 0.0825, 0.1887} (UISelectionOutline in the prefabs)
    const float k = (float)(cos(t / 0.5) * 0.5 + 0.5);
    const float a[3] = {0.087f, 0.406f, 0.802f}, b[3] = {0.0f, 0.0825f, 0.1887f};
    uint32_t c = 0xff000000u;
    for (int i = 0; i < 3; i++) {
        const float v = a[i] + (b[i] - a[i]) * k;
        c |= (uint32_t)(v * 255.0f + 0.5f) << (16 - 8 * i);
    }
    return c;
}

void ScreenStack::open(const std::string& name, int* movement) {
    if (s_.empty()) { *movement = 1; s_.push_back(name); return; }
    if (s_.back() == name) { *movement = 0; return; }
    if (std::find(s_.begin(), s_.end(), name) != s_.end()) {
        int n = 0;
        while (s_.back() != name) { s_.pop_back(); n++; }
        *movement = -n;
        return;
    }
    *movement = 1;
    s_.push_back(name);
}

// FW: quad rotation and CanvasGroup alpha helpers
void rotate_point(const DrawRot& r, float* x, float* y) {
    const float a = r.deg * 0.017453292f, c = cosf(a), s = sinf(a), dx = *x - r.px, dy = *y - r.py;
    *x = r.px + dx * c + dy * s;
    *y = r.py - dx * s + dy * c;
}
void fade_quads(DrawList& out, size_t from, float alpha) {
    if (alpha >= 1.0f) return;
    for (size_t i = from; i < out.quads.size(); i++) {
        uint32_t c = out.quads[i].color;
        uint32_t al = (uint32_t)((c >> 24) * (alpha < 0 ? 0 : alpha) + 0.5f);
        out.quads[i].color = (c & 0x00ffffff) | (al << 24);
    }
}

// ---------- Ui ----------
// GAME: H7 ViewControllerManager.FadeInCanvasGroup / InputCooldownDuration
void Ui::start_root_fade() {
    if (!transitions) return;
    rootFading_ = true; rootA_ = 0.003921569f;
}
void Ui::tick(float dt) {
    if (dt > 0.3333f) dt = 0.3333f;   // Time.maximumDeltaTime
    clock_ += dt;
    float* a = rootFading_ ? &rootA_ : ovFading_ ? &ovA_ : 0;   // a popup waits for the opening screen
    if (a) {
        *a += dt / 0.2f;
        if (*a >= 1.0f) {
            *a = 1.0f;
            if (rootFading_) rootFading_ = false; else ovFading_ = false;
            if (!input_blocked()) lastSubmit_ = clock_;
        }
    }
    for (size_t i = 0; i < overlays.size(); i++) { glide_outline(overlays[i].get(), dt); overlays[i]->on_tick(*this, dt); }
    if (screen) { glide_outline(screen.get(), dt); screen->on_tick(*this, dt); }
}
// GAME: H9e UISelectionOutline.FixedUpdate: position = Lerp(position, target, Speed) every 0.016 s; enabled only with a
// target. It starts at the panel centre (new_mine.prefab places it mid-panel) and keeps the target's size.
void Ui::glide_outline(Screen* s, float dt) {
    if (s->outlineSpeed <= 0 || s->focus < 0 || s->focus >= (int)s->w.size() || !s->w[s->focus].selectable) return;
    const Rect t = s->outline_rect(s->focus);
    if (!s->outlineOn) {
        const Rect p = s->w.empty() ? t : s->w[0].r;   // w[0] = the screen's panel
        s->outline = Rect(p.cx() - t.w * 0.5f, p.cy() - t.h * 0.5f, t.w, t.h);
        s->outlineOn = true;
        s->outlineAcc = 0;
    }
    s->outlineAcc += dt;
    for (; s->outlineAcc >= 0.016f; s->outlineAcc -= 0.016f) {
        const float k = s->outlineSpeed;
        s->outline.x += (t.x - s->outline.x) * k;
        s->outline.y += (t.y - s->outline.y) * k;
        s->outline.w += (t.w - s->outline.w) * k;
        s->outline.h += (t.h - s->outline.h) * k;
    }
}
void Ui::game_started() {
    if (stack.count() == 0) { int m; stack.open("GameScreen", &m); }
    start_root_fade();
}

bool Ui::init_assets(const std::string& dir, const char* locale, std::string* err) {
    packDir = dir;
    if (!assets.load(dir, err)) return false;
    if (!fonts.load(dir, err)) return false;
    if (!str.load(dir, locale, err)) return false;
    relayout();
    return true;
}

void Ui::relayout() {
    cs = canvas_scale(screenW_, screenH_, dpi, model ? model->content_scale() : 1.0f);
    // same widgets at a new size: the player's focus stays (rebuild alone takes the screen's initial focus)
    auto keep = [this](Screen* s) {
        const int f = s->focus;
        rebuild(s);
        // notify: build() leaves every selection-dependent widget visible (hint variants), on_selection picks one
        const int now = f >= 0 && f < (int)s->w.size() && s->w[f].selectable ? f : s->focus;
        if (now >= 0) set_focus(s, now, true);
    };
    if (screen) keep(screen.get());
    for (size_t i = 0; i < overlays.size(); i++) keep(overlays[i].get());
}

void Ui::open(Screen* s) { pendingScreen_.reset(s); pending_ = true; }
void Ui::open_game() { pendingScreen_.reset(); pending_ = true; }

void Ui::push_overlay(Screen* s) {
    overlays.push_back(std::unique_ptr<Screen>(s));
    s->build(*this);
    if (transitions) { ovFading_ = true; ovA_ = 0.003921569f; ovFadeScreen_ = s; }   // OpenOverlayAsync: no sound
}

void Ui::close_overlay(Screen* s) { closeOverlays_.push_back(s); }

void Ui::confirm(const std::string& text, std::function<void()> yes, std::function<void()> no) {
    push_overlay(make_popup_confirmation(text, yes, no));
}

void Ui::information(const std::string& text, std::function<void()> onClose) {
    push_overlay(make_popup_information(text, onClose));
}

void Ui::rebuild(Screen* s) {
    int f = s->focus;
    std::vector<float> offs;
    for (size_t i = 0; i < s->scrolls.size(); i++) offs.push_back(s->scrolls[i].offset);
    s->w.clear();
    s->scrolls.clear();
    s->focus = -1;
    s->build(*this);
    for (size_t i = 0; i < s->scrolls.size() && i < offs.size(); i++) s->scrolls[i].offset = offs[i];
    if (s->focus < 0 && f >= 0 && f < (int)s->w.size() && s->w[f].selectable) set_focus(s, f, false);
    else if (s->focus >= 0) set_focus(s, s->focus, false);  // re-clamp scroll
}

void Ui::set_focus(Screen* s, int i, bool notify) {
    s->focus = i;
    if (i >= 0 && i < (int)s->w.size() && s->w[i].scroll >= 0) {
        ScrollRegion& r = s->scrolls[s->w[i].scroll];
        // GAME: H9f ShowSelectionInScrollView.SnapTo centres the selection (stick-scrolled views only show it)
        r.offset = r.free ? scroll_to_show(r.offset, r.view.h, r.contentH, s->w[i].r.y, s->w[i].r.h)
                          : scroll_to_centre(r.view.h, r.contentH, s->w[i].r.y, s->w[i].r.h);
    }
    if (notify) s->on_selection(*this, i);
}

void Ui::apply_pending() {
    for (size_t k = 0; k < closeOverlays_.size(); k++)
        for (size_t i = 0; i < overlays.size(); i++)
            if (overlays[i].get() == closeOverlays_[k]) { overlays.erase(overlays.begin() + i); break; }
    closeOverlays_.clear();
    if (!pending_) return;
    pending_ = false;
    std::unique_ptr<Screen> s(pendingScreen_.release());
    const int before = stack.count();
    stack.open(s ? s->name() : std::string("GameScreen"), &lastMovement);
    // GAME: H7 OpenAsync: GUIScreenOpen / GUIScreenClose, silent for the very first screen
    if (before && lastMovement && model) model->play_sound(lastMovement < 0 ? SND_SCREEN_CLOSE : SND_SCREEN_OPEN);
    start_root_fade();
    screen.reset(s.release());
    if (screen) {
        screen->build(*this);
        if (screen->focus >= 0) set_focus(screen.get(), screen->focus, true);
    }
}

// GAME: H9b SelectionAudio.OnSelect: only widgets that carry it tick
void Ui::selection_sound(const Screen* s, int i) {
    if (model && i >= 0 && i < (int)s->w.size() && (clickSounds || s->w[i].selectSound)) model->play_sound(SND_SELECT);
}

void Ui::nav(Screen* s, NavDir d) {
    if (s->focus < 0) {
        int f = s->first_selectable();
        if (f >= 0) { set_focus(s, f, true); selection_sound(s, f); }
        return;
    }
    Widget& cur = s->w[s->focus];
    if (cur.kind == WK_SLIDER && cur.interactable && (d == NAV_LEFT || d == NAV_RIGHT)) {
        float step = cur.whole ? 1.0f : (cur.vmax - cur.vmin) * 0.1f;  // Slider.stepSize
        float v = cur.value + (d == NAV_RIGHT ? step : -step);
        v = std::min(cur.vmax, std::max(cur.vmin, v));
        if (cur.whole) v = floorf(v + 0.5f);
        if (v != cur.value) {
            cur.value = v;
            s->on_value(*this, s->focus);
        }
        return;
    }
    std::vector<Rect> rs;
    std::vector<bool> ok;
    for (size_t i = 0; i < s->w.size(); i++) {
        rs.push_back(s->screen_rect((int)i));
        ok.push_back(s->w[i].visible && s->w[i].selectable && s->w[i].interactable);
    }
    int n = nav_find(rs, ok, s->focus, d);
    if (n >= 0) {
        set_focus(s, n, true);
        selection_sound(s, n);
    }
}

// FW: navigation directions held on the d-pad or left stick
static uint32_t held_dirs(const UiInput& in) {
    uint32_t dirs = 0;
    if ((in.down & BTN_UP) || in.ly < -0.5f) dirs |= BTN_UP;
    if ((in.down & BTN_DOWN) || in.ly > 0.5f) dirs |= BTN_DOWN;
    if ((in.down & BTN_LEFT) || in.lx < -0.5f) dirs |= BTN_LEFT;
    if ((in.down & BTN_RIGHT) || in.lx > 0.5f) dirs |= BTN_RIGHT;
    return dirs;
}

void Ui::update(const UiInput& in, float dt) {
    tick(dt);
    apply_pending();
    Screen* s = top();
    if (!s) return;
    if (in.rawPressed && s->on_raw_input(*this, in.rawPressed)) {  // L2l press-to-bind
        heldDir_ = held_dirs(in);   // FW: a captured direction does not also move the selection while it stays held
        repeat_ = 1e9f;
        apply_pending();
        return;
    }
    touch_update(s, in);
    apply_pending();
    s = top();
    if (!s) return;
    const uint32_t dirs = held_dirs(in);
    uint32_t fire = 0;
    if (dirs != heldDir_) {
        fire = dirs & ~heldDir_;
        heldDir_ = dirs;
        repeat_ = 0.5f;           // InputSystemUIInputModule moveRepeatDelay
    } else if (dirs) {
        repeat_ -= dt;
        if (repeat_ <= 0) { fire = dirs; repeat_ += 0.1f; }  // moveRepeatRate
    }
    float fs = in.ry + ((in.down & BTN_R) ? 1.0f : 0.0f) - ((in.down & BTN_L) ? 1.0f : 0.0f);
    for (size_t i = 0; i < s->scrolls.size(); i++) {
        ScrollRegion& r = s->scrolls[i];
        if (!r.free || fabsf(fs) < 0.2f) continue;
        r.offset = std::min(std::max(0.0f, r.contentH - r.view.h), std::max(0.0f, r.offset + fs * 300.0f * dt));
    }
    if (fire & BTN_UP) nav(s, NAV_UP);
    else if (fire & BTN_DOWN) nav(s, NAV_DOWN);
    else if (fire & BTN_LEFT) nav(s, NAV_LEFT);
    else if (fire & BTN_RIGHT) nav(s, NAV_RIGHT);

    if (in.pressed || fire) {   // FW: the pad takes over: drop an armed touch control and touch-only visibility
        arm_more(s, false);
        set_touch_mode(false);
        padSeen_ = true;
    }

    // GAME: H7 OnSubmit / OnCancel / OnMoreInformation are dropped during a fade; button clicks are not
    const bool blocked = input_blocked();
    if (in.pressed & BTN_CONFIRM) {
        if (s->focus >= 0 && s->focus < (int)s->w.size() && s->w[s->focus].interactable &&
            !(blocked && s->click_waits_for_fade(s->focus))) {
            Widget& wd = s->w[s->focus];
            if (wd.kind == WK_BUTTON) {
                if (model && clickSounds) model->play_sound(SND_SUBMIT);
                s->on_click(*this, s->focus);
            } else if (wd.kind == WK_TOGGLE) {
                wd.on = !wd.on;
                if (model && clickSounds) model->play_sound(SND_SUBMIT);
                s->on_value(*this, s->focus);
            }
        } else if (s->focus < 0 && (!transitions || (!blocked && clock_ > lastSubmit_ + 0.2))) {
            lastSubmit_ = clock_;
            s->on_submit(*this);
        }
    } else if ((in.pressed & BTN_CANCEL) && !blocked) {
        if (model && clickSounds) model->play_sound(SND_CANCEL);
        s->on_exit(*this);
    } else if ((in.pressed & BTN_ALT) && !blocked) {
        s->on_more_info(*this);
    }
    apply_pending();
}

// ---------- L2n: front touch ----------
int Ui::touch_hit(Screen* s, float px, float py) const {
    float k = cs.pxPerUnit;
    if (k <= 0) return -1;
    float ux = px / k, uy = py / k;
    for (int i = (int)s->w.size() - 1; i >= 0; i--) {
        const Widget& wd = s->w[i];
        if (!wd.visible || !wd.interactable) continue;
        if (!wd.tapCmd && (!wd.selectable || (wd.kind != WK_BUTTON && wd.kind != WK_TOGGLE && wd.kind != WK_SLIDER))) continue;
        if (wd.scroll >= 0 && !s->scrolls[wd.scroll].view.contains(ux, uy)) continue;   // scrolled out of view
        if (s->screen_rect(i).contains(ux, uy)) return i;
    }
    return -1;
}

void Ui::touch_slider(Screen* s, int i, float px) {
    Widget& wd = s->w[i];
    Rect r = s->screen_rect(i);
    float t = r.w > 0 ? (px / cs.pxPerUnit - r.x) / r.w : 0;
    t = std::min(1.0f, std::max(0.0f, t));
    float v = wd.vmin + t * (wd.vmax - wd.vmin);
    if (wd.whole) v = floorf(v + 0.5f);
    if (v != wd.value) { wd.value = v; s->on_value(*this, i); }
}

// FW: a tap on a touch-only control does what its pad button does, under the same fade rules, without moving focus
void Ui::tap_command(Screen* s, int cmd) {
    if (input_blocked()) return;
    if (cmd == TAP_SUBMIT) {
        if (transitions && clock_ <= lastSubmit_ + 0.2) return;
        lastSubmit_ = clock_;
        s->on_submit(*this);
    } else if (cmd == TAP_EXIT) {
        if (model && clickSounds) model->play_sound(SND_CANCEL);
        s->on_exit(*this);
    } else if (cmd == TAP_MORE) {
        arm_more(s, !s->moreArmed);
    }
}

void Ui::arm_more(Screen* s, bool on) {
    if (s->moreArmed == on) return;
    s->moreArmed = on;
    for (size_t i = 0; i < s->w.size(); i++)
        if (s->w[i].tapCmd == TAP_MORE) s->w[i].tint = on ? TAP_ARMED_TINT : TAP_TINT;   // lit while armed
}

void Ui::set_touch_mode(bool on) {
    if (touchMode_ == on) return;
    touchMode_ = on;
    if (screen) screen->on_touch_mode(*this);
    for (size_t i = 0; i < overlays.size(); i++) overlays[i]->on_touch_mode(*this);
}

void Ui::touch_update(Screen* s, const UiInput& in) {
    const float kDragPx = 12.0f;
    if (!in.touch) {
        bool wasDown = touchDown_;
        bool dragged = touchDrag_;
        touchDown_ = false; touchIgnore_ = false; touchDrag_ = false;
        if (!wasDown || touchScreen_ != s || dragged) return;
        int i = touchWidget_;   // finger lifted without dragging: the tap
        if (i >= 0 && i < (int)s->w.size()) {
            if (s->w[i].tapCmd) {
                if (s->w[i].visible) tap_command(s, s->w[i].tapCmd);
                return;
            }
            if (input_blocked() && (s->moreArmed || s->click_waits_for_fade(i))) return;
            const bool more = s->moreArmed;
            arm_more(s, false);
            Widget& wd = s->w[i];
            if (wd.kind == WK_BUTTON) {
                if (model && clickSounds) model->play_sound(SND_SUBMIT);
                if (more) s->on_more_info(*this);   // FW: focus moved to the item on touch down
                else s->on_click(*this, i);
            } else if (wd.kind == WK_TOGGLE) {
                wd.on = !wd.on;
                if (model && clickSounds) model->play_sound(SND_SUBMIT);
                s->on_value(*this, i);
            }
        } else if (touchRegion_ < 0) {
            arm_more(s, false);
            if (s->touch_back_outside() && !input_blocked() &&
                s->touch_is_outside(touchX0_ / cs.pxPerUnit, touchY0_ / cs.pxPerUnit)) {
                if (model && clickSounds) model->play_sound(SND_CANCEL);
                s->on_exit(*this);
            }
        }
        return;
    }
    if (touchIgnore_) return;    // the finger was already down when the menu opened
    if (!touchDown_) {           // touch began
        touchDown_ = true; touchDrag_ = false;
        touchX0_ = in.tx; touchY0_ = in.ty; touchLastY_ = in.ty;
        touchScreen_ = s;
        set_touch_mode(true);
        padSeen_ = false;
        touchWidget_ = touch_hit(s, in.tx, in.ty);
        touchRegion_ = -1;
        float ux = in.tx / cs.pxPerUnit, uy = in.ty / cs.pxPerUnit;
        for (size_t r = 0; r < s->scrolls.size(); r++)
            if (s->scrolls[r].view.contains(ux, uy)) touchRegion_ = (int)r;
        if (touchWidget_ >= 0 && !s->w[touchWidget_].tapCmd) {
            if (s->focus != touchWidget_) {
                set_focus(s, touchWidget_, true);
                selection_sound(s, touchWidget_);
            }
            if (s->w[touchWidget_].kind == WK_SLIDER) touch_slider(s, touchWidget_, in.tx);
        }
        return;
    }
    if (touchScreen_ != s) return;
    if (touchWidget_ >= 0 && s->w[touchWidget_].kind == WK_SLIDER) {
        touch_slider(s, touchWidget_, in.tx);
        touchDrag_ = true;       // no click on release
        return;
    }
    if (!touchDrag_ && touchRegion_ >= 0 && fabsf(in.ty - touchY0_) > kDragPx) touchDrag_ = true;
    if (touchDrag_ && touchRegion_ >= 0 && touchRegion_ < (int)s->scrolls.size()) {
        ScrollRegion& r = s->scrolls[touchRegion_];
        float d = (in.ty - touchLastY_) / cs.pxPerUnit;   // content follows the finger
        r.offset = std::min(std::max(0.0f, r.contentH - r.view.h), std::max(0.0f, r.offset - d));
    }
    touchLastY_ = in.ty;
}

// ---------- drawing ----------
static uint32_t mul_alpha(uint32_t c, float a) {
    uint32_t al = (uint32_t)((c >> 24) * a + 0.5f);
    return (c & 0x00ffffff) | (al << 24);
}

void Ui::draw_rect(DrawList& out, const Rect& r, uint32_t color, int clip) {
    float k = cs.pxPerUnit;
    DrawQuad q = {TEX_WHITE, r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k, 0, 0, 1, 1, color, clip};
    out.quads.push_back(q);
}

void Ui::draw_sprite(DrawList& out, int sid, const Rect& r, uint32_t tint, float ppuMul, int clip) {
    if (sid < 0 || sid >= (int)assets.sprites.size()) return;
    const UiSprite& sp = assets.sprites[sid];
    float aw = (float)assets.atlasW[sp.atlas], ah = (float)assets.atlasH[sp.atlas];
    float k = cs.pxPerUnit;
    bool sliced = sp.border[0] > 0 || sp.border[1] > 0 || sp.border[2] > 0 || sp.border[3] > 0;
    if (!sliced) {
        DrawQuad q = {sp.atlas, r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k,
                      sp.x / aw, sp.y / ah, (sp.x + sp.w) / aw, (sp.y + sp.h) / ah, tint, clip};
        out.quads.push_back(q);
        return;
    }
    Slice9 s = slice9(r, (float)sp.w, (float)sp.h, sp.border, sp.ppu, ppuMul);
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            if (s.x[i + 1] <= s.x[i] || s.y[j + 1] <= s.y[j]) continue;
            DrawQuad q = {sp.atlas, s.x[i] * k, s.y[j] * k, s.x[i + 1] * k, s.y[j + 1] * k,
                          (sp.x + s.u[i] * sp.w) / aw, (sp.y + s.v[j] * sp.h) / ah,
                          (sp.x + s.u[i + 1] * sp.w) / aw, (sp.y + s.v[j + 1] * sp.h) / ah, tint, clip};
            out.quads.push_back(q);
        }
}

void Ui::draw_text(DrawList& out, const TextPart& t, const Rect& box, int clip) {
    if (t.text.empty() || fonts.fonts.empty()) return;
    TextStyle st = t.style;
    st.maxWidth = box.w;
    TextLayout L;
    layout_text(fonts, t.text, st, &L);
    float ox = box.x;
    if (!st.wrap) ox += (box.w - L.width) * (st.align == ALIGN_CENTER ? 0.5f : st.align == ALIGN_RIGHT ? 1.0f : 0.0f);
    float oy = box.y + (t.valign == 1 ? (box.h - L.height) * 0.5f : t.valign == 2 ? box.h - L.height : 0.0f);
    float k = cs.pxPerUnit;
    for (size_t i = 0; i < L.glyphs.size(); i++) {
        const PlacedGlyph& g = L.glyphs[i];
        const Font& f = fonts.fonts[g.font];
        const Glyph& gl = f.glyphs[g.slot];
        DrawQuad q = {TEX_FONT_BASE + g.font, (ox + g.x) * k, (oy + g.y) * k, (ox + g.x + g.w) * k, (oy + g.y + g.h) * k,
                      gl.x / (float)f.aw, gl.y / (float)f.ah, (gl.x + gl.rw) / (float)f.aw, (gl.y + gl.rh) / (float)f.ah,
                      g.color, clip};
        out.quads.push_back(q);
        if (g.bold) {  // faux bold: second pass shifted by ~0.75 px (TMP dilates the SDF instead)
            q.x0 += 0.75f; q.x1 += 0.75f;
            out.quads.push_back(q);
        }
    }
}

void Ui::draw_screen(DrawList& out, Screen* s) {
    std::vector<int> clipOf(s->scrolls.size(), -1);
    float k = cs.pxPerUnit;
    for (size_t i = 0; i < s->scrolls.size(); i++) {
        const Rect& v = s->scrolls[i].view;
        out.clips.push_back(Rect(v.x * k, v.y * k, v.w * k, v.h * k));
        clipOf[i] = (int)out.clips.size() - 1;
    }
    int outline = assets.find_sprite("GUI selection outline");
    bool outlineLate = false;
    int outlineClip = -1;
    for (size_t i = 0; i < s->w.size(); i++) {
        const Widget& wd = s->w[i];
        if (!wd.visible) continue;
        Rect r = s->screen_rect((int)i);
        int clip = wd.scroll >= 0 ? clipOf[wd.scroll] : -1;
        if (wd.scroll >= 0) {
            const Rect& v = s->scrolls[wd.scroll].view;
            if (r.y + r.h < v.y || r.y > v.y + v.h) continue;
        }
        const float sc = wd.scale;   // FW: localScale about the centre: rect, sub-rects and text size
        if (sc != 1.0f) r = Rect(r.cx() - r.w * sc * 0.5f, r.cy() - r.h * sc * 0.5f, r.w * sc, r.h * sc);
        auto sub = [&](const Rect& rel) { return Rect(r.x + rel.x * sc, r.y + rel.y * sc, rel.w * sc, rel.h * sc); };
        float a = wd.interactable ? 1.0f : 0.5f;
        // GAME: H9a/H9e as the original UIButtonController: these buttons lose their background once the pad is used
        const bool flat = (wd.tapCmd || wd.flatOnPad) && padSeen_;
        if (wd.fill && !flat) draw_rect(out, wd.bgR.w > 0 ? sub(wd.bgR) : r, mul_alpha(wd.fill, a), clip);
        if (wd.sprite >= 0 && !flat) {
            Rect br = wd.bgR.w > 0 ? sub(wd.bgR) : r;
            uint32_t tint = wd.tint;
            if ((int)i == s->focus && wd.kind == WK_BUTTON && wd.focusTint) {  // Button ColorBlock.selectedColor (0.6 grey)
                uint32_t rr = (tint >> 16) & 255, gg = (tint >> 8) & 255, bb = tint & 255;
                tint = (tint & 0xff000000u) | ((rr * 6 / 10) << 16) | ((gg * 6 / 10) << 8) | (bb * 6 / 10);
            }
            draw_sprite(out, wd.sprite, br, mul_alpha(tint, a), wd.ppuMul / sc, clip);
        }
        if (wd.kind == WK_SLIDER) {
            Rect tr(r.x, r.y + r.h * 0.35f, r.w, r.h * 0.3f);
            draw_rect(out, tr, 0xff5a4a3a, clip);
            float t = wd.vmax > wd.vmin ? (wd.value - wd.vmin) / (wd.vmax - wd.vmin) : 0;
            draw_rect(out, Rect(tr.x, tr.y, tr.w * t, tr.h), 0xffe8b84a, clip);
            float hw = r.h * 0.8f;
            draw_sprite(out, assets.find_sprite("GUI button"), Rect(r.x + (r.w - hw) * t, r.y + r.h * 0.1f, hw, hw),
                        0xffffffff, 4.0f, clip);
        } else if (wd.kind == WK_TOGGLE) {
            float b = r.h * 0.8f;
            Rect box(r.x + r.w - b - r.h * 0.1f, r.y + r.h * 0.1f, b, b);
            draw_sprite(out, assets.find_sprite("GUI sub panel"), box, 0xffffffff, 8.0f, clip);
            if (wd.on) draw_sprite(out, assets.find_sprite("GUI yes"), box, 0xffffffff, 1.0f, clip);
        }
        if (wd.icon >= 0) {
            const UiSprite& sp = assets.sprites[wd.icon];
            Rect ir = sub(wd.iconR);
            float isc = std::min(ir.w / sp.w, ir.h / sp.h);  // Image.preserveAspect
            float w2 = sp.w * isc, h2 = sp.h * isc;
            draw_sprite(out, wd.icon, Rect(ir.x + (ir.w - w2) * 0.5f, ir.y + (ir.h - h2) * 0.5f, w2, h2),
                        mul_alpha(wd.iconTint, a), 1.0f, clip);
            if (wd.iconRot != 0) out.rotate_last(wd.iconRot, (ir.x + ir.w * 0.5f) * k, (ir.y + ir.h * 0.5f) * k);
        }
        for (size_t t = 0; t < wd.texts.size(); t++) {
            const TextPart& tp = wd.texts[t];
            TextPart c = tp;
            // H9e a flat button's dark label would vanish on the dark panel: light text (unverified against the PC)
            c.style.color = mul_alpha(flat && wd.flatOnPad ? 0xffefefefu : tp.style.color, a);
            c.style.size *= sc;
            draw_text(out, c, sub(tp.r), clip);
        }
        if ((int)i == s->focus && wd.selectable) {
            if (s->outlineSpeed > 0) {   // GAME: H9e the five screens with a UISelectionOutline: gliding, pulsing blue
                if (s->outlineOn) { outlineLate = true; outlineClip = clip; }  // M2B: drawn after every widget, never covered
            } else if (wd.sprite < 0 || wd.kind != WK_BUTTON || !wd.focusTint || flat) {
                // FW: no outline on this screen and no background to darken: the old white frame keeps the focus visible
                const float m = 3.0f;
                draw_sprite(out, outline, Rect(r.x - m, r.y - m, r.w + 2 * m, r.h + 2 * m), 0xffffffff, 6.0f, clip);
            }
        }
    }
    if (outlineLate && outlineClip >= 0) {   // M2B: the outline sprite extends past its item, so give it a clip 6 units wider than the list view
        Rect c = out.clips[outlineClip];
        const float m = 6.0f * k;
        out.clips.push_back(Rect(c.x - m, c.y - m, c.w + 2 * m, c.h + 2 * m));
        outlineClip = (int)out.clips.size() - 1;
    }
    if (outlineLate) draw_sprite(out, outline, s->outline, outline_colour(clock_), 6.0f, outlineClip);
}

void Ui::draw(DrawList& out) {
    out.clear();
    if (screen) {
        draw_screen(out, screen.get());
        fade_quads(out, 0, root_alpha());
    }
    for (size_t i = 0; i < overlays.size(); i++) {
        const size_t from = out.quads.size();
        draw_rect(out, Rect(0, 0, cs.unitsW, cs.unitsH), 0x80000000, -1);
        draw_screen(out, overlays[i].get());
        if (ovFading_ && overlays[i].get() == ovFadeScreen_) fade_quads(out, from, ovA_);
    }
}

// ---------- builders ----------
Widget make_label(const Rect& r, const std::string& text, float size, uint32_t color, int align, int valign) {
    Widget w;
    w.kind = WK_LABEL;
    w.r = r;
    TextPart t;
    t.text = text;
    t.style.size = size;
    t.style.color = color;
    t.style.align = align;
    t.style.wrap = true;
    t.r = Rect(0, 0, r.w, r.h);
    t.valign = valign;
    w.texts.push_back(t);
    return w;
}

Widget make_button(const Ui& ui, const Rect& r, const std::string& text, int action, int icon) {
    // pause.prefab button: GUI button background inset (18,4)-(18,4), icon 45x45 at the left, text after it.
    Widget w;
    w.kind = WK_BUTTON;
    w.r = r;
    w.sprite = ui.assets.find_sprite("GUI button");
    w.ppuMul = 1.0f;
    w.selectable = true;
    w.action = action;
    float tx = 10;
    if (icon >= 0) {
        w.icon = icon;
        float is = std::min(r.h - 4, 40.0f);
        w.iconR = Rect(6, (r.h - is) * 0.5f, is, is);
        tx = 6 + is + 6;
    }
    TextPart t;
    t.text = text;
    t.style.size = 14;
    t.style.color = COL_TEXT;
    t.style.align = icon >= 0 ? ALIGN_LEFT : ALIGN_CENTER;
    t.style.wrap = false;
    t.r = Rect(tx, 0, r.w - tx - 10, r.h);
    w.texts.push_back(t);
    return w;
}

} // namespace mdd_ui
