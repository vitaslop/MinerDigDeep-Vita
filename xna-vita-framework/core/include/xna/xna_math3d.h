// FW: math. XNA 4 Matrix / Quaternion / Plane / Ray / BoundingBox / BoundingSphere / BoundingFrustum, row-vector convention,
// float operation order kept as in XNA (cos/sin/tan/sqrt through double like the C# Math class). Re-implemented natively.
#pragma once
#include <xna/xna_math.h>
#include <xna/strict.h>
#include "../../../shared/xna_kernels/xk_matrix.h"   // relative: games add core/include by hand

namespace xna {

enum class ContainmentType { Disjoint = 0, Contains = 1, Intersects = 2 };
enum class PlaneIntersectionType { Front = 0, Back = 1, Intersecting = 2 };

// 4x4 row-major matrix, row vectors (v * M). m[] aliases M11..M44 (also what SpriteBatch's transform reads).
struct Matrix {
    union {
        struct { float M11, M12, M13, M14, M21, M22, M23, M24, M31, M32, M33, M34, M41, M42, M43, M44; };
        float m[16];
    };
    Matrix() { for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0f : 0.0f; }
    Matrix(float m11, float m12, float m13, float m14, float m21, float m22, float m23, float m24,
           float m31, float m32, float m33, float m34, float m41, float m42, float m43, float m44) {
        M11 = m11; M12 = m12; M13 = m13; M14 = m14; M21 = m21; M22 = m22; M23 = m23; M24 = m24;
        M31 = m31; M32 = m32; M33 = m33; M34 = m34; M41 = m41; M42 = m42; M43 = m43; M44 = m44;
    }
    static Matrix Identity() { return Matrix(); }
    Vector3 Translation() const { return Vector3(M41, M42, M43); }
    void SetTranslation(const Vector3& v) { M41 = v.X; M42 = v.Y; M43 = v.Z; }
    Vector3 Up() const { return Vector3(M21, M22, M23); }
    Vector3 Down() const { return Vector3(-M21, -M22, -M23); }
    Vector3 Right() const { return Vector3(M11, M12, M13); }
    Vector3 Left() const { return Vector3(-M11, -M12, -M13); }
    Vector3 Forward() const { return Vector3(-M31, -M32, -M33); }
    Vector3 Backward() const { return Vector3(M31, M32, M33); }

