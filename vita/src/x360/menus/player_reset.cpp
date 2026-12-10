// PlayerResetMenu.cs port (moved here from the K8 slice stub, same code).
#include "x360/menus/player_reset.h"

namespace x360 {

PlayerResetMenu::PlayerResetMenu(Minor& g, GameState previousState) : MenuBase(g, GameState::TeleporterMenu, previousState) {}

MenuBase* makePlayerResetMenu(Minor& g, GameState previous) { return new PlayerResetMenu(g, previous); }

void PlayerResetMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    Player& p = *game.player;
    if (game.keyEnterHit) {
        p.kill();
        p.DiedByBoulder = false;
        p.DiedByFall = false;
        p.DiedByTeleporter = false;
        p.isDead = false;
        game.setGameState(previousState);
    }
    if (game.keyBackHit || game.keyBHit) game.setGameState(previousState);
}

void PlayerResetMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    game.drawGame(elapsedMs);
    game.begin(sb);
    game.drawMessage(sb, xna::Vector2(0.8f, 0.4f),
                     "By waiting for rescue\nyou will lose your mined resources,\nbut return to the surface.\n\n\n{a} Continue\n{b} Back",
                     transition);
    sb.End();
}

}  // namespace x360
