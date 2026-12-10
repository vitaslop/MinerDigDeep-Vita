// Hand port of D360 Rope.cs (manualControl = true path; the keyboard arrows are never pressed on the Vita).
#include "x360/rope.h"
#include <cmath>
#include <cstdlib>
#include "x360/player.h"
#include "x360/tiles.h"
#include <xna/content.h>
#include <xna/gamepad.h>

namespace x360 {

int Rope::width_ = 6;
const xna::Texture2D* Rope::texture_ = nullptr;
const xna::Texture2D* Rope::machineTexture_ = nullptr;
const xna::Texture2D* Rope::sproketTexture_ = nullptr;
const xna::Texture2D* Rope::platformTexture_ = nullptr;
Animation Rope::ropeAnim_(nullptr, 200.0f, true, 32);

// C#: the ctor's depth loop (for i = getTopY(); i < getEndY(); ...) starts with depth 0, so it never runs: depth = 0.
Rope::Rope(int topX, int topY, int maxDepth, World* world)
    : PlayerCalling(false), PlayerOn(false), TopPlatformExist(true), topX_(topX), topY_(topY), depth_(0.0f),
      maximumDepth_(kTileSize * maxDepth), world_(world), elevator_(this, 0.1f) {
    ropeSprite_.play(&ropeAnim_);
    isRunning_ = false;
}

void Rope::saveData(xna::BinaryWriter& w) const {
    w.WriteInt32(topX_);
    w.WriteInt32(topY_);
    w.WriteDouble((double)depth_);
    w.WriteInt32(maximumDepth_);
    w.WriteInt32(width_);
    w.Write(isRunning_);
    elevator_.saveData(w);
}

void Rope::loadData(xna::BinaryReader& r) {
    topX_ = r.ReadInt32();
    topY_ = r.ReadInt32();
    depth_ = (float)r.ReadDouble();
    maximumDepth_ = r.ReadInt32();
    width_ = r.ReadInt32();
    isRunning_ = r.ReadBoolean();
    elevator_.loadData(r);
}

void Rope::LoadContent(xna::ContentManager& c) {
    Elevator::LoadContent(c);
    texture_ = c.Load<xna::Texture2D>("items/rope");
    machineTexture_ = c.Load<xna::Texture2D>("items/elevator_frame");
    sproketTexture_ = c.Load<xna::Texture2D>("items/sproket");
    platformTexture_ = c.Load<xna::Texture2D>("items/elevator");
    ropeAnim_ = Animation(c.Load<xna::Texture2D>("items/Rope_original"), 200.0f, true, 32);
}

static bool ropeStops(TILE_TYPE t) {  // blueprints and teleporters are never dug by a rope
    return t == BLUE_PRINT_1_1 || t == BLUE_PRINT_1_2 || t == BLUE_PRINT_1_3 || t == BLUE_PRINT_1_4 || t == BLUE_PRINT_1_5 ||
           t == BLUE_PRINT_2_1 || t == BLUE_PRINT_2_2 || t == BLUE_PRINT_2_3 || t == BLUE_PRINT_2_4 || t == BLUE_PRINT_2_5 ||
           t == TELEPORTER;
}

void Rope::move(float downAmount) {
    (void)downAmount;
    World& world = *world_;
    depth_ = -1.0f;
    int num = topY_;
    while (depth_ < -0.5f) {
        if (world.mapSolidCollision(getTopX(), num * kTileSize + kTileSize / 2, 2, 2) ||
            world.mapCollision(getTopX(), num * kTileSize + kTileSize / 2, 2, 2, 22))
            depth_ = (float)((num - topY_ - 1) * kTileSize);
        num++;
    }
    if (depth_ < (float)maximumDepth_) {
        TILE_TYPE tile = world.getTile(getTopX(), getEndY());
        if (!ropeStops(tile)) {
            int num2 = getEndY();
            while (world.getTile(getTopX(), num2) == ROCK) {
                num2 += kTileSize;
                if (num2 > (worldHeight - 1) * kTileSize) {
                    num2 = (worldHeight - 1) * kTileSize;
                    break;
                }
                if (num2 - getTopY() > maximumDepth_) {
                    num2 = getTopY() + maximumDepth_;
                    break;
                }
                if (num2 > (worldHeight - 400) * kTileSize) {
                    num2 = (worldHeight - 400) * kTileSize;
                    break;
                }
            }
            tile = world.getTile(getTopX(), num2);
            if (!ropeStops(tile)) world.dig(getTopX(), num2, 0.016f * tileData[2].maxDamage * 2.0f, true);
        }
    }
    if (depth_ > (float)maximumDepth_) depth_ = (float)maximumDepth_;
}

void Rope::update(float deltaTime) {
    if (PlayerOn) {
        xna::GamePadState state = xna::GamePad::GetState(xna::PlayerIndex::One);
        elevator_.Speed = 0.0f - state.RightThumbstick().Y;
        int num = 0;  // Keyboard Up/Down: never pressed here
        elevator_.Speed += (float)num;
        elevator_.Speed *= 8.0f;
        elevator_.update(deltaTime);
        elapsedTime_ += (int)(deltaTime * 1000.0f * elevator_.Speed);
        seekSpeed_ = 0.0f;
    } else {
        if (PlayerCalling) {
            elevator_.Speed = seekSpeed_ * 12.0f;
            elevator_.update(deltaTime);
            elapsedTime_ += (int)(deltaTime * 1000.0f * elevator_.Speed);
        }
        seekSpeed_ = 0.0f;
    }
}

void Rope::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    const int ts = kTileSize;
    xna::Rectangle value(0, 0, texture_ ? texture_->Width() : 0, texture_ ? texture_->Height() : 0);
    xna::Rectangle val;
    val.Width = ts;
    val.Height = ts;
    xna::Vector2 position;
    position.X = (float)(getTopX() / ts);
    position.X *= (float)ts;
    position.X -= (float)(int)camera.X;
    for (int i = getTopY(); i < getEndY(); i += ts) {
        position.Y = (float)(i - (int)camera.Y);
        ropeSprite_.draw(sb, position, xna::SpriteEffects_None);
    }
    const int sw = sproketTexture_ ? sproketTexture_->Width() : 0, sh = sproketTexture_ ? sproketTexture_->Height() : 0;
    const xna::Vector2 sOrigin((float)(sw / 2), (float)(sh / 2));
    const float rot = (float)elapsedTime_ / 320.0f;
    val.X = getTopX();
    val.X /= ts;
    val.X *= ts;
    val.X -= (int)camera.X;
    val.Y = getTopY() - ts;
    val.Y -= (int)camera.Y;
    val.Width = ts;
    val.Height = ts;
    if (machineTexture_) sb.Draw(machineTexture_, val, xna::Color::White());
    val.Y += ts / 4;
    value = xna::Rectangle(0, 0, sw, sh);
    val.X += val.Width / 2;
    val.Y += val.Height / 2;
    if (sproketTexture_) sb.Draw(sproketTexture_, val, &value, xna::Color::White(), rot, sOrigin, xna::SpriteEffects_None, 1.0f);
    val.X -= val.Width / 2;
    val.Y = getEndY() - ts;
    val.Y -= (int)camera.Y;
    value.Width = machineTexture_ ? machineTexture_->Width() : 0;
    value.Height = machineTexture_ ? machineTexture_->Height() : 0;
    if (machineTexture_)
        sb.Draw(machineTexture_, val, &value, xna::Color::White(), 0.0f, xna::Vector2(), xna::SpriteEffects_None, 0.0f);
    val.Y -= ts / 4;
    val.Y += ts / 2;
    value = xna::Rectangle(0, 0, sw, sh);
    val.X += val.Width / 2;
    val.Y += val.Height / 2;
    if (sproketTexture_) sb.Draw(sproketTexture_, val, &value, xna::Color::White(), rot, sOrigin, xna::SpriteEffects_None, 1.0f);
    if (TopPlatformExist) {
        val.X = getTopX();
        val.X /= ts;
        val.X *= ts;
        val.X -= (int)camera.X;
        val.Y = getTopY();
        val.Y -= (int)camera.Y;
        val.Y -= ts / 8;
        val.Width = ts;
        val.Height = ts / 2;
        if (platformTexture_) sb.Draw(platformTexture_, val, xna::Color::DarkOliveGreen());
    }
    elevator_.draw(sb, camera, cameraSize);
}

