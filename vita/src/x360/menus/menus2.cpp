// registerMenus2 (see menus2.h). PlayerUnconscious/Reset/FoundCrystal share the base state TeleporterMenu in the C#; the
// dispatch key is the GameState that Minor switches to.
#include "x360/menus/menus2.h"

namespace x360 {

void registerMenus2() {
    menuDispatch[(int)GameState::ShopMenu] = &makeShopMenu;
    menuDispatch[(int)GameState::InventoryMenu] = &makeInventoryMenu;
    menuDispatch[(int)GameState::TutorialScreen] = &makeTutorialScreen;
    menuDispatch[(int)GameState::TeleporterMenu] = &makeTeleporterMenu;
    menuDispatch[(int)GameState::PlayerUnconsciousMenu] = &makePlayerUnconsciousMenu;
    menuDispatch[(int)GameState::PlayerResetMenu] = &makePlayerResetMenu;
    menuDispatch[(int)GameState::FoundCrystalMenu] = &makeFoundCrystalMenu;
}

}  // namespace x360
