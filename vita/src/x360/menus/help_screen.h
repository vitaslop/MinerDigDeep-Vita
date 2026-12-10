// HelpScreen.cs (15 pages).
#pragma once
#include "x360/menus/menus1_common.h"
namespace x360 {
MenuBase* makeHelpScreen(Minor& game, GameState previous);
// HelpScreen.getScreenNumber (Minor.drawGame moves the camera per page); 0 when m is not the help screen.
int helpScreenNumber(const MenuBase* m);
}
