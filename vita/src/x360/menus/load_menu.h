// LoadMenu.cs over one fixed storage folder (see save_menu.h).
#pragma once
#include "x360/menus/menus1_common.h"
namespace x360 {
MenuBase* makeLoadMenu(Minor& game, GameState previous);
}
