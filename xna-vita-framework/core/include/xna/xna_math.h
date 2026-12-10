// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/math.h (copied; includes rewritten to <xna/...>).
// XNA 4 math subset used by the 360 game (Vector2/3, Point, Rectangle, Color, MathHelper), float order as in XNA.
#pragma once
#include <cmath>
#include <cstdint>
#include <xna/strict.h>

namespace xna {

// C# Math.Round(double) rounds half to even; nearbyint in the default rounding mode does the same.
inline double MathRound(double v) { return std::nearbyint(v); }
inline double MathCeiling(double v) { return std::ceil(v); }
// C# (int)float truncates; out of range / NaN is unspecified in C#, x86 gives int.MinValue, so do we.
inline int32_t ToInt(double v) {
    if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;
    return (int32_t)v;
}
// C# unchecked int arithmetic wraps.
inline int32_t WrapAdd(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
inline int32_t WrapSub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
inline int32_t WrapMul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

namespace MathHelper {
const float E = 2.71828175f;
const float Log10E = 0.4342945f;
const float Log2E = 1.442695f;
const float Pi = 3.14159274f;
const float PiOver2 = 1.57079637f;
const float PiOver4 = 0.7853982f;
const float TwoPi = 6.28318548f;
inline float Clamp(float v, float lo, float hi) { v = (v > hi) ? hi : v; v = (v < lo) ? lo : v; return v; }
inline int Clamp(int v, int lo, int hi) { v = (v > hi) ? hi : v; v = (v < lo) ? lo : v; return v; }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float Min(float a, float b) { return a < b ? a : b; }
inline float Max(float a, float b) { return a > b ? a : b; }
inline float ToRadians(float d) { return d * 0.0174532924f; }
inline float ToDegrees(float r) { return r * 57.2957764f; }
inline float Distance(float a, float b) { return std::fabs(a - b); }
inline float Hermite(float v1, float t1, float v2, float t2, float a) {
    float s = a, s2 = s * s, s3 = s * s2;
    if (a == 0.0f) return v1;
    if (a == 1.0f) return v2;
    return (2.0f * v1 - 2.0f * v2 + t2 + t1) * s3 + (3.0f * v2 - 3.0f * v1 - 2.0f * t1 - t2) * s2 + t1 * s + v1;
}
inline float SmoothStep(float a, float b, float t) { t = Clamp(t, 0.0f, 1.0f); return Hermite(a, 0.0f, b, 0.0f, t); }
inline bool IsPowerOfTwo(int v) { return v > 0 && (v & (v - 1)) == 0; }
inline float Barycentric(float v1, float v2, float v3, float a1, float a2) { return v1 + (v2 - v1) * a1 + (v3 - v1) * a2; }
inline float CatmullRom(float v1, float v2, float v3, float v4, float a) {
    float n = a * a, n2 = a * n;
    return 0.5f * (2.0f * v2 + (-v1 + v3) * a + (2.0f * v1 - 5.0f * v2 + 4.0f * v3 - v4) * n + (-v1 + 3.0f * v2 - 3.0f * v3 + v4) * n2);
}
inline float WrapAngle(float angle) {
    angle = (float)std::remainder((double)angle, 6.2831854820251465);
    if (angle <= -3.14159274f) angle += 6.28318548f;
    else if (angle > 3.14159274f) angle -= 6.28318548f;
    return angle;
}
}  // namespace MathHelper

struct Point {
    int32_t X = 0, Y = 0;
    Point() {}
    Point(int32_t x, int32_t y) : X(x), Y(y) {}
    bool operator==(const Point& o) const { return X == o.X && Y == o.Y; }
    bool operator!=(const Point& o) const { return !(*this == o); }
};

struct Vector2 {
    float X = 0, Y = 0;
    Vector2() {}
    Vector2(float x, float y) : X(x), Y(y) {}
    explicit Vector2(float v) : X(v), Y(v) {}
    static Vector2 Zero() { return Vector2(0, 0); }
    static Vector2 One() { return Vector2(1, 1); }
    static Vector2 UnitX() { return Vector2(1, 0); }
    static Vector2 UnitY() { return Vector2(0, 1); }
    float LengthSquared() const { return X * X + Y * Y; }
    float Length() const { return (float)std::sqrt((double)(X * X + Y * Y)); }
    void Normalize() { float f = 1.0f / (float)std::sqrt((double)(X * X + Y * Y)); X *= f; Y *= f; }
    Vector2 operator+(const Vector2& o) const { return Vector2(X + o.X, Y + o.Y); }
    Vector2 operator-(const Vector2& o) const { return Vector2(X - o.X, Y - o.Y); }
    Vector2 operator*(const Vector2& o) const { return Vector2(X * o.X, Y * o.Y); }
    Vector2 operator/(const Vector2& o) const { return Vector2(X / o.X, Y / o.Y); }
    Vector2 operator*(float s) const { return Vector2(X * s, Y * s); }
    Vector2 operator/(float d) const { float f = 1.0f / d; return Vector2(X * f, Y * f); }  // XNA multiplies by the reciprocal
    Vector2 operator-() const { return Vector2(-X, -Y); }
    Vector2& operator+=(const Vector2& o) { *this = *this + o; return *this; }
    Vector2& operator-=(const Vector2& o) { *this = *this - o; return *this; }
    Vector2& operator*=(float s) { *this = *this * s; return *this; }
    Vector2& operator/=(float d) { *this = *this / d; return *this; }
    bool operator==(const Vector2& o) const { return X == o.X && Y == o.Y; }
    bool operator!=(const Vector2& o) const { return !(*this == o); }
    static float Dot(const Vector2& a, const Vector2& b) { return a.X * b.X + a.Y * b.Y; }
    static float DistanceSquared(const Vector2& a, const Vector2& b) { float x = a.X - b.X, y = a.Y - b.Y; return x * x + y * y; }
    static float Distance(const Vector2& a, const Vector2& b) { return (float)std::sqrt((double)DistanceSquared(a, b)); }
    static Vector2 Normalize(const Vector2& v) { Vector2 r = v; r.Normalize(); return r; }
    static Vector2 Lerp(const Vector2& a, const Vector2& b, float t) { return Vector2(a.X + (b.X - a.X) * t, a.Y + (b.Y - a.Y) * t); }
    static Vector2 Min(const Vector2& a, const Vector2& b) { return Vector2(a.X < b.X ? a.X : b.X, a.Y < b.Y ? a.Y : b.Y); }
    static Vector2 Max(const Vector2& a, const Vector2& b) { return Vector2(a.X > b.X ? a.X : b.X, a.Y > b.Y ? a.Y : b.Y); }
    static Vector2 Clamp(const Vector2& v, const Vector2& lo, const Vector2& hi) {
        return Vector2(MathHelper::Clamp(v.X, lo.X, hi.X), MathHelper::Clamp(v.Y, lo.Y, hi.Y));
    }
};
inline Vector2 operator*(float s, const Vector2& v) { return v * s; }

struct Matrix;
struct Quaternion;

struct Vector3 {
    float X = 0, Y = 0, Z = 0;
    Vector3() {}
    Vector3(float x, float y, float z) : X(x), Y(y), Z(z) {}
    explicit Vector3(float v) : X(v), Y(v), Z(v) {}
    static Vector3 Zero() { return Vector3(0, 0, 0); }
    static Vector3 One() { return Vector3(1, 1, 1); }
    static Vector3 UnitX() { return Vector3(1, 0, 0); }
    static Vector3 UnitY() { return Vector3(0, 1, 0); }
    static Vector3 UnitZ() { return Vector3(0, 0, 1); }
    static Vector3 Up() { return Vector3(0, 1, 0); }
    static Vector3 Down() { return Vector3(0, -1, 0); }
    static Vector3 Right() { return Vector3(1, 0, 0); }
    static Vector3 Left() { return Vector3(-1, 0, 0); }
    static Vector3 Forward() { return Vector3(0, 0, -1); }
    static Vector3 Backward() { return Vector3(0, 0, 1); }
    float LengthSquared() const { return X * X + Y * Y + Z * Z; }
    float Length() const { return (float)std::sqrt((double)LengthSquared()); }
    void Normalize() { float f = 1.0f / (float)std::sqrt((double)(X * X + Y * Y + Z * Z)); X *= f; Y *= f; Z *= f; }
    Vector3 operator+(const Vector3& o) const { return Vector3(X + o.X, Y + o.Y, Z + o.Z); }
    Vector3 operator-(const Vector3& o) const { return Vector3(X - o.X, Y - o.Y, Z - o.Z); }
    Vector3 operator*(const Vector3& o) const { return Vector3(X * o.X, Y * o.Y, Z * o.Z); }
    Vector3 operator/(const Vector3& o) const { return Vector3(X / o.X, Y / o.Y, Z / o.Z); }
    Vector3 operator*(float s) const { return Vector3(X * s, Y * s, Z * s); }
    Vector3 operator/(float d) const { float f = 1.0f / d; return Vector3(X * f, Y * f, Z * f); }  // XNA: reciprocal
    Vector3 operator-() const { return Vector3(-X, -Y, -Z); }
    Vector3& operator+=(const Vector3& o) { *this = *this + o; return *this; }
    Vector3& operator-=(const Vector3& o) { *this = *this - o; return *this; }
    Vector3& operator*=(float s) { *this = *this * s; return *this; }
    Vector3& operator/=(float d) { *this = *this / d; return *this; }
    bool operator==(const Vector3& o) const { return X == o.X && Y == o.Y && Z == o.Z; }
    bool operator!=(const Vector3& o) const { return !(*this == o); }
    static float Dot(const Vector3& a, const Vector3& b) { return a.X * b.X + a.Y * b.Y + a.Z * b.Z; }
    static Vector3 Cross(const Vector3& a, const Vector3& b) {
        return Vector3(a.Y * b.Z - b.Y * a.Z, b.X * a.Z - a.X * b.Z, a.X * b.Y - b.X * a.Y);
    }
    static float DistanceSquared(const Vector3& a, const Vector3& b) {
        float x = a.X - b.X, y = a.Y - b.Y, z = a.Z - b.Z; return x * x + y * y + z * z;
    }
    static float Distance(const Vector3& a, const Vector3& b) { return (float)std::sqrt((double)DistanceSquared(a, b)); }
    static Vector3 Normalize(const Vector3& v) { Vector3 r = v; r.Normalize(); return r; }
    static Vector3 Lerp(const Vector3& a, const Vector3& b, float t) {
        return Vector3(a.X + (b.X - a.X) * t, a.Y + (b.Y - a.Y) * t, a.Z + (b.Z - a.Z) * t);
    }
    static Vector3 Min(const Vector3& a, const Vector3& b) {
        return Vector3(a.X < b.X ? a.X : b.X, a.Y < b.Y ? a.Y : b.Y, a.Z < b.Z ? a.Z : b.Z);
    }
    static Vector3 Max(const Vector3& a, const Vector3& b) {
        return Vector3(a.X > b.X ? a.X : b.X, a.Y > b.Y ? a.Y : b.Y, a.Z > b.Z ? a.Z : b.Z);
    }
    static Vector3 Clamp(const Vector3& v, const Vector3& lo, const Vector3& hi) {
        return Vector3(MathHelper::Clamp(v.X, lo.X, hi.X), MathHelper::Clamp(v.Y, lo.Y, hi.Y), MathHelper::Clamp(v.Z, lo.Z, hi.Z));
    }
    static Vector3 Reflect(const Vector3& v, const Vector3& n) {
        float d = v.X * n.X + v.Y * n.Y + v.Z * n.Z;
        return Vector3(v.X - 2.0f * n.X * d, v.Y - 2.0f * n.Y * d, v.Z - 2.0f * n.Z * d);
    }
    // Defined in xna_math3d.h (need Matrix / Quaternion).
    static Vector3 Transform(const Vector3& v, const Matrix& m);
    static Vector3 TransformNormal(const Vector3& v, const Matrix& m);
    static Vector3 Transform(const Vector3& v, const Quaternion& q);
};
inline Vector3 operator*(float s, const Vector3& v) { return v * s; }

struct Vector4 {
    float X = 0, Y = 0, Z = 0, W = 0;
    Vector4() {}
    Vector4(float x, float y, float z, float w) : X(x), Y(y), Z(z), W(w) {}
    Vector4(const Vector3& v, float w) : X(v.X), Y(v.Y), Z(v.Z), W(w) {}
    explicit Vector4(float v) : X(v), Y(v), Z(v), W(v) {}
    static Vector4 Zero() { return Vector4(0, 0, 0, 0); }
    static Vector4 One() { return Vector4(1, 1, 1, 1); }
    float LengthSquared() const { return X * X + Y * Y + Z * Z + W * W; }
    float Length() const { return (float)std::sqrt((double)LengthSquared()); }
    void Normalize() { float f = 1.0f / (float)std::sqrt((double)(X * X + Y * Y + Z * Z + W * W)); X *= f; Y *= f; Z *= f; W *= f; }
    Vector4 operator+(const Vector4& o) const { return Vector4(X + o.X, Y + o.Y, Z + o.Z, W + o.W); }
    Vector4 operator-(const Vector4& o) const { return Vector4(X - o.X, Y - o.Y, Z - o.Z, W - o.W); }
    Vector4 operator*(const Vector4& o) const { return Vector4(X * o.X, Y * o.Y, Z * o.Z, W * o.W); }
    Vector4 operator*(float s) const { return Vector4(X * s, Y * s, Z * s, W * s); }
    Vector4 operator/(float d) const { float f = 1.0f / d; return Vector4(X * f, Y * f, Z * f, W * f); }
    Vector4 operator-() const { return Vector4(-X, -Y, -Z, -W); }
    bool operator==(const Vector4& o) const { return X == o.X && Y == o.Y && Z == o.Z && W == o.W; }
    bool operator!=(const Vector4& o) const { return !(*this == o); }
    static float Dot(const Vector4& a, const Vector4& b) { return a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W; }
    static float DistanceSquared(const Vector4& a, const Vector4& b) {
        float x = a.X - b.X, y = a.Y - b.Y, z = a.Z - b.Z, w = a.W - b.W; return x * x + y * y + z * z + w * w;
    }
    static float Distance(const Vector4& a, const Vector4& b) { return (float)std::sqrt((double)DistanceSquared(a, b)); }
    static Vector4 Normalize(const Vector4& v) { Vector4 r = v; r.Normalize(); return r; }
    static Vector4 Lerp(const Vector4& a, const Vector4& b, float t) {
        return Vector4(a.X + (b.X - a.X) * t, a.Y + (b.Y - a.Y) * t, a.Z + (b.Z - a.Z) * t, a.W + (b.W - a.W) * t);
    }
    static Vector4 Min(const Vector4& a, const Vector4& b) {
        return Vector4(a.X < b.X ? a.X : b.X, a.Y < b.Y ? a.Y : b.Y, a.Z < b.Z ? a.Z : b.Z, a.W < b.W ? a.W : b.W);
    }
    static Vector4 Max(const Vector4& a, const Vector4& b) {
        return Vector4(a.X > b.X ? a.X : b.X, a.Y > b.Y ? a.Y : b.Y, a.Z > b.Z ? a.Z : b.Z, a.W > b.W ? a.W : b.W);
    }
    static Vector4 Clamp(const Vector4& v, const Vector4& lo, const Vector4& hi) {
        return Vector4(MathHelper::Clamp(v.X, lo.X, hi.X), MathHelper::Clamp(v.Y, lo.Y, hi.Y),
                       MathHelper::Clamp(v.Z, lo.Z, hi.Z), MathHelper::Clamp(v.W, lo.W, hi.W));
    }
    static Vector4 Transform(const Vector4& v, const Matrix& m);  // xna_math3d.h
};
inline Vector4 operator*(float s, const Vector4& v) { return v * s; }

struct Rectangle {
    int32_t X = 0, Y = 0, Width = 0, Height = 0;
    Rectangle() {}
    Rectangle(int32_t x, int32_t y, int32_t w, int32_t h) : X(x), Y(y), Width(w), Height(h) {}
    int32_t Left() const { return X; }
    int32_t Right() const { return WrapAdd(X, Width); }
    int32_t Top() const { return Y; }
    int32_t Bottom() const { return WrapAdd(Y, Height); }
    Point Center() const { return Point(WrapAdd(X, Width / 2), WrapAdd(Y, Height / 2)); }
    Point Location() const { return Point(X, Y); }
    bool IsEmpty() const { return Width == 0 && Height == 0 && X == 0 && Y == 0; }
    bool Intersects(const Rectangle& v) const { return v.X < Right() && X < v.Right() && v.Y < Bottom() && Y < v.Bottom(); }
    bool Contains(int32_t x, int32_t y) const { return X <= x && x < Right() && Y <= y && y < Bottom(); }
    bool Contains(const Point& p) const { return Contains(p.X, p.Y); }
    bool Contains(const Rectangle& v) const { return X <= v.X && v.Right() <= Right() && Y <= v.Y && v.Bottom() <= Bottom(); }
    void Offset(int32_t dx, int32_t dy) { X = WrapAdd(X, dx); Y = WrapAdd(Y, dy); }
    void Inflate(int32_t h, int32_t v) {
        X = WrapSub(X, h); Y = WrapSub(Y, v);
        Width = WrapAdd(Width, WrapMul(h, 2)); Height = WrapAdd(Height, WrapMul(v, 2));
    }
    static Rectangle Intersect(const Rectangle& a, const Rectangle& b) {
        if (!strict_xna && !a.Intersects(b)) return Rectangle();
        int32_t r = a.Right() < b.Right() ? a.Right() : b.Right();
        int32_t bt = a.Bottom() < b.Bottom() ? a.Bottom() : b.Bottom();
        int32_t l = a.X > b.X ? a.X : b.X;
        int32_t t = a.Y > b.Y ? a.Y : b.Y;
        if (strict_xna && !(r > l && bt > t)) return Rectangle();   // XNA: empty unless the overlap has positive size
        return Rectangle(l, t, WrapSub(r, l), WrapSub(bt, t));
    }
    static Rectangle Union(const Rectangle& a, const Rectangle& b) {
        int32_t r = a.Right() > b.Right() ? a.Right() : b.Right();
        int32_t bt = a.Bottom() > b.Bottom() ? a.Bottom() : b.Bottom();
        int32_t l = a.X < b.X ? a.X : b.X;
        int32_t t = a.Y < b.Y ? a.Y : b.Y;
        return Rectangle(l, t, WrapSub(r, l), WrapSub(bt, t));
    }
    bool operator==(const Rectangle& o) const { return X == o.X && Y == o.Y && Width == o.Width && Height == o.Height; }
    bool operator!=(const Rectangle& o) const { return !(*this == o); }
};

// Byte RGBA like XNA 4; scaling touches all four channels (premultiplied use).
struct Color {
    uint8_t R = 0, G = 0, B = 0, A = 0;
    Color() {}
    Color(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) : R(r), G(g), B(b), A(a) {}
    static uint8_t cl(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
    static uint8_t clf(float v) { return (uint8_t)(int)(v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v); }
    static Color FromInts(int r, int g, int b, int a = 255) { return Color(cl(r), cl(g), cl(b), cl(a)); }
    // XNA new Color(float r, g, b, a) / new Color(Vector4): 0..1, scaled to 255, clamped, rounded half to even; NaN = 0.
    static uint8_t unorm(float v) { v *= 255.0f; return (uint8_t)(int)std::nearbyint(!(v > 0.0f) ? 0.0f : v > 255.0f ? 255.0f : v); }
    static Color FromFloats(float r, float g, float b, float a = 1.0f) { return Color(unorm(r), unorm(g), unorm(b), unorm(a)); }
    bool operator==(const Color& o) const { return R == o.R && G == o.G && B == o.B && A == o.A; }
    bool operator!=(const Color& o) const { return !(*this == o); }
    // XNA Color.Multiply: per channel (byte)Clamp(c * scale, 0, 255), truncating.
    static Color Multiply(const Color& c, float s) { return Color(clf((float)c.R * s), clf((float)c.G * s), clf((float)c.B * s), clf((float)c.A * s)); }
    Color operator*(float s) const { return Multiply(*this, s); }
    // XNA Color.Lerp: amount clamped to 0..1, per channel (int)(a + (b - a) * t), truncating.
    static Color Lerp(const Color& a, const Color& b, float t) {
        t = MathHelper::Clamp(t, 0.0f, 1.0f);
        return Color(cl((int)MathHelper::Lerp(a.R, b.R, t)), cl((int)MathHelper::Lerp(a.G, b.G, t)),
                     cl((int)MathHelper::Lerp(a.B, b.B, t)), cl((int)MathHelper::Lerp(a.A, b.A, t)));
    }
    uint32_t PackedValue() const { return (uint32_t)A << 24 | (uint32_t)B << 16 | (uint32_t)G << 8 | R; }

    static Color White() { return Color(255, 255, 255); }
    static Color Black() { return Color(0, 0, 0); }
    static Color Transparent() { return Color(0, 0, 0, 0); }
    static Color Gray() { return Color(128, 128, 128); }
    static Color LightGray() { return Color(211, 211, 211); }
    static Color Silver() { return Color(192, 192, 192); }
    static Color Red() { return Color(255, 0, 0); }
    static Color Green() { return Color(0, 128, 0); }
    static Color Blue() { return Color(0, 0, 255); }
    static Color Cyan() { return Color(0, 255, 255); }
    static Color Yellow() { return Color(255, 255, 0); }
    static Color Orange() { return Color(255, 165, 0); }
    static Color LightGreen() { return Color(144, 238, 144); }
    static Color Gold() { return Color(255, 215, 0); }
    static Color Purple() { return Color(128, 0, 128); }
    static Color PowderBlue() { return Color(176, 224, 230); }
    static Color MidnightBlue() { return Color(25, 25, 112); }
    static Color MediumOrchid() { return Color(186, 85, 211); }
    static Color Honeydew() { return Color(240, 255, 240); }
    static Color Goldenrod() { return Color(218, 165, 32); }
    static Color Fuchsia() { return Color(255, 0, 255); }
    static Color ForestGreen() { return Color(34, 139, 34); }
    static Color DarkOliveGreen() { return Color(85, 107, 47); }
    static Color DarkGoldenrod() { return Color(184, 134, 11); }
    static Color Crimson() { return Color(220, 20, 60); }
    static Color Chocolate() { return Color(210, 105, 30); }
    static Color Brown() { return Color(165, 42, 42); }
};

}  // namespace xna
