// Sprite (D360 Sprite.cs): plays one Animation; update(ms) advances frames exactly as the C# (float elapsed time).
#pragma once
#include "x360/animation.h"
#include <xna/sprite_batch.h>

namespace x360 {

class Sprite {
public:
    static float scale;  // drawn scale; every Sprite ctor sets it to gameScale (the C# does the same)
    Sprite();
    void setColour(xna::Color c) { colour_ = c; }
    xna::Color getColour() const { return colour_; }
    bool isAnimOver() const { return animOver_; }
    float getSpeed() const { return speed_; }
    void setSpeed(float s) { speed_ = s < 0.0f ? -s : s; }
    bool isAnimPlaying(const Animation* a) const { return a == anim_; }
    void play(const Animation* a);
    void draw(xna::SpriteBatch& sb, xna::Vector2 position, xna::SpriteEffects fx) const;
    void update(float deltaMS);
    // Trace/debug access (golden "anim=name:frame:elapsed").
    const Animation* anim() const { return anim_; }
    int currentFrame() const { return currentFrame_; }
    float elapsedTime() const { return elapsedTime_; }
private:
    const Animation* anim_ = nullptr;
    float speed_ = 1.0f;
    float elapsedTime_ = 0.0f;
    int currentFrame_ = 0;
    bool animOver_ = false;
    xna::Color colour_;
};

}  // namespace x360
