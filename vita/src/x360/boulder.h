// Falling rock / dirt / ladder (D360/Boulder.cs). Fields mirror Obj (position, velocity, size, touchingFloor) so the
// templated World collision queries take a Boulder exactly like any other Obj.
#pragma once
#include <xna/xna_math.h>
#include <xna/binio.h>

namespace x360 {

class World;

enum BoulderType { BoulderType_Rock = 0, BoulderType_Dirt = 1, BoulderType_Ladder = 2 };

struct Boulder {
    // Obj
    xna::Vector2 position, velocity, size;
    bool touchingFloor = false;
    // Boulder
    xna::Vector2 gravity;
    BoulderType type;
    bool deleteMe = false;

    explicit Boulder(BoulderType t);
    xna::Rectangle getRectangle() const {
        return xna::Rectangle((int)position.X, (int)position.Y, (int)size.X, (int)size.Y);
    }
    bool DeleteMe() const { return deleteMe; }
    void update(float deltaTime, World& world);
    void saveData(xna::BinaryWriter& w) const;  // Obj.saveObjData + gravity, deleteMe, type
    void loadData(xna::BinaryReader& r);

    static void (*onImpact)();  // Minor.boulderImpactSound.Play(); null = silent
};

}  // namespace x360
