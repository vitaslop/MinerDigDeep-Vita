// Hand port of D360/World.cs (non-drawing part). Line refs are to that file; odd code marked "sic" is original behaviour.
#include "world.h"
#include <cstring>

namespace x360 {

int worldWidth = 64, worldHeight = 1500, earthTop = 50;
int tileSize = 48;
xna::Vector2 lanternsPos[10];
float lanternsDist[10];
bool isTrialMode = false;
bool compactUpdates = true;

// ---------------- hooks ----------------

void CountingParticleSink::addDigParticle(const DigParticle& p) {
    // Particle ctor (Particle.cs 132): lifetime, then velocity X, velocity Y.
    (void)rnd.NextDouble();
    (void)rnd.NextDouble();
    (void)rnd.NextDouble();
    (void)p;
    if (count < 1024) count++;
}

xna::Vector2 SceneryRecorder::create(int sceneryType, bool inFront) {
    (void)rnd.NextDouble();  // Scenery.setup: velocity X
    (void)rnd.NextDouble();  // velocity Y
    Rec r;
    r.type = sceneryType;
    r.inFront = inFront;
    r.size = lightSize;
    list.push_back(r);
    return r.size;
}

void SceneryRecorder::place(const xna::Vector2& position) {
    if (!list.empty()) list.back().position = position;
}

void World::spawnParticle(const DigParticle& p) { (particles ? particles : &defaultSink_)->addDigParticle(p); }

// ---------------- construction, save ----------------

World::World(int w, int h) : mapWidth_(w), mapHeight_(h), tiles_((size_t)w * h) {
    for (int i = 0; i < mapWidth_; i++)
        for (int j = 0; j < mapHeight_; j++) {
            Tile& t = tiles_[tileIndex(i, j)];
            t.edges = 0;
            t.damage = 0.0f;
            t.type = EMPTY;
            t.random = (uint8_t)(rnd.NextDouble() * 12.0);
        }
}

void World::fixBluePrintFromEdges(int x, int y, int idx) {  // World.cs 65
    uint8_t type = tiles_[tileIndex(x, y)].type;
    if (x >= worldWidth - 5 || x < 5) {
        int num;
        const int ww = worldWidth < mapWidth_ ? worldWidth : mapWidth_;  // R1: stay inside the loaded map
        for (num = 4; num < ww - 4; num++) {
            uint8_t t = tiles_[tileIndex(num, y)].type;
            if (num > 0 && num < ww && (t == EMPTY || t == DIRT_WEAK)) {
                tiles_[tileIndex(x, y)].type = ROCK;
                tiles_[tileIndex(num, y)].type = type;
                uint8_t up = y > 0 ? tiles_[tileIndex(num, y - 1)].type : (uint8_t)ROCK;
                if (up == EMPTY || up == DIRT_WEAK) tiles_[tileIndex(num, y - 1)].type = GEM_SAPHIRE;  // sic: 9
                break;
            }
        }
        lanternsPos[idx].X = (float)(num * tileSize + tileSize / 2);
        lanternsPos[idx].Y = (float)(y * tileSize + tileSize / 2);
    } else {
        lanternsPos[idx].X = (float)(x * tileSize + tileSize / 2);
        lanternsPos[idx].Y = (float)(y * tileSize + tileSize / 2);
    }
    lanternsDist[idx] = (float)(tileSize * 5);
}

bool World::loadData(xna::BinaryReader& r) {  // World(ref FileStream), World.cs 166
    boulders_.clear();
    mapWidth_ = r.ReadInt32();
    mapHeight_ = r.ReadInt32();
    if (r.fail() || mapWidth_ <= 0 || mapHeight_ <= 0 || (int64_t)mapWidth_ * mapHeight_ > 4000000) return false;
    tiles_.assign((size_t)mapWidth_ * mapHeight_, Tile());
    int num = r.ReadInt32();
    if (num < 0 || num > (int)tiles_.size()) return false;  // the original would throw
    for (int i = 0; i < num; i++) {
        tiles_[i].edges = r.ReadByte();
        tiles_[i].damage = r.ReadSingle();
        tiles_[i].type = r.ReadByte();
        if (tiles_[i].type >= TILE_TYPE_Count) return false;  // R3: tileData[] index
        tiles_[i].random = r.ReadByte();
    }
    if (r.fail()) return false;
    int num2 = r.ReadInt32();
    if (r.fail() || num2 < 0 || num2 > 100000) return false;
    for (int j = 0; j < num2; j++) {
        Boulder b(BoulderType_Dirt);
        b.loadData(r);
        boulders_.push_back(b);
    }
    r.ReadBoolean();
    if (r.fail()) return false;
    for (int k = 0; k < 10; k++) {
        lanternsPos[k].X = -100.0f;
        lanternsPos[k].Y = -100.0f;
        lanternsDist[k] = 0.0f;
    }
    // sic: loops over Minor.worldWidth/Height (still the previous game's values), not the loaded size
    // R1: never past the loaded map (damaged header / smaller map than the globals)
    const int lw = worldWidth < mapWidth_ ? worldWidth : mapWidth_;
    const int lh = worldHeight < mapHeight_ ? worldHeight : mapHeight_;
    for (int l = 0; l < lw; l++)
        for (int m = 0; m < lh; m++) {
            int t = tiles_[tileIndex(l, m)].type;
            if (t >= BLUE_PRINT_1_1 && t <= BLUE_PRINT_2_5) {
                int idx = t - BLUE_PRINT_1_1;
                lanternsPos[idx].X = (float)(l * tileSize + tileSize / 2);
                lanternsPos[idx].Y = (float)(m * tileSize + tileSize / 2);
                lanternsDist[idx] = (float)(tileSize * 5);
                fixBluePrintFromEdges(l, m, idx);  // type 31 is an inlined copy in the original, same effect
            }
            if (l < 2 || l >= mapWidth_ - 2) tiles_[tileIndex(l, m)].type = ROCK;
        }
    return true;
}

void World::saveData(xna::BinaryWriter& w) const {  // World.cs 300
    w.WriteInt32(mapWidth_);
    w.WriteInt32(mapHeight_);
    w.WriteInt32((int32_t)tiles_.size());
    // GAME: 7 bytes per tile (edges, damage as little-endian float, type, random), packed once and written in one call.
    std::vector<uint8_t> packed(tiles_.size() * 7);
    uint8_t* o = packed.data();
    for (const Tile& t : tiles_) {
        uint32_t d;
        std::memcpy(&d, &t.damage, 4);
        o[0] = t.edges;
        o[1] = (uint8_t)d;
        o[2] = (uint8_t)(d >> 8);
        o[3] = (uint8_t)(d >> 16);
        o[4] = (uint8_t)(d >> 24);
        o[5] = t.type;
        o[6] = t.random;
        o += 7;
    }
    w.WriteBytes(packed.data(), packed.size());
    w.WriteInt32((int32_t)boulders_.size());
    for (size_t j = 0; j < boulders_.size(); j++) boulders_[j].saveData(w);
    w.Write(false);
}

// ---------------- queries ----------------

int World::getBlueprintCount(int layer) const {  // World.cs 97 (the original throws for other layers)
    int num = 0;
    for (int i = 0; i < worldWidth; i++)
        for (int j = 0; j < worldHeight; j++) {
            int t = tiles_[tileIndex(i, j)].type;
            if (layer == 1) {
                if (i >= 2 && i < worldWidth - 2 && j < 250 && t >= BLUE_PRINT_1_1 && t <= BLUE_PRINT_1_5) num++;
            } else if (layer == 2) {
                if (i >= 2 && i < worldWidth - 2 && j > 250 && j < 600 && t >= BLUE_PRINT_2_1 && t <= BLUE_PRINT_2_5) num++;
            }
        }
    return num;
}

int World::getTotalResourceValue(int top, int bottom, int (*itemValue)(int)) const {  // World.cs 519
    int num = 0;
    for (int i = 0; i < mapWidth_; i++)
        for (int j = top; j <= bottom; j++) {
            int type = tiles_[i + j * mapWidth_].type;
            int item = tileData[type].itemGiven;
            if (item != ItemsId::None && item != ItemsId::Count) num += itemValue(item) / 2;
        }
    return num;
}

bool World::isTileFilled(int x, int y) const {  // World.cs 542
    if (x >= 0 && y >= 0 && x < worldWidth && y < worldHeight) {
        int t = tiles_[tileIndex(x, y)].type;
        return !(t == EMPTY || t == EMPTY_UNKNOWN || t == LADDER || t == SKY || t == TELEPORTER || t == START);
    }
    return false;
}

void World::updateEdge(int x, int y) {  // World.cs 556
    Tile& t = tiles_[tileIndex(x, y)];
    t.edges = 0;
    if (x <= 0 || y <= 0 || x >= mapWidth_ - 1 || y >= mapHeight_ - 1) return;
    if (!isTileFilled(x, y)) {
        if (isTileFilled(x, y - 1) && isTileFilled(x - 1, y)) t.edges |= 1;  // sic: 1, updateEdges uses 16
        if (isTileFilled(x, y + 1) && isTileFilled(x - 1, y)) t.edges |= 64;
        if (isTileFilled(x, y + 1) && isTileFilled(x + 1, y)) t.edges |= 128;
        if (isTileFilled(x, y - 1) && isTileFilled(x + 1, y)) t.edges |= 32;
    } else {
        if (!isTileFilled(x, y - 1) && !isTileFilled(x - 1, y) && !isTileFilled(x - 1, y - 1)) t.edges |= 1;
        if (!isTileFilled(x, y + 1) && !isTileFilled(x - 1, y) && !isTileFilled(x - 1, y + 1)) t.edges |= 4;
        if (!isTileFilled(x, y + 1) && !isTileFilled(x + 1, y) && !isTileFilled(x + 1, y + 1)) t.edges |= 8;
        if (!isTileFilled(x, y - 1) && !isTileFilled(x + 1, y) && !isTileFilled(x + 1, y - 1)) t.edges |= 2;
    }
}

void World::updateEdges(int x, int y) {  // World.cs 604
    for (int i = x - 2; i <= x + 2; i++) {
        int num = i;
        if (num < 0) num += mapWidth_ - 1;
        num %= mapWidth_ - 1;
        for (int j = y - 1; j <= y + 1; j++) {
            if (num <= 0 || j <= 0 || num >= mapWidth_ - 1 || j >= mapHeight_ - 1) continue;
            Tile& t = tiles_[tileIndex(num, j)];
            t.edges = 0;
            if (!isTileFilled(num, j)) {
                if (isTileFilled(num, j - 1) && isTileFilled(num - 1, j)) t.edges |= 16;
                if (isTileFilled(num, j + 1) && isTileFilled(num - 1, j)) t.edges |= 64;
                if (isTileFilled(num, j + 1) && isTileFilled(num + 1, j)) t.edges |= 128;
                if (isTileFilled(num, j - 1) && isTileFilled(num + 1, j)) t.edges |= 32;
            } else {
                if (!isTileFilled(num, j - 1) && !isTileFilled(num - 1, j) && !isTileFilled(num - 1, j - 1)) t.edges |= 1;
                if (!isTileFilled(num, j + 1) && !isTileFilled(num - 1, j) && !isTileFilled(num - 1, j + 1)) t.edges |= 4;
                if (!isTileFilled(num, j + 1) && !isTileFilled(num + 1, j) && !isTileFilled(num + 1, j + 1)) t.edges |= 8;
                if (!isTileFilled(num, j - 1) && !isTileFilled(num + 1, j) && !isTileFilled(num + 1, j - 1)) t.edges |= 2;
            }
        }
    }
}

void World::uncoverUnknown(const xna::Vector2& position) {  // World.cs 665
    int i = tileIndex((int)position.X / tileSize, (int)position.Y / tileSize);
    if (tiles_[i].type == EMPTY_UNKNOWN) tiles_[i].type = EMPTY;
}

void World::setTile(int x, int y, TILE_TYPE type) { tiles_[tileIndex(x / tileSize, y / tileSize)].type = (uint8_t)type; }

TILE_TYPE World::getTile(int x, int y) const { return (TILE_TYPE)tiles_[tileIndex(x / tileSize, y / tileSize)].type; }

float World::getSolidPercent(int x, int y, int width, int height) const {  // World.cs 1293
    int num = x / tileSize;
    int num2 = y / tileSize;
    if (num2 < earthTop) num2 = earthTop;
    int num3 = 0, num4 = 0;
    for (int i = num; i < num + width / tileSize; i++) {
        if (i <= 0 || i >= worldWidth - 1) continue;
        for (int j = num2; j < num2 + height / tileSize; j++) {
            if (isTileFilled(i, j)) num3++;
            num4++;
        }
    }
    return (float)num3 / (float)num4;
}

// ---------------- collision ----------------

bool World::mapCollision(int x, int y, int w, int h, int typeCheck) const {  // World.cs 1182
    int num = x / tileSize;
    if (num < 0) num = 0;
    int num2 = y / tileSize;
    if (num2 < 0) num2 = 0;
    int num3 = (x + w) / tileSize;
    if (num3 >= mapWidth_) num3 = mapWidth_ - 1;
    int num4 = (y + h) / tileSize;
    if (num4 >= mapHeight_) num4 = mapHeight_ - 1;
    for (int i = num; i <= num3; i++)
        for (int j = num2; j <= num4; j++) {
            int idx = tileIndex(i % (mapWidth_ - 1), j);
            if (rectangleCollision(x, y, w, h, i * tileSize, j * tileSize, tileSize, tileSize) && tiles_[idx].type == typeCheck)
                return true;
        }
    return false;
}

bool World::mapSolidCollision(int x, int y, int w, int h) const {  // World.cs 1219
    int num = x / tileSize;
    int num2 = y / tileSize;
    if (num2 < 0) num2 = 0;
    int num3 = (x + w) / tileSize;
    int num4 = (y + h) / tileSize;
    if (num4 >= mapHeight_) num4 = mapHeight_ - 1;
    for (int i = num; i <= num3; i++)
        for (int j = num2; j <= num4; j++) {
            int idx = tileIndex(i % (mapWidth_ - 1), j);
            if (idx < 0 || idx >= (int)tiles_.size()) return true;  // the original throws here (never reached: rock border)
            if (rectangleCollision(x, y, w, h, i * tileSize, j * tileSize, tileSize, tileSize) && tileData[tiles_[idx].type].isSolid)
                return true;
        }
    return false;
}

// ---------------- digging ----------------

bool World::ladder(int x, int y, float deltaTime) {  // World.cs 1248
    int num = x / tileSize;
    int num2 = y / tileSize;
    Tile& t = tiles_[tileIndex(num, num2)];
    if (t.type != EMPTY) return false;
    t.damage += deltaTime;
    if (0.01 < (double)t.damage) {
        t.type = LADDER;
        t.damage = 0.0f;
        if (!isTileFilled(num, num2 + 1)) {
            tiles_[tileIndex(num, num2)].type = DIRT_WEAK;
            dig(x, y, deltaTime * 100000.0f, false);
            updateEdges(num, num2);
            Boulder b(BoulderType_Ladder);
            b.position.X = (float)(num * tileSize);
            b.position.Y = (float)(num2 * tileSize);
            boulders_.push_back(b);
        }
        return true;
    }
    return false;
}

int World::dig(int x, int y, float deltaTime, bool createParticles) {  // World.cs 1321
    int num = x / tileSize;
    int num2 = y / tileSize;
    int num3 = tileIndex(num, num2);
    int type = tiles_[num3].type;
    bool flag = false, flag2 = false;
    xna::Vector2 val((float)(num * tileSize), (float)(num2 * tileSize));
    val.X += (float)(tileSize / 2);
    val.Y += (float)(tileSize / 2);
    xna::Color newColour(255, 255, 255);
    int num4 = 0;
    if (tileData[tiles_[num3].type].isDrillable) {
        tiles_[num3].damage += deltaTime;
        num4 = 1;
        if (tileData[tiles_[num3].type].maxDamage < tiles_[num3].damage) {
            flag = true;
            flag2 = true;
            newColour = tileData[tiles_[num3].type].particleColour;
        }
    }
    if (!flag) return -(1 + num4);
    int t = tiles_[num3].type;
    if (t >= BLUE_PRINT_1_1 && t <= BLUE_PRINT_2_5) lanternsDist[t - BLUE_PRINT_1_1] = (float)tileSize * 4.5f;
    tiles_[num3].type = EMPTY;
    tiles_[num3].damage = 0.0f;
    if (num < 0) num += tileSize * worldWidth;  // sic
    if (tiles_[tileIndex(num, num2 - 1)].type == ROCK) {
        tiles_[tileIndex(num, num2 - 1)].type = DIRT_WEAK;
        dig(x, y - tileSize, deltaTime * 100000.0f, true);
        updateEdges(num, num2 - 1);
        Boulder b(BoulderType_Rock);
        b.position.X = (float)(num * tileSize);
        b.position.Y = (float)((num2 - 1) * tileSize);
        boulders_.push_back(b);
    } else if (tiles_[tileIndex(num, num2 - 1)].type == LADDER) {
        tiles_[tileIndex(num, num2 - 1)].type = DIRT_WEAK;
        dig(x, y - tileSize, deltaTime * 100000.0f, false);
        updateEdges(num, num2 - 1);
        Boulder b(BoulderType_Ladder);
        b.position.X = (float)(num * tileSize);
        b.position.Y = (float)((num2 - 1) * tileSize);
        boulders_.push_back(b);
    }
    updateEdges(num, num2);
    if (createParticles) {
        int up = tiles_[tileIndex(num, num2 - 1)].type;
        xna::Vector2 val2;
        DigParticle p;
        p.minVelocity = xna::Vector2(-100.0f, -100.0f);
        p.maxVelocity = xna::Vector2(100.0f, -1.0f);
        p.gravity = xna::Vector2(0.0f, (float)tileSize * 9.8f);
        p.hitReaction = 2;  // BOUNCE
        p.bounceEnergy = 0.5f;
        if (up != BARRIER_1 && up != BARRIER_2) {
            for (int i = 0; i < 30; i++) {
                val2.X = (float)rnd.NextDouble() * (float)tileSize * 0.75f;
                val2.X -= (float)(tileSize / 2);
                val2.Y = (float)rnd.NextDouble() * (float)tileSize * 0.75f;
                val2.Y -= (float)(tileSize / 2);
                p.position = val + val2;
                p.minLifeTime = 300;
                p.maxLifeTime = 2000;
                p.colour = xna::Color(106, 53, 0, 255);
                spawnParticle(p);
            }
        }
        if (flag2) {
            for (int j = 0; j < 15; j++) {
                val2.X = (float)rnd.NextDouble() * (float)tileSize;
                val2.X -= (float)(tileSize / 2);
                val2.Y = (float)rnd.NextDouble() * (float)tileSize;
                val2.Y -= (float)(tileSize / 2);
                p.position = val;  // sic: val2 is drawn but not used
                p.minLifeTime = 400;
                p.maxLifeTime = 1000;
                p.colour = newColour;
                spawnParticle(p);
            }
        }
    }
    return type;
}

// ---------------- boulders ----------------

void World::update(float deltaTime) {  // World.cs 506
    if (compactUpdates) {
        // Boulder::update only touches tiles (setTile/updateEdges) and the impact sound, never the boulder list, so
        // updating all and then dropping the dead ones in order gives the same list as erasing inside the loop.
        size_t keep = 0;
        for (size_t i = 0; i < boulders_.size(); i++) {
            boulders_[i].update(deltaTime, *this);
            if (boulders_[i].deleteMe) continue;
            if (keep != i) boulders_[keep] = boulders_[i];
            keep++;
        }
        boulders_.erase(boulders_.begin() + (long)keep, boulders_.end());
        return;
    }
    for (size_t i = 0; i < boulders_.size(); i++) {
        boulders_[i].update(deltaTime, *this);
        if (boulders_[i].deleteMe) {
            boulders_.erase(boulders_.begin() + i);
            i--;
        }
    }
}

// ---------------- map generation ----------------

void World::addKillPit(int x, int startY, int depth, TILE_TYPE pitType) {  // World.cs 2182
    if (x <= 0 || x >= worldWidth - 1) return;
    for (int num = startY; num > startY - depth; num--) {
        if (!(num > 0 && num < worldHeight && num > earthTop + 1)) continue;
        int t = tiles_[tileIndex(x, num)].type;
        if (t != BARRIER_1 && t != BARRIER_2 && !(t >= BLUE_PRINT_1_1 && t <= BLUE_PRINT_2_5) && t != GRASS &&
            t != GRASS_TALL && t != SKY && t != TELEPORTER)
            tiles_[tileIndex(x, num)].type = (uint8_t)pitType;
    }
}

void World::addTeleporter(int x, int y, SceneryHost& scenery) {  // World.cs 2197
    if (x > 4 && x < worldWidth - 4) {
        tiles_[tileIndex(x, y)].type = TELEPORTER;
        tiles_[tileIndex(x, y + 1)].type = GRASS;
        tiles_[tileIndex(x - 1, y + 1)].type = GRASS;
        tiles_[tileIndex(x + 1, y + 1)].type = GRASS;
        updateEdges(x, y);
        updateEdges(x - 1, y + 1);
        updateEdges(x, y + 1);
        updateEdges(x + 1, y + 1);
        xna::Vector2 size = scenery.create(SceneryType_Light, true);
        xna::Vector2 pos;
        pos.X = (float)(x * tileSize + tileSize / 2) - size.X / 2.0f;
        pos.Y = (float)(y * tileSize + tileSize / 2) - size.Y / 2.0f;
        scenery.place(pos);
    }
}

// Ore table per depth band (World.cs 1490-2024): thresholds tested in order on the float draw widened to double.
// kill = addKillPit(depth, type) instead of a tile type.
namespace {
struct Band { int below; const double* thr; const int* typ; int n; };
const int KP5 = -1, KP10U = -2;  // kill pit 5 deep EMPTY / 10 deep EMPTY_UNKNOWN

const double t100[] = {0.0025, 0.05, 0.07, 0.08, 0.13};
const int y100[] = {7, 11, 12, 3, 5};
const double t200[] = {0.0035, 0.04, 0.06, 0.1, 0.15, 0.158};
const int y200[] = {7, 11, 12, 3, 5, 13};
const double t300[] = {0.0025, 0.015, 0.02, 0.023, 0.075, 0.078, 0.085, 0.09, 0.091};
const int y300[] = {8, 14, 16, 3, 5, 15, 11, 12, KP5};
const double t400[] = {0.0035, 0.01, 0.02, 0.04, 0.05, 0.055, 0.075, 0.085, 0.1, 0.102};
const int y400[] = {8, 16, 3, 5, 15, 20, 11, 12, 14, KP10U};
const double t500[] = {0.005, 0.025, 0.035, 0.036, 0.06, 0.0608, 0.065, 0.07, 0.09};
const int y500[] = {17, 16, 20, 9, 5, 15, 11, 12, 14};
const double t600[] = {0.02, 0.0245, 0.0265, 0.021, 0.058, 0.063, 0.073, 0.083, 0.086};
const int y600[] = {17, 20, 9, 3, 5, 16, 12, 14, KP10U};
const double t700[] = {0.004, 0.014, 0.14, 0.15, 0.16, 0.17, 0.171};
const int y700[] = {18, 10, 5, 16, 17, 14, KP5};
const double t800[] = {0.004, 0.014, 0.14, 0.15, 0.16, 0.17, 0.175, 0.176};
const int y800[] = {18, 10, 5, 16, 17, 14, 38, KP5};
const double t900[] = {0.004, 0.014, 0.14, 0.15, 0.16, 0.17, 0.18, 0.185, 0.187};
const int y900[] = {18, 10, 5, 16, 17, 14, 38, 40, KP10U};
const double t1000[] = {0.004, 0.014, 0.14, 0.16, 0.17, 0.18, 0.183, 0.1831};
const int y1000[] = {18, 10, 5, 14, 38, 40, 39, KP10U};
const double t1100[] = {0.014, 0.14, 0.16, 0.163, 0.18, 0.183, 0.1831};
const int y1100[] = {10, 5, 16, 38, 40, 39, KP10U};
const double t1200[] = {0.014, 0.14, 0.16, 0.163, 0.18, 0.189, 0.192, 0.1921};
const int y1200[] = {10, 5, 16, 38, 40, 39, 42, KP10U};
const double t1300[] = {0.14, 0.16, 0.163, 0.165, 0.17, 0.175, 0.1751};
const int y1300[] = {5, 16, 38, 40, 39, 42, KP10U};
const double t1400[] = {0.14, 0.16, 0.163, 0.165, 0.17, 0.175, 0.1751};
const int y1400[] = {5, 16, 41, 40, 39, 42, KP10U};
const double t1500[] = {0.14, 0.183, 0.195};
const int y1500[] = {5, 41, 42};
#define BAND(b, t, y) {b, t, y, (int)(sizeof(t) / sizeof(t[0]))}
// rows < 100 and < 200 redraw before testing; the deeper bands reuse the first draw (the original's "else if (i < 200)"
// duplicate band is dead code and omitted).
const Band kBands[] = {BAND(300, t300, y300),   BAND(400, t400, y400),   BAND(500, t500, y500),   BAND(600, t600, y600),
                       BAND(700, t700, y700),   BAND(800, t800, y800),   BAND(900, t900, y900),   BAND(1000, t1000, y1000),
                       BAND(1100, t1100, y1100), BAND(1200, t1200, y1200), BAND(1300, t1300, y1300), BAND(1400, t1400, y1400),
                       BAND(1500, t1500, y1500)};
#undef BAND
}  // namespace

void World::newMap(SceneryHost& scenery) {  // World.cs 1465
    for (int i = 0; i < mapHeight_; i++)
        for (int j = 0; j < mapWidth_; j++) {
            int num = tileIndex(j, i);
            Tile& tile = tiles_[num];
            tile.type = SKY;
            if (i > mapHeight_ - 10) {
                tile.type = ROCK;
            } else if (i > earthTop) {
                tile.type = DIRT_WEAK;
                float num2 = (float)rnd.NextDouble();
                if (i > 53) {
                    const double* thr = nullptr;
                    const int* typ = nullptr;
                    int n = 0;
                    if (i < 100) {
                        num2 = (float)rnd.NextDouble();
                        thr = t100; typ = y100; n = 5;
                    } else if (i < 200) {
                        num2 = (float)rnd.NextDouble();
                        thr = t200; typ = y200; n = 6;
                    } else {
                        for (size_t b = 0; b < sizeof(kBands) / sizeof(kBands[0]); b++)
                            if (i < kBands[b].below) { thr = kBands[b].thr; typ = kBands[b].typ; n = kBands[b].n; break; }
                    }
                    for (int k = 0; k < n; k++) {
                        if ((double)num2 < thr[k]) {
                            if (typ[k] == KP5) addKillPit(j, i, 5, EMPTY);
                            else if (typ[k] == KP10U) addKillPit(j, i, 10, EMPTY_UNKNOWN);
                            else tile.type = (uint8_t)typ[k];
                            break;
                        }
                    }
                }
            }
            if (i == earthTop + 1) {
                tile.type = GRASS;
                if (j / 3 == tileSize / 3) tile.type = EMPTY;
            }
            if (i == earthTop && j / 3 != tileSize / 3) tile.type = GRASS_TALL;
            if (i == earthTop + 3 && j / 3 == tileSize / 3) tile.type = GRASS;
            if (j < 2 || j >= mapWidth_ - 2) tile.type = ROCK;
        }
    for (int i = 0; i < mapHeight_; i++)
        for (int j = 0; j < mapWidth_; j++)
            if (j >= 2 && j < mapWidth_ - 2) {
                int num = tileIndex(j, i);
                if (i == 250) tiles_[num].type = BARRIER_1;
                if (i == 600) tiles_[num].type = BARRIER_2;
                updateEdge(j, i);
            }
    int j, i;
    if (isTrialMode) {
        j = (int)((float)worldWidth / 1.5f * (float)tileSize) + tileSize / 2;
        i = (earthTop + 3) * tileSize + tileSize / 2;
        j /= tileSize;
        i /= tileSize;
        tiles_[tileIndex(j - 3, i)].type = GEM_RUBY;
    }
    const int num3 = 20, num4 = worldWidth - 15;
    int num5 = earthTop + 2, num6 = 249;
    j = (int)(rnd.NextDouble() * (double)(num4 - num3)) + num3;
    i = (int)(rnd.NextDouble() * (double)(num6 - num5)) + num5;
    j = (int)((float)worldWidth / 1.5f * (float)tileSize) + tileSize / 2;  // sic: overwrites the draws
    i = (earthTop + 3) * tileSize + tileSize / 2;
    j /= tileSize;
    i /= tileSize;
    // blueprints 1_1..1_5: first fixed, the rest at random cells not already holding an earlier one of the set
    for (int bp = 0; bp < 5; bp++) {
        if (bp > 0) {
            for (;;) {
                int t = tiles_[tileIndex(j, i)].type;
                if (!(t >= BLUE_PRINT_1_1 && t < BLUE_PRINT_1_1 + bp)) break;
                j = (int)(rnd.NextDouble() * (double)(num4 - num3)) + num3;
                i = (int)(rnd.NextDouble() * (double)(num6 - num5)) + num5;
            }
        }
        tiles_[tileIndex(j, i)].type = (uint8_t)(BLUE_PRINT_1_1 + bp);
        lanternsPos[bp].X = (float)(j * tileSize + tileSize / 2);
        lanternsPos[bp].Y = (float)(i * tileSize + tileSize / 2);
        lanternsDist[bp] = (float)(tileSize * 5);
    }
    j = (int)(rnd.NextDouble() * (double)(num4 - num3)) + num3;
    num5 = 350;
    num6 = 450;
    addTeleporter(worldWidth / 2, 300, scenery);
    addTeleporter(worldWidth / 2, 650, scenery);
    addTeleporter(worldWidth / 2, 900, scenery);
    addTeleporter(worldWidth / 2, 1200, scenery);
    addTeleporter(worldWidth / 2, 1400, scenery);
    j = (int)(rnd.NextDouble() * (double)(num4 - num3)) + num3;
    i = (int)(rnd.NextDouble() * (double)(num6 - num5)) + num5;
    for (int bp = 0; bp < 5; bp++) {
        if (bp > 0) {
            for (;;) {
                int t = tiles_[tileIndex(j, i)].type;
                if (!(t >= BLUE_PRINT_2_1 && t < BLUE_PRINT_2_1 + bp)) break;
                j = (int)(rnd.NextDouble() * (double)(num4 - num3)) + num3;
                i = (int)(rnd.NextDouble() * (double)(num6 - num5)) + num5;
            }
        }
        tiles_[tileIndex(j, i)].type = (uint8_t)(BLUE_PRINT_2_1 + bp);
        lanternsPos[5 + bp].X = (float)(j * tileSize + tileSize / 2);
        lanternsPos[5 + bp].Y = (float)(i * tileSize + tileSize / 2);
        lanternsDist[5 + bp] = (float)(tileSize * 5);
    }
}

}  // namespace x360
