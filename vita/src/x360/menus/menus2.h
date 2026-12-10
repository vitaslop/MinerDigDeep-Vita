// K11 in-game screens: shop, inventory, tutorial, teleporter, unconscious, reset, found crystal (end scenes).
// registerMenus2() fills menuDispatch for them (call once at start, next to K9's registerMenus1()).
#pragma once
#include "x360/menus/found_crystal.h"
#include "x360/menus/inventory_menu.h"
#include "x360/menus/player_reset.h"
#include "x360/menus/player_unconscious.h"
#include "x360/menus/shop_menu.h"
#include "x360/menus/teleporter_menu.h"
#include "x360/menus/tutorial_screen.h"

namespace x360 {

void registerMenus2();

}  // namespace x360
