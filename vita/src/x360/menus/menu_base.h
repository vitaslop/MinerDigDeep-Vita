// MenuBase (D360 MenuBase.cs): the fade-in/out every 360 screen shares. K9/K11 derive the real menus from it.
#pragma once
#include <xna/sprite_batch.h>

namespace x360 {

class Minor;
enum class GameState : int;

class MenuBase {
public:
    static float transitionTime;  // 0.2 s
    MenuBase(Minor& game, GameState state, GameState previousState)
        : game(game), previousState(previousState), state_(state) {}
    virtual ~MenuBase() {}
    GameState getPreviousState() const { return previousState; }
    GameState getState() const { return state_; }
    bool isTransitionOver() const { return transition <= 0.0f && !transitionIn; }
    void setTransitionOut() { transitionIn = false; }
    virtual void update(float deltaTime) {
        if (transitionIn) {
            if (transition < 1.0f) {
                transition += deltaTime / transitionTime;
                if (transition > 1.0f) transition = 1.0f;
            }
        } else if (transition > 0.0f) {
            transition -= deltaTime / transitionTime;
            if (transition < 0.0f) transition = 0.0f;
        }
    }
    virtual void draw(xna::SpriteBatch& sb, int elapsedMs) { (void)sb; (void)elapsedMs; }
    virtual const char* name() const { return "menu"; }

protected:
    float menuChange = 0.0f;
    Minor& game;
    int menuChoice = 0;
    float transition = 0.0f;
    bool transitionIn = true;
    GameState previousState;

private:
    GameState state_;
};

}  // namespace x360
