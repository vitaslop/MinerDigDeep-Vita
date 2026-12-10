// Player Animator (card G10): Player.controller's two layers (base override + additive look layer) and the player /
// broken-hammer clips from player_anim_data.h, evaluated with Unity's Hermite keys. No GL: host-testable.
// Simplifications vs Unity (see objectives/G10_report.md): no interruption of running transitions, rotation blended
// as Z angles (the rig is 2D), exit time checked as a normalized-time crossing.
#pragma once
#include "player_anim_data.h"

namespace mdd_anim {

enum { MAX_BONES = 16, CH_PX = 0, CH_PY, CH_ROT, CH_SX, CH_SY, CH_ALPHA, CH_COUNT };

// Local transforms of one rig (rest pose + clip values).
struct Pose {
    float v[CH_COUNT][MAX_BONES];
    int bones;
    void rest(const Bone* b, int n);
};

float eval_curve(const Curve& c, float t);                      // Unity AnimationCurve.Evaluate (clamped ends)
// Writes the clip's channels at time t (seconds) into p (other channels keep their value).
void sample_clip(int clip, float t, Pose& p);

struct Animator {
    float param[PARAM_COUNT];
    bool trigger[PARAM_COUNT];
    struct LayerState {
        int cur, next;        // next = -1: no transition running
        float nt, ntPrev;     // normalized time of cur
        float ntNext;         // normalized time of next
        float tt, td;         // transition elapsed / duration (s)
    } layer[2];
    void reset();
    void set_float(int p, float v) { param[p] = v; }
    void set_bool(int p, bool v) { param[p] = v ? 1.0f : 0.0f; }
    void set_trigger(int p) { trigger[p] = true; }
    void update(float dt);    // Animator update: advance, then fire transitions (triggers consumed)
    void evaluate(Pose& out) const;   // player rig pose (kPlayerBones)
    const char* state_name(int l) const { return kStates[layer[l].cur].name; }
private:
    float state_length(int s) const;
    float state_speed(int s) const;
    bool cond_ok(const Transition& t) const;
    bool exit_ok(const Transition& t, const LayerState& L) const;
    void fire(LayerState& L, const Transition& t, bool* consumed);
    void state_pose(int s, float nt, Pose& p) const;
};

// One-shot hammer_broken clip on the broken hammer rig (HammerDestroyAnim): active for its 1 s length.
struct HammerBroken {
    bool active = false;
    float x = 0, y = 0, t = 0;
    void start(float wx, float wy) { active = true; x = wx; y = wy; t = 0; }
    void update(float dt);
    void evaluate(Pose& out) const;
};

// GAME (card L2g): Drill.controller on the "drill" bone: drill_hide (default) <-> drilling (loop 0.1833 s) on the
// bool drill = _isDrilling, transitions of duration 0. drilling shakes the drill (rotZ, px, py) and shows the
// "animation overlay" child with a stepped flipY; drill_hide hides the overlay and the bone keeps its rest pose.
struct DrillAnim {
    bool drilling = false;
    float t = 0;
    void update(float dt, bool isDrilling);
    void apply(Pose& p) const;        // writes the drill bone's px/py/rot while drilling
    bool overlay_on() const { return drilling; }
    bool overlay_flip_y() const;      // SpriteRenderer.flipY of the overlay (mirror about the pivot: scaleY -1)
};

// GAME (card L2g): local transform of an animated above-ground node (SellCart / Moley controllers).
// rotX: Euler x in degrees (the cart tips over x while dumping: seen from the front, y shrinks by cos(rotX)).
struct NodeXf { float px, py, rotZ, rotX, sx, sy; };
// Unity Euler order Z, X, Y on a 2D point: x' = m0 x + m1 y + m4, y' = m2 x + m3 y + m5 (parent space).
void node_affine(const NodeXf& n, float m[6]);
// Moves a pre-flattened item of a node's subtree from the rest pose to the animated pose: (x, y) relative to the
// node's parent, rotDeg / scaleY of the item. Rotation adds the rotZ delta; scaleY takes the sy and cos(rotX) ratios
// (exact for the cart's near-zero rotZ while tipping, approximate otherwise).
void node_retarget(const NodeXf& rest, const NodeXf& now, float* x, float* y, float* rotDeg, float* scaleY);

// SellCart.controller: sellcart_idle (default, static pose) -> Play("sellcart_use") on GameScreen.OnSellCart -> exit
// time 1 back to idle. sellcart_use also disables the cart's BoxCollider2D until its end (stepped m_Enabled).

// GAME (card H4): SellcartPresentation's 120 ore sprites, local to "sell cart" (res (0..2) and their clones).
enum { CART_SLOTS = 120 };
struct CartSlot { float x, y, rot; };
const CartSlot* sell_cart_slots();

struct SellCartAnim {
    bool using_ = false;
    float t = 0;
    int resCount = 0;                    // SellcartPresentation._nextResIndex: slots 0..resCount-1 are shown
    int resIds[CART_SLOTS] = {};         // Resources enum id of each shown slot
    // AddResource; false when all slots are taken (the biggest bag holds exactly CART_SLOTS).
    bool add_resource(int resource) {
        if (resCount >= CART_SLOTS) return false;
        resIds[resCount++] = resource;
        return true;
    }
    void play() { using_ = true; t = 0; }
    void update(float dt);               // also runs the clip event ClearResources (1.7166667 s)
    bool behind_shop() const;            // clip position z > 0: the cart sorts behind the other order -3 sprites
    // Slot i of the animated cart, relative to "Shop and cart".
    void resource_pose(int i, float* x, float* y, float* rotDeg, float* scaleY) const;
    NodeXf root() const;                 // "sell cart" local pose (parent "Shop and cart")
    bool collider_enabled() const { return !using_; }
    static NodeXf rest();                // world.unity pose of "sell cart"
};

// Moley.controller: moley_idle (25 s loop) on "moley head" / "moley body" (parent "moley").
struct MoleyAnim {
    float t = 0;
    void update(float dt);
    NodeXf head() const;
    NodeXf body() const;
    static NodeXf head_rest();
    static NodeXf body_rest();
};

} // namespace mdd_anim
