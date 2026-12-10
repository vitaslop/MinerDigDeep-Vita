// Menu UI of Miner: Dig Deep on the Vita (card F1a). Retained screens ported from the C# VCs, drawn over the world.
// Integration (card G1, main.cpp): ui_init once after render_init; each frame ui_update(input, dt) and, after
// render_end_frame, ui_draw(). While ui_active() the game ignores its own input (the original pauses in menus).
#pragma once
#include "../input.h"
#include "ui_model.h"

namespace mdd_ui {

class Ui;

// packDir with trailing slash. locale "en" or "zh-Hant" (REF_save_audio_i18n: system language). Loads sprites.json,
// ui.json, fonts and strings (no GL work; textures load lazily in ui_draw). False + *err when the pack lacks UI data
// (run vita/tools/convert/convert_ui.py).
bool ui_init(const char* packDir, const char* locale, UiModel* model, int screenW, int screenH, const char** err);
// L2e: pure mapping of SCE_SYSTEM_PARAM_LANG_* to a locale: traditional Chinese (id 10) -> "zh-Hant", else "en".
const char* ui_locale_for_system_lang(int sceLang);
// Locale for ui_init: file switch dataDir+"switch_steam_locale_zh" / "_en" wins, else the Vita system language
// (sceAppUtil, weak-linked: "en" when unavailable). dataDir with trailing slash.
const char* ui_pick_locale(const char* dataDir);
void ui_shutdown();
void ui_set_model(UiModel* model);
void ui_update(const InputState& in, float dt);   // does nothing while no menu is open
bool ui_active();                                  // a screen or popup is open
// GAME: H7 ViewControllerManager fades
void ui_tick(float dt);                            // frames without a menu (ui_update ticks on menu frames)
bool ui_input_blocked();                           // IsInputBlocked: a screen or popup is still fading in
void ui_game_started();                            // session start: GameScreen on the stack, HUD fades in
void ui_set_transitions(bool on);
void ui_draw();                                    // vitaGL; pixel projection of its own; no-op when inactive
class Hud;
Hud& ui_hud();                                     // in-game HUD state (ui_hud.h), fed by the game each frame
void ui_draw_hud();                                // vitaGL; draws the HUD (pixel projection of its own)
int ui_prewarm_hud();   // P4b: decode + upload the textures the HUD draws (no drawing); returns textures bound

// What the game opens (GameScreen / GameController in the original).
void ui_open_pause();
void ui_open_shop();
void ui_open_inventory();
void ui_open_select_save();
void ui_open_new_mine(bool allowExit);   // false on first boot without saves
void ui_open_end_game();
void ui_show_help();                      // HelpPopup ("UI popup help")
void ui_show_information(const char* key);// PopupInformation with a table string
void ui_close();                          // back to the game (GameScreen)
Ui& ui_instance();                        // for tests and the demo
// GAME: H9g a port-added string (PortText in ui_text.h: PT_SAVE_NOT_LOADED, PT_SAVE_BACKUP_LOADED, PT_360_VERSION,
// PT_360_CONFIRM) in the loaded locale, English fallback
const char* ui_port_text(int id);

// Test mode behind <dataDir>switch_ui_demo: a fake inventory (real Shop/PlayerInventory rules) and saves list,
// starting at the pause screen; START reopens it, SELECT cycles Shop / Inventory / SelectSave / NewMine / EndGame.
bool ui_demo_enabled(const char* dataDir);
// Call once per frame between the frame clear and the swap; initialises itself on the first call.
void ui_demo_frame(const char* packDir, const InputState& in, float dt);

} // namespace mdd_ui