    static Matrix CreateTranslation(float x, float y, float z = 0.0f) { Matrix r; r.M41 = x; r.M42 = y; r.M43 = z; return r; }
    static Matrix CreateTranslation(const Vector3& v) { return CreateTranslation(v.X, v.Y, v.Z); }
    static Matrix CreateScale(float x, float y, float z = 1.0f) { Matrix r; r.M11 = x; r.M22 = y; r.M33 = z; return r; }
    static Matrix CreateScale(float s) { return CreateScale(s, s, s); }
    static Matrix CreateScale(const Vector3& v) { return CreateScale(v.X, v.Y, v.Z); }
    static Matrix CreateRotationX(float a) {
        Matrix r; float c = (float)std::cos((double)a), s = (float)std::sin((double)a);
        r.M22 = c; r.M23 = s; r.M32 = -s; r.M33 = c; return r;
    }
    static Matrix CreateRotationY(float a) {
        Matrix r; float c = (float)std::cos((double)a), s = (float)std::sin((double)a);
        r.M11 = c; r.M13 = -s; r.M31 = s; r.M33 = c; return r;
    }
    static Matrix CreateRotationZ(float a) {
        Matrix r; float c = (float)std::cos((double)a), s = (float)std::sin((double)a);
        r.M11 = c; r.M12 = s; r.M21 = -s; r.M22 = c; return r;
    }
    static Matrix CreateFromAxisAngle(const Vector3& axis, float angle) {
        float x = axis.X, y = axis.Y, z = axis.Z;
        float s = (float)std::sin((double)angle), c = (float)std::cos((double)angle);
        float xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z;
        Matrix r;
        r.M11 = xx + c * (1.0f - xx); r.M12 = xy - c * xy + s * z; r.M13 = xz - c * xz - s * y; r.M14 = 0;
        r.M21 = xy - c * xy - s * z; r.M22 = yy + c * (1.0f - yy); r.M23 = yz - c * yz + s * x; r.M24 = 0;
        r.M31 = xz - c * xz + s * y; r.M32 = yz - c * yz - s * x; r.M33 = zz + c * (1.0f - zz); r.M34 = 0;
        r.M41 = 0; r.M42 = 0; r.M43 = 0; r.M44 = 1;
        return r;
    }
    static Matrix CreateFromQuaternion(const Quaternion& q);
    static Matrix CreateFromYawPitchRoll(float yaw, float pitch, float roll);
    static Matrix CreateWorld(const Vector3& position, const Vector3& forward, const Vector3& up) {
        Vector3 z = Vector3::Normalize(-forward);
        Vector3 x = Vector3::Normalize(Vector3::Cross(up, z));
        Vector3 y = Vector3::Cross(z, x);
        Matrix r;
        r.M11 = x.X; r.M12 = x.Y; r.M13 = x.Z; r.M14 = 0;
        r.M21 = y.X; r.M22 = y.Y; r.M23 = y.Z; r.M24 = 0;
        r.M31 = z.X; r.M32 = z.Y; r.M33 = z.Z; r.M34 = 0;
        r.M41 = position.X; r.M42 = position.Y; r.M43 = position.Z; r.M44 = 1;
        return r;
    }
    static Matrix CreateLookAt(const Vector3& pos, const Vector3& target, const Vector3& up) {
        Vector3 z = Vector3::Normalize(pos - target);
        Vector3 x = Vector3::Normalize(Vector3::Cross(up, z));
        Vector3 y = Vector3::Cross(z, x);
        Matrix r;
        r.M11 = x.X; r.M12 = y.X; r.M13 = z.X; r.M14 = 0;
        r.M21 = x.Y; r.M22 = y.Y; r.M23 = z.Y; r.M24 = 0;
        r.M31 = x.Z; r.M32 = y.Z; r.M33 = z.Z; r.M34 = 0;
        r.M41 = -Vector3::Dot(x, pos); r.M42 = -Vector3::Dot(y, pos); r.M43 = -Vector3::Dot(z, pos); r.M44 = 1;
        return r;
    }
    // Callers must pass valid ranges (XNA throws on invalid input; we return identity instead: no exceptions here).
    static Matrix CreatePerspectiveFieldOfView(float fov, float aspect, float nearPlane, float farPlane) {
        if (fov <= 0.0f || fov >= 3.14159274f || nearPlane <= 0.0f || farPlane <= 0.0f || nearPlane >= farPlane) return Matrix();
        float f = 1.0f / (float)std::tan((double)(fov * 0.5f));
        Matrix r;
        r.M11 = f / aspect; r.M12 = r.M13 = r.M14 = 0;
        r.M22 = f; r.M21 = r.M23 = r.M24 = 0;
        r.M31 = r.M32 = 0;
        r.M33 = farPlane / (nearPlane - farPlane); r.M34 = -1.0f;
        r.M41 = r.M42 = r.M44 = 0;
        r.M43 = nearPlane * farPlane / (nearPlane - farPlane);
        return r;
    }
    static Matrix CreatePerspective(float width, float height, float nearPlane, float farPlane) {
        if (nearPlane <= 0.0f || farPlane <= 0.0f || nearPlane >= farPlane) return Matrix();
        Matrix r;
        r.M11 = 2.0f * nearPlane / width; r.M12 = r.M13 = r.M14 = 0;
        r.M22 = 2.0f * nearPlane / height; r.M21 = r.M23 = r.M24 = 0;
        r.M33 = farPlane / (nearPlane - farPlane); r.M31 = r.M32 = 0; r.M34 = -1.0f;
        r.M41 = r.M42 = r.M44 = 0;
        r.M43 = nearPlane * farPlane / (nearPlane - farPlane);
        return r;
    }
    static Matrix CreatePerspectiveOffCenter(float l, float rt, float b, float t, float nearPlane, float farPlane) {
        if (nearPlane <= 0.0f || farPlane <= 0.0f || nearPlane >= farPlane) return Matrix();
        Matrix r;
        r.M11 = 2.0f * nearPlane / (rt - l); r.M12 = r.M13 = r.M14 = 0;
        r.M22 = 2.0f * nearPlane / (t - b); r.M21 = r.M23 = r.M24 = 0;
        r.M31 = (l + rt) / (rt - l); r.M32 = (t + b) / (t - b);
        r.M33 = farPlane / (nearPlane - farPlane); r.M34 = -1.0f;
        r.M43 = nearPlane * farPlane / (nearPlane - farPlane);
        r.M41 = r.M42 = r.M44 = 0;
        return r;
    }
    static Matrix CreateOrthographic(float width, float height, float nearPlane, float farPlane) {
        Matrix r;
        r.M11 = 2.0f / width; r.M12 = r.M13 = r.M14 = 0;
        r.M22 = 2.0f / height; r.M21 = r.M23 = r.M24 = 0;
        r.M33 = 1.0f / (nearPlane - farPlane); r.M31 = r.M32 = r.M34 = 0;
        r.M41 = r.M42 = 0; r.M43 = nearPlane / (nearPlane - farPlane); r.M44 = 1.0f;
        return r;
    }
    static Matrix CreateOrthographicOffCenter(float l, float rt, float b, float t, float nearPlane, float farPlane) {
        Matrix r;
        r.M11 = (float)(2.0 / ((double)rt - (double)l)); r.M12 = r.M13 = r.M14 = 0;
        r.M22 = (float)(2.0 / ((double)t - (double)b)); r.M21 = r.M23 = r.M24 = 0;
        r.M33 = (float)(1.0 / ((double)nearPlane - (double)farPlane)); r.M31 = r.M32 = r.M34 = 0;
        r.M41 = (float)(((double)l + (double)rt) / ((double)l - (double)rt));
        r.M42 = (float)(((double)t + (double)b) / ((double)b - (double)t));
        r.M43 = (float)((double)nearPlane / ((double)nearPlane - (double)farPlane));
        r.M44 = 1.0f;
        return r;
    }

