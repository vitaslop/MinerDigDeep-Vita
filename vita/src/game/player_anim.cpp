// Player Animator (card G10); see player_anim.h.
#include "player_anim.h"
#include "dotnet_random.h"
#include <math.h>
#include <string.h>

namespace mdd_anim {

void Pose::rest(const Bone* b, int n) {
    bones = n < MAX_BONES ? n : MAX_BONES;
    for (int i = 0; i < bones; i++) {
        v[CH_PX][i] = b[i].px; v[CH_PY][i] = b[i].py; v[CH_ROT][i] = b[i].rot;
        v[CH_SX][i] = b[i].sx; v[CH_SY][i] = b[i].sy; v[CH_ALPHA][i] = b[i].a;
    }
}

float eval_curve(const Curve& c, float t) {
    const Key* k = &kKeys[c.first];
    int n = c.count;
    if (n <= 0) return 0;
    if (n == 1 || t <= k[0].t) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int i = 0;
    while (i + 1 < n - 1 && t >= k[i + 1].t) i++;
    const Key& a = k[i];
    const Key& b = k[i + 1];
    float dt = b.t - a.t;
    if (dt <= 0) return b.v;
    if (isinf(a.out) || isinf(b.in)) return a.v;   // stepped tangent
    float s = (t - a.t) / dt, s2 = s * s, s3 = s2 * s;
    float m0 = a.out * dt, m1 = b.in * dt;
    return (2 * s3 - 3 * s2 + 1) * a.v + (s3 - 2 * s2 + s) * m0 + (-2 * s3 + 3 * s2) * b.v + (s3 - s2) * m1;
}

void sample_clip(int clip, float t, Pose& p) {
    const Clip& c = kClips[clip];
    for (int i = 0; i < c.curveCount; i++) {
        const Curve& cv = kCurves[c.firstCurve + i];
        if (cv.bone < p.bones) p.v[cv.chan][cv.bone] = eval_curve(cv, t);
    }
}

// Clip time of a state at normalized time nt (loop wraps, else clamps at the end).
static float clip_time(int clip, float nt) {
    const Clip& c = kClips[clip];
    if (c.length <= 0) return 0;
    if (c.loop) return (nt - floorf(nt)) * c.length;
    return (nt > 1 ? 1 : nt) * c.length;
}

// 1D blend tree weights on yDir (thresholds ascending), Unity's linear neighbour weights, clamped at the ends.
static void blend_weights(int m0, int n, float x, float* w) {
    for (int i = 0; i < n; i++) w[i] = 0;
    if (n == 1) { w[0] = 1; return; }
    if (x <= kMotions[m0].threshold) { w[0] = 1; return; }
    if (x >= kMotions[m0 + n - 1].threshold) { w[n - 1] = 1; return; }
    for (int i = 0; i + 1 < n; i++) {
        float a = kMotions[m0 + i].threshold, b = kMotions[m0 + i + 1].threshold;
        if (x >= a && x <= b) { float k = (x - a) / (b - a); w[i] = 1 - k; w[i + 1] = k; return; }
    }
}

void Animator::reset() {
    for (int i = 0; i < PARAM_COUNT; i++) { param[i] = kParams[i].def; trigger[i] = false; }
    for (int l = 0; l < 2; l++) {
        LayerState& L = layer[l];
        L.cur = kLayers[l].defaultState; L.next = -1;
        L.nt = L.ntPrev = L.ntNext = 0; L.tt = L.td = 0;
    }
}

float Animator::state_length(int s) const {
    const State& st = kStates[s];
    float w[4];
    blend_weights(st.motion0, st.motionCount, param[P_Y_DIR], w);
    float len = 0;
    for (int i = 0; i < st.motionCount; i++) len += w[i] * kClips[kMotions[st.motion0 + i].clip].length;
    return len;
}

float Animator::state_speed(int s) const {
    const State& st = kStates[s];
    return st.speed * (st.speedParam >= 0 ? param[st.speedParam] : 1.0f);
}

bool Animator::cond_ok(const Transition& t) const {
    for (int i = 0; i < t.condCount; i++) {
        const Condition& c = kConditions[t.cond0 + i];
        float v = param[c.param];
        bool trig = kParams[c.param].type == 9;
        bool on = trig ? trigger[c.param] : v != 0;
        switch (c.mode) {
        case 1: if (!on) return false; break;
        case 2: if (on) return false; break;
        case 3: if (!(v > c.threshold)) return false; break;
        case 4: if (!(v < c.threshold)) return false; break;
        case 6: if (!(v == c.threshold)) return false; break;
        case 7: if (!(v != c.threshold)) return false; break;
        default: break;
        }
    }
    return true;
}

// Exit time e: below 1 it repeats every loop (crossing k + e), from 1 up once (crossing e).
bool Animator::exit_ok(const Transition& t, const LayerState& L) const {
    if (!t.hasExit) return true;
    float e = t.exitTime;
    if (e >= 1.0f) return L.ntPrev < e && L.nt >= e;
    float k = floorf(L.nt - e);
    float cross = k + e;
    return cross >= 0 && L.ntPrev < cross && L.nt >= cross;
}

void Animator::fire(LayerState& L, const Transition& t, bool* consumed) {
    for (int i = 0; i < t.condCount; i++) {
        const Condition& c = kConditions[t.cond0 + i];
        if (kParams[c.param].type == 9 && c.mode == 1) consumed[c.param] = true;
    }
    float dur = t.fixed ? t.duration : t.duration * state_length(L.cur);
    if (dur <= 0) {
        L.cur = t.dst; L.next = -1;
        L.nt = L.ntPrev = t.offset;
        return;
    }
    L.next = t.dst; L.ntNext = t.offset; L.tt = 0; L.td = dur;
}

void Animator::update(float dt) {
    if (dt <= 0) return;   // Animator disabled while paused
    bool consumed[PARAM_COUNT];
    memset(consumed, 0, sizeof consumed);
    for (int l = 0; l < kLayerCount && l < 2; l++) {
        LayerState& L = layer[l];
        float len = state_length(L.cur);
        L.ntPrev = L.nt;
        L.nt += len > 0 ? dt * state_speed(L.cur) / len : dt * 60.0f;
        if (L.next >= 0) {
            float ln = state_length(L.next);
            L.ntNext += ln > 0 ? dt * state_speed(L.next) / ln : dt * 60.0f;
            L.tt += dt;
            if (L.tt >= L.td) { L.cur = L.next; L.nt = L.ntPrev = L.ntNext; L.next = -1; }
            continue;   // no interruptions (InterruptionSource None for all but 4 transitions)
        }
        const Layer& ly = kLayers[l];
        const Transition* hit = 0;
        for (int i = 0; i < ly.anyCount && !hit; i++) {
            const Transition& t = kTransitions[ly.any0 + i];
            if (t.dst == L.cur && !t.canSelf) continue;
            if (cond_ok(t) && exit_ok(t, L)) hit = &t;
        }
        const State& st = kStates[L.cur];
        for (int i = 0; i < st.transCount && !hit; i++) {
            const Transition& t = kTransitions[st.trans0 + i];
            if (t.condCount == 0 && !t.hasExit) continue;
            if (cond_ok(t) && exit_ok(t, L)) hit = &t;
        }
        if (hit) fire(L, *hit, consumed);
    }
    // Triggers seen by both layers in the same update; a used trigger resets, an unused one stays set (Unity).
    for (int i = 0; i < PARAM_COUNT; i++) if (consumed[i]) trigger[i] = false;
}

void Animator::state_pose(int s, float nt, Pose& p) const {
    const State& st = kStates[s];
    float w[4];
    blend_weights(st.motion0, st.motionCount, param[P_Y_DIR], w);
    Pose acc;
    acc.bones = p.bones;
    for (int c = 0; c < CH_COUNT; c++) for (int b = 0; b < p.bones; b++) acc.v[c][b] = 0;
    for (int i = 0; i < st.motionCount; i++) {
        if (w[i] <= 0) continue;
        Pose one = p;
        int clip = kMotions[st.motion0 + i].clip;
        sample_clip(clip, clip_time(clip, nt), one);
        for (int c = 0; c < CH_COUNT; c++) for (int b = 0; b < p.bones; b++) acc.v[c][b] += w[i] * one.v[c][b];
    }
    p = acc;
}

static void lerp_pose(Pose& a, const Pose& b, float k) {
    for (int c = 0; c < CH_COUNT; c++) for (int i = 0; i < a.bones; i++) a.v[c][i] += (b.v[c][i] - a.v[c][i]) * k;
}

void Animator::evaluate(Pose& out) const {
    Pose rest;
    rest.rest(kPlayerBones, kPlayerBonesCount);
    // base layer (override)
    out = rest;
    state_pose(layer[0].cur, layer[0].nt, out);
    if (layer[0].next >= 0) {
        Pose n = rest;
        state_pose(layer[0].next, layer[0].ntNext, n);
        lerp_pose(out, n, layer[0].td > 0 ? layer[0].tt / layer[0].td : 1);
    }
    // additive layer: clip(t) - clip(0) of the state (Unity's default additive reference = first frame)
    if (kLayerCount > 1) {
        const LayerState& L = layer[1];
        Pose cur = rest, ref = rest;
        state_pose(L.cur, L.nt, cur);
        state_pose(L.cur, 0, ref);
        if (L.next >= 0) {
            Pose n = rest, nref = rest;
            state_pose(L.next, L.ntNext, n);
            state_pose(L.next, 0, nref);
            float k = L.td > 0 ? L.tt / L.td : 1;
            lerp_pose(cur, n, k); lerp_pose(ref, nref, k);
        }
        for (int b = 0; b < out.bones; b++) {
            out.v[CH_PX][b] += cur.v[CH_PX][b] - ref.v[CH_PX][b];
            out.v[CH_PY][b] += cur.v[CH_PY][b] - ref.v[CH_PY][b];
            out.v[CH_ROT][b] += cur.v[CH_ROT][b] - ref.v[CH_ROT][b];
            if (ref.v[CH_SX][b] != 0) out.v[CH_SX][b] *= cur.v[CH_SX][b] / ref.v[CH_SX][b];
            if (ref.v[CH_SY][b] != 0) out.v[CH_SY][b] *= cur.v[CH_SY][b] / ref.v[CH_SY][b];
        }
    }
}

void HammerBroken::update(float dt) {
    if (!active) return;
    t += dt;
    if (t >= kClips[CLIP_HAMMER_BROKEN].length) active = false;   // anim event DisableGameObject at the end
}

void HammerBroken::evaluate(Pose& out) const {
    out.rest(kHammerBones, kHammerBonesCount);
    sample_clip(CLIP_HAMMER_BROKEN, t, out);
}

// ---- card L2g: drill overlay loop, sell cart and moley clips (keys from drilling / sellcart_* / moley_idle.anim) ----

// GAME: same evaluation as eval_curve on a local key array.
static float eval_keys(const Key* k, int n, float t) {
    if (n <= 0) return 0;
    if (n == 1 || t <= k[0].t) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int i = 0;
    while (i + 1 < n - 1 && t >= k[i + 1].t) i++;
    const Key& a = k[i];
    const Key& b = k[i + 1];
    float dt = b.t - a.t;
    if (dt <= 0) return b.v;
    if (isinf(a.out) || isinf(b.in)) return a.v;
    float s = (t - a.t) / dt, s2 = s * s, s3 = s2 * s;
    float m0 = a.out * dt, m1 = b.in * dt;
    return (2 * s3 - 3 * s2 + 1) * a.v + (s3 - 2 * s2 + s) * m0 + (-2 * s3 + 3 * s2) * b.v + (s3 - s2) * m1;
}
#define MDD_N(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const float kDrillLen = 0.18333334f;
static const Key kDrillRot[] = {{0, 0, 0, 0}, {0.033333335f, 2, -5.754626e-06f, 0}, {0.1f, -4, 6.9602924e-05f, 0},
                                {0.15f, 1, -3.4112923e-05f, 0}, {0.18333334f, 0, -9.632125e-07f, 0}};
static const Key kDrillPx[] = {{0, 0.087f, 0, 0}, {0.016666668f, 0.086f, -1.9371617e-08f, 0},
                               {0.05f, 0.094f, -7.092953e-08f, 0}, {0.083333336f, 0.093f, -0.059999667f, -0.059999675f},
                               {0.11666667f, 0.043f, -4.072985e-07f, 0}, {0.13333334f, 0.08128047f, 1.2399997f, 1.2399998f},
                               {0.16666667f, 0.105f, 0.7143907f, 0.71439064f}, {0.18333334f, 0.117f, 1.1669911e-07f, 0}};
static const Key kDrillPy[] = {{0, -0.112f, 0, 0}, {0.016666668f, -0.121f, -0.71999973f, -0.71999973f},
                               {0.05f, -0.148f, 1.2951593e-07f, 0}, {0.083333336f, -0.071f, 1.1081996e-06f, 0},
                               {0.11666667f, -0.126f, 1.037518e-06f, 0}, {0.13333334f, -0.06864609f, -2.6830105e-07f, 0},
                               {0.16666667f, -0.122f, -1.1827769e-06f, 0}, {0.18333334f, -0.11f, 2.5749213e-07f, 0}};
static const Key kDrillFlip[] = {{0, 0, 0, INFINITY}, {0.033333335f, 1, 0, INFINITY}, {0.05f, 0, 0, INFINITY},
                                 {0.083333336f, 1, 0, INFINITY}, {0.11666667f, 0, 0, INFINITY},
                                 {0.13333334f, 1, 0, INFINITY}, {0.16666667f, 0, 0, 0}, {0.18333334f, 0, 0, 0}};

void DrillAnim::update(float dt, bool isDrilling) {
    if (!isDrilling) { drilling = false; t = 0; return; }   // drill_hide (rest pose, overlay off)
    if (!drilling) { drilling = true; t = 0; return; }      // enters drilling at time 0 (duration-0 transition)
    t += dt;
    if (t >= kDrillLen) t = fmodf(t, kDrillLen);            // loop
}

void DrillAnim::apply(Pose& p) const {
    if (!drilling) return;
    for (int i = 0; i < p.bones && i < kPlayerBonesCount; i++) {
        if (strcmp(kPlayerBones[i].name, "drill")) continue;
        p.v[CH_PX][i] = eval_keys(kDrillPx, MDD_N(kDrillPx), t);
        p.v[CH_PY][i] = eval_keys(kDrillPy, MDD_N(kDrillPy), t);
        p.v[CH_ROT][i] = eval_keys(kDrillRot, MDD_N(kDrillRot), t);
    }
}

bool DrillAnim::overlay_flip_y() const {
    return drilling && eval_keys(kDrillFlip, MDD_N(kDrillFlip), t) > 0.5f;
}

void node_affine(const NodeXf& n, float m[6]) {
    float c = cosf(n.rotZ * 0.017453292f), s = sinf(n.rotZ * 0.017453292f), cx = cosf(n.rotX * 0.017453292f);
    m[0] = c * n.sx; m[1] = -s * n.sy;
    m[2] = cx * s * n.sx; m[3] = cx * c * n.sy;
    m[4] = n.px; m[5] = n.py;
}

void node_retarget(const NodeXf& rest, const NodeXf& now, float* x, float* y, float* rotDeg, float* scaleY) {
    float a[6], b[6];
    node_affine(rest, a); node_affine(now, b);
    float det = a[0] * a[3] - a[1] * a[2];
    if (fabsf(det) < 1e-12f) return;
    float dx = *x - a[4], dy = *y - a[5];
    float lx = (a[3] * dx - a[1] * dy) / det, ly = (-a[2] * dx + a[0] * dy) / det;  // item in the node's space
    *x = b[0] * lx + b[1] * ly + b[4];
    *y = b[2] * lx + b[3] * ly + b[5];
    *rotDeg += now.rotZ - rest.rotZ;
    float c0 = cosf(rest.rotX * 0.017453292f), c1 = cosf(now.rotX * 0.017453292f);
    if (fabsf(c0) > 1e-6f) *scaleY *= c1 / c0;
    if (fabsf(rest.sy) > 1e-6f) *scaleY *= now.sy / rest.sy;
}

static const float kSellUseLen = 3.2833333f;
static const Key kSellRotX[] = {{0, 0, 0, 0}, {0.41666666f, 0, 0, 0}, {0.8666667f, 0, 0, 0}, {1.2f, 0, 0, 0},
                                {1.55f, 0, 0, 0}, {1.7666667f, 33.393017f, 251.74689f, 251.74692f},
                                {2.15f, 90, -133.24959f, -133.2496f}, {2.2333333f, 0, 0.00033043008f, 0},
                                {2.5666666f, 0, 0, 0}, {2.9166667f, 0, 0, 0}, {3.2833333f, 0, 0, 0}};
static const Key kSellRotZ[] = {{0, -9.356001f, 0, 0}, {0.41666666f, -9.356001f, 0, 0},
                                {0.8666667f, -2.894f, 12.350495f, 12.3505f}, {1.2f, 0.55300003f, 6.873224f, 6.873226f},
                                {1.55f, 1.7449083f, 1.8641264f, 1.8641269f}, {1.7666667f, 1.8148484f, 3.105239e-07f, 0},
                                {2.15f, 1.8127478f, -0.92077094f, -0.9207709f},
                                {2.2333333f, 1.6993706f, -1.8432823f, -1.8432826f},
                                {2.5666666f, 0.55300003f, -6.64384f, -6.64384f},
                                {2.9166667f, -2.894f, -13.736097f, -13.736105f}, {3.2833333f, -9.356001f, -17.623648f, 0}};
static const Key kSellPx[] = {{0, 4.909f, 0, -0.83231294f}, {0.41666666f, 4.909f, -4.8654858e-11f, 0},
                              {0.8666667f, 3.199984f, -4.9813824f, -4.9813824f}, {1.2f, 1.145f, -5.2600627f, -5.260062f},
                              {1.6833333f, -0.96f, -2.1775866f, -2.1775868f}, {2.2333333f, -0.96f, 3.157501f, 3.1575007f},
                              {2.5666666f, 1.145f, 6.0931916f, 6.093191f}, {2.9166667f, 3.199984f, 5.266167f, 5.266167f},
                              {3.2833333f, 4.909f, 4.660954f, 0}};
static const Key kSellPy[] = {{0, 0.122f, 0, 0}, {0.41666666f, 0.122f, 0, 0}, {0.8666667f, 0.341f, 0.25533333f, 0.25533333f},
                              {1.2f, 0.349f, 0.020390315f, 0.020390375f}, {1.6833333f, 0.35711068f, 0.008390352f, 0.008390352f},
                              {2.2333333f, 0.35711068f, -0.012166011f, -0.012166011f},
                              {2.5666666f, 0.349f, -0.0235946f, -0.023594601f},
                              {2.9166667f, 0.341f, -0.31006503f, -0.31006503f}, {3.2833333f, 0.122f, -0.5972729f, 0}};

// GAME: SellcartPresentation.Start (card H4): three authored ores, then clones in rows 0.3 higher each, jittered with
// System.Random(0) in the C# call order (angle, x, y).
const CartSlot* sell_cart_slots() {
    static CartSlot s[CART_SLOTS];
    static bool init = false;
    if (init) return s;
    init = true;
    s[0] = CartSlot{0.0f, 1.07f, 0.0f};
    s[1] = CartSlot{-0.35f, 1.37f, 32.380001f};   // quaternion z 0.27882352 w 0.96034235
    s[2] = CartSlot{0.38f, 1.43f, 330.0f};        // quaternion z -0.258819
    mdd::DotNetRandom rnd(0);
    auto lerp = [&rnd](float a, float b) { return a + (b - a) * (float)rnd.NextDouble(); };
    for (int n = 3; n < CART_SLOTS; n++) {
        const CartSlot& o = s[n % 3];
        CartSlot c;
        c.rot = o.rot + lerp(-15.0f, 15.0f);
        c.x = o.x + lerp(-0.07f, 0.07f);
        c.y = o.y + 0.3f * (float)(n / 3) + lerp(-0.01f, 0.01f);
        s[n] = c;
    }
    return s;
}

static const float kSellClearAt = 1.7166667f;   // sellcart_use event ClearResources

void SellCartAnim::update(float dt) {
    if (!using_) return;
    const float before = t;
    t += dt;
    if (before < kSellClearAt && t >= kSellClearAt) resCount = 0;
    if (t >= kSellUseLen) { using_ = false; t = 0; }   // exit time 1, duration 0 -> sellcart_idle
}

// position.z of sellcart_use is above 0 only between these keys (0.106 at 1.2 -> 0.1025 -> 0 at 2.5667).
bool SellCartAnim::behind_shop() const { return using_ && t > 1.2f && t < 2.5666666f; }

void SellCartAnim::resource_pose(int i, float* x, float* y, float* rotDeg, float* scaleY) const {
    const CartSlot& s = sell_cart_slots()[i];
    const NodeXf n = root();
    float m[6];
    node_affine(n, m);
    *x = m[0] * s.x + m[1] * s.y + m[4];
    *y = m[2] * s.x + m[3] * s.y + m[5];
    *rotDeg = s.rot + n.rotZ;
    *scaleY = cosf(n.rotX * 0.017453292f);
}

NodeXf SellCartAnim::root() const {
    if (!using_) return NodeXf{4.909f, 0.122f, -9.356001f, 0, 1, 1};   // sellcart_idle
    return NodeXf{eval_keys(kSellPx, MDD_N(kSellPx), t), eval_keys(kSellPy, MDD_N(kSellPy), t),
                  eval_keys(kSellRotZ, MDD_N(kSellRotZ), t), eval_keys(kSellRotX, MDD_N(kSellRotX), t), 1, 1};
}

NodeXf SellCartAnim::rest() { return NodeXf{4.909f, 0.122f, -9.356449f, 0, 1, 1}; }  // quaternion z -0.08155973

static const float kMoleyLen = 25.0f;
static const Key kMoleyHeadRot[] = {{0, 0, 0, 0}, {8.8f, 1, -3.116929e-08f, 0}, {19.1f, -0.967705f, -8.213458e-08f, 0},
                                    {25, 0, -8.0885e-08f, 0}};
static const Key kMoleyHeadPy[] = {{0, 1.4449877f, 0, 0}, {2.8f, 1.4588519f, 1.5490254e-09f, 0},
                                   {6.2f, 1.4449877f, 4.7469084e-10f, 0}, {8.8f, 1.4588519f, 2.7603787e-11f, 0},
                                   {11.3f, 1.4449877f, 2.3283064e-09f, 0}, {14.1f, 1.4588519f, 1.8877788e-09f, 0},
                                   {17.5f, 1.4449877f, 6.5211586e-11f, 0}, {20.1f, 1.4588519f, 2.7603787e-11f, 0},
                                   {22.8f, 1.4449877f, 2.370053e-10f, 0}, {23.9f, 1.4588519f, 4.713098e-09f, 0},
                                   {25, 1.4449877f, -4.713098e-09f, 0}};
static const Key kMoleyBodyPx[] = {{0, 1.038f, 0, 0}, {6.1f, 1.035f, 5.372906e-11f, 0}, {25, 1.038f, -4.3804214e-11f, 0}};
static const Key kMoleyBodySy[] = {{0, 1, 0, 0}, {16.5f, 1.01f, -1.1254997e-11f, 0}, {25, 1, 7.730705e-11f, 0}};

void MoleyAnim::update(float dt) { t = fmodf(t + dt, kMoleyLen); }

NodeXf MoleyAnim::head() const {
    return NodeXf{1.027f, eval_keys(kMoleyHeadPy, MDD_N(kMoleyHeadPy), t), eval_keys(kMoleyHeadRot, MDD_N(kMoleyHeadRot), t),
                  0, 1, 1};
}

NodeXf MoleyAnim::body() const {
    return NodeXf{eval_keys(kMoleyBodyPx, MDD_N(kMoleyBodyPx), t), 1.173f, 0, 0, 1,
                  eval_keys(kMoleyBodySy, MDD_N(kMoleyBodySy), t)};
}

NodeXf MoleyAnim::head_rest() { return NodeXf{1.027f, 1.449f, 0, 0, 1, 1}; }
NodeXf MoleyAnim::body_rest() { return NodeXf{1.038f, 1.173f, 0, 0, 1, 1}; }

} // namespace mdd_anim
