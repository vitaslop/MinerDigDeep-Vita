// Port of D360 Grabhook.cs.
#include "x360/player_grabhook.h"
#include "x360/player.h"
#include <xna/content.h>
#include <xna/sprite_batch.h>

namespace x360 {

const xna::Texture2D* Grabhook::cableTexture_ = nullptr;
const xna::Texture2D* Grabhook::hookTexture_ = nullptr;
const xna::Texture2D* Grabhook::grabHookTexture_ = nullptr;

Grabhook::Grabhook(Player* player, World* world) : world(world), player_(player), state_(GrabHookState::notInUse) {
    size.X = (float)(kTileSize / 4);
    size.Y = 0.0f;
    position = player->position + size / 2.0f;
    setMaxLength(3);
}

void Grabhook::LoadContent(xna::ContentManager& c) {
    cableTexture_ = c.Load<xna::Texture2D>("items/rope");
    hookTexture_ = c.Load<xna::Texture2D>("items/hook");
    grabHookTexture_ = c.Load<xna::Texture2D>("items/grabHookItem");
}

static std::unique_ptr<xna::SoundEffectInstance> playChain(const xna::SoundEffect* fx) {
    if (!fx) return nullptr;
    std::unique_ptr<xna::SoundEffectInstance> inst(new xna::SoundEffectInstance(fx));
    inst->IsLooped = true;
    inst->SetVolume(0.55f);
    inst->Play();
    return inst;
}

void Grabhook::launch() {
    if (state_ != GrabHookState::notInUse) return;
    update(0.0f);
    int num = (int)position.X / kTileSize;
    num *= kTileSize;
    position.X = (float)(num + kTileSize / 2);
    state_ = GrabHookState::goingUp;
    if (playerEnv.launchGrabHookSound) playerEnv.launchGrabHookSound->Play();
    if (!chainMoveSound_ || chainMoveSound_->State() == xna::SoundState::Stopped)
        chainMoveSound_ = playChain(playerEnv.grabHookMoveSound);
}

void Grabhook::update(float deltaTime) {
    Player& p = *player_;
    const float quarter = (float)(kTileSize / 4) * kGameScale;
    if (state_ == GrabHookState::attached) {
        if (chainMoveSound_) {
            chainMoveSound_->Stop();
            chainMoveSound_.reset();
        }
        p.position.X = position.X - p.size.X / 2.0f;
        p.position.Y = position.Y + size.Y;
        p.velocity.Y = 0.0f;
        position.Y -= quarter;
        if (!world->objectMapSolidOverlap(*this)) state_ = GrabHookState::notInUse;
        if (world->isBoulderHittingObject(*this, BoulderType_Rock) || world->isBoulderHittingObject(*this, BoulderType_Dirt)) state_ = GrabHookState::notInUse;
        position.Y += quarter;
        if (p.controls[4] || p.controls[6]) {
            state_ = GrabHookState::notInUse;
            if (p.velocity.X > 1.0f) p.velocity.X = (float)(kTileSize * 4);
            else if (p.velocity.X < -1.0f) p.velocity.X = (float)(-kTileSize * 4);
        }
    } else if (state_ == GrabHookState::fallingDown) {
        position.Y += (float)(speed_ * kTileSize) * deltaTime * 3.0f;
        size.Y -= (float)(speed_ * kTileSize) * deltaTime * 3.0f;
        if (chainMoveSound_) chainMoveSound_->SetPitch(0.1f);
        if (size.Y <= 0.0f) state_ = GrabHookState::notInUse;
    } else if (state_ == GrabHookState::goingUp) {
        if (size.Y > (float)(maxLength_ + (kTileSize - (int)p.size.Y))) state_ = GrabHookState::fallingDown;
        if (chainMoveSound_) chainMoveSound_->SetPitch(0.0f);
        position.Y -= (float)(speed_ * kTileSize) * deltaTime;
        size.Y += (float)(speed_ * kTileSize) * deltaTime;
        p.velocity.X = 0.0f;
        if (p.velocity.Y > (float)kTileSize * 1.8f) {
            state_ = GrabHookState::notInUse;
            return;
        }
        p.position.Y = position.Y + size.Y;
        if (world->objectMapSolidOverlap(*this)) {
            int num = (int)position.Y / kTileSize;
            num++;
            num *= kTileSize;
            position.Y = (float)num;
            size.Y = p.position.Y - position.Y;
            if (playerEnv.digDirtSound[0]) playerEnv.digDirtSound[0]->Play();
            state_ = GrabHookState::pullingUp;
        }
        if (world->isBoulderHittingObject(*this, BoulderType_Rock) || world->isBoulderHittingObject(*this, BoulderType_Dirt)) state_ = GrabHookState::notInUse;
        p.position.X = position.X - p.size.X / 2.0f;
    } else if (state_ == GrabHookState::pullingUp) {
        size.Y -= (float)(speed_ * kTileSize) * deltaTime;
        if (size.Y <= 0.0f) {
            size.Y = 0.0f;
            state_ = GrabHookState::attached;
        }
        if (chainMoveSound_) chainMoveSound_->SetPitch(-0.1f);
        position.Y -= 16.0f * kGameScale;
        if (!world->objectMapSolidOverlap(*this)) state_ = GrabHookState::notInUse;
        if (world->isBoulderHittingObject(*this, BoulderType_Rock) || world->isBoulderHittingObject(*this, BoulderType_Dirt)) state_ = GrabHookState::notInUse;
        position.Y += 16.0f * kGameScale;
        p.velocity.Y = 0.0f;
        p.position.X = position.X - p.size.X / 2.0f;
        p.position.Y = position.Y + size.Y;
    } else if (state_ == GrabHookState::notInUse) {
        if (chainMoveSound_) {
            chainMoveSound_->Stop();
            chainMoveSound_.reset();
        }
        size.Y = 0.0f;
        position.X = p.position.X + size.X / 2.0f;
        position.Y = p.position.Y;
    }
}

void Grabhook::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    (void)cameraSize;
    if (!cableTexture_) return;
    xna::Rectangle rectangle = getRectangle();
    rectangle.X -= (int)camera.X;
    rectangle.Y -= (int)camera.Y;
    xna::Rectangle value(0, 0, cableTexture_->Width(), rectangle.Height);
    sb.Draw(cableTexture_, rectangle, &value, xna::Color::White());
    if (state_ != GrabHookState::notInUse) {
        const Player& p = *player_;
        rectangle.Height = rectangle.Width;
        sb.Draw(hookTexture_, rectangle, xna::Color::White());
        rectangle.Width = (int)p.size.X;
        rectangle.Height = (int)p.size.Y;
        rectangle.X = (int)p.position.X;
        rectangle.Y = (int)p.position.Y;
        rectangle.X -= (int)camera.X;
        rectangle.Y -= (int)camera.Y;
        if (getRectangle().Height > (int)(p.size.Y / 2.0f)) rectangle.Y -= (int)(p.size.Y / 2.0f);
        else rectangle.Y = getRectangle().Y - (int)camera.Y;
        sb.Draw(grabHookTexture_, rectangle, xna::Color::White());
    }
}

void Grabhook::saveData(xna::BinaryWriter& w) const {
    saveObjData(w);
    w.WriteInt32((int)state_);
    w.WriteInt32(maxLength_);
    w.WriteInt32(speed_);
}

void Grabhook::loadData(xna::BinaryReader& r) {
    loadObjData(r);
    state_ = (GrabHookState)r.ReadInt32();
    maxLength_ = r.ReadInt32();
    speed_ = r.ReadInt32();
}

// No Pause/Resume in the shim's SoundEffectInstance yet (K6): the chain sound keeps playing under menus.
void Grabhook::pauseSounds() {}
void Grabhook::resumeSounds() {}

}  // namespace x360
