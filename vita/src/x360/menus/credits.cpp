// CreditsScreen.cs port.
#include "x360/menus/credits.h"

namespace x360 {
namespace {

class CreditsScreen : public MenuBase {
public:
    CreditsScreen(Minor& g, GameState prev) : MenuBase(g, GameState::Credits, prev) { menuChoice = 0; }

    void update(float dt) override {
        MenuBase::update(dt);
        if (game.keyStartHit || game.keyEnterHit || game.keyXHit || game.keyBHit || game.keyBackHit || game.keyEscapeHit)
            game.setGameState(GameState::MainMenu);
    }

    void draw(xna::SpriteBatch& sb, int ms) override {
        game.drawGame(ms);
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        xna::Rectangle r((int)(0.1f * W), (int)(0.1f * H), (int)(0.8f * W), (int)(0.8f * H));
        game.begin(sb);
        sb.Draw(game.menuTexture, r, xna::Color(0, 0, 0, 192));
        drawText(sb, game, 14,
                 "Credits\n\nGame design / Graphics / Programming:\n   Brendan Ribaux\n   James Ribaux\n\nMusic:\n   James "
                 "Ribaux\n\nController button icons created by Jeff aka Sinnix\n\n",
                 xna::Vector2((0.1f + 0.01f) * W, 0.1f * H), xna::Color::White());
        game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.85f), xna::Color::White());
        sb.End();
    }
    const char* name() const override { return "credits"; }
};

}  // namespace

MenuBase* makeCreditsScreen(Minor& g, GameState prev) { return new CreditsScreen(g, prev); }

}  // namespace x360
