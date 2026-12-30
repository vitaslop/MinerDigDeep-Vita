// FW: shared kernels (origin: core/include/xna/xna_math.h + modules/tmf-transpiler/engine/xna/xna_math.h, docs/MERGE_XNA.md step 2)
// Scalar MathHelper kernels for both XNA dialects: C++17, header only, no exceptions, no allocation, no XNA types.
// Where the dialects differ in result bits both forms are here; each caller keeps the one it has today.
// Build with -ffp-contract=off: the operation order below is the contract.
#pragma once
#include <cmath>

namespace xk {

// Upper bound first, then lower (XNA order: lo wins when lo > hi). NaN passes through.
template <class T> constexpr T clamp(T v, T lo, T hi) {
    v = v > hi ? hi : v;
    return v < lo ? lo : v;
}

// XNA formula. Not exactly b at t == 1.
constexpr float lerp(float a, float b, float t) { return a + (b - a) * t; }
// Exact end point: b for every t >= 1 (the 360 evaluated wider, so games compare with ==).
constexpr float lerp_end(float a, float b, float t) { return t >= 1.0f ? b : a + (b - a) * t; }

// Power form with exact end points (XNA 4.0 MathHelper.Hermite).
constexpr float hermite(float v1, float t1, float v2, float t2, float s) {
    if (s == 0.0f) return v1;
    if (s == 1.0f) return v2;
    const float s2 = s * s, s3 = s * s2;
    return (2.0f * v1 - 2.0f * v2 + t2 + t1) * s3 + (3.0f * v2 - 3.0f * v1 - 2.0f * t1 - t2) * s2 + t1 * s + v1;
}
// Basis form (the transpiler shim's): same curve, other rounding.
constexpr float hermite_basis(float v1, float t1, float v2, float t2, float s) {
    const float s2 = s * s, s3 = s * s2;
    const float h1 = 2.0f * s3 - 3.0f * s2 + 1.0f, h2 = -2.0f * s3 + 3.0f * s2, h3 = s3 - 2.0f * s2 + s, h4 = s3 - s2;
    return v1 * h1 + v2 * h2 + t1 * h3 + t2 * h4;
}

// Core's form: Hermite with zero tangents.
constexpr float smoothstep_hermite(float a, float b, float t) { return hermite(a, 0.0f, b, 0.0f, clamp(t, 0.0f, 1.0f)); }
// The shim's form: n*n*(3-2n), then the exact-end lerp.
constexpr float smoothstep_poly(float a, float b, float t) {
    const float n = clamp(t, 0.0f, 1.0f);
    return lerp_end(a, b, n * n * (3.0f - 2.0f * n));
}

constexpr float barycentric(float v1, float v2, float v3, float a1, float a2) { return v1 + (v2 - v1) * a1 + (v3 - v1) * a2; }

constexpr float catmull_rom(float v1, float v2, float v3, float v4, float t) {
    const float t2 = t * t, t3 = t * t2;
    return 0.5f * (2.0f * v2 + (-v1 + v3) * t + (2.0f * v1 - 5.0f * v2 + 4.0f * v3 - v4) * t2 + (-v1 + 3.0f * v2 - 3.0f * v3 + v4) * t3);
}

// Result in (-pi, pi].
inline float wrap_angle(float a) {
    a = (float)std::remainder((double)a, 6.2831854820251465);
    if (a <= -3.14159274f) a += 6.28318548f;
    else if (a > 3.14159274f) a -= 6.28318548f;
    return a;
}

}  // namespace xk
