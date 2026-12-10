// The 360 World (D360/World.cs) hand-ported: map gen, edges, dig, collision queries, boulders, save v8 world block.
// Pure logic (drawing is the renderer's job; it reads tiles() directly). Must stay bit-exact with the K3 goldens:
// every Minor.rnd draw happens in the original order (particle and scenery construction go through the hooks below).
// Objects (player, particles, grab hook, ...) are passed as templates: any type with public `position`, `velocity`,
// `size` (xna::Vector2) and `touchingFloor` (bool) works, exactly like the original's Obj.
#pragma once
#include <cstdint>
#include <vector>
#include <xna/xna_math.h>
#include <xna/binio.h>
#include "x360/tiles.h"
#include "x360/boulder.h"
#include "x360/random360.h"

namespace x360 {

// ---- Minor statics the World reads/writes (one definition, in world.cpp) ----
extern int worldWidth, worldHeight, earthTop;  // Minor.worldWidth/worldHeight/earthTop (newGame: 64, 1500, 50)
extern int tileSize;                           // World.tileSize = (int)(32 * gameScale) = 48
extern xna::Vector2 lanternsPos[10];           // Minor.lanternsPos (blueprint lights)
extern float lanternsDist[10];                 // Minor.lanternsDist
extern bool isTrialMode;                       // Guide.IsTrialMode
extern bool compactUpdates;                    // GAME: perf2 item 3 (switch_360_compact): one-pass removal of dead particles / boulders

const int kBarrier1Depth = 250, kBarrier2Depth = 600, kRandomDirt = 12, kMapBorderSize = 2;

// One dig-dust particle as World.dig builds it. The sink must construct the real Particle (its ctor draws 3 values
// from rnd: lifetime, velocity X, velocity Y) and add it to Minor.partSys (which keeps at most 1024).
struct DigParticle {
    xna::Vector2 position, minVelocity, maxVelocity, gravity;
    int minLifeTime, maxLifeTime;
    int hitReaction;  // PARTICLE_REACTION (BOUNCE = 2)
    xna::Color colour;
    float bounceEnergy;
};
struct ParticleSink {
    virtual ~ParticleSink() {}
    virtual void addDigParticle(const DigParticle& p) = 0;
};
// Stand-in until the particle system exists: same rnd draws as the Particle ctor, counts like ParticleSystem (cap 1024).
struct CountingParticleSink : ParticleSink {
    int count = 0;
    void addDigParticle(const DigParticle& p) override;
};

// newMap's teleporters add `new Scenery(SceneryType.Light, inFront: true)`; Scenery.setup draws 2 values from rnd.
// create() must construct it (with those draws) and return its size; place() then sets that scenery's position.
struct SceneryHost {
    virtual ~SceneryHost() {}
    virtual xna::Vector2 create(int sceneryType, bool inFront) = 0;
    virtual void place(const xna::Vector2& position) = 0;
};
// Stand-in recorder: 2 rnd draws per scenery (velocity X, Y) and the Light texture size 256x256.
struct SceneryRecorder : SceneryHost {
    struct Rec { int type; bool inFront; xna::Vector2 position, size; };
    std::vector<Rec> list;
    xna::Vector2 lightSize = xna::Vector2(256.0f, 256.0f);
    xna::Vector2 create(int sceneryType, bool inFront) override;
    void place(const xna::Vector2& position) override;
};
const int SceneryType_Light = 6;

class World {
public:
    World(int mapWidth, int mapHeight);  // all EMPTY, random = (byte)(rnd.NextDouble() * 12), x-major
    World() {}
    bool loadData(xna::BinaryReader& r);  // World(ref FileStream): forces x<2 / x>=w-2 to ROCK, sets blueprint lights
    void saveData(xna::BinaryWriter& w) const;
    void newMap(SceneryHost& scenery);

    ParticleSink* particles = nullptr;    // null = internal CountingParticleSink

    // tiles
    int width() const { return mapWidth_; }
    int height() const { return mapHeight_; }
    Tile* tiles() { return tiles_.data(); }
    const Tile* tiles() const { return tiles_.data(); }
    int tileIndex(int x, int y) const { return x + y * mapWidth_; }
    bool isTileFilled(int x, int y) const;
    void updateEdge(int x, int y);
    void updateEdges(int x, int y);
    void uncoverUnknown(const xna::Vector2& position);
    void setTile(int x, int y, TILE_TYPE type);  // pixel coordinates
    TILE_TYPE getTile(int x, int y) const;      // pixel coordinates
    float getSolidPercent(int x, int y, int width, int height) const;
    int getBlueprintCount(int blueprintLayer) const;
    int getTotalResourceValue(int top, int bottom, int (*itemValue)(int item)) const;  // itemValue = new Item(i).value
    void addKillPit(int x, int startY, int depth, TILE_TYPE pitType);
    void addTeleporter(int x, int y, SceneryHost& scenery);

