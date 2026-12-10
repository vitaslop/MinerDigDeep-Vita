// Particle effects (card L2g): the Shuriken subset the game's dig / dust / rock-break prefabs use, read from the pack's
// particles.txt (written by tools/convert/convert_raw.py from the ParticleSystem prefabs). No GL here: parser,
// simulation and quad building are host-testable; particles_gl.cpp uploads and draws.
//
// particles.txt (one record per line, '#' comments):
//   version 1
//   role <name> <effect>                  dig_progress dig_dirt dig_dust destroy_stone impact
//   tile <type> <isDirt> <effect|-1>      TilePresentationData per tile type (128 = any resource)
//   effect <name> ... end                 one prefab; systems in hierarchy order
//   system <name> ... endsystem           xf px py pz qx qy qz qw (root-relative; Instantiate makes the root identity)
//     main duration looping maxParticles simSpace | lifetime/speed/size/rotation/gravity <mmc> | color <mmg>
//     shape type angle length radius radiusThickness arc px py pz rx ry rz sx sy sz bx by bz randDir spherDir randPos
//     emission <mmc> | burst time cycles interval probability <mmc> | sizelife sep <mmc> | <mmc> | rotlife <mmc>
//     colorlife <mmg> | limit sep dampen <mmc> | collision type mode minKill maxKill radiusScale <mmc>|<mmc>|<mmc>
//     render sortOrder r g b a | uv tilesX tilesY animType rowIndex cycles <mmc> | <mmc> | texture <file>
//     frame qx0 qy0 qx1 qy1 u0 v0 u1 v1 [sprite]   per grid cell: quad sub-rect (0..1, y up) + uv (sprite or texture)
//   mmc: c v | r min max | k scalar n (t v in out)*n | kk scalar n (...) n (...)
//   mmg: c rgba | cc rgba rgba | g grad | gg grad grad | rg grad;  grad: nc (r g b t)*nc na (a t)*na mode
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace mdd_render {

struct Pack;

// FW: Unity AnimationCurve / MinMaxCurve / Gradient / MinMaxGradient evaluation (any Unity port).
struct PCurve {
    std::vector<float> k;  // t, v, in, out per key
    float eval(float t) const;  // Unity AnimationCurve.Evaluate, clamped ends, inf tangent = step
};
struct PMinMax {
    enum { CONST, RANDOM, CURVE, CURVES };
    int mode = CONST;
    float a = 0, b = 0;   // const: a; random: a..b; curves: b = scalar
    PCurve c0, c1;        // curve: c1; curves: c0 (min) .. c1 (max)
    float eval(float t, float rnd) const;  // t = normalized time, rnd 0..1 (per particle)
};
struct PGradient {
    std::vector<float> c, a;  // r g b t / a t
    int mode = 0;             // 0 blend, 1 fixed
    void eval(float t, float* rgba) const;
};
struct PMinMaxGrad {
    enum { COLOR, COLORS, GRAD, GRADS, RANDOM_COLOR };
    int mode = COLOR;
    float c0[4] = {1, 1, 1, 1}, c1[4] = {1, 1, 1, 1};
    PGradient g0, g1;
    void eval(float t, float rnd, float* rgba) const;
};

struct PFrame {
    float q[4];   // quad sub-rect: x0 y0 x1 y1 (0..1 of the particle quad, y up)
    float uv[4];  // u0 v0 u1 v1 inside the sprite / texture (v0 = top)
    std::string sprite;  // atlas sprite name, empty = loose texture (or empty cell when q is all 0)
    // resolved by particles_resolve
    int slot = -1;        // texture slot, -1 = draw nothing
    float tuv[4] = {0, 0, 0, 0};  // final texture uv (top-left, bottom-right)
};

struct PSystemDef {
    std::string name;
    float pos[3] = {0, 0, 0}, rot[4] = {0, 0, 0, 1};
    float duration = 1; int looping = 0, maxParticles = 1000, simSpace = 0;
    PMinMax lifetime, speed, size, rotation, gravity;
    PMinMaxGrad color;
    bool hasShape = false;
    int shapeType = 0;  // 4 cone, 5 box, 8 cone volume (others: a point)
    float angle = 0, length = 0, radius = 0, radiusThickness = 1, arc = 360;
    float shPos[3] = {0, 0, 0}, shRot[3] = {0, 0, 0}, shScale[3] = {1, 1, 1}, boxThick[3] = {0, 0, 0};
    float randDir = 0, spherDir = 0, randPos = 0;
    bool hasEmission = false;
    PMinMax rate;
    struct Burst { float time; int cycles; float interval, probability; PMinMax count; };
    std::vector<Burst> bursts;
    bool hasSizeLife = false; int sizeSep = 0; PMinMax sizeX, sizeY;
    bool hasRotLife = false; PMinMax rotLife;
    bool hasColorLife = false; PMinMaxGrad colorLife;
    bool hasLimit = false; int limitSep = 0; float limitDampen = 0; PMinMax limit;
    bool hasCollision = false; int colType = 0, colMode = 0; float minKill = 0, maxKill = 10000, radiusScale = 1;
    PMinMax dampen, bounce, lifeLoss;
    int sortOrder = 0; float tint[4] = {1, 1, 1, 1};
    bool hasUV = false; int tilesX = 1, tilesY = 1, animType = 0, rowIndex = 0; float cycles = 1;
    PMinMax frameOverTime, startFrame;
    std::string texture;  // loose texture (pack-relative), empty = atlas sprites
    std::vector<PFrame> frames;
};

struct PEffectDef { std::string name; std::vector<PSystemDef> systems; };

enum ParticleRole { ROLE_DIG_PROGRESS, ROLE_DIG_DIRT, ROLE_DIG_DUST, ROLE_DESTROY_STONE, ROLE_IMPACT, ROLE_COUNT };

struct ParticleTable {
    std::vector<PEffectDef> effects;
    int role[ROLE_COUNT] = {-1, -1, -1, -1, -1};
    struct Tile { int type, isDirt, effect; };
    std::vector<Tile> tiles;
    // texture slots after particles_resolve: atlas file (shared with the renderer) or a loose texture
    struct Slot { std::string file; bool atlas; };
    std::vector<Slot> slots;
    const Tile* tile(int type) const;  // resources (bit 7 set) map to 128; null = unknown type
};

// FW: text parser (mixed with the game's table layout). Returns false + *err on the first bad line.
bool particles_parse(const std::string& text, ParticleTable* out, std::string* err);
// Maps atlas sprite frames to atlas texture slots + uv and loose textures to their own slots. Frames whose sprite is
// missing from the pack draw nothing. Returns the number of unresolved sprite frames.
int particles_resolve(ParticleTable* t, const Pack& pack);

// FW: deterministic xorshift32 (fixed seed: the same event sequence gives the same particles).
struct PRng {
    uint32_t s = 0x2545F491u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float unit() { return (next() >> 8) * (1.0f / 16777216.0f); }  // [0,1)
};

struct Particle {
    float p[3], v[3];
    float age, life, startLife;
    float size, rot, rotVel;
    float col[4];
    float rndSize, rndRot, rndCol, rndLimit, startFrame;
    uint16_t effect, system;
    uint8_t frame;
};

// Solid test for 2D world collision (layer "Solid"): cell coordinates.
typedef bool (*SolidFn)(int cx, int cy, void* user);

struct ParticleQuad { float x, y, sx, sy, rotRad, rgba[4]; int effect, system, frame; };

// FW: CPU particle simulation (mixed with the game's role names). One instance per spawned prefab.
class ParticleSim {
public:
    enum { MAX_PARTICLES = 2048, MAX_EMITTERS = 128 };
    explicit ParticleSim(uint32_t seed = 0x2545F491u) { reset(seed); }
    void reset(uint32_t seed = 0x2545F491u);
    const ParticleTable* table = nullptr;
    // Instantiate(effect prefab, (x, y, 0), identity). Returns false when the table / effect is missing or full.
    bool spawn(int effect, float x, float y);
    bool spawn_role(int role, float x, float y);
    // GAME: World.DigCell effects at cell + 0.5: the tile's digParticlesPrefab, plus DugTile + dust if it is dirt.
    // tileType: tile id, resources = 128 + resource id (any value >= 128).
    void dig_cell(int cx, int cy, int tileType);
    // GAME: FallingObjectHazard.OnImpact: dust for falling rocks (FallingRock / FallingRockRound only).
    void impact(float x, float y) { spawn_role(ROLE_IMPACT, x, y); }
    // GAME: World.ClearTutorialStones per cleared cell: DestroyStone + dust at cell + 0.5.
    void destroy_stone(int cx, int cy);
    void update(float dt, SolidFn solid, void* user);
    int count() const { return (int)parts.size(); }
    int emitters() const { return (int)emit.size(); }
    const std::vector<Particle>& particles() const { return parts; }
    // Visible quads with minOrder <= sortOrder <= maxOrder, in emission order.
    int quads(int minOrder, int maxOrder, std::vector<ParticleQuad>* out) const;
    uint32_t hash() const;  // state checksum (host determinism test)
private:
    struct Emitter { uint16_t effect, system; float x, y, z, t, acc; int burstFired[4]; };
    PRng rng;
    std::vector<Particle> parts;
    std::vector<Emitter> emit;
    void emit_one(const Emitter& e, const PSystemDef& d, float nt);
};

// Vertex layout shared with particles_gl.cpp (matches render.cpp's Vert).
struct PVert { float x, y, u, v; uint32_t c; };
// FW: batches the quads of a sort-order range into one vertex list per texture slot (4 verts per quad, BL BR TR TL).
int particles_build(const ParticleSim& sim, int minOrder, int maxOrder, std::vector<std::vector<PVert>>* perSlot);

// ---- GL side (particles_gl.cpp, Vita only) ----
// Loads <packDir>particles.txt + resolves frames against <packDir>sprites.json. false: no effects (missing table).
bool particles_load(const char* packDir);
ParticleSim& particles_sim();
void particles_set_enabled(bool on);  // test switch "noparticles": off = nothing spawns or draws
bool particles_enabled();
// Draws the sort-order range with a world projection from cam (restores the previous matrices). One draw per texture.
struct Camera;
void particles_draw(const Camera& cam, int minOrder, int maxOrder);

// GAME: tutorial extra light (World.CreateTutorialLight + TutorialCleanupScreen's shrink): a LightMask for
// WorldView.extraLights. create() on Submit, start_shrink() once the stones are cleared + 1.5 s, update(dt) each frame
// while shrinking, clear() when the camera reached the player / Skip / NewWorld / CreateMineObjects.
struct TutorialLight {
    bool active = false, shrinking = false;
    float t = 0;
    void create() { active = true; shrinking = false; t = 0; }
    void clear() { active = false; shrinking = false; }
    void start_shrink() { if (active) { shrinking = true; t = 0; } }
    void update(float dt) { if (active && shrinking) t += dt; }
    // false when there is no light; else fills x, y, diameter (18) and diameterY (16) as Unity scales the prefab.
    bool mask(float* x, float* y, float* diameter, float* diameterY) const;
};

} // namespace mdd_render