    // a * b: apply a first, then b (row vectors). Term order as XNA's Matrix.Multiply.
    static Matrix Multiply(const Matrix& a, const Matrix& b) {
        Matrix r;
        r.M11 = a.M11 * b.M11 + a.M12 * b.M21 + a.M13 * b.M31 + a.M14 * b.M41;
        r.M12 = a.M11 * b.M12 + a.M12 * b.M22 + a.M13 * b.M32 + a.M14 * b.M42;
        r.M13 = a.M11 * b.M13 + a.M12 * b.M23 + a.M13 * b.M33 + a.M14 * b.M43;
        r.M14 = a.M11 * b.M14 + a.M12 * b.M24 + a.M13 * b.M34 + a.M14 * b.M44;
        r.M21 = a.M21 * b.M11 + a.M22 * b.M21 + a.M23 * b.M31 + a.M24 * b.M41;
        r.M22 = a.M21 * b.M12 + a.M22 * b.M22 + a.M23 * b.M32 + a.M24 * b.M42;
        r.M23 = a.M21 * b.M13 + a.M22 * b.M23 + a.M23 * b.M33 + a.M24 * b.M43;
        r.M24 = a.M21 * b.M14 + a.M22 * b.M24 + a.M23 * b.M34 + a.M24 * b.M44;
        r.M31 = a.M31 * b.M11 + a.M32 * b.M21 + a.M33 * b.M31 + a.M34 * b.M41;
        r.M32 = a.M31 * b.M12 + a.M32 * b.M22 + a.M33 * b.M32 + a.M34 * b.M42;
        r.M33 = a.M31 * b.M13 + a.M32 * b.M23 + a.M33 * b.M33 + a.M34 * b.M43;
        r.M34 = a.M31 * b.M14 + a.M32 * b.M24 + a.M33 * b.M34 + a.M34 * b.M44;
        r.M41 = a.M41 * b.M11 + a.M42 * b.M21 + a.M43 * b.M31 + a.M44 * b.M41;
        r.M42 = a.M41 * b.M12 + a.M42 * b.M22 + a.M43 * b.M32 + a.M44 * b.M42;
        r.M43 = a.M41 * b.M13 + a.M42 * b.M23 + a.M43 * b.M33 + a.M44 * b.M43;
        r.M44 = a.M41 * b.M14 + a.M42 * b.M24 + a.M43 * b.M34 + a.M44 * b.M44;
        return r;
    }
    static Matrix Multiply(const Matrix& a, float s) {
        Matrix r;
        for (int i = 0; i < 16; i++) r.m[i] = a.m[i] * s;
        return r;
    }
    Matrix operator*(const Matrix& o) const { return Multiply(*this, o); }
    Matrix operator*(float s) const { return Multiply(*this, s); }
    Matrix operator+(const Matrix& o) const { Matrix r; for (int i = 0; i < 16; i++) r.m[i] = m[i] + o.m[i]; return r; }
    Matrix operator-(const Matrix& o) const { Matrix r; for (int i = 0; i < 16; i++) r.m[i] = m[i] - o.m[i]; return r; }
    Matrix operator-() const { Matrix r; for (int i = 0; i < 16; i++) r.m[i] = -m[i]; return r; }
    bool operator==(const Matrix& o) const { for (int i = 0; i < 16; i++) if (m[i] != o.m[i]) return false; return true; }
    bool operator!=(const Matrix& o) const { return !(*this == o); }
    static Matrix Lerp(const Matrix& a, const Matrix& b, float t) {
        Matrix r; for (int i = 0; i < 16; i++) r.m[i] = a.m[i] + (b.m[i] - a.m[i]) * t; return r;
    }
    static Matrix Transpose(const Matrix& a) {
        return Matrix(a.M11, a.M21, a.M31, a.M41, a.M12, a.M22, a.M32, a.M42, a.M13, a.M23, a.M33, a.M43, a.M14, a.M24, a.M34, a.M44);
    }
    static float Det3(float a, float b, float c, float d, float e, float f, float g, float h, float i) {
        return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    }
    float Determinant() const {
        return M11 * Det3(M22, M23, M24, M32, M33, M34, M42, M43, M44) - M12 * Det3(M21, M23, M24, M31, M33, M34, M41, M43, M44) +
               M13 * Det3(M21, M22, M24, M31, M32, M34, M41, M42, M44) - M14 * Det3(M21, M22, M23, M31, M32, M33, M41, M42, M43);
    }
    // Adjugate / determinant. A singular matrix (det == 0) yields infinities as XNA does; the result is NOT bit-identical to
    // XNA's hand-unrolled Invert (different term grouping), only equal to a few ulp.
    // strict_xna (xna/strict.h): XNA's own form, shared/xna_kernels/xk_matrix.h. Default stays the adjugate below.
    static Matrix Invert(const Matrix& a) {
        if (strict_xna) { Matrix x; xk::mat_invert_xna(a.m, x.m); return x; }
        float d = a.Determinant();
        float f = 1.0f / d;
        Matrix r;
        r.M11 = Det3(a.M22, a.M23, a.M24, a.M32, a.M33, a.M34, a.M42, a.M43, a.M44) * f;
        r.M21 = -Det3(a.M21, a.M23, a.M24, a.M31, a.M33, a.M34, a.M41, a.M43, a.M44) * f;
        r.M31 = Det3(a.M21, a.M22, a.M24, a.M31, a.M32, a.M34, a.M41, a.M42, a.M44) * f;
        r.M41 = -Det3(a.M21, a.M22, a.M23, a.M31, a.M32, a.M33, a.M41, a.M42, a.M43) * f;
        r.M12 = -Det3(a.M12, a.M13, a.M14, a.M32, a.M33, a.M34, a.M42, a.M43, a.M44) * f;
        r.M22 = Det3(a.M11, a.M13, a.M14, a.M31, a.M33, a.M34, a.M41, a.M43, a.M44) * f;
        r.M32 = -Det3(a.M11, a.M12, a.M14, a.M31, a.M32, a.M34, a.M41, a.M42, a.M44) * f;
        r.M42 = Det3(a.M11, a.M12, a.M13, a.M31, a.M32, a.M33, a.M41, a.M42, a.M43) * f;
        r.M13 = Det3(a.M12, a.M13, a.M14, a.M22, a.M23, a.M24, a.M42, a.M43, a.M44) * f;
        r.M23 = -Det3(a.M11, a.M13, a.M14, a.M21, a.M23, a.M24, a.M41, a.M43, a.M44) * f;
        r.M33 = Det3(a.M11, a.M12, a.M14, a.M21, a.M22, a.M24, a.M41, a.M42, a.M44) * f;
        r.M43 = -Det3(a.M11, a.M12, a.M13, a.M21, a.M22, a.M23, a.M41, a.M42, a.M43) * f;
        r.M14 = -Det3(a.M12, a.M13, a.M14, a.M22, a.M23, a.M24, a.M32, a.M33, a.M34) * f;
        r.M24 = Det3(a.M11, a.M13, a.M14, a.M21, a.M23, a.M24, a.M31, a.M33, a.M34) * f;
        r.M34 = -Det3(a.M11, a.M12, a.M14, a.M21, a.M22, a.M24, a.M31, a.M32, a.M34) * f;
        r.M44 = Det3(a.M11, a.M12, a.M13, a.M21, a.M22, a.M23, a.M31, a.M32, a.M33) * f;
        return r;
    }
    // Old SpriteBatch helper: 2D transform of (x, y).
    Vector2 Transform(float x, float y) const { return Vector2(x * M11 + y * M21 + M41, x * M12 + y * M22 + M42); }
};

struct Quaternion {
    float X = 0, Y = 0, Z = 0, W = 1;
    Quaternion() {}
    Quaternion(float x, float y, float z, float w) : X(x), Y(y), Z(z), W(w) {}
    Quaternion(const Vector3& v, float w) : X(v.X), Y(v.Y), Z(v.Z), W(w) {}
    static Quaternion Identity() { return Quaternion(0, 0, 0, 1); }
    bool IsIdentity() const { return X == 0 && Y == 0 && Z == 0 && W == 1; }
    float LengthSquared() const { return X * X + Y * Y + Z * Z + W * W; }
    float Length() const { return (float)std::sqrt((double)LengthSquared()); }
    void Normalize() { float f = 1.0f / (float)std::sqrt((double)(X * X + Y * Y + Z * Z + W * W)); X *= f; Y *= f; Z *= f; W *= f; }
    static Quaternion Normalize(const Quaternion& q) { Quaternion r = q; r.Normalize(); return r; }
    static Quaternion Conjugate(const Quaternion& q) { return Quaternion(-q.X, -q.Y, -q.Z, q.W); }
    static Quaternion Inverse(const Quaternion& q) {
        float f = 1.0f / (q.X * q.X + q.Y * q.Y + q.Z * q.Z + q.W * q.W);
        return Quaternion(-q.X * f, -q.Y * f, -q.Z * f, q.W * f);
    }
    static float Dot(const Quaternion& a, const Quaternion& b) { return a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W; }
    // XNA: Multiply(a, b) = a then b ("Concatenate" order in XNA is Multiply(value2, value1)).
    static Quaternion Multiply(const Quaternion& q1, const Quaternion& q2) {
        float x = q1.X, y = q1.Y, z = q1.Z, w = q1.W, x2 = q2.X, y2 = q2.Y, z2 = q2.Z, w2 = q2.W;
        float n12 = y * z2 - z * y2, n11 = z * x2 - x * z2, n10 = x * y2 - y * x2, n9 = x * x2 + y * y2 + z * z2;
        return Quaternion(x * w2 + x2 * w + n12, y * w2 + y2 * w + n11, z * w2 + z2 * w + n10, w * w2 - n9);
    }
    static Quaternion Concatenate(const Quaternion& a, const Quaternion& b) {
        float x = b.X, y = b.Y, z = b.Z, w = b.W, x2 = a.X, y2 = a.Y, z2 = a.Z, w2 = a.W;
        float n12 = y * z2 - z * y2, n11 = z * x2 - x * z2, n10 = x * y2 - y * x2, n9 = x * x2 + y * y2 + z * z2;
        return Quaternion(x * w2 + x2 * w + n12, y * w2 + y2 * w + n11, z * w2 + z2 * w + n10, w * w2 - n9);
    }
    Quaternion operator*(const Quaternion& o) const { return Multiply(*this, o); }
    Quaternion operator*(float s) const { return Quaternion(X * s, Y * s, Z * s, W * s); }
    Quaternion operator+(const Quaternion& o) const { return Quaternion(X + o.X, Y + o.Y, Z + o.Z, W + o.W); }
    Quaternion operator-(const Quaternion& o) const { return Quaternion(X - o.X, Y - o.Y, Z - o.Z, W - o.W); }
    bool operator==(const Quaternion& o) const { return X == o.X && Y == o.Y && Z == o.Z && W == o.W; }
    bool operator!=(const Quaternion& o) const { return !(*this == o); }
    static Quaternion CreateFromAxisAngle(const Vector3& axis, float angle) {
        float h = angle * 0.5f, s = (float)std::sin((double)h), c = (float)std::cos((double)h);
        return Quaternion(axis.X * s, axis.Y * s, axis.Z * s, c);
    }
    static Quaternion CreateFromYawPitchRoll(float yaw, float pitch, float roll) {
        float hr = roll * 0.5f, sr = (float)std::sin((double)hr), cr = (float)std::cos((double)hr);
        float hp = pitch * 0.5f, sp = (float)std::sin((double)hp), cp = (float)std::cos((double)hp);
        float hy = yaw * 0.5f, sy = (float)std::sin((double)hy), cy = (float)std::cos((double)hy);
        return Quaternion(cy * sp * cr + sy * cp * sr, sy * cp * cr - cy * sp * sr, cy * cp * sr - sy * sp * cr,
                          cy * cp * cr + sy * sp * sr);
    }
    static Quaternion CreateFromRotationMatrix(const Matrix& m) {
        Quaternion q;
        float tr = m.M11 + m.M22 + m.M33;
        if (tr > 0.0f) {
            float n = (float)std::sqrt((double)(tr + 1.0f));
            q.W = n * 0.5f; n = 0.5f / n;
            q.X = (m.M23 - m.M32) * n; q.Y = (m.M31 - m.M13) * n; q.Z = (m.M12 - m.M21) * n;
        } else if (m.M11 >= m.M22 && m.M11 >= m.M33) {
            float n = (float)std::sqrt((double)(1.0f + m.M11 - m.M22 - m.M33)), n2 = 0.5f / n;
            q.X = 0.5f * n; q.Y = (m.M12 + m.M21) * n2; q.Z = (m.M13 + m.M31) * n2; q.W = (m.M23 - m.M32) * n2;
        } else if (m.M22 > m.M33) {
            float n = (float)std::sqrt((double)(1.0f + m.M22 - m.M11 - m.M33)), n2 = 0.5f / n;
            q.X = (m.M21 + m.M12) * n2; q.Y = 0.5f * n; q.Z = (m.M32 + m.M23) * n2; q.W = (m.M31 - m.M13) * n2;
        } else {
            float n = (float)std::sqrt((double)(1.0f + m.M33 - m.M11 - m.M22)), n2 = 0.5f / n;
            q.X = (m.M31 + m.M13) * n2; q.Y = (m.M32 + m.M23) * n2; q.Z = 0.5f * n; q.W = (m.M12 - m.M21) * n2;
        }
        return q;
    }
    static Quaternion Lerp(const Quaternion& a, const Quaternion& b, float t) {
        float t1 = 1.0f - t, d = a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
        Quaternion r;
        if (d >= 0.0f) { r.X = t1 * a.X + t * b.X; r.Y = t1 * a.Y + t * b.Y; r.Z = t1 * a.Z + t * b.Z; r.W = t1 * a.W + t * b.W; }
        else { r.X = t1 * a.X - t * b.X; r.Y = t1 * a.Y - t * b.Y; r.Z = t1 * a.Z - t * b.Z; r.W = t1 * a.W - t * b.W; }
        float f = 1.0f / (float)std::sqrt((double)(r.X * r.X + r.Y * r.Y + r.Z * r.Z + r.W * r.W));
        r.X *= f; r.Y *= f; r.Z *= f; r.W *= f;
        return r;
    }
    static Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t) {
        float c = a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W, s1, s2;
        bool neg = false;
        if (c < 0.0f) { neg = true; c = -c; }
        if (c > 0.999999f) { s1 = 1.0f - t; s2 = neg ? -t : t; }
        else {
            float ac = (float)std::acos((double)c), inv = (float)(1.0 / std::sin((double)ac));
            s1 = (float)std::sin((double)((1.0f - t) * ac)) * inv;
            s2 = neg ? (float)-std::sin((double)(t * ac)) * inv : (float)std::sin((double)(t * ac)) * inv;
        }
        return Quaternion(s1 * a.X + s2 * b.X, s1 * a.Y + s2 * b.Y, s1 * a.Z + s2 * b.Z, s1 * a.W + s2 * b.W);
    }
};

