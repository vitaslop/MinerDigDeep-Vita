// Pure maths of the above-ground scene and the background shader (host-testable, no GL). Sources: GraniteLib ParallaxEffect,
// CloudMoveEffect, Unity AnimationCurve (Hermite keys), and the disassembled "Game/Background dirt" vertex shader.
#pragma once
#include <math.h>
#include <string.h>

namespace mdd_render {

// ParallaxEffect.LateUpdate: x = camX + (originalX - camX) / z for z > 0 (y untouched).
inline float parallax_x(float camX, float originalX, float z) { return z > 0 ? camX + (originalX - camX) / z : originalX; }

// CloudMoveEffect.Update: originalX += speed * dt; past 36 it wraps back by 72.
inline float cloud_advance(float originalX, float speed, float dt) {
    originalX += speed * dt;
    if (originalX > 36.0f) originalX -= 72.0f;
    return originalX;
}

// Unity AnimationCurve.Evaluate for non-weighted keys: cubic Hermite per segment with out/in slopes scaled by the span.
// keys sorted by t; t is clamped (the caller wraps looping clips).
template <class K> float curve_eval(const K* k, int n, float t) {
    if (n <= 0) return 0;
    if (t <= k[0].t) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int i = 0;
    while (i + 1 < n && k[i + 1].t < t) i++;
    const K& a = k[i]; const K& b = k[i + 1];
    float dt = b.t - a.t;
    if (dt <= 0) return a.v;
    if (isinf(a.out) || isinf(b.in)) return a.v;  // stepped key
    float s = (t - a.t) / dt, s2 = s * s, s3 = s2 * s;
    float m0 = a.out * dt, m1 = b.in * dt;
    return (2 * s3 - 3 * s2 + 1) * a.v + (s3 - 2 * s2 + s) * m0 + (-2 * s3 + 3 * s2) * b.v + (s3 - s2) * m1;
}

// GAME: (cards H4/H5) above-ground items that an Animator or SellcartPresentation moves, by their sprite name in
// surface_data.h (each name is used only there). SN_ORE = the three authored cart ores, hidden by the original's Start.
enum SurfaceNode { SN_NONE = 0, SN_CART, SN_CART_BACK, SN_ORE, SN_MOLE_HEAD, SN_MOLE_BODY };
inline int surface_node_for(const char* sprite) {
    if (!strcmp(sprite, "sell cart")) return SN_CART;
    if (!strcmp(sprite, "sell cart back")) return SN_CART_BACK;
    if (!strcmp(sprite, "Ore Tin")) return SN_ORE;
    if (!strcmp(sprite, "moley head")) return SN_MOLE_HEAD;
    if (!strcmp(sprite, "moley body")) return SN_MOLE_BODY;
    return SN_NONE;
}

// "Game/Background dirt" vertex shader: uv = (pos.xy - camPos.xy * 0.1) * (1/4, 1/2.88) (texture _ParallaxTex = dirt
// background.png, ST 1,1,0,0). So one texture repeat covers 4 x 2.88 world units and the repeat grid starts at camPos*0.1.
const float kBgRepeatW = 4.0f, kBgRepeatH = 1.0f / 0.347222f, kBgCameraFactor = 0.1f;
inline void background_origin(float camX, float camY, float* ox, float* oy) { *ox = camX * kBgCameraFactor; *oy = camY * kBgCameraFactor; }

// "Game/supersample" pixel shader: 4 taps at uv + o*(1,1) with o = a*ddx(u) + b*ddy(u), (a,b) in this table, averaged.
const float kSuperTaps[4][2] = {{0.125f, 0.375f}, {0.375f, -0.125f}, {-0.125f, -0.375f}, {-0.375f, 0.125f}};

} // namespace mdd_render