    // digging: returns the broken tile's type, -1 not drillable, -2 damaged but not broken
    int dig(int x, int y, float deltaTime, bool createParticles);
    bool ladder(int x, int y, float deltaTime);

    // collision (pixel rectangles)
    bool mapCollision(int x, int y, int w, int h, int typeCheck) const;
    bool mapSolidCollision(int x, int y, int w, int h) const;
    template <class O> bool objectMapOverlap(const O& ob, int typeCheck) const {
        return mapCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y, typeCheck);
    }
    template <class O> bool objectMapSolidOverlap(const O& ob) const {
        return mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y);
    }
    template <class O> bool objectMapSolidCollision(O& ob, float deltaTime);
    template <class O> bool objectMapSolidCollision(O& ob, bool& hitY, float deltaTime);
    template <class O> bool objectMapSolidCollisionBounce(O& ob, float deltaTime);

    // boulders
    std::vector<Boulder>& getBoulders() { return boulders_; }
    const std::vector<Boulder>& getBoulders() const { return boulders_; }
    void addBoulder(const Boulder& b) { boulders_.push_back(b); }
    void update(float deltaTime);
    template <class O> bool isBoulderHittingObject(const O& ob, BoulderType type) const;
    // P also needs getRectangle(), a `DiedByBoulder` bool member and kill().
    template <class P> bool isBoulderHittingPlayer(P& player);

private:
    void fixBluePrintFromEdges(int x, int y, int lightIndex);
    void spawnParticle(const DigParticle& p);
    static bool rectangleCollision(int x1, int y1, int w1, int h1, int x2, int y2, int w2, int h2) {
        return x1 < x2 + w2 && x2 < x1 + w1 && y1 < y2 + h2 && y2 < y1 + h1;
    }
    int mapWidth_ = 0, mapHeight_ = 0;
    std::vector<Tile> tiles_;
    std::vector<Boulder> boulders_;
    CountingParticleSink defaultSink_;
};

// ---------------- templates (World.cs 327, 479, 972-1180) ----------------

template <class O> bool World::objectMapSolidCollision(O& ob, float deltaTime) {
    bool result = false;
    float x = ob.position.X;
    ob.position.X += ob.velocity.X * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        int num3 = (int)ob.position.X / tileSize;
        num3 *= tileSize;
        num3 += tileSize / 2;
        if (ob.position.X + ob.size.X / 2.0f > (float)num3) {
            int num4 = (int)ob.position.X / tileSize;
            ob.position.X = (float)(num4 * tileSize);
            ob.position.X += (float)tileSize - ob.size.X;
            ob.position.X = x;
        } else {
            int num4 = (int)ob.position.X / tileSize;
            num4++;
            ob.position.X = (float)(num4 * tileSize);
            ob.position.X = x;
        }
        ob.velocity.X = 0.0f;
        result = true;
    }
    float y = ob.position.Y;
    ob.touchingFloor = false;
    ob.position.Y += ob.velocity.Y * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        if (!mapSolidCollision((int)ob.position.X + (int)ob.size.X / 2, (int)ob.position.Y, 2, (int)ob.size.Y)) {
            int num5 = (int)ob.position.X + (int)ob.size.X / 2;
            num5 /= tileSize;
            ob.position.X = (float)(num5 * tileSize);
        }
        if (ob.velocity.Y > 0.0f) {
            int num4 = (int)ob.position.Y / tileSize;
            ob.position.Y = (float)(num4 * tileSize);
            ob.touchingFloor = true;
            ob.position.Y += (float)tileSize - ob.size.Y;
            ob.position.Y = y;
        } else {
            int num4 = (int)ob.position.Y / tileSize;
            num4++;
            ob.position.Y = (float)(num4 * tileSize);
        }
        ob.velocity.Y = 0.0f;
        result = true;
    }
    return result;
}