inline Matrix Matrix::CreateFromQuaternion(const Quaternion& q) {
    float xx = q.X * q.X, yy = q.Y * q.Y, zz = q.Z * q.Z, xy = q.X * q.Y, zw = q.Z * q.W, zx = q.Z * q.X;
    float yw = q.Y * q.W, yz = q.Y * q.Z, xw = q.X * q.W;
    Matrix r;
    r.M11 = 1.0f - 2.0f * (yy + zz); r.M12 = 2.0f * (xy + zw); r.M13 = 2.0f * (zx - yw); r.M14 = 0;
    r.M21 = 2.0f * (xy - zw); r.M22 = 1.0f - 2.0f * (zz + xx); r.M23 = 2.0f * (yz + xw); r.M24 = 0;
    r.M31 = 2.0f * (zx + yw); r.M32 = 2.0f * (yz - xw); r.M33 = 1.0f - 2.0f * (yy + xx); r.M34 = 0;
    r.M41 = 0; r.M42 = 0; r.M43 = 0; r.M44 = 1;
    return r;
}
inline Matrix Matrix::CreateFromYawPitchRoll(float yaw, float pitch, float roll) {
    return CreateFromQuaternion(Quaternion::CreateFromYawPitchRoll(yaw, pitch, roll));
}

inline Vector3 Vector3::Transform(const Vector3& v, const Matrix& m) {
    return Vector3(v.X * m.M11 + v.Y * m.M21 + v.Z * m.M31 + m.M41, v.X * m.M12 + v.Y * m.M22 + v.Z * m.M32 + m.M42,
                   v.X * m.M13 + v.Y * m.M23 + v.Z * m.M33 + m.M43);
}
inline Vector3 Vector3::TransformNormal(const Vector3& v, const Matrix& m) {
    return Vector3(v.X * m.M11 + v.Y * m.M21 + v.Z * m.M31, v.X * m.M12 + v.Y * m.M22 + v.Z * m.M32,
                   v.X * m.M13 + v.Y * m.M23 + v.Z * m.M33);
}
inline Vector3 Vector3::Transform(const Vector3& v, const Quaternion& q) {
    float n = q.X + q.X, n2 = q.Y + q.Y, n3 = q.Z + q.Z;
    float n4 = q.W * n, n5 = q.W * n2, n6 = q.W * n3, n7 = q.X * n, n8 = q.X * n2, n9 = q.X * n3;
    float n10 = q.Y * n2, n11 = q.Y * n3, n12 = q.Z * n3;
    return Vector3(v.X * (1.0f - n10 - n12) + v.Y * (n8 - n6) + v.Z * (n9 + n5),
                   v.X * (n8 + n6) + v.Y * (1.0f - n7 - n12) + v.Z * (n11 - n4),
                   v.X * (n9 - n5) + v.Y * (n11 + n4) + v.Z * (1.0f - n7 - n10));
}
inline Vector4 Vector4::Transform(const Vector4& v, const Matrix& m) {
    return Vector4(v.X * m.M11 + v.Y * m.M21 + v.Z * m.M31 + v.W * m.M41, v.X * m.M12 + v.Y * m.M22 + v.Z * m.M32 + v.W * m.M42,
                   v.X * m.M13 + v.Y * m.M23 + v.Z * m.M33 + v.W * m.M43, v.X * m.M14 + v.Y * m.M24 + v.Z * m.M34 + v.W * m.M44);
}

