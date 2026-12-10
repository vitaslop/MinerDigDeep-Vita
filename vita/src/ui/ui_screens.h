// The game's menu screens and popups, ported from decomp/MainAssembly (one class per VC, in ui_screens.cpp).
#pragma once
#include <functional>
#include <string>

namespace mdd_ui {

class Screen;

Screen* make_popup_confirmation(const std::string& text, std::function<void()> confirm, std::function<void()> cancel);
Screen* make_popup_information(const std::string& text, std::function<void()> onClose);
Screen* make_help_popup(const std::string& text);
Screen* make_pause_screen();
Screen* make_options_screen();
enum ControlsBack { CONTROLS_BACK_INFO, CONTROLS_BACK_OPTIONS };
Screen* make_controls_screen(ControlsBack back);
Screen* make_change_controls_screen();   // L2l
Screen* make_info_screen();
Screen* make_shop_screen();
Screen* make_inventory_screen();
Screen* make_select_save_screen();
Screen* make_new_mine_screen(bool allowExit);
Screen* make_end_game_screen();

} // namespace mdd_ui