template <class O> bool World::objectMapSolidCollision(O& ob, bool& hitY, float deltaTime) {
    bool result = false;
    hitY = false;
    float x = ob.position.X;
    ob.position.X += ob.velocity.X * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        int num3 = (int)ob.position.X / tileSize;
        num3 *= tileSize;
        num3 += tileSize / 2;
        if (ob.position.X + ob.size.X / 2.0f > (float)num3) {
            int num4 = (int)ob.position.X / tileSize;
            ob.position.X = (float)(num4 * tileSize);
            ob.position.X += (float)tileSize - ob.size.X;
            ob.position.X = x;
            num3 = (int)(ob.position.X + ob.size.X) / tileSize;
        } else {
            int num4 = (int)ob.position.X / tileSize;
            num4++;
            ob.position.X = (float)(num4 * tileSize);
            ob.position.X = x;
            num3 = (int)ob.position.X / tileSize;
        }
        int num5 = (int)(ob.position.Y + ob.size.Y) / tileSize;
        if (isTileFilled(num3, num5) && !isTileFilled(num3, num5 - 1) && !isTileFilled(num3, num5 - 2)) {
            num5 *= tileSize;
            if (ob.position.Y + ob.size.Y < (float)(num5 + tileSize / 3)) ob.position.Y = (float)num5 - ob.size.Y;
        }
        ob.velocity.X = 0.0f;
        result = true;
    }
    float y = ob.position.Y;
    ob.touchingFloor = false;
    ob.position.Y += ob.velocity.Y * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        if (ob.velocity.Y < 0.0f) {
            if (!mapSolidCollision((int)ob.position.X + (int)ob.size.X / 2, (int)ob.position.Y, 2, (int)ob.size.Y)) {
                int num6 = (int)ob.position.X + (int)ob.size.X / 2;
                num6 /= tileSize;
                ob.position.X = (float)(num6 * tileSize + 4);
            }
        } else if (!mapSolidCollision((int)ob.position.X + (int)ob.size.X / 3, (int)ob.position.Y, (int)ob.size.X / 3,
                                      (int)ob.size.Y)) {
            int num7 = (int)ob.position.X + (int)ob.size.X / 2;
            num7 /= tileSize;
            if ((ob.position.X - (float)(num7 * tileSize + 4) < 0.0f && ob.velocity.X > 0.0f) ||
                (ob.position.X - (float)(num7 * tileSize + 4) > 0.0f && ob.velocity.X < 0.0f))
                ob.position.X = (float)(num7 * tileSize + 4);
        }
    }
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        if (ob.velocity.Y > 0.0f) {
            int num4 = (int)ob.position.Y / tileSize;
            ob.position.Y = (float)(num4 * tileSize);
            ob.touchingFloor = true;
            ob.position.Y += (float)tileSize - ob.size.Y;
            ob.position.Y = y;
            hitY = true;
        } else {
            int num4 = (int)ob.position.Y / tileSize;
            num4++;
            ob.position.Y = (float)(num4 * tileSize);
        }
        ob.velocity.Y = 0.0f;
        result = true;
    }
    return result;
}

template <class O> bool World::objectMapSolidCollisionBounce(O& ob, float deltaTime) {
    bool result = false;
    float x = ob.position.X;
    ob.position.X += ob.velocity.X * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        ob.position.X = x;
        ob.velocity.X = 0.0f - ob.velocity.X;
        result = true;
    }
    ob.touchingFloor = false;
    ob.position.Y += ob.velocity.Y * deltaTime;
    if (mapSolidCollision((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y)) {
        ob.position.X = x;  // sic: the original restores X here, not Y
        ob.velocity.Y = 0.0f - ob.velocity.Y;
        result = true;
    }
    return result;
}

template <class O> bool World::isBoulderHittingObject(const O& ob, BoulderType type) const {
    xna::Rectangle rect((int)ob.position.X, (int)ob.position.Y, (int)ob.size.X, (int)ob.size.Y);
    for (size_t i = 0; i < boulders_.size(); i++)
        if (boulders_[i].type == type && boulders_[i].getRectangle().Intersects(rect)) return true;
    return false;
}

template <class P> bool World::isBoulderHittingPlayer(P& player) {
    bool result = false;
    bool flag = false;  // sic: never reset between boulders
    xna::Rectangle rect = player.getRectangle();
    for (size_t i = 0; i < boulders_.size(); i++) {
        const Boulder& b = boulders_[i];
        if (b.type == BoulderType_Ladder) continue;
        if (!b.getRectangle().Intersects(rect)) continue;
        result = true;
        if (b.position.Y + b.size.Y / 3.0f > player.position.Y + player.size.Y) {
            player.velocity.Y = 0.0f;
            player.position.Y = b.position.Y - player.size.Y;
            flag = true;
        }
        if (flag) continue;
        int num = (int)b.position.X / tileSize;
        num = (!(player.position.X + player.size.X / 2.0f > b.position.X + b.size.X / 2.0f)) ? (num - 1) : (num + 1);
        player.position.X = (float)(num * tileSize);
        player.position.X += (float)((tileSize - (int)player.size.X) / 2);
        int num2 = (int)player.position.Y / tileSize;
        if (tileData[tiles_[tileIndex(num, num2)].type].isSolid) {
            player.DiedByBoulder = true;
            player.kill();
        } else {
            if (!objectMapSolidOverlap(player)) continue;
            for (int j = num - 1; j <= num + 1; j++)
                for (int k = num2 - 1; k <= num2 + 1; k++)
                    if (!tileData[tiles_[tileIndex(j, k)].type].isSolid) {
                        player.position.X = (float)(j * tileSize);
                        player.position.X += (float)((tileSize - (int)player.size.X) / 2);
                        player.position.Y = (float)(k * tileSize);
                        player.position.Y += (float)((tileSize - (int)player.size.Y) / 2);
                    }
        }
    }
    return result;
}

}  // namespace x360
