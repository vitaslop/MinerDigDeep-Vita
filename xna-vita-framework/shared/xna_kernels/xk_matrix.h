// FW: shared kernels (origin: modules/tmf-transpiler/engine/xna/xna_math.cpp MAT/QUAT, docs/MERGE_XNA.md step 5)
// Matrix and quaternion kernels on plain float arrays: matrix = 16 floats row-major (M11 M12 .. M44), quaternion = X Y Z W,
// vector = X Y Z. Operation order is the transpiler shim's (XNA 4.0 hand-unrolled forms); do not regroup terms.
// Header only, inline, no allocation, no XNA types. Build with -ffp-contract=off.
// Outputs may alias inputs: every input is read into locals before the first store.
#pragma once
#include <cmath>

namespace xk {

// sqrt through double, rounded to float (the shim's xna::fsqrt).
inline float sqrt_d(float v) { return (float)std::sqrt((double)v); }

// XNA 4.0 Matrix.Invert (term grouping of the 360 code). Singular input gives inf/nan like XNA.
inline void mat_invert_xna(const float* in, float* out) {
    const float m11 = in[0], m12 = in[1], m13 = in[2], m14 = in[3], m21 = in[4], m22 = in[5], m23 = in[6], m24 = in[7];
    const float m31 = in[8], m32 = in[9], m33 = in[10], m34 = in[11], m41 = in[12], m42 = in[13], m43 = in[14], m44 = in[15];
    const float n17 = m33 * m44 - m34 * m43, n18 = m32 * m44 - m34 * m42, n19 = m32 * m43 - m33 * m42;
    const float n20 = m31 * m44 - m34 * m41, n21 = m31 * m43 - m33 * m41, n22 = m31 * m42 - m32 * m41;
    const float n23 = m22 * n17 - m23 * n18 + m24 * n19;
    const float n24 = -(m21 * n17 - m23 * n20 + m24 * n21);
    const float n25 = m21 * n18 - m22 * n20 + m24 * n22;
    const float n26 = -(m21 * n19 - m22 * n21 + m23 * n22);
    const float n27 = 1.0f / (m11 * n23 + m12 * n24 + m13 * n25 + m14 * n26);
    float r[16];
    r[0] = n23 * n27; r[4] = n24 * n27; r[8] = n25 * n27; r[12] = n26 * n27;
    r[1] = -(m12 * n17 - m13 * n18 + m14 * n19) * n27;
    r[5] = (m11 * n17 - m13 * n20 + m14 * n21) * n27;
    r[9] = -(m11 * n18 - m12 * n20 + m14 * n22) * n27;
    r[13] = (m11 * n19 - m12 * n21 + m13 * n22) * n27;
    const float n28 = m23 * m44 - m24 * m43, n29 = m22 * m44 - m24 * m42, n30 = m22 * m43 - m23 * m42;
    const float n31 = m21 * m44 - m24 * m41, n32 = m21 * m43 - m23 * m41, n33 = m21 * m42 - m22 * m41;
    r[2] = (m12 * n28 - m13 * n29 + m14 * n30) * n27;
    r[6] = -(m11 * n28 - m13 * n31 + m14 * n32) * n27;
    r[10] = (m11 * n29 - m12 * n31 + m14 * n33) * n27;
    r[14] = -(m11 * n30 - m12 * n32 + m13 * n33) * n27;
    const float n34 = m23 * m34 - m24 * m33, n35 = m22 * m34 - m24 * m32, n36 = m22 * m33 - m23 * m32;
    const float n37 = m21 * m34 - m24 * m31, n38 = m21 * m33 - m23 * m31, n39 = m21 * m32 - m22 * m31;
    r[3] = -(m12 * n34 - m13 * n35 + m14 * n36) * n27;
    r[7] = (m11 * n34 - m13 * n37 + m14 * n38) * n27;
    r[11] = -(m11 * n35 - m12 * n37 + m14 * n39) * n27;
    r[15] = (m11 * n36 - m12 * n38 + m13 * n39) * n27;
    for (int i = 0; i < 16; i++) out[i] = r[i];
}

// Matrix from a unit quaternion (q = X Y Z W).
inline void mat_from_quaternion(const float* q, float* out) {
    const float X = q[0], Y = q[1], Z = q[2], W = q[3];
    const float xx = X * X, yy = Y * Y, zz = Z * Z, xy = X * Y, zw = Z * W, zx = Z * X, yw = Y * W, yz = Y * Z, xw = X * W;
    const float r[16] = {1.0f - 2.0f * (yy + zz), 2.0f * (xy + zw), 2.0f * (zx - yw), 0,
                         2.0f * (xy - zw), 1.0f - 2.0f * (zz + xx), 2.0f * (yz + xw), 0,
                         2.0f * (zx + yw), 2.0f * (yz - xw), 1.0f - 2.0f * (yy + xx), 0, 0, 0, 0, 1};
    for (int i = 0; i < 16; i++) out[i] = r[i];
}

// Rotation matrix to quaternion (XNA branch order).
inline void quat_from_matrix(const float* m, float* q) {
    const float M11 = m[0], M12 = m[1], M13 = m[2], M21 = m[4], M22 = m[5], M23 = m[6], M31 = m[8], M32 = m[9], M33 = m[10];
    const float tr = M11 + M22 + M33;
    float X, Y, Z, W;
    if (tr > 0.0f) {
        float s = sqrt_d(tr + 1.0f); W = s * 0.5f; s = 0.5f / s;
        X = (M23 - M32) * s; Y = (M31 - M13) * s; Z = (M12 - M21) * s;
    } else if (M11 >= M22 && M11 >= M33) {
        const float s = sqrt_d(1.0f + M11 - M22 - M33), i = 0.5f / s;
        X = 0.5f * s; Y = (M12 + M21) * i; Z = (M13 + M31) * i; W = (M23 - M32) * i;
    } else if (M22 > M33) {
        const float s = sqrt_d(1.0f + M22 - M11 - M33), i = 0.5f / s;
        X = (M21 + M12) * i; Y = 0.5f * s; Z = (M32 + M23) * i; W = (M31 - M13) * i;
    } else {
        const float s = sqrt_d(1.0f + M33 - M11 - M22), i = 0.5f / s;
        X = (M31 + M13) * i; Y = (M32 + M23) * i; Z = 0.5f * s; W = (M12 - M21) * i;
    }
    q[0] = X; q[1] = Y; q[2] = Z; q[3] = W;
}

// Spherical interpolation, shortest arc (angles through double like the shim).
inline void quat_slerp(const float* a, const float* b, float t, float* out) {
    const float ax = a[0], ay = a[1], az = a[2], aw = a[3], bx = b[0], by = b[1], bz = b[2], bw = b[3];
    float d = ax * bx + ay * by + az * bz + aw * bw, s1, s2;
    bool neg = false;
    if (d < 0.0f) { neg = true; d = -d; }
    if (d > 0.999999f) { s1 = 1.0f - t; s2 = neg ? -t : t; }
    else {
        const float ang = (float)std::acos((double)d), inv = (float)(1.0 / std::sin((double)ang));
        s1 = (float)std::sin((double)((1.0f - t) * ang)) * inv;
        s2 = neg ? -(float)std::sin((double)(t * ang)) * inv : (float)std::sin((double)(t * ang)) * inv;
    }
    out[0] = s1 * ax + s2 * bx; out[1] = s1 * ay + s2 * by; out[2] = s1 * az + s2 * bz; out[3] = s1 * aw + s2 * bw;
}

// Right-handed look-at; pos, target, up = X Y Z.
inline void mat_lookat(const float* pos, const float* target, const float* up, float* out) {
    const float px = pos[0], py = pos[1], pz = pos[2];
    float zx = px - target[0], zy = py - target[1], zz = pz - target[2];
    float n = 1.0f / sqrt_d(zx * zx + zy * zy + zz * zz);
    zx *= n; zy *= n; zz *= n;
    float xx = up[1] * zz - up[2] * zy, xy = up[2] * zx - up[0] * zz, xz = up[0] * zy - up[1] * zx;
    n = 1.0f / sqrt_d(xx * xx + xy * xy + xz * xz);
    xx *= n; xy *= n; xz *= n;
    const float yx = zy * xz - zz * xy, yy = zz * xx - zx * xz, yz = zx * xy - zy * xx;
    const float r[16] = {xx, yx, zx, 0, xy, yy, zy, 0, xz, yz, zz, 0,
                         -(xx * px + xy * py + xz * pz), -(yx * px + yy * py + yz * pz), -(zx * px + zy * py + zz * pz), 1};
    for (int i = 0; i < 16; i++) out[i] = r[i];
}

// Perspective projections. No argument checks here: the caller validates (the shim throws).
inline void mat_perspective_fov(float fov, float aspect, float zn, float zf, float* out) {
    const float yScale = 1.0f / (float)std::tan((double)(fov * 0.5f)), xScale = yScale / aspect;
    const float r[16] = {xScale, 0, 0, 0, 0, yScale, 0, 0, 0, 0, zf / (zn - zf), -1, 0, 0, zn * zf / (zn - zf), 0};
    for (int i = 0; i < 16; i++) out[i] = r[i];
}
inline void mat_perspective(float w, float h, float zn, float zf, float* out) {
    const float r[16] = {2.0f * zn / w, 0, 0, 0, 0, 2.0f * zn / h, 0, 0, 0, 0, zf / (zn - zf), -1, 0, 0, zn * zf / (zn - zf), 0};
    for (int i = 0; i < 16; i++) out[i] = r[i];
}
inline void mat_perspective_offcenter(float l, float r_, float b, float t, float zn, float zf, float* out) {
    const float r[16] = {2.0f * zn / (r_ - l), 0, 0, 0, 0, 2.0f * zn / (t - b), 0, 0, (l + r_) / (r_ - l), (t + b) / (t - b), zf / (zn - zf), -1,
                         0, 0, zn * zf / (zn - zf), 0};
    for (int i = 0; i < 16; i++) out[i] = r[i];
}

// Matrix.Decompose: row lengths = scale (a mirrored basis negates scale X); false = degenerate (q = identity).
inline bool mat_decompose(const float* m, float* scale, float* quat, float* trans) {
    trans[0] = m[12]; trans[1] = m[13]; trans[2] = m[14];
    float x = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]), y = std::sqrt(m[4] * m[4] + m[5] * m[5] + m[6] * m[6]),
          z = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    const float det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
    if (det < 0) x = -x;
    scale[0] = x; scale[1] = y; scale[2] = z;
    if (std::fabs(x) < 1e-6f || y < 1e-6f || z < 1e-6f) { quat[0] = 0; quat[1] = 0; quat[2] = 0; quat[3] = 1; return false; }
    float r[16];
    for (int i = 0; i < 16; i++) r[i] = m[i];
    r[0] /= x; r[1] /= x; r[2] /= x; r[4] /= y; r[5] /= y; r[6] /= y; r[8] /= z; r[9] /= z; r[10] /= z;
    r[3] = r[7] = r[11] = r[12] = r[13] = r[14] = 0; r[15] = 1;
    quat_from_matrix(r, quat);
    return true;
}

}  // namespace xk
