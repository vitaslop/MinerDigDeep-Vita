// HelpScreen.cs port (15 pages; texts verbatim).
#include "x360/menus/help_screen.h"
#include <cstring>

namespace x360 {
namespace {

const char* const kPages[16] = {
    nullptr,
    "{sl} Movement\n\n{a} Jump\n\n{x} Dig dirt\n\n{b} Use item\n\n{y} Show inventory\n",
    "This is the shop.\n\n{x} to enter.\n\nResources you have mined can be sold here.\n\nItems can also be bought to help you mine.\n",
    "Save your game by pressing {x} on your tent.\n",
    "The grass above ground cannot be dug.\n",
    "Make sure that you keep your lantern's \nkerosene from running low.\n\nDigging in the dark can be dangerous,\nand it's hard to see what to dig.\n",
    "This is the mine entrance.\n\nTo dig, move the {sl} in the direction you wish \nto dig and press {x}.\n",
    "Remember, it pays to think about getting\nout of the mine before you dig too deep.\n\n\nYou can climb on to ledges by moving\nthe {sl} to the top left or top right.\n\n\nIf you do get stuck in the mine press{tl} and {tr} \ntogether.\n",
    "Be careful when digging out large open areas.\nIf an area is dug out too much in one place,\nthen it can cave in, filling with dirt.\nBefore there is a cave in, there are warning\ntremors.\n",
    "The drill allows for continuous digging.\nIn order for the drill to operate,\nit must have fuel in its tank,\nso be sure to buy some.\n",
    "The pick allows you to dig any soft dirt\nand resources such as ore.\nUse the {sl} to choose the direction to dig in,\nthen {x} to dig.\n\nRemember: You can only jump so high, so a\nladder is useful.\n",
    "The ladder is an item that can be\nbuilt inside your mine.\n\nYou can tell whether you will be able to build your\nladder by the red or green indicator shown.\n\nYou cannot jump while on a ladder.\n",
    "The elevator can be built inside your mine.\nOnce built, it will dig down until it\nreaches its length limit.\nWhen you are on the elevator its platform can be\n moved using {sr}.\n\nWhen you are not on the elevator's platform\na platform will appear at the top of the lift\nfor you to stand on while you wait.\n",
    "The Grab hook can be used in the mine to\nmove upwards.\nThe chain will shoot up from the player\nuntil the roof is hit.\nWhen the grab hook is attatched to the roof,\nit will drag you up.\n",
    "When all the pieces of a blueprint have been found,\nthe shop is able to build new advances in\nequipment to sell to you.\nBlueprint pieces can be found in the mine.\nThey are surrounded by glow of light.\n",
    "Boulders found under ground will fall when\nthere is nothing underneath to support them.\nBe carefull when digging around them.\n",
};

class HelpScreen : public MenuBase {
public:
    HelpScreen(Minor& g, GameState prev) : MenuBase(g, GameState::HelpScreen, prev) { menuChoice = 0; }
    int getScreenNumber() const { return screenNumber_; }

    void update(float dt) override {
        MenuBase::update(dt);
        if (game.keyEscapeHit) game.setGameState(GameState::MainMenu);
        if (xna::GamePad::GetState(xna::PlayerIndex::One).Back()) game.setGameState(GameState::MainMenu);
        if (coolDownTime_ > 0) coolDownTime_ -= (int)(dt * 1000.0f);
        if (coolDownTime_ <= 0 && game.keyEnterHit) {
            coolDownTime_ = 500;
            screenNumber_++;
            if (screenNumber_ >= kScreenCount) game.setGameState(GameState::MainMenu);
        }
        if (game.keyStartHit) game.setGameState(GameState::MainMenu);
        if (screenNumber_ < kScreenCount && game.keyBHit) {
            screenNumber_--;
            if (screenNumber_ < 1) game.setGameState(GameState::MainMenu);
        }
    }

    void draw(xna::SpriteBatch& sb, int ms) override {
        game.drawGame(ms);  // sic: Minor.Draw already drew the game for this state; the C# draws it twice
        const float W = (float)game.getScreenWidth(), H = (float)game.getScreenHeight();
        xna::Color white = xna::Color::White();
        xna::Rectangle r((int)(0.1f * W), (int)(0.1f * H), (int)(0.8f * W), (int)(0.8f * H));
        game.begin(sb);
        sb.Draw(game.menuTexture, r, xna::Color(0, 0, 0, 192));
        if (screenNumber_ == 1)
            drawText(sb, game, 16, "Controls", xna::Vector2((0.1f + 0.01f) * W, 0.12f * H), white);
        const char* text = screenNumber_ >= 1 && screenNumber_ < kScreenCount ? kPages[screenNumber_] : "";
        if (text && text[0]) {
            xna::Vector2 m = game.stringMeasure(16, text);
            game.drawString(sb, 16, text, xna::Vector2((W - m.X) * 0.5f, H * 0.45f - m.Y * 0.5f), white);
        }
        game.drawString(sb, 18, "{start} Skip", xna::Vector2(W * 0.43f, H * 0.85f), xna::Color::White());
        uint8_t a = coolDownTime_ > 0 ? 128 : 255;
        game.drawString(sb, 18, "{a} Next", xna::Vector2(W * 0.78f, H * 0.85f), xna::Color(255, 255, 255, a));
        game.drawString(sb, 18, "{b} Back", xna::Vector2(W * 0.1f, H * 0.85f), xna::Color(255, 255, 255, 255));
        sb.End();
    }
    const char* name() const override { return "help"; }

private:
    static const int kScreenCount = 16;
    int coolDownTime_ = 0;
    int screenNumber_ = 1;
};

}  // namespace

MenuBase* makeHelpScreen(Minor& g, GameState prev) { return new HelpScreen(g, prev); }

int helpScreenNumber(const MenuBase* m) {
    if (!m || std::strcmp(m->name(), "help") != 0) return 0;
    return static_cast<const HelpScreen*>(m)->getScreenNumber();
}

}  // namespace x360