struct BoundingBox;
struct BoundingSphere;

struct Plane {
    Vector3 Normal;
    float D = 0;
    Plane() {}
    Plane(float a, float b, float c, float d) : Normal(a, b, c), D(d) {}
    Plane(const Vector3& n, float d) : Normal(n), D(d) {}
    Plane(const Vector3& p1, const Vector3& p2, const Vector3& p3) {
        float x1 = p2.X - p1.X, y1 = p2.Y - p1.Y, z1 = p2.Z - p1.Z, x2 = p3.X - p1.X, y2 = p3.Y - p1.Y, z2 = p3.Z - p1.Z;
        float yz = y1 * z2 - z1 * y2, zx = z1 * x2 - x1 * z2, xy = x1 * y2 - y1 * x2;
        float f = 1.0f / (float)std::sqrt((double)(yz * yz + zx * zx + xy * xy));
        Normal = Vector3(yz * f, zx * f, xy * f);
        D = -(Normal.X * p1.X + Normal.Y * p1.Y + Normal.Z * p1.Z);
    }
    void Normalize() {
        float f = 1.0f / (float)std::sqrt((double)(Normal.X * Normal.X + Normal.Y * Normal.Y + Normal.Z * Normal.Z));
        Normal = Vector3(Normal.X * f, Normal.Y * f, Normal.Z * f);
        D *= f;
    }
    static Plane Normalize(const Plane& p) { Plane r = p; r.Normalize(); return r; }
    float Dot(const Vector4& v) const { return Normal.X * v.X + Normal.Y * v.Y + Normal.Z * v.Z + D * v.W; }
    float DotCoordinate(const Vector3& v) const { return Normal.X * v.X + Normal.Y * v.Y + Normal.Z * v.Z + D; }
    float DotNormal(const Vector3& v) const { return Normal.X * v.X + Normal.Y * v.Y + Normal.Z * v.Z; }
    PlaneIntersectionType Intersects(const Vector3& point) const {
        float d = DotCoordinate(point);
        return d > 0.0f ? PlaneIntersectionType::Front : (d < 0.0f ? PlaneIntersectionType::Back : PlaneIntersectionType::Intersecting);
    }
    inline PlaneIntersectionType Intersects(const BoundingBox& b) const;
    inline PlaneIntersectionType Intersects(const BoundingSphere& s) const;
    bool operator==(const Plane& o) const { return Normal == o.Normal && D == o.D; }
    bool operator!=(const Plane& o) const { return !(*this == o); }
};

