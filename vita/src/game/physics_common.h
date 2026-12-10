// Shared helpers for the gameplay physics port (card C3): Unity Mathf semantics, Vector2 math in float, the
// GraniteLib TimeStepper, AABB trigger overlap, and the event queue the presentation layer drains.
// The original has no physics engine in gameplay (docs/REF_physics.md): every function here mirrors C# float code.
#pragma once
#include <math.h>
#include <stdint.h>
#include <vector>

namespace mdd {
namespace phys {

struct Vec2 {
    float x, y;
};
inline Vec2 v2(float x, float y) { Vec2 v = {x, y}; return v; }
inline Vec2 operator+(Vec2 a, Vec2 b) { return v2(a.x + b.x, a.y + b.y); }
inline Vec2 operator-(Vec2 a, Vec2 b) { return v2(a.x - b.x, a.y - b.y); }
inline Vec2 operator*(Vec2 a, float s) { return v2(a.x * s, a.y * s); }
inline Vec2 operator/(Vec2 a, float s) { return v2(a.x / s, a.y / s); }
inline bool operator==(Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; }

// Mathf.* = (float)System.Math.*((double)f). Mathf.Round is banker's rounding (Math.Round): rint() in the
// default round-to-nearest-even mode.
inline float mf_floor(float f) { return (float)floor((double)f); }
inline float mf_ceil(float f) { return (float)ceil((double)f); }
inline float mf_round(float f) { return (float)rint((double)f); }
inline int mf_round_to_int(float f) { return (int)rint((double)f); }
inline int mf_floor_to_int(float f) { return (int)floor((double)f); }
inline float mf_abs(float f) { return fabsf(f); }
inline float mf_sin(float f) { return (float)sin((double)f); }
inline float mf_cos(float f) { return (float)cos((double)f); }
inline float mf_atan(float f) { return (float)atan((double)f); }
inline float mf_pow(float f, float p) { return (float)pow((double)f, (double)p); }
inline float mf_sqrt(float f) { return (float)sqrt((double)f); }
inline float mf_sign(float f) { return f >= 0.0f ? 1.0f : -1.0f; }
inline float mf_min(float a, float b) { return a < b ? a : b; }
inline float mf_max(float a, float b) { return a > b ? a : b; }
inline float mf_clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float mf_clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
inline float mf_lerp(float a, float b, float t) { return a + (b - a) * mf_clamp01(t); }
inline float mf_lerp_unclamped(float a, float b, float t) { return a + (b - a) * t; }
inline float v2_magnitude(Vec2 v) { return mf_sqrt(v.x * v.x + v.y * v.y); }
inline float v2_sqr_magnitude(Vec2 v) { return v.x * v.x + v.y * v.y; }
static const float PI_F = 3.14159265358979323846f; // (float)Math.PI
static const float PHYSICS2D_GRAVITY_Y = -80.0f;    // Physics2DSettings gravity (read only by MovingTiles)
static const float FIXED_DELTA_TIME = 0.016f;       // TimeManager fixed timestep
static const float MAXIMUM_DELTA_TIME = 0.33333334f; // TimeManager maximum allowed timestep

// GraniteLib TimeStepper: double accumulator, float steps; without AllowSmallerStepDurations the remainder carries.
struct TimeStepper {
    float stepDuration;
    bool allowSmaller;
    double accumulator;
    TimeStepper(float step, bool smaller) : stepDuration(step), allowSmaller(smaller), accumulator(0.0) {}
    void ProgressTime(float realDeltaTime) { accumulator += realDeltaTime; }
    bool NextStep(float* out) {
        if (allowSmaller) {
            if (accumulator > 0.0) {
                *out = mf_min((float)accumulator, stepDuration);
                accumulator -= *out;
                return true;
            }
        } else if (accumulator >= (double)stepDuration) {
            *out = stepDuration;
            accumulator -= *out;
            return true;
        }
        *out = 0.0f;
        return false;
    }
};

// Unity 2D trigger overlap stand-in (Physics2D is only used for triggers, REF_physics.md). Box2D reports a
// trigger contact when the gap between two polygons is below their summed radii; Unity's polygon radius is the
// default contact offset 0.01 (Physics2DSettings), so two boxes touch when they are closer than 2 * 0.01.
static const float TRIGGER_CONTACT_OFFSET = 0.01f;
struct Box {
    float cx, cy, hx, hy; // centre and half extents
};
inline Box box_make(float cx, float cy, float sx, float sy) { Box b = {cx, cy, sx * 0.5f, sy * 0.5f}; return b; }
inline bool boxes_touch(const Box& a, const Box& b) {
    float m = 2.0f * TRIGGER_CONTACT_OFFSET;
    return fabsf(a.cx - b.cx) < a.hx + b.hx + m && fabsf(a.cy - b.cy) < a.hy + b.hy + m;
}

// Everything the C# did through Animator triggers, AudioSource.PlayOneShot, UnityEvents and Instantiate is
// reported here; the presentation/game layer drains PhysicsSim::events once per frame.
enum SimEventType {
    // sounds (SoundsPlayer clip names)
    EV_SND_JUMP, EV_SND_JUMP_LANDING, EV_SND_FALL_LANDING, EV_SND_LADDER_RUNG, EV_SND_PICKAXE_USE,
    EV_SND_PICKAXE_DIG_IMPACT, EV_SND_HAMMER_IMPACT, EV_SND_ROCK_BREAKING, EV_SND_DIRT_CRUMBLING,
    EV_SND_LADDER_BUILT, EV_SND_LIFT_BUILT, EV_SND_GRABHOOK_USE, EV_SND_FAINTED, EV_SND_TELEPORT,
    // animator triggers
    EV_ANIM_JUMP, EV_ANIM_LANDED, EV_ANIM_SWING_PICK, EV_ANIM_SWING_HAMMER, EV_ANIM_HAMMER_BROKEN,
    // effects: x,y = world position
    EV_FX_DIG_PARTICLES, EV_FX_PARACHUTE_CLOSING,
    // PlatformerCharacter events
    EV_OPEN_SHOP, EV_SELL_CART, EV_TELEPORTER_USED, EV_TELEPORTER_GO_DOWN_USED, EV_FOUND_GIANT_CRYSTAL,
    EV_LIGHT_FUEL_EMPTY, EV_ENTERING_MINE, EV_HIT_BY_ROCK, EV_TELEPORTER_DEPTH, EV_VIEW_STATISTICS,
    EV_MAY_REQUIRE_RESCUE, EV_NO_LIFTS_BELOW_HERE, EV_INPUT_CONTEXT_CHANGED, // x,y = tutorial position
    EV_DIG,          // a = DigResult, b = dug tile byte, c = bag overflowed (0/1), x,y = target cell
    EV_PLAYER_DIED,  // Death() ran (after EV_SND_FAINTED)
    // World.DigCell completed (a,b = cell, c = dug tile byte): dig particles / dirt / blueprint light removal
    EV_CELL_DUG,
    // moving tiles: a = object id, b = MovingObjectKind
    EV_MO_SPAWN, EV_MO_IMPACT, EV_MO_REMOVE,
    // cave-ins: a,b = area min, c,d = area max; EV_CAVEIN_WARNING a = level (0 low, 1 medium, 2 high)
    EV_CAVEIN_START, EV_CAVEIN_END, EV_CAVEIN_CLEAR, EV_CAVEIN_WARNING,
    EV_LIFT_ADDED // a = lift index
};
struct SimEvent {
    int type;
    int a, b, c, d;
    float x, y;
};

} // namespace phys
} // namespace mdd
