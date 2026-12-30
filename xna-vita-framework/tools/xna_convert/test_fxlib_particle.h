// FW: FW-NP-FXLIB-PARTICLE3D (origin: new). Host harness of test_fxlib_particle.py, included twice: the Cg types before the generated
// vertex stage, then main(). 3.1 form: points go through the engine's own expansion (xna_pointsprite.h). One output line per vertex.
#ifndef P3D_TYPES
#define P3D_TYPES
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "xna_enums.h"
#include "xna_pointsprite.h"
struct float2 { float x, y; float2() : x(0), y(0) {} float2(float a, float b) : x(a), y(b) {} };
struct float3 { float x, y, z; };
struct float4 { float x, y, z, w; float4() : x(0), y(0), z(0), w(0) {} float4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {}
                float4(float3 v, float d) : x(v.x), y(v.y), z(v.z), w(d) {} };
inline float2 operator+(float2 a, float s) { return {a.x + s, a.y + s}; }
inline float2 operator-(float2 a, float s) { return {a.x - s, a.y - s}; }
inline float2 operator*(float2 a, float s) { return {a.x * s, a.y * s}; }
inline float3 operator*(float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float3& operator+=(float3& a, float3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
inline float4 operator*(float s, float4 a) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
inline float4 operator+(float4 a, float4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline float saturate(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float4 lerp(float4 a, float4 b, float t) { return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t)}; }
using std::abs; using std::cos; using std::sin;
#else
static bool rd(float* f, int n) { for (int i = 0; i < n; i++) if (scanf("%f", f + i) != 1) return false; return true; }
int main() {
    struct V { float pos[3], vel[3]; uint8_t rnd[4]; float time; };   // the sample's 3.1 ParticleVertex, 32 bytes
    static_assert(sizeof(V) == 32, "layout");
    float f[7 + 4];
    while (rd(f, 11)) {
        V v; memcpy(v.pos, f, 24); for (int i = 0; i < 4; i++) v.rnd[i] = (uint8_t)f[6 + i];
        v.time = f[10];
        float m[32], sc[2], s[3], g[3], ev, mn[4], mx[4], r[6];
        if (!rd(m, 32) || !rd(sc, 2) || !rd(s, 3) || !rd(g, 3) || !rd(&ev, 1) || !rd(mn, 4) || !rd(mx, 4) || !rd(r, 6)) { printf("short input\n"); return 3; }
        float4 view[4], proj[4]; memcpy((void*)view, m, 64); memcpy((void*)proj, m + 16, 64);
        float2 corner[4]; V q[4];
#ifdef P3D_FORM_POINT
        using namespace xna;
        VertexLayout in, out; in.stride = 32; in.count = 4;
        in.el[0] = {0, VertexElementFormat::Vector3, VertexElementUsage::Position, 0}; in.el[1] = {12, VertexElementFormat::Vector3, VertexElementUsage::Normal, 0};
        in.el[2] = {24, VertexElementFormat::Color, VertexElementUsage::Color, 0}; in.el[3] = {28, VertexElementFormat::Single, VertexElementUsage::TextureCoordinate, 0};
        uint8_t ex[4 * 40]; std::vector<uint16_t> ix;
        // the corner must arrive as TEXCOORD1 = aTex1, and the two triangles must cover the four corners
        if (!point_quad_layout(in, out) || out.stride != 40 || out.el[4].offset != 32 || out.el[4].usage != VertexElementUsage::TextureCoordinate || out.el[4].usageIndex != 1) { printf("layout\n"); return 4; }
        point_quad_verts((const uint8_t*)&v, 32, 40, 1, ex); point_quad_indices(ix, 1);
        if (ix != std::vector<uint16_t>{0, 1, 2, 2, 1, 3}) { printf("indices\n"); return 5; }
        for (int i = 0; i < 4; i++) { memcpy((void*)&q[i], ex + i * 40, 32); memcpy((void*)&corner[i], ex + i * 40 + 32, 8); }
#else
        const float2 own[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int i = 0; i < 4; i++) { q[i] = v; corner[i] = own[i]; }
#endif
        for (int i = 0; i < 4; i++) {
            const V& a = q[i];
            const float3 pos{a.pos[0], a.pos[1], a.pos[2]}, vel{a.vel[0], a.vel[1], a.vel[2]}, grav{g[0], g[1], g[2]};
            const float4 rnd(a.rnd[0] / 255.0f, a.rnd[1] / 255.0f, a.rnd[2] / 255.0f, a.rnd[3] / 255.0f);
            const float4 cmin(mn[0], mn[1], mn[2], mn[3]), cmax(mx[0], mx[1], mx[2], mx[3]);
            float4 o, c; float2 t;
#ifdef P3D_FORM_POINT
            cg_main(pos, corner[i],
#else
            cg_main(corner[i], pos, float2(sc[0], sc[1]),
#endif
                    vel, rnd, a.time, view, proj, s[0], s[1], s[2], grav, ev, cmin, cmax, float2(r[0], r[1]), float2(r[2], r[3]), float2(r[4], r[5]), o, c, t);
            printf("%.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", o.x, o.y, o.z, o.w, c.x, c.y, c.z, c.w, t.x, t.y);
        }
    }
    return 0;
}
#endif
