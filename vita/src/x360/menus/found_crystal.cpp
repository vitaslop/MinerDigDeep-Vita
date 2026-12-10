// FoundCrystalMenu.cs port (see found_crystal.h). The firework draws from Minor.rnd keep the C# order (angle, speed, then
// the Particle ctor's three draws) so a seeded run matches the 360.
#include "x360/menus/found_crystal.h"
#include <cmath>
#include <cstring>
#include "x360/menus/menu_util.h"
#include "x360/random360.h"

namespace x360 {

CrystalHooks& crystalHooks() {
    static CrystalHooks h;
    return h;
}

FoundCrystalMenu::FoundCrystalMenu(Minor& g, GameState previousState) : MenuBase(g, GameState::TeleporterMenu, previousState) {
    if (crystalHooks().stopAllMusic) crystalHooks().stopAllMusic(g);
    fadeAmount_ = 0.0f;
    currentScene_ = EndScenes::FadeToBlack;
    givenMoney_ = false;
    coolDown_ = 2000;
    menuChoice = 0;
}

MenuBase* makeFoundCrystalMenu(Minor& g, GameState previous) { return new FoundCrystalMenu(g, previous); }

bool foundCrystalMovesCamera(const MenuBase* m) {
    if (!m || std::strcmp(m->name(), "foundcrystal") != 0) return false;
    return static_cast<const FoundCrystalMenu*>(m)->moveCamera();
}

void FoundCrystalMenu::createFireWork(xna::Vector2 position, xna::Color colour) {
    xna::Vector2 val;
    xna::Vector2 gravity(0.0f, 300.0f);
    const int minLife = 700, maxLife = 1000;
    for (int i = 0; i < 170; i++) {
        float num = (float)rnd.NextDouble() * 3.14159274f * 2.0f;  // (float)Math.PI
        float num2 = (float)rnd.NextDouble() * 280.0f + 10.0f;
        val.X = (float)std::cos(num) * num2 * 1.35f;
        val.Y = (float)std::sin(num) * num2;
        Particle p(position, val, val, gravity, minLife, maxLife, PR_NONE, game.fireworkImage, colour, 0.0f);
        partSys_.addParticle(p);
    }
}

void FoundCrystalMenu::update(float deltaTime) {
    MenuBase::update(deltaTime);
    if (coolDown_ > 0) coolDown_ -= (int)(deltaTime * 1000.0f);
    if (currentScene_ == EndScenes::FadeToBlack) {
        if (fadeAmount_ < 1.0f) fadeAmount_ += deltaTime * 0.2f;
        if (fadeAmount_ >= 1.0f) {
            currentScene_ = EndScenes::FadeFromBlack;
            fadeAmount_ = 1.0f;
        }
    } else if (currentScene_ == EndScenes::FadeFromBlack) {
        if (fadeAmount_ > 0.0f) fadeAmount_ -= deltaTime * 0.6f;
        if (fadeAmount_ <= 0.0f) {
            fadeAmount_ = 0.0f;
            currentScene_ = EndScenes::FireWorks;
            coolDown_ = 1000;
        }
    } else if (currentScene_ == EndScenes::FireWorks || currentScene_ == EndScenes::MessageDisplay) {
        if (!finalStarted_) {
            finalStarted_ = true;
            if (crystalHooks().startFinalMusic) crystalHooks().startFinalMusic(game);
        }
        partSys_.update(deltaTime, nullptr);
        if (rnd.NextDouble() < 0.06) {
            xna::Vector2 position;
            position.X = game.getCamera().X + game.getCameraSize().X * (float)rnd.NextDouble();
            position.Y = game.getCamera().Y + game.getCameraSize().Y * (float)rnd.NextDouble();
            if (position.Y < (float)((earthTop - 7) * tileSize)) {
                double d = rnd.NextDouble();
                xna::Color colour = xna::Color::White();
                if (d < 0.1) colour = xna::Color::Red();
                else if (d < 0.2) colour = xna::Color::Blue();
                else if (d < 0.3) colour = xna::Color::Green();
                else if (d < 0.4) colour = xna::Color::Cyan();
                else if (d < 0.5) colour = xna::Color::Crimson();
                else if (d < 0.6) colour = xna::Color::MediumOrchid();
                else if (d < 0.7) colour = xna::Color::MidnightBlue();
                else if (d < 0.8) colour = xna::Color::Honeydew();
                else if (d < 0.9) colour = xna::Color::Goldenrod();
                else if (d <= 1.0) colour = xna::Color::Fuchsia();
                float pan = (position.X - game.getCamera().X) / game.getCameraSize().X;
                pan -= 0.5f;
                menuPlay(Minor::boulderImpactSound, 0.8f, 0.0f, pan);
                createFireWork(position, colour);
            }
        }
        if (currentScene_ == EndScenes::FireWorks) {
            if (game.keyEnterHit || game.keyStartHit) {
                transition = 0.0f;
                currentScene_ = EndScenes::MessageDisplay;
            }
        } else if (currentScene_ == EndScenes::MessageDisplay && coolDown_ <= 0) {
            bool chosen = true;
            if (game.keyYHit) {
                game.foundCrystal = false;
                game.newMine();
                game.setGameState(previousState);
            } else if (game.keyBHit) {
                game.setGameState(previousState);
            } else if (game.keyXHit) {
                game.player->teleport();
                game.setGameState(previousState);
            } else {
                chosen = false;
            }
            if (chosen && crystalHooks().stopFinalMusic) crystalHooks().stopFinalMusic(game);
            if (game.getGameState() != GameState::FoundCrystalMenu && !givenMoney_) {
                givenMoney_ = true;
                game.player->increaseMoney(10000000);
            }
        }
    }
}

void FoundCrystalMenu::draw(xna::SpriteBatch& sb, int elapsedMs) {
    Minor& g = game;
    const int W = g.getScreenWidth(), H = g.getScreenHeight();
    g.drawGame(elapsedMs);
    if (currentScene_ == EndScenes::FireWorks || currentScene_ == EndScenes::MessageDisplay ||
        currentScene_ == EndScenes::FadeFromBlack) {
        g.begin(sb, xna::BlendMode::Alpha);
        g.drawMessage(sb, xna::Vector2(3.0f, 3.0f), "", 1.0f);
        if (currentScene_ == EndScenes::FireWorks)
            g.drawString(sb, 16, "{a} Continue", xna::Vector2((float)W * 0.1f, (float)H * 0.85f), xna::Color::White());
        sb.End();
    }
    if (currentScene_ == EndScenes::FireWorks || currentScene_ == EndScenes::MessageDisplay) {
        g.begin(sb, xna::BlendMode::Additive);
        partSys_.draw(sb, g.getCamera(), g.getCameraSize());
        sb.End();
    }
    if (currentScene_ == EndScenes::MessageDisplay) {
        g.begin(sb);
        g.drawMessage(sb, xna::Vector2(1.0f, 0.45f),
                      "You have found the largest diamond on earth!\n\nYour lifes work is now complete having achieved\nwhat no "
                      "other person ever has!\n\nChoose your next step carefully:\n{x} Return to the surface.\n{y} Start a new "
                      "mine, but retain your items.\n{b} Stay here.\n",
                      transition);
        sb.End();
    }
    if (currentScene_ == EndScenes::FadeToBlack || currentScene_ == EndScenes::FadeFromBlack) {
        g.begin(sb);
        sb.Draw(g.dark, xna::Rectangle(0, 0, W, H), xna::Color(0, 0, 0, (uint8_t)(255.0f * fadeAmount_)));
        sb.End();
    }
}

}  // namespace x360