xna::Rectangle Rope::getRectangle() const {
    int num = getTopX() / kTileSize;
    num *= kTileSize;
    return xna::Rectangle(num, getTopY() - kTileSize, kTileSize, getEndY() - getTopY() + kTileSize);
}

bool Rope::playerElevatorCollision(Player& player) {
    const int ts = kTileSize;
    Elevator& el = elevator_;
    player.controls[8] = false;  // sic: the C# clears the LB "drop through" control before testing it
    if (PlayerCalling) {
        if (player.position.Y + player.size.Y > el.position.Y) seekSpeed_ = 1.0f;
        else seekSpeed_ = -1.0f;
        int value = (int)player.position.Y + (int)player.size.Y - (int)el.position.Y;
        if (std::abs(value) < ts / 4) {
            seekSpeed_ = 0.0f;
            PlayerCalling = false;
        }
        if (std::abs(value) < ts) seekSpeed_ /= 4.0f;
    }
    bool flag = false;
    xna::Rectangle val((int)el.position.X, (int)el.position.Y - ts / 2, (int)el.size.X, (int)el.size.Y + ts / 2);
    player.position.X += 11.0f * kGameScale;
    player.size.X -= 22.0f * kGameScale;
    bool flag2 = player.velocity.Y > Player::maxFallSpeed;
    if (currentCoolDown_ <= 0 && !waiting_) {
        if (player.position.Y < (float)((getTopY() + getEndY()) / 2)) {
            if (std::abs(el.position.Y - (float)getTopY()) < (float)(ts / 4)) {
                waiting_ = true;
                currentWaitingTime_ = waitingTime_;
            }
        } else if (std::abs(el.position.Y - (float)getEndY()) < (float)(ts / 4)) {
            waiting_ = true;
            currentWaitingTime_ = waitingTime_;
        }
    }
    bool flag3 = false;
    int value2 = (int)player.position.Y + (int)player.size.Y - (int)el.position.Y;
    if (std::abs(value2) < ts && player.getRectangle().Intersects(val)) {
        if (flag2) {
            player.DiedByFall = true;
            player.kill();
        } else {
            if (player.controls[8]) {
                waiting_ = true;
                currentWaitingTime_ = 1;
            }
            flag = true;
            if (player.controls[8]) {
                val = xna::Rectangle((int)el.position.X, (int)el.position.Y + 1, (int)el.size.X, (int)el.size.Y + ts / 3);
                if (player.ScramblingUp) {
                    flag3 = true;
                    flag = false;
                }
                if (player.getRectangle().Intersects(val)) {
                    player.position.Y = (float)((int)el.position.Y - (int)player.size.Y + ts / 8);
                    if (player.velocity.Y > 0.0f) player.velocity.Y = el.getSpeed();
                    if (player.ScramblingUp) flag = true;
                }
            } else {
                player.position.Y = (float)((int)el.position.Y - (int)player.size.Y);
                player.velocity.Y = el.getSpeed();
            }
            if (el.Speed != 0.0f || !PlayerOn) {
                player.position.X = el.position.X + el.size.X / 2.0f - player.size.X / 2.0f;
                player.velocity.X = 0.0f;
            }
            if (PlayerOn && el.Speed == 0.0f) {
                int num = (int)el.position.Y + ts / 2;
                num /= ts;
                el.position.Y = (float)(num * ts - ts / 8);
            }
            player.position.Y = (float)((int)el.position.Y - (int)player.size.Y + ts / 8);
            player.velocity.Y = el.getSpeed();
            player.touchingFloor = true;
            if (!PlayerOn) {
                currentWaitingTime_ = 0;
                waiting_ = false;
                currentCoolDown_ = coolDown_;
            }
            PlayerOn = true;
        }
    }
    player.position.X -= 11.0f * kGameScale;
    player.size.X += 22.0f * kGameScale;
    if (!flag || flag3) PlayerOn = false;
    return flag;
}

}  // namespace x360
