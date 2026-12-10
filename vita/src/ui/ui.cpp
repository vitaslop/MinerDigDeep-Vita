// Public UI entry points (see ui.h). ui_draw / GL resources live in ui_gl.cpp (Vita only).
#include "ui.h"
#include "ui_core.h"
#include "ui_screens.h"
#include "ui_hud.h"
#include <string>
#include <string.h>

#include <stdio.h>
#ifdef __vita__
#include <psp2/apputil.h>
#include <psp2/system_param.h>
extern "C" int sceAppUtilInit(SceAppUtilInitParam*, SceAppUtilBootParam*) __attribute__((weak));
extern "C" int sceAppUtilSystemParamGetInt(unsigned int, int*) __attribute__((weak));
#endif

namespace mdd_ui {

void ui_gl_release();   // ui_gl.cpp

namespace {
Ui g_ui;
Hud g_hud;
std::string g_err;
}

Ui& ui_instance() { return g_ui; }
const char* ui_port_text(int id) { return port_text(id, g_ui.str.locale); }
Hud& ui_hud() { return g_hud; }

// FW: system language -> locale; both Chinese variants pick zh-Hant as the original's SteamLocaleSelector does; cs is disabled there.
const char* ui_locale_for_system_lang(int sceLang) { return sceLang == 10 || sceLang == 11 ? "zh-Hant" : "en"; }   // LANG_CHINESE_T / _S

static bool file_there(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (f) fclose(f); return f != 0; }

const char* ui_pick_locale(const char* dataDir) {
    std::string d = dataDir ? dataDir : "";
    if (file_there(d + "switch_steam_locale_zh")) return "zh-Hant";
    if (file_there(d + "switch_steam_locale_en")) return "en";
#ifdef __vita__
    if (sceAppUtilInit && sceAppUtilSystemParamGetInt) {
        SceAppUtilInitParam ip; SceAppUtilBootParam bp;
        memset(&ip, 0, sizeof ip); memset(&bp, 0, sizeof bp);
        sceAppUtilInit(&ip, &bp);   // harmless if already initialised
        int lang = 1;
        if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang) == 0) return ui_locale_for_system_lang(lang);
    }
#endif
    return "en";
}

bool ui_init(const char* packDir, const char* locale, UiModel* model, int w, int h, const char** err) {
    g_ui.model = model;
    g_ui.set_screen_size((float)w, (float)h);
    g_err.clear();
    bool ok = g_ui.init_assets(packDir, locale, &g_err);
    if (!ok && strcmp(locale, "en") != 0) ok = g_ui.init_assets(packDir, "en", &g_err);
    if (err) *err = g_err.c_str();
    g_ui.transitions = true;   // H7: screen fades and submit debounce of the original
    return ok;
}

void ui_shutdown() {
    ui_gl_release();
    g_ui.screen.reset();
    g_ui.overlays.clear();
}

void ui_set_model(UiModel* m) { g_ui.model = m; g_ui.relayout(); }

void ui_update(const InputState& in, float dt) {
    if (!g_ui.active()) { g_ui.tick(dt); g_ui.touch_arm(in.touch); return; }   // L2n: a finger held while the menu opens is ignored
    UiInput u;
    u.down = in.down;
    u.pressed = in.pressed;
    u.rawPressed = in.rawPressed;
    u.lx = in.lx;
    u.ly = in.ly;    // input_map keeps the Vita's y-down stick axes, like the UI
    u.ry = in.ry;
    u.touch = in.touch;   // L2n front touch (screen px)
    u.tx = in.tx;
    u.ty = in.ty;
    g_ui.update(u, dt);
}

bool ui_active() { return g_ui.active(); }
void ui_tick(float dt) { g_ui.tick(dt); }
bool ui_input_blocked() { return g_ui.input_blocked(); }
void ui_game_started() { g_ui.game_started(); }
void ui_set_transitions(bool on) { g_ui.transitions = on; }

void ui_open_pause() { g_ui.open(make_pause_screen()); }
void ui_open_shop() { g_ui.open(make_shop_screen()); }
void ui_open_inventory() { g_ui.open(make_inventory_screen()); }
void ui_open_select_save() { g_ui.open(make_select_save_screen()); }
void ui_open_new_mine(bool allowExit) { g_ui.open(make_new_mine_screen(allowExit)); }
void ui_open_end_game() { g_ui.open(make_end_game_screen()); }
void ui_show_help() { g_ui.push_overlay(make_help_popup(g_ui.tr("UI popup help"))); }
void ui_show_information(const char* key) { g_ui.information(g_ui.tr(key)); }
void ui_close() { g_ui.open_game(); }

} // namespace mdd_ui
