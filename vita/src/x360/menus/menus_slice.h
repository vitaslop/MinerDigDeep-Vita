// K8 slice menus: a minimal pause menu (MainMenu state), save/load to game0.sav, item cycling for the inventory, and
// stubs for the screens K9/K11 port; plus the three small 360 screens gameplay needs (unconscious, reset, teleporter),
// ported as they are. Real menus replace these through Minor's menuDispatch table.
#pragma once
#include "x360/menus/menu_base.h"

namespace x360 {

MenuBase* makeStubMenu(Minor& game, GameState state, GameState previous);
extern const char* kSlotFile;              // "game0.sav": the slot the slice saves and loads

}  // namespace x360
