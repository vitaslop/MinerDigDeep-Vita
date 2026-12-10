// Hand port of D360 Elevator.cs.
#include "x360/elevator.h"
#include "x360/rope.h"
#include <xna/content.h>

namespace x360 {

const xna::Texture2D* Elevator::texture_ = nullptr;

Elevator::Elevator(Rope* rope, float speed) : Speed(speed), goingUp(false), rope_(rope) {
    position.X = (float)rope->getTopX() - size.X / 2.0f;
    position.Y = (float)(rope->getEndY() + kTileSize / 2);
}

void Elevator::saveData(xna::BinaryWriter& w) const {
    saveObjData(w);
    w.Write(goingUp);
    w.WriteDouble((double)Speed);
}

void Elevator::loadData(xna::BinaryReader& r) {
    loadObjData(r);
    goingUp = r.ReadBoolean();
    Speed = (float)r.ReadDouble();
    Speed = 0.1f;  // sic: the C# overwrites the loaded speed
}

float Elevator::getSpeed() const {
    if (goingUp) return (0.0f - Speed) * (float)kTileSize;
    return Speed * (float)kTileSize;
}

void Elevator::LoadContent(xna::ContentManager& c) { texture_ = c.Load<xna::Texture2D>("items/elevator"); }

void Elevator::clamp() {
    if (position.Y < (float)(rope_->getTopY() - kTileSize / 8)) {
        position.Y = (float)(rope_->getTopY() - kTileSize / 8);
        Speed = 0.0f;
    }
    if (position.Y >= (float)(rope_->getEndY() - kTileSize / 4)) {
        position.Y = (float)(rope_->getEndY() - kTileSize / 4);
        Speed = 0.0f;
    }
}

void Elevator::update(float deltaTime) {
    position.Y += Speed * (float)kTileSize * deltaTime;
    clamp();
}

void Elevator::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    (void)cameraSize;
    clamp();
    xna::Rectangle val;
    val.Width = (int)size.X;
    val.Height = kTileSize / 2;
    val.X = (int)position.X - (int)camera.X;
    val.Y = (int)position.Y - (int)camera.Y;
    if (texture_) sb.Draw(texture_, val, xna::Color::White());
}

}  // namespace x360
