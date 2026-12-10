// GAME: H11a teleporter and giant crystal prefabs (see world_objects.h). Values copied from the AssetRipper export:
// GameObject/Teleporter.prefab, GameObject/TeleporterGoDown Variant.prefab, AnimationClip/teleporter_idle.anim,
// AnimationClip/teleporter_off.anim, GameObject/end game giant crystal.prefab.
#include "world_objects.h"
#include <math.h>

namespace mdd_wobj {
using mdd_render::WorldSprite;

float curve_eval(const Key* k, int n, float t) {
    if (n <= 0) return 0;
    if (t <= k[0].t || n == 1) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int i = 0;
    while (i < n - 2 && t >= k[i + 1].t) i++;
    const Key& a = k[i]; const Key& b = k[i + 1];
    const float dt = b.t - a.t, s = (t - a.t) / dt, s2 = s * s, s3 = s2 * s;
    return (2 * s3 - 3 * s2 + 1) * a.v + (s3 - 2 * s2 + s) * a.out * dt + (-2 * s3 + 3 * s2) * b.v + (s3 - s2) * b.in * dt;
}

void tele_anim_step(TeleAnim* a, bool isOn, float dt) {
    if (isOn != a->on) { a->on = isOn; a->time = 0; }
    a->time += dt;
    const float len = a->on ? 1.0f : 10.0f;   // m_StopTime of teleporter_idle / teleporter_off
    if (a->time >= len) a->time = fmodf(a->time, len);
}

namespace {
// teleporter_idle (1 s): per effect 1..4, localEulerAngles.z, localScale.x, localScale.y, m_Color.a.
const Key kRot[4][5] = {
    {{0, -396.2054f, 0, 1384.4279f}, {0.25f, -50.098454f, 1384.4283f, -496.9486f}, {0.5f, -174.3356f, -496.9486f, -473.31042f},
     {0.75f, -292.6632f, -473.31042f, -417.29077f}, {1, -396.9859f, -417.29077f, 0}},
    {{0, -292.6632f, 0, -426.65686f}, {0.25f, -399.32742f, -426.65686f, 1396.9159f}, {0.5f, -50.098454f, 1396.9154f, -496.9486f},
     {0.75f, -174.3356f, -496.9486f, -473.31042f}, {1, -292.6632f, -473.31042f, 0}},
    {{0, -174.3356f, 0, -471.948f}, {0.25f, -292.3226f, -471.948f, -421.77515f}, {0.5f, -397.7664f, -421.77515f, 1390.6718f},
     {0.75f, -50.098454f, 1390.6713f, -496.9486f}, {1, -174.3356f, -496.9486f, 0}},
    {{0, -50.098454f, 0, -519.6731f}, {0.25f, -180.01672f, -519.6731f, -456.61255f}, {0.5f, -294.16986f, -456.61255f, -423.7522f},
     {0.75f, -400.1079f, -423.7522f, 1400.0378f}, {1, -50.098454f, 1400.0374f, 0}},
};
const Key kScaleX[4][5] = {
    {{0, 0, 0, 4}, {0.25f, 1, 4, -0.55758333f}, {0.5f, 0.86060417f, -0.55758333f, -0.9634278f},
     {0.75f, 0.6197472f, -0.9634278f, -2.1652799f}, {1, 0.078427255f, -2.1652799f, 0}},
    {{0, 0.45077434f, 0, -1.0830973f}, {0.25f, 0.18f, -1.0830969f, 3.28f}, {0.5f, 1, 3.280001f, -0.82793856f},
     {0.75f, 0.79301536f, -0.82793856f, -1.3689641f}, {1, 0.45077434f, -1.3689636f, 0}},
    {{0, 0.79301697f, 0, -1.2024395f}, {0.25f, 0.49240708f, -1.2024395f, -1.9696283f}, {0.5f, 0, -1.9696283f, 4},
     {0.75f, 1, 4, -0.8279321f}, {1, 0.79301697f, -0.8279321f, 0}},
    {{0, 1, 0, -0.86431336f}, {0.25f, 0.78392166f, -0.86431336f, -0.55777f}, {0.5f, 0.64447916f, -0.55777f, -2.1723871f},
     {0.75f, 0.10138236f, -2.1723871f, 3.5944705f}, {1, 1, 3.5944695f, 0}},
};
const Key kScaleY[4][5] = {
    {{0, 0, 0, 4}, {0.25f, 1, 4, -0.55758333f}, {0.5f, 0.86060417f, -0.55758333f, -0.9296448f},
     {0.75f, 0.62819296f, -0.9296448f, -2.1652493f}, {1, 0.086880624f, -2.1652493f, 0}},
    {{0, 0.45077434f, 0, -1.0830973f}, {0.25f, 0.18f, -1.0830969f, 3.28f}, {0.5f, 1, 3.280001f, -0.82793856f},
     {0.75f, 0.79301536f, -0.82793856f, -1.3689641f}, {1, 0.45077434f, -1.3689636f, 0}},
    {{0, 0.79301697f, 0, -1.2024395f}, {0.25f, 0.49240708f, -1.2024395f, -1.9696283f}, {0.5f, 0, -1.9696283f, 4},
     {0.75f, 1, 4, -0.8279321f}, {1, 0.79301697f, -0.8279321f, 0}},
    {{0, 1, 0, -0.6421809f}, {0.25f, 0.83945477f, -0.6421809f, -0.98266125f}, {0.5f, 0.59378946f, -0.98266125f, -1.9696283f},
     {0.75f, 0.10138236f, -1.9696283f, 3.5944705f}, {1, 1, 3.5944695f, 0}},
};
const Key kAlpha1[5] = {{0, 0, 0, 0}, {0.25f, 0, 0, 4}, {0.5f, 1, 4, -0.61446935f}, {0.875f, 0.769574f, -5.2e-8f, 0}, {1, 0, -6.156594f, 0}};
const Key kAlpha2[6] = {{0, 0.8f, 0, -0.94623566f}, {0.125f, 0.68172055f, 0, 0}, {0.25f, 0, -5.4537663f, 0}, {0.5f, 0, 0, 4},
                        {0.75f, 1, 4, -0.79999995f}, {1, 0.8f, -0.79999995f, 0}};
const Key kAlpha3[5] = {{0, 1, 0, -0.7360921f}, {0.375f, 0.72396547f, 5.2e-8f, 0}, {0.5f, 0, -5.7917256f, 0}, {0.75f, 0, 0, 4}, {1, 1, 4, 0}};
const Key kAlpha4[5] = {{0, 0, 0, 4}, {0.25f, 1, 4, -0.82621384f}, {0.625f, 0.6901698f, -9.7e-8f, 0}, {0.75f, 0, -5.5213585f, 0}, {1, 0, 0, 0}};
const Key* const kAlpha[4] = {kAlpha1, kAlpha2, kAlpha3, kAlpha4};
const int kAlphaN[4] = {5, 6, 5, 5};
const float kIdleGlowAlpha = 0.28235295f;
// teleporter_off (10 s): glow localEulerAngles.z and alpha; constant glow / front frame grey.
const Key kOffGlowRot[3] = {{0, 0, 0, 0}, {5, 180, 36, 36}, {10, 360, 2.74e-6f, 0}};
const Key kOffGlowAlpha[3] = {{0, 0.23921569f, 0, 0}, {5, 0.3254902f, 1.3e-8f, 0}, {10, 0.23921569f, -1.3e-8f, 0}};
const float kOffGlowRgb = 0.4245283f, kOffFrameRgb = 0.745283f;

// Prefab SpriteRenderer colours (m_Color): root Circle and the four effects.
const float kCircle[2][4] = {{0.8396226f, 0.8396226f, 0.33664113f, 1}, {0.0745098f, 0.1682212f, 0.67058825f, 1}};
const float kEffect[2][4][3] = {
    {{1, 0.97177446f, 0.4575472f}, {0.9981183f, 1, 0.482f}, {1, 0.97320735f, 0.504f}, {0.9898987f, 1, 0.468f}},
    {{0.062656015f, 0.5100188f, 0.97900003f}, {0.062656015f, 0.5100188f, 0.97900003f}, {0.062656015f, 0.5100188f, 0.97900003f},
     {0.062656015f, 0.5100188f, 0.97900003f}},
};

void put(WorldSprite* o, int sid, int order, float x, float y, float sx, float sy, float rot, float r, float g, float b, float a) {
    o->d.sprite = sid; o->d.x = x; o->d.y = y; o->d.scaleX = sx; o->d.scaleY = sy; o->d.rotDeg = rot;
    o->d.r = r; o->d.g = g; o->d.b = b; o->d.a = a; o->order = order; o->disc = 0;
}
}  // namespace

int tele_sprites(const Ids& ids, Kind kind, const TeleAnim& a, float x, float y, WorldSprite* out) {
    const int k = kind == TELE_GO_DOWN ? 1 : 0;
    int n = 0;
    // Root Circle (order -11): the off clip disables it (m_Enabled 0); idle restores it (write defaults).
    if (a.on && ids.circle >= 0) {
        put(&out[n], ids.circle, -11, x, y, 1, 1, 0, kCircle[k][0], kCircle[k][1], kCircle[k][2], kCircle[k][3]);
        out[n++].disc = 1;
    }
    const float fr = a.on ? 1.0f : kOffFrameRgb;
    if (ids.frame >= 0) put(&out[n++], ids.frame, -9, x, y, 1, 1, 0, fr, fr, fr, 1);
    if (ids.glow >= 0) {
        if (a.on) put(&out[n++], ids.glow, -8, x, y, 2, 2, 0, 1, 1, 1, kIdleGlowAlpha);
        else put(&out[n++], ids.glow, -8, x, y, 2, 2, curve_eval(kOffGlowRot, 3, a.time), kOffGlowRgb, kOffGlowRgb, kOffGlowRgb,
                 curve_eval(kOffGlowAlpha, 3, a.time));
    }
    if (a.on)   // the off clip disables the four effects
        for (int e = 0; e < 4; e++) {
            if (ids.effect[e] < 0) continue;
            const float sx = curve_eval(kScaleX[e], 5, a.time), sy = curve_eval(kScaleY[e], 5, a.time);
            const float al = curve_eval(kAlpha[e], kAlphaN[e], a.time);
            put(&out[n++], ids.effect[e], -10, x, y, sx, sy, curve_eval(kRot[e], 5, a.time), kEffect[k][e][0], kEffect[k][e][1],
                kEffect[k][e][2], al);
        }
    return n;
}

int crystal_sprites(const Ids& ids, WorldSprite* out) {
    int n = 0;
    const float cx = 0.0f, cy = -723.0f + 5.2f;   // child "giant crystal" of the root at cell (0,-723)
    if (ids.crystal >= 0) put(&out[n++], ids.crystal, -9, cx, cy, 1, 1, 0, 1, 1, 1, 1);
    if (ids.diamond >= 0) put(&out[n++], ids.diamond, -10, cx + 0.7f, cy - 1.76f, 1, 1, 0, 1, 1, 1, 1);
    return n;
}

mdd_render::LightMask crystal_light() {
    mdd_render::LightMask m = {0.0f, -723.0f + 5.2f, 16.0f, 0.0f};
    return m;
}

void sort_by_order(WorldSprite* s, int n) {
    for (int i = 1; i < n; i++) {
        WorldSprite v = s[i];
        int j = i - 1;
        while (j >= 0 && s[j].order > v.order) { s[j + 1] = s[j]; j--; }
        s[j + 1] = v;
    }
}

}  // namespace mdd_wobj