struct BoundingBox {
    Vector3 Min, Max;
    BoundingBox() {}
    BoundingBox(const Vector3& mn, const Vector3& mx) : Min(mn), Max(mx) {}
    void GetCorners(Vector3* c) const {  // 8 corners, XNA order
        c[0] = Vector3(Min.X, Max.Y, Max.Z); c[1] = Vector3(Max.X, Max.Y, Max.Z);
        c[2] = Vector3(Max.X, Min.Y, Max.Z); c[3] = Vector3(Min.X, Min.Y, Max.Z);
        c[4] = Vector3(Min.X, Max.Y, Min.Z); c[5] = Vector3(Max.X, Max.Y, Min.Z);
        c[6] = Vector3(Max.X, Min.Y, Min.Z); c[7] = Vector3(Min.X, Min.Y, Min.Z);
    }
    static BoundingBox CreateFromPoints(const Vector3* pts, int n) {
        BoundingBox b(Vector3(3.40282347e+38f, 3.40282347e+38f, 3.40282347e+38f),
                      Vector3(-3.40282347e+38f, -3.40282347e+38f, -3.40282347e+38f));
        for (int i = 0; i < n; i++) { b.Min = Vector3::Min(b.Min, pts[i]); b.Max = Vector3::Max(b.Max, pts[i]); }
        return b;
    }
    static BoundingBox CreateMerged(const BoundingBox& a, const BoundingBox& b) {
        return BoundingBox(Vector3::Min(a.Min, b.Min), Vector3::Max(a.Max, b.Max));
    }
    ContainmentType Contains(const Vector3& p) const {
        if (Min.X <= p.X && p.X <= Max.X && Min.Y <= p.Y && p.Y <= Max.Y && Min.Z <= p.Z && p.Z <= Max.Z) return ContainmentType::Contains;
        return ContainmentType::Disjoint;
    }
    ContainmentType Contains(const BoundingBox& b) const {
        if (Max.X < b.Min.X || Min.X > b.Max.X || Max.Y < b.Min.Y || Min.Y > b.Max.Y || Max.Z < b.Min.Z || Min.Z > b.Max.Z)
            return ContainmentType::Disjoint;
        if (Min.X <= b.Min.X && b.Max.X <= Max.X && Min.Y <= b.Min.Y && b.Max.Y <= Max.Y && Min.Z <= b.Min.Z && b.Max.Z <= Max.Z)
            return ContainmentType::Contains;
        return ContainmentType::Intersects;
    }
    inline ContainmentType Contains(const BoundingSphere& s) const;
    bool Intersects(const BoundingBox& b) const {
        return !(Max.X < b.Min.X || Min.X > b.Max.X || Max.Y < b.Min.Y || Min.Y > b.Max.Y || Max.Z < b.Min.Z || Min.Z > b.Max.Z);
    }
    inline bool Intersects(const BoundingSphere& s) const;
    PlaneIntersectionType Intersects(const Plane& p) const { return p.Intersects(*this); }
    bool operator==(const BoundingBox& o) const { return Min == o.Min && Max == o.Max; }
    bool operator!=(const BoundingBox& o) const { return !(*this == o); }
};

