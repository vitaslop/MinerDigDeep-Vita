// TutorialScreen.cs port (see tutorial_screen.h). Text is the game's own, byte for byte.
#include "x360/menus/tutorial_screen.h"
#include <cstring>
#include "x360/menus/menu_util.h"
#include <xna/gamepad.h>

namespace x360 {

TutorialScreen::TutorialScreen(Minor& g, GameState previousState) : MenuBase(g, GameState::TutorialScreen, previousState) {
    coolDownTime_ = 0;
    screenNumber_ = 0;
    menuChoice = 0;
}

MenuBase* makeTutorialScreen(Minor& g, GameState previous) {
    TutorialScreen* t = new TutorialScreen(g, previous);
    t->setScreenNumber(g.tutorialScreen);
    return t;
}

int tutorialScreenNumber(const MenuBase* m) {
    if (!m || std::strcmp(m->name(), "tutorial") != 0) return -1;
    return static_cast<const TutorialScreen*>(m)->getScreenNumber();
}

void TutorialScreen::update(float deltaTime) {
    MenuBase::update(deltaTime);
    if (game.keyEscapeHit) game.setGameState(GameState::GameLoop);
    if (game.keyBackPressed) game.setGameState(GameState::MainMenu);
    if (coolDownTime_ > 0) coolDownTime_ -= (int)(deltaTime * 1000.0f);
    if (coolDownTime_ <= 0 && game.keyEnterHit) {
        coolDownTime_ = 500;
        screenNumber_++;
        if (screenNumber_ >= screenCount_) {
            screenNumber_--;
            game.setGameState(GameState::GameLoop);
        }
    }
    if (game.keyStartHit) game.setGameState(GameState::GameLoop);
    if (screenNumber_ < screenCount_ && game.keyBHit) {
        screenNumber_--;
        if (screenNumber_ < 0) {
            screenNumber_++;
            game.setGameState(GameState::MainMenu);
        }
    }
}

std::string TutorialScreen::pageText() const {
    const Player& p = *game.player;
    switch (screenNumber_) {
    case 0: return "Welcome to Miner: Dig Deep.\n";
    case 1: return "\n{sl} Movement\n\n{a} Jump\n\n{x} Dig dirt\n\n{b} Use item\n\n{y} Show inventory";
    case 2: return "This is the shop.\n\n{x} to enter.\n\nResources you have mined can be sold here.\n\nItems can also be bought to help you mine.\n";
    case 3: return "Save your game by pressing {x} on your tent.\n";
    case 4: return "The grass you are standing on cannot be dug.\n";
    case 5: return "Make sure that you keep your lantern's \nkerosene from running low.\n\nDigging in the dark can be dangerous,\nand it's hard to see what to dig.\n";
    case 6: return "This is the mine entrance.\n\nTo dig, move the {sl} in the direction you wish \nto dig and press {x}.\n";
    case 7: return "Remember, it pays to think about getting\nout of the mine before you dig too deep.\n\n\nYou can climb on to ledges by moving\nthe {sl} to the top left or top right.\n\n\nIf you do get stuck in the mine press{tl} and {tr} \ntogether.\n";
    case 8: return "The drill allows for continuous digging.\nIn order for the drill to operate,\nit must have fuel in its tank,\nso be sure to buy some.\n";
    case 9: return "The pick allows you to dig any soft dirt\nand resources such as ore.\nUse the {sl} to choose the direction to dig in,\nthen {x} to dig.\n\nRemember: You can only jump so high, so a\nladder is useful.\n";
    case 10: return "The ladder is an item that can be\nbuilt inside your mine.\n\nYou can tell whether you will be able to build your\nladder by the red or green indicator shown.\n\nYou cannot jump while on a ladder.\n";
    case 11: return "The elevator can be built inside your mine.\nOnce built, it will dig down until it\nreaches its length limit.\nWhen you are on the elevator its platform can be\n moved using {sr}.\n\nWhen you are not on the elevator's platform\na platform will appear at the top of the lift\nfor you to stand on while you wait.\n";
    case 12: return "The Grabhook can be used in the mine to\nmove upwards.\nThe chain will shoot up from the player\nuntil the roof is hit.\nWhen the grabhook is attatched to the roof,\nit will drag you up.\n";
    case 13: return "Teleporter.";
    case 14: return "You have found part of a blueprint for an\nadvanced new tool.\nIf you can find the other four pieces,\nthe shop will be able to sell you the tool\nthat the blueprints describe.\n";
    case 15: {
        Item item(Items::PickAxeMedium), item2(Items::PickAxeLarge);
        if (p.getItem(Items::PickAxeMedium) == -1)
            return "You have all the pieces of the blueprint!\n\nWhen you purchase a " + item.name + " then\nthe " + item2.name +
                   " will be available in the shop.\nThis new pick axe is required to break through\nthe ice barrier in the mine.\n";
        return "You have all the pieces of the blueprint!\n\nThe " + item2.name +
               " is now available in the shop,\nand is needed to get through the ice barrier\nin the mine.\n";
    }
    case 16: {  // sic: the C# tests the pick axe here too
        Item item3(Items::DrillMedium), item4(Items::DrillFast);
        if (p.getItem(Items::PickAxeMedium) == -1)
            return "You have all the pieces of the blueprint!\n\nWhen you purchase a " + item3.name + " then\nthe " + item4.name +
                   " will be available in the shop.\nThis new drill is required to break through\nthe ice barrier in the mine.\n";
        return "You have all the pieces of the blueprint!\n\nThe " + item4.name +
               " is now available in the shop,\nand is needed to get through the ice barrier\nin the mine.\n";
    }
    case 17:
        return p.getItem(Items::PickAxeLarge) == -1
                   ? "This ice barrier can only be dug by a pick\nmade of a certain metal.\nTo get this pick and go deeper in the mine,\nfind the pieces of the blueprints in the mine.\n"
                   : "This ice barrier can be dug by your pick.\n";
    case 18: return "Warning: Move carefully.\n\nYou are approaching an area that has large\npits that you could fall in.\n\nThey are not clearly visible and are only\nrevealed by lantern light.\n";
    case 19:
        return !(p.position.X > (float)(worldWidth / 2 * tileSize))
                   ? "At your current depth, there is a\nteleportation device.\nIf you travel to the right you should\nfind it.\n"
                   : "At your current depth, there is a\nteleportation device.\nIf you travel to the left you should\nfind it.\n";
    case 20: return "You can no longer build elevators after this\ndepth as the dirt down here is too hard for\nthem to operate.\n";
    case 21:
        return (p.getItem(Items::DrillFast) == -1 && p.getItem(Items::DrillColossal) == -1 && p.getItem(Items::DrillGigantic) == -1 &&
                p.getItem(Items::DrillLaser) == -1)
                   ? "This ice barrier can only be dug by a\ndrill made of titanium.\n\n\nTo get this drill and go deeper in the mine,\nfind the pieces of the blueprint in the mine.\n"
                   : "This ice barrier can be dug with your drill.\n";
    case 22: return "Remember, if you get stuck in the mine press\n{tl} and {tr} together.\n";
    default: return "";
    }
}

void TutorialScreen::draw(xna::SpriteBatch& sb, int elapsedMs) {
    Minor& g = game;
    const int W = g.getScreenWidth(), H = g.getScreenHeight();
    g.drawGame(elapsedMs);
    const xna::Color white = xna::Color::White();
    xna::Rectangle val((int)(0.1f * (float)W), (int)(0.1f * (float)H), (int)(0.8f * (float)W), (int)(0.8f * (float)H));
    g.begin(sb);
    sb.Draw(g.menuTexture, val, xna::Color(0, 0, 0, 192));
    if (screenNumber_ == 1) menuText(g, sb, 16, "Controls", xna::Vector2((0.1f + 0.01f) * (float)W, 0.12f * (float)H), white);
    std::string text = pageText();
    if (!text.empty()) {
        xna::Vector2 m = g.stringMeasure(16, text);
        g.drawString(sb, 16, text, xna::Vector2(((float)W - m.X) * 0.5f, (float)H * 0.45f - m.Y * 0.5f), white);
    }
    if (screenNumber_ <= 7) g.drawString(sb, 18, "{start} Skip", xna::Vector2((float)W * 0.43f, (float)H * 0.85f), white);
    uint8_t b = coolDownTime_ > 0 ? 128 : 255;
    g.drawString(sb, 18, "{a} Next", xna::Vector2((float)W * 0.78f, (float)H * 0.85f), xna::Color(255, 255, 255, b));
    if (screenNumber_ <= 7) g.drawString(sb, 18, "{b} Back", xna::Vector2((float)W * 0.1f, (float)H * 0.85f), white);
    sb.End();
}

}  // namespace x360
