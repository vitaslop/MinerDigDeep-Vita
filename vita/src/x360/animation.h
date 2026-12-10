// Animation (D360 Animation.cs): a horizontal strip of frameWidth-wide frames in one texture.
#pragma once
#include <xna/texture.h>

namespace x360 {

class Animation {
public:
    Animation(const xna::Texture2D* texture, float frameTime, bool loop, int frameWidth)
        : texture_(texture), frameTime_(frameTime), loop_(loop), frameWidth_(frameWidth) {}
    // A missing texture (C#: NullReferenceException) counts as one frame so a broken pack cannot divide by zero.
    int getFrameCount() const { return texture_ ? texture_->Width() / frameWidth_ : 1; }
    int getFrameHeight() const { return texture_ ? texture_->Height() : 0; }
    int getFrameWidth() const { return frameWidth_; }
    void setFrameWidth(int w) { frameWidth_ = w; }
    bool getLooping() const { return loop_; }
    float getFrameTime() const { return frameTime_; }
    const xna::Texture2D* getTexture() const { return texture_; }
private:
    const xna::Texture2D* texture_;
    float frameTime_;
    bool loop_;
    int frameWidth_;
};

}  // namespace x360
