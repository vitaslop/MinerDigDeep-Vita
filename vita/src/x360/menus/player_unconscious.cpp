// PlayerUnconsciousMenu.cs port (moved here from the K8 slice stub, same code and text).
#include "x360/menus/player_unconscious.h"

namespace x360 {

PlayerUnconsciousMenu::PlayerUnconsciousMenu(Minor& g, GameState previousState)
    : MenuBase(g, GameState::TeleporterMenu, previousState) {
    menuChoice = 0;
}

MenuBase* makePlayerUnconsciousMenu(Minor& g, GameState previous) { return new PlayerUnconsciousMenu(g, previous); }

void PlayerUnconsciousMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    Player& p = *game.player;
    if (p.DiedByTeleporter) {
        game.setGameState(previousState);
        p.isDead = false;
    }
    if (game.keyEnterHit) {
        p.DiedByBoulder = false;
        p.DiedByFall = false;
        p.DiedByTeleporter = false;
        p.isDead = false;
        game.setGameState(previousState);
    }
}

void PlayerUnconsciousMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    game.drawGame(elapsedMs);
    Player& p = *game.player;
    game.begin(sb);
    sb.Draw(game.dark, xna::Rectangle(-100, 0, game.getScreenWidth() * 3, game.getScreenHeight()),
            xna::Color(0, 0, 0, (uint8_t)(255.0f * transition)));
    std::string text;
    if (!p.DiedByTeleporter) {
        if (p.getLanternOilAmount() < 10) {
            if (p.DiedByBoulder) text = "Digging under boulders in the\ndark is dangerous.";
            if (p.DiedByFall) text = "You have fallen from a great\nheight in the dark.";
        } else {
            if (p.DiedByBoulder) text = "You were hit by a falling boulder.";
            if (p.DiedByFall) text = "You have fallen from a great height.";
        }
        game.drawMessage(sb, xna::Vector2(1.0f, 1.0f),
                         "\n\n" + text +
                             "\nYou have fallen unconscious.\n\nFortunately you have been rescued and\nreturned to the "
                             "surface.\n\nUnfortunately the resources you\nmined have been lost.\n\n\n{a} Continue",
                         transition);
    } else {
        game.setGameState(previousState);
        p.isDead = false;
    }
    if (!transitionIn)
        sb.Draw(game.dark, xna::Rectangle(0, 0, game.getScreenWidth(), game.getScreenHeight()),
                xna::Color(255, 255, 255, (uint8_t)(255.0f * transition)));
    sb.End();
}

}  // namespace x360
