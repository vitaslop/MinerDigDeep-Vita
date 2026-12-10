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

// GAME: K27 tree reveal circle (always on, user 2026-11-27; replaces K26's per-sprite fade option). Near the tent or
// the shop, FRONT trees are transparent inside a fixed-size circle around the player (per pixel, the tree_reveal
// effect); background trees stay opaque and draw behind the buildings. Render only: no rnd, no save bytes, no logic.
struct TreeFade {
    bool on = false;          // this frame: the player is near a building (set by Minor::drawGame; false = original)
    float strength = 0.0f;    // 0..1 alpha of the reveal (never the size), ramps over kTriggerBand outside kTrigger
    xna::Vector2 center;      // player centre in screen coords (logic px, before the view matrix)
    xna::Effect* effect = nullptr;  // tree_reveal (nullptr: not compiled -> front trees draw as the original)
};
namespace treefade {
// Radius (logic px, fixed; user playtest): the player (36 px tall: collision box and still/run frames) plus one player
// height above the head, then +50% (user): clear to 72 px from the player centre, then a visible 26 px smoothstep ramp to
// opaque (user playtest: a transition, not a rim), so the circle ends at 98 (x360_minor k27 checks).
const float kRadius = 98.0f;
const float kEdge = 26.0f;         // smoothstep ramp inside kRadius (logic px; ~17 screen px at view 2/3)
const float kTrigger = 240.0f;     // the player within this distance of the tent / shop drawing ...
const float kTriggerBand = 240.0f; // ... fading the reveal in over this band (alpha only)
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
