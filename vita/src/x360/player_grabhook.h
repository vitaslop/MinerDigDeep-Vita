// Grabhook (D360 Grabhook.cs): the player's grab hook (state machine, launch/stop, update, draw, save/load).
// Ported with the Player (K5) because the player save and update need it; K10 may move it to grabhook.* unchanged.
#pragma once
#include <memory>
#include "x360/obj.h"
#include "x360/world.h"
#include <xna/sound.h>
#include <xna/texture.h>

namespace xna { class ContentManager; }

namespace x360 {

class Player;

enum class GrabHookState : int { goingUp, pullingUp, fallingDown, attached, notInUse };

class Grabhook : public Obj {
public:
    World* world = nullptr;
    Grabhook(Player* player, World* world);
    static void LoadContent(xna::ContentManager& content);
    void setMaxLength(int maxLength) { maxLength_ = maxLength * kTileSize; }
    void launch();
    void stop() { state_ = GrabHookState::notInUse; }
    void update(float deltaTime) override;
    bool isInUse() const { return state_ != GrabHookState::notInUse; }
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) override;
    void saveData(xna::BinaryWriter& w) const;
    void loadData(xna::BinaryReader& r);
    void pauseSounds();
    void resumeSounds();
    GrabHookState state() const { return state_; }
    int maxLength() const { return maxLength_; }  // trace access
private:
    static const xna::Texture2D* cableTexture_;
    static const xna::Texture2D* hookTexture_;
    static const xna::Texture2D* grabHookTexture_;
    Player* player_;
    GrabHookState state_;
    std::unique_ptr<xna::SoundEffectInstance> chainMoveSound_;
    int maxLength_ = 0;
    int speed_ = 3;
};

}  // namespace x360
