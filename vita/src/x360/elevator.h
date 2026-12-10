// Elevator (D360 Elevator.cs): the platform that rides a Rope. Save = Obj + goingUp + speed (load forces speed 0.1).
#pragma once
#include "x360/obj.h"
#include <xna/sprite_batch.h>
#include <xna/texture.h>

namespace xna { class ContentManager; }

namespace x360 {

class Rope;

class Elevator : public Obj {
public:
    Elevator(Rope* rope, float speed);
    float Speed = 0.0f;  // the C# `speed` field behind the Speed property
    bool goingUp = false;
    void saveData(xna::BinaryWriter& w) const;
    void loadData(xna::BinaryReader& r);
    float getSpeed() const;
    static void LoadContent(xna::ContentManager& content);
    void update(float deltaTime) override;
    // Draw clamps position/speed to the rope ends as the C# does (a logic side effect: keep drawing in step).
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) override;

private:
    void clamp();
    Rope* rope_;
    static const xna::Texture2D* texture_;
};

}  // namespace x360