struct BoundingSphere {
    Vector3 Center;
    float Radius = 0;
    BoundingSphere() {}
    BoundingSphere(const Vector3& c, float r) : Center(c), Radius(r) {}
    static BoundingSphere CreateFromBoundingBox(const BoundingBox& b) {
        Vector3 c((b.Min.X + b.Max.X) * 0.5f, (b.Min.Y + b.Max.Y) * 0.5f, (b.Min.Z + b.Max.Z) * 0.5f);
        return BoundingSphere(c, Vector3::Distance(b.Min, b.Max) * 0.5f);
    }
    static BoundingSphere CreateMerged(const BoundingSphere& a, const BoundingSphere& b) {
        Vector3 d = b.Center - a.Center;
        float len = d.Length(), r1 = a.Radius, r2 = b.Radius;
        if (r1 + r2 >= len) {
            if (r1 - r2 >= len) return a;
            if (r2 - r1 >= len) return b;
        }
        Vector3 dir = d * (1.0f / len);
        float lo = (-r1 < len - r2) ? -r1 : len - r2;
        float hi = (r1 > len + r2) ? r1 : len + r2;
        float half = (hi - lo) * 0.5f;
        return BoundingSphere(a.Center + dir * (half + lo), half);
    }
    ContainmentType Contains(const Vector3& p) const {
        return Vector3::DistanceSquared(p, Center) < Radius * Radius ? ContainmentType::Contains : ContainmentType::Disjoint;
    }
    ContainmentType Contains(const BoundingSphere& s) const {
        float d = Vector3::Distance(Center, s.Center);
        if (Radius + s.Radius < d) return ContainmentType::Disjoint;
        if (Radius - s.Radius < d) return ContainmentType::Intersects;
        return ContainmentType::Contains;
    }
    ContainmentType Contains(const BoundingBox& b) const {
        if (!b.Intersects(*this)) return ContainmentType::Disjoint;
        float r2 = Radius * Radius;
        Vector3 c[8]; b.GetCorners(c);
        for (int i = 0; i < 8; i++) if (Vector3::DistanceSquared(c[i], Center) > r2) return ContainmentType::Intersects;
        return ContainmentType::Contains;
    }
    bool Intersects(const BoundingSphere& s) const {
        float d = Vector3::DistanceSquared(Center, s.Center), r = Radius + s.Radius;
        return d <= r * r;
    }
    bool Intersects(const BoundingBox& b) const { return b.Intersects(*this); }
    PlaneIntersectionType Intersects(const Plane& p) const { return p.Intersects(*this); }
};

inline bool BoundingBox::Intersects(const BoundingSphere& s) const {
    Vector3 c = Vector3::Clamp(s.Center, Min, Max);
    return Vector3::DistanceSquared(s.Center, c) <= s.Radius * s.Radius;
}
inline ContainmentType BoundingBox::Contains(const BoundingSphere& s) const {
    Vector3 c = Vector3::Clamp(s.Center, Min, Max);
    float d = Vector3::DistanceSquared(s.Center, c), r = s.Radius;
    if (d > r * r) return ContainmentType::Disjoint;
    if (Min.X + r <= s.Center.X && s.Center.X <= Max.X - r && Min.Y + r <= s.Center.Y && s.Center.Y <= Max.Y - r &&
        Min.Z + r <= s.Center.Z && s.Center.Z <= Max.Z - r && Max.X - Min.X > r && Max.Y - Min.Y > r && Max.Z - Min.Z > r)
        return ContainmentType::Contains;
    return ContainmentType::Intersects;
}
inline PlaneIntersectionType Plane::Intersects(const BoundingBox& b) const {
    Vector3 lo((Normal.X >= 0.0f) ? b.Min.X : b.Max.X, (Normal.Y >= 0.0f) ? b.Min.Y : b.Max.Y, (Normal.Z >= 0.0f) ? b.Min.Z : b.Max.Z);
    Vector3 hi((Normal.X >= 0.0f) ? b.Max.X : b.Min.X, (Normal.Y >= 0.0f) ? b.Max.Y : b.Min.Y, (Normal.Z >= 0.0f) ? b.Max.Z : b.Min.Z);
    if (Normal.X * lo.X + Normal.Y * lo.Y + Normal.Z * lo.Z + D > 0.0f) return PlaneIntersectionType::Front;
    if (Normal.X * hi.X + Normal.Y * hi.Y + Normal.Z * hi.Z + D < 0.0f) return PlaneIntersectionType::Back;
    return PlaneIntersectionType::Intersecting;
}
inline PlaneIntersectionType Plane::Intersects(const BoundingSphere& s) const {
    float d = Normal.X * s.Center.X + Normal.Y * s.Center.Y + Normal.Z * s.Center.Z + D;
    if (d > s.Radius) return PlaneIntersectionType::Front;
    if (d < -s.Radius) return PlaneIntersectionType::Back;
    return PlaneIntersectionType::Intersecting;
}

