// MainMenu.cs (trial/purchase paths dropped: the Vita port is the full game). Also hosts registerMenus1 and the hooks.
#pragma once
#include "x360/menus/menus1_common.h"
namespace x360 {
MenuBase* makeMainMenu(Minor& game, GameState previous);
}
