// TeleporterMenu.cs port (moved here from the K8 slice stub, same code).
#include "x360/menus/teleporter_menu.h"

namespace x360 {

TeleporterMenu::TeleporterMenu(Minor& g, GameState previousState) : MenuBase(g, GameState::TeleporterMenu, previousState) {
    menuChoice = 0;
}

MenuBase* makeTeleporterMenu(Minor& g, GameState previous) { return new TeleporterMenu(g, previous); }

void TeleporterMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    if (game.keyEnterHit) {
        game.player->teleport();
        game.player->DiedByTeleporter = true;
        game.setGameState(previousState);
    }
    if (game.keyBackHit || game.keyBHit) game.setGameState(previousState);
}

void TeleporterMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    game.drawGame(elapsedMs);
    game.begin(sb);
    game.drawMessage(sb, xna::Vector2(0.8f, 0.4f),
                     "Do you wish to teleport with\nyour resources to the surface?\n\n\n\n{a} Continue\n{b} Back", transition);
    sb.End();
}

}  // namespace x360
