// SplashScreen.cs port: pad 1 only (no keyboard, no gamer profile); it never calls MenuBase::update, as the C#.
#include "x360/menus/splash.h"

namespace x360 {
namespace {

class SplashScreen : public MenuBase {
public:
    SplashScreen(Minor& g, GameState prev) : MenuBase(g, GameState::SplashScreen, prev) {}

    void update(float dt) override {
        if (!game.player) game.newGame();
        MenuHooks& h = menuHooks();
        if (h.introStart && h.introPlaying && !h.introPlaying(game)) h.introStart(game);
        if (splashFade_ >= 0.0f && splashFade_ <= 1.0f) {
            splashFade_ += dt;
        } else if (xna::GamePad::GetState(xna::PlayerIndex::One).Start()) {
            splashFade_ = 0.0f;
            return;
        }
        if (splashFade_ >= 1.0f) {
            Minor::generalFader = 1.0f;
            game.setGameState(GameState::MainMenu);
        }
    }

    void draw(xna::SpriteBatch& sb, int) override {
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        game.begin(sb);
        drawText(sb, game, 18, "Press Start",
                 xna::Vector2((float)(game.getScreenWidth() / 2) - 64.0f * game.config().screenScale, H * 0.65f),
                 xna::Color(0, 0, 0, 255));
        drawText(sb, game, 14, "Copyright   James Ribaux & Brendan Ribaux   2009", xna::Vector2(W * 0.1f, H * 0.83f),
                 xna::Color(0, 0, 0, 196));
        // (byte)(splashFade * 255) of -1 wraps to 1 in the C#: a barely visible veil, kept.
        sb.Draw(game.dark, xna::Rectangle(0, 0, game.getScreenWidth(), game.getScreenHeight()),
                xna::Color(255, 255, 255, (uint8_t)(int)(splashFade_ * 255.0f)));
        sb.End();
    }
    const char* name() const override { return "splash"; }

private:
    float splashFade_ = -1.0f;
};

}  // namespace

MenuBase* makeSplashScreen(Minor& g, GameState prev) { return new SplashScreen(g, prev); }

}  // namespace x360
