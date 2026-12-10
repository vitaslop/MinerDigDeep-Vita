// Obj (D360 Obj.cs): base of every moving thing (player, grab hook, boulders, ropes). Save = 6 doubles + bool.
#pragma once
#include <xna/binio.h>
#include <xna/xna_math.h>

namespace xna { class SpriteBatch; }

namespace x360 {

// Minor.gameScale and World.tileSize = (int)(32f * gameScale): never changed at run time (world.h `tileSize` = 48 too).
static const float kGameScale = 1.5f;
static const int kTileSize = 48;

class Obj {
public:
    xna::Vector2 position, velocity, size;
    bool touchingFloor = false;

    Obj() : size((float)kTileSize, (float)kTileSize) {}
    virtual ~Obj() {}

    void saveObjData(xna::BinaryWriter& w) const {
        w.WriteDouble((double)position.X);
        w.WriteDouble((double)position.Y);
        w.WriteDouble((double)velocity.X);
        w.WriteDouble((double)velocity.Y);
        w.WriteDouble((double)size.X);
        w.WriteDouble((double)size.Y);
        w.Write(touchingFloor);
    }
    void loadObjData(xna::BinaryReader& r) {
        position.X = (float)r.ReadDouble();
        position.Y = (float)r.ReadDouble();
        velocity.X = (float)r.ReadDouble();
        velocity.Y = (float)r.ReadDouble();
        size.X = (float)r.ReadDouble();
        size.Y = (float)r.ReadDouble();
        touchingFloor = r.ReadBoolean();
    }
    xna::Rectangle getRectangle() const {
        return xna::Rectangle((int)position.X, (int)position.Y, (int)size.X, (int)size.Y);
    }
    // The C# base versions throw ("Child classes ... should be called"); every child overrides them.
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) { (void)sb; (void)camera; (void)cameraSize; }
};

}  // namespace x360
