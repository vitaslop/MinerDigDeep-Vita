// Scenery (D360 Scenery.cs + Resources/scenery.xml): clouds, mountains, hills, shop, save point, trees, grass tufts,
// teleporter lights, crystal. Ported with K8 because newGame/save/load need it (rnd order, save bytes); K10 may extend.
#pragma once
#include <string>
#include "x360/animation.h"
#include "x360/obj.h"
#include "x360/sprite.h"
#include <xna/effect.h>
#include <xna/texture.h>

namespace x360 {

enum SceneryType {
    ST_Shop, ST_Tree, ST_Grass, ST_Cloud, ST_SavePoint, ST_Steel, ST_Light, ST_Mist, ST_Crystal, ST_Mountains, ST_Hills,
    ST_Count
};

// GAME: K27 tree reveal circle (user 2026-11-27; Options "See-through trees", Off = original). Near the tent or the
// shop, FRONT trees get partly transparent in a fixed-size circle around the player, most at the centre, never fully,
// and only within a radius of the building (user 12-11; per pixel, the tree_reveal effect); background trees stay
// opaque and draw behind the buildings. Render only.
struct TreeFade {
    bool on = false;          // this frame: the player is near a building (set by Minor::drawGame; false = original)
    float strength = 0.0f;    // 0..1 alpha of the reveal (never the size), ramps over kTriggerBand outside kTrigger
    xna::Vector2 center;      // player centre in screen coords (logic px, before the view matrix)
    xna::Effect* effect = nullptr;  // tree_reveal (nullptr: not compiled -> front trees draw as the original)
    // Tent / shop circles (centre x, y, radius, soft edge; screen logic px): nothing is see-through outside them.
    float clip[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
};
namespace treefade {
// Radius (logic px, fixed; user playtest). User 12-13: the inner half of the radius is completely clear (player and their
// surroundings fully visible); the smoothstep fade only blends the transparency away between r/2 and r.
extern float kRadius;  // runtime: 98 * the Options slider (scenery.cpp)
extern float kEdge;    // inner half (r/2) fully clear, smoothstep fade from r/2 out to r (user 12-13)
void setRadiusScale(float s);  // sets kRadius = 98 * s, kEdge = kRadius / 2
const float kMaxClear = 1.0f;    // fully clear at the centre: the player and what is around them are seen as if there were no tree
const float kTrigger = 240.0f;     // the player within this distance of the tent / shop drawing ...
const float kTriggerBand = 240.0f; // ... fading the reveal in over this band (alpha only)
const float kClipMargin = 32.0f;   // building circle: half the drawing's diagonal plus this ...
const float kClipEdge = 32.0f;     // ... with this soft edge inside it
float smooth(float e0, float e1, float x);                       // smoothstep, 0 below e0, 1 above e1
float distToRect(xna::Vector2 p, float x, float y, float w, float h);  // 0 inside
// The shader's per-pixel factor on the tree alpha: 1 - strength * (1 - smooth(r - edge, r, |p - c|)) (all target px).
float revealFactor(float px, float py, float cx, float cy, float r, float edge, float strength);
extern const char* const kVertSrc;  // tree_reveal.vert.cg / .frag.cg, built in (no pack or VPK file needed)
extern const char* const kFragSrc;
}  // namespace treefade

// The Minor statics Scenery uses (set by Minor::LoadContent / per frame).
struct SceneryEnv {
    const xna::Texture2D* textures[ST_Count] = {};  // Minor.sceneryTextures (Mist has none in the 360 game)
    const xna::Texture2D* treeTrunk = nullptr;
    const xna::Texture2D* treeLeaves = nullptr;
    xna::Effect* grassSway = nullptr;
    const xna::Matrix* view = nullptr;  // port: the draw scale matrix every SpriteBatch.Begin gets
    bool grassEffect = true;            // switch_360_nograss = false
    int totalTimeMS = 0;                // Minor.totalTimeMS (tree sway)
    TreeFade treeFade;                  // K26/K27
};
extern SceneryEnv sceneryEnv;

class Scenery : public Obj {
public:
    // Parses Resources/scenery.xml once (setup re-reads it per object in the C#; the values are the same).
    static bool LoadXml(const std::string& xml, std::string* err);
    static void ResetLeaves();  // tests: a fresh process's state (the next Scenery redraws the 80 Random(998) leaves)

    Scenery(SceneryType type, bool inFront);
    explicit Scenery(xna::BinaryReader& r);  // Scenery(ref FileStream): loadData then setup (redraws velocity)
    Scenery(const Scenery&) = delete;  // the sprite points at animation_: keep each Scenery at one address
    Scenery& operator=(const Scenery&) = delete;
    void saveData(xna::BinaryWriter& w) const;
    SceneryType getSceneryType() const { return type_; }
    bool isInFront() const { return drawInFront_; }
    void setInFront(bool inFront) { drawInFront_ = inFront; setup(); }
    void update(float deltaTime) override;
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) override;
    bool ok() const { return ok_; }
    // K26: where draw() puts the sprite this frame (screen coords, logic px; size scaled as Sprite draws it).
    xna::Rectangle screenRect(xna::Vector2 camera) const;  // false: type missing from scenery.xml (C#: throws)

private:
    void setup();
    void loadData(xna::BinaryReader& r);
    bool drawInFront_ = false;
    Sprite sprite_;
    Animation animation_{nullptr, 500.0f, true, 1};
    SceneryType type_ = ST_Shop;
    xna::Vector2 gravity_;
    bool darkenBackground_ = false;
    float parallaxValue_ = 1.0f;
    float scale_ = 1.0f;
    bool ok_ = true;
};

}  // namespace x360
