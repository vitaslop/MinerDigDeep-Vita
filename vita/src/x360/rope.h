// Rope (D360 Rope.cs): a rope elevator built from an elevator machine. It digs its own shaft down to its maximum depth
// (Rope.move), the Elevator rides it (right stick), the player calls it and stands on it (playerElevatorCollision).
// Save = topX, topY, (double)depth, maximumDepth, width, isRunning + Elevator (83 bytes).
#pragma once
#include "x360/animation.h"
#include "x360/elevator.h"
#include "x360/sprite.h"
#include "x360/world.h"

namespace x360 {

class Player;

class Rope {
public:
    static const int kSaveBytes = 83;
    Rope(int topX, int topY, int maxDepth, World* world);
    Rope(const Rope&) = delete;  // the Elevator points back at its Rope
    Rope& operator=(const Rope&) = delete;

    void saveData(xna::BinaryWriter& w) const;
    void loadData(xna::BinaryReader& r);
    static void LoadContent(xna::ContentManager& content);

    int getTopX() const { return topX_ * kTileSize + kTileSize / 2; }
    int getTopY() const { return (topY_ + 1) * kTileSize; }
    int getEndY() const { return (topY_ + 1) * kTileSize + (int)depth_; }
    void move(float downAmount);
    void update(float deltaTime);
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize);
    xna::Rectangle getRectangle() const;
    bool playerElevatorCollision(Player& player);

    bool PlayerCalling = false;
    bool PlayerOn = false;
    bool TopPlatformExist = true;

    // Trace/test access.
    int topX() const { return topX_; }
    int topY() const { return topY_; }
    float depth() const { return depth_; }
    int maximumDepth() const { return maximumDepth_; }
    int elapsedTime() const { return elapsedTime_; }
    bool waiting() const { return waiting_; }
    int currentWaitingTime() const { return currentWaitingTime_; }
    int currentCoolDown() const { return currentCoolDown_; }
    float seekSpeed() const { return seekSpeed_; }
    const Elevator& elevator() const { return elevator_; }
    void setWorld(World* w) { world_ = w; }

private:
    int topX_, topY_;
    float depth_ = 0.0f;
    int maximumDepth_;
    static int width_;  // static in the C# (6), saved per rope
    World* world_;
    bool isRunning_ = false;
    int elapsedTime_ = 0;
    Sprite ropeSprite_;
    bool waiting_ = false;
    int waitingTime_ = 3000;
    int currentWaitingTime_ = 0;
    int coolDown_ = 2000;
    int currentCoolDown_ = 0;
    float seekSpeed_ = 0.0f;
    Elevator elevator_;

    static const xna::Texture2D* texture_;
    static const xna::Texture2D* machineTexture_;
    static const xna::Texture2D* sproketTexture_;
    static const xna::Texture2D* platformTexture_;
    static Animation ropeAnim_;
};

}  // namespace x360
