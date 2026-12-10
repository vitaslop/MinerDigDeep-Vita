#include "x360/sprite.h"
#include "x360/obj.h"

namespace x360 {

float Sprite::scale = 1.0f;

Sprite::Sprite() : colour_(xna::Color::White()) { scale = kGameScale; }

void Sprite::play(const Animation* a) {
    if (a != anim_) {
        anim_ = a;
        elapsedTime_ = 0.0f;
        currentFrame_ = 0;
        animOver_ = false;
    }
}

void Sprite::draw(xna::SpriteBatch& sb, xna::Vector2 position, xna::SpriteEffects fx) const {
    if (!anim_) return;  // C#: NotSupportedException("Animation not given.")
    xna::Rectangle src(currentFrame_ * anim_->getFrameWidth(), 0, anim_->getFrameWidth(), anim_->getFrameHeight());
    sb.Draw(anim_->getTexture(), position, &src, colour_, 0.0f, xna::Vector2(0.0f, 0.0f), scale, fx, 0.0f);
}

void Sprite::update(float deltaMS) {
    if (!anim_) return;  // C#: NotSupportedException
    if (deltaMS <= 0.0f) return;
    deltaMS *= speed_;
    elapsedTime_ += deltaMS;
    if (elapsedTime_ >= anim_->getFrameTime()) {
        int num = (int)(elapsedTime_ / anim_->getFrameTime());
        elapsedTime_ -= (float)num * anim_->getFrameTime();
        int num2 = currentFrame_ + num;
        animOver_ = false;
        if (!anim_->getLooping() && num2 >= anim_->getFrameCount()) {
            num2 = anim_->getFrameCount() - 1;
            animOver_ = true;
        }
        currentFrame_ = num2 % anim_->getFrameCount();
    }
}

}  // namespace x360
