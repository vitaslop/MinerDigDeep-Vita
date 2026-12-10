// FoundCrystalMenu (D360 FoundCrystalMenu.cs + EndScenes.cs): the ending. Fade to black, fade in on fireworks over the
// camera fly-up, A/Start shows the choice (X surface, Y new mine keeping items, B stay) and grants $10,000,000.
// Minor keeps the music voices private: K8/main360 sets the three hooks (null = silent, the host tests run without).
#pragma once
#include "x360/menus/menu_base.h"
#include "x360/minor.h"
#include "x360/particle.h"

namespace x360 {

struct CrystalHooks {
    void (*stopAllMusic)(Minor&) = nullptr;   // ctor: belowMusicInstance / aboveMusicInstance .Stop() and = null
    void (*startFinalMusic)(Minor&) = nullptr;  // aboveMusicInstance = finalMusic.Play(1, 0, 0, false) (called once)
    void (*stopFinalMusic)(Minor&) = nullptr;   // aboveMusicInstance.Stop() when the choice is made
};
CrystalHooks& crystalHooks();

enum class EndScenes : int { FadeToBlack, FadeFromBlack, FireWorks, MessageDisplay };

class FoundCrystalMenu : public MenuBase {
public:
    FoundCrystalMenu(Minor& game, GameState previousState);
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, int elapsedMs) override;
    const char* name() const override { return "foundcrystal"; }
    bool moveCamera() const { return currentScene_ != EndScenes::FadeToBlack; }  // Minor.drawGame camera fly-up
    EndScenes scene() const { return currentScene_; }
    int particleCount() const { return partSys_.count(); }
    bool givenMoney() const { return givenMoney_; }

private:
    void createFireWork(xna::Vector2 position, xna::Color colour);
    int coolDown_ = 0;
    bool givenMoney_ = false;
    float fadeAmount_ = 0.0f;
    EndScenes currentScene_ = EndScenes::FadeToBlack;
    ParticleSystem partSys_;
    bool finalStarted_ = false;
};

MenuBase* makeFoundCrystalMenu(Minor& game, GameState previous);
// For Minor.drawGame: FoundCrystalMenu.moveCamera() of `m`; false when `m` is not the end scene.
bool foundCrystalMovesCamera(const MenuBase* m);

}  // namespace x360
