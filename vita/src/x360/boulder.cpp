// Hand port of D360/Boulder.cs.
#include "boulder.h"
#include "x360/devtune.h"
#include "world.h"

namespace x360 {

void (*Boulder::onImpact)() = nullptr;

Boulder::Boulder(BoulderType t) : type(t) {
    size.X = (float)tileSize;  // Obj ctor and Boulder ctor both set the tile size
    size.Y = (float)tileSize;
    gravity.Y = 100.0f;
    deleteMe = false;
}

void Boulder::saveData(xna::BinaryWriter& w) const {
    w.WriteDouble((double)position.X);
    w.WriteDouble((double)position.Y);
    w.WriteDouble((double)velocity.X);
    w.WriteDouble((double)velocity.Y);
    w.WriteDouble((double)size.X);
    w.WriteDouble((double)size.Y);
    w.Write(touchingFloor);
    w.WriteSingle(gravity.X);
    w.WriteSingle(gravity.Y);
    w.Write(deleteMe);
    w.WriteInt32((int32_t)type);
}

void Boulder::loadData(xna::BinaryReader& r) {
    position.X = (float)r.ReadDouble();
    position.Y = (float)r.ReadDouble();
    velocity.X = (float)r.ReadDouble();
    velocity.Y = (float)r.ReadDouble();
    size.X = (float)r.ReadDouble();
    size.Y = (float)r.ReadDouble();
    touchingFloor = r.ReadBoolean();
    gravity.X = r.ReadSingle();
    gravity.Y = r.ReadSingle();
    deleteMe = r.ReadBoolean();
    type = (BoulderType)r.ReadInt32();
}

void Boulder::update(float deltaTime, World& world) {  // Boulder.cs 58
    if (deleteMe) return;
    if (velocity.Y * deltaTime > (float)(tileSize / 4)) velocity.Y = (float)(tileSize / 4) / deltaTime;
    if (velocity.Y * deltaTime < (float)(-(tileSize / 4))) velocity.Y = 0.0f - (float)(tileSize / 4) / deltaTime;
    position += velocity * deltaTime;
    velocity += gravity * g_dev.boulder * deltaTime;  // GAME: dev boulder gravity scale
    bool flag = false;
    if (world.objectMapSolidOverlap(*this)) flag = true;
    if (type == BoulderType_Ladder && world.objectMapOverlap(*this, LADDER)) flag = true;
    if (world.objectMapOverlap(*this, TELEPORTER)) flag = true;
    if (!flag) return;
    if (velocity.Y > 0.0f && type != BoulderType_Ladder && onImpact) onImpact();
    int cx = (int)(position.X + size.X / 2.0f), cy = (int)(position.Y + size.Y / 2.0f);
    TILE_TYPE tile = world.getTile(cx, cy);
    bool keep = tile == TELEPORTER || (tile >= BLUE_PRINT_1_1 && tile <= BLUE_PRINT_2_5) || tile == BARRIER_1 ||
                tile == BARRIER_2 || tile == GRASS_TALL || tile == GRASS;
    if (keep) return;
    deleteMe = true;
    if (type == BoulderType_Rock) world.setTile(cx, cy, ROCK);
    else if (type == BoulderType_Dirt) world.setTile(cx, cy, DIRT_WEAK);
    else if (type == BoulderType_Ladder) world.setTile(cx, cy, LADDER);
    world.updateEdges(cx / tileSize, cy / tileSize);
}

}  // namespace x360