struct Ray {
    Vector3 Position, Direction;
    Ray() {}
    Ray(const Vector3& p, const Vector3& d) : Position(p), Direction(d) {}
    // XNA returns float? (null = miss); here false = miss and *t gets the distance along Direction.
    bool Intersects(const BoundingBox& b, float* t) const {
        float tmin = 0.0f, tmax = 3.40282347e+38f;
        const float p[3] = {Position.X, Position.Y, Position.Z}, d[3] = {Direction.X, Direction.Y, Direction.Z};
        const float lo[3] = {b.Min.X, b.Min.Y, b.Min.Z}, hi[3] = {b.Max.X, b.Max.Y, b.Max.Z};
        for (int i = 0; i < 3; i++) {
            if (std::fabs(d[i]) < 1e-6f) {
                if (p[i] < lo[i] || p[i] > hi[i]) return false;
            } else {
                float inv = 1.0f / d[i], n1 = (lo[i] - p[i]) * inv, n2 = (hi[i] - p[i]) * inv;
                if (n1 > n2) { float s = n1; n1 = n2; n2 = s; }
                tmin = n1 > tmin ? n1 : tmin;
                tmax = n2 < tmax ? n2 : tmax;
                if (tmin > tmax) return false;
            }
        }
        if (t) *t = tmin;
        return true;
    }
    bool Intersects(const BoundingSphere& s, float* t) const {
        Vector3 v = s.Center - Position;
        float l2 = v.LengthSquared(), r2 = s.Radius * s.Radius;
        if (l2 < r2) { if (t) *t = 0.0f; return true; }
        float along = v.X * Direction.X + v.Y * Direction.Y + v.Z * Direction.Z;
        if (along < 0.0f) return false;
        float perp = l2 - along * along;
        if (perp > r2) return false;
        if (t) *t = along - (float)std::sqrt((double)(r2 - perp));
        return true;
    }
    bool Intersects(const Plane& p, float* t) const {
        float den = p.Normal.X * Direction.X + p.Normal.Y * Direction.Y + p.Normal.Z * Direction.Z;
        if (std::fabs(den) < 1e-5f) return false;
        float num = p.Normal.X * Position.X + p.Normal.Y * Position.Y + p.Normal.Z * Position.Z;
        float d = (-p.D - num) / den;
        if (d < 0.0f) { if (d < -1e-5f) return false; d = 0.0f; }
        if (t) *t = d;
        return true;
    }
};

// Frustum from a view * projection matrix (XNA D3D clip space z 0..1). Plane normals point outwards.
struct BoundingFrustum {
    Matrix matrix;
    Plane planes[6];  // 0 near, 1 far, 2 left, 3 right, 4 top, 5 bottom
    BoundingFrustum() {}
    explicit BoundingFrustum(const Matrix& m) { SetMatrix(m); }
    void SetMatrix(const Matrix& m) {
        matrix = m;
        planes[0] = Plane(-m.M13, -m.M23, -m.M33, -m.M43);
        planes[1] = Plane(m.M13 - m.M14, m.M23 - m.M24, m.M33 - m.M34, m.M43 - m.M44);
        planes[2] = Plane(-m.M14 - m.M11, -m.M24 - m.M21, -m.M34 - m.M31, -m.M44 - m.M41);
        planes[3] = Plane(m.M11 - m.M14, m.M21 - m.M24, m.M31 - m.M34, m.M41 - m.M44);
        planes[4] = Plane(m.M12 - m.M14, m.M22 - m.M24, m.M32 - m.M34, m.M42 - m.M44);
        planes[5] = Plane(-m.M14 - m.M12, -m.M24 - m.M22, -m.M34 - m.M32, -m.M44 - m.M42);
        for (int i = 0; i < 6; i++) planes[i].Normalize();
    }
    ContainmentType Contains(const Vector3& p) const {
        for (int i = 0; i < 6; i++) if (planes[i].DotCoordinate(p) > 1e-5f) return ContainmentType::Disjoint;
        return ContainmentType::Contains;
    }
    ContainmentType Contains(const BoundingBox& b) const {
        ContainmentType r = ContainmentType::Contains;
        for (int i = 0; i < 6; i++) {
            PlaneIntersectionType t = planes[i].Intersects(b);
            if (t == PlaneIntersectionType::Front) return ContainmentType::Disjoint;
            if (t == PlaneIntersectionType::Intersecting) r = ContainmentType::Intersects;
        }
        return r;
    }
    ContainmentType Contains(const BoundingSphere& s) const {
        ContainmentType r = ContainmentType::Contains;
        for (int i = 0; i < 6; i++) {
            float d = planes[i].DotCoordinate(s.Center);
            if (d > s.Radius) return ContainmentType::Disjoint;
            if (d > -s.Radius) r = ContainmentType::Intersects;
        }
        return r;
    }
    bool Intersects(const BoundingBox& b) const { return Contains(b) != ContainmentType::Disjoint; }
    bool Intersects(const BoundingSphere& s) const { return Contains(s) != ContainmentType::Disjoint; }
};

}  // namespace xna
