// GAME: H11a world prefabs the tilemaps do not cover: Teleporter / TeleporterGoDown Variant (with the teleporter_idle and
// teleporter_off clips of Teleporter.controller) and the end game giant crystal. GL-free so the host test can check it.
#pragma once
#include "render.h"

namespace mdd_wobj {

// Unity AnimationCurve key (weightedMode 0): value + tangents in units per second.
struct Key { float t, v, in, out; };
// Unity Hermite evaluation; t is clamped to the first/last key.
float curve_eval(const Key* k, int n, float t);

// Sprite ids (render_find_sprite; -1 = missing, the part is skipped).
struct Ids { int circle, frame, glow, effect[4], crystal, diamond; };

// Animator of one teleporter: default state teleporter_off; isOn true -> teleporter_idle, false -> off, both transitions
// with duration 0 and no exit time, so the new state starts at time 0. Both clips loop.
struct TeleAnim { bool on; float time; };
void tele_anim_step(TeleAnim* a, bool isOn, float dt);

enum Kind { TELE_NORMAL, TELE_GO_DOWN };
enum { kTeleSprites = 7, kCrystalSprites = 2 };
// The prefab's SpriteRenderers in hierarchy order at the cell centre (x, y); returns how many were written (<= 7).
int tele_sprites(const Ids& ids, Kind kind, const TeleAnim& a, float x, float y, mdd_render::WorldSprite* out);
// Giant crystal (order -9) and diamond (order -10); the instance root is cell (0,-723).
int crystal_sprites(const Ids& ids, mdd_render::WorldSprite* out);
// The crystal's SpriteMask child "Light": diameter 16 at the giant crystal's position.
mdd_render::LightMask crystal_light();
// Stable sort by sorting order (same order keeps hierarchy / creation order).
void sort_by_order(mdd_render::WorldSprite* s, int n);

}  // namespace mdd_wobj
