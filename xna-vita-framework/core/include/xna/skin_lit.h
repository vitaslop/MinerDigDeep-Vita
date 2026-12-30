// FW: GPU-SKIN lit GPU skinning for SkinnedEffect-style models (origin: castleminer-z-vita vita/src/enemy/gpu_skin, method only; own code)
// Static vertex buffer (position, normal, uv, 4 bones, 4 weights, specular exponent), bone palette as float4 rows, one directional light:
// Lambert + Blinn specular per vertex, rounded to bytes like a CPU skinner that writes RGBA8 colours. Draws nothing by itself: the game (or a
// backend) uploads SkinLitVertex once, sets the uniforms below and draws with kSkinLitVs / kSkinLitFs. SkinLitGpu is the shader in C++,
// SkinLitCpu the usual CPU loop (blend the matrix, then transform): the fallback and the reference.
// The avatar path (backend.h SkinDraw) is another look: screen-space orthographic, byte weights, rim light.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <xna/xna_math3d.h>

namespace xna {

constexpr int kSkinLitMaxBones = 54;   // 162 rows; more bones do not fit the vertex uniform budget the shader was sized for

struct SkinLitVertex {
    float x, y, z, nx, ny, nz, u, v;
    uint8_t bone[4];    // plain numbers, not normalised (GL_UNSIGNED_BYTE, GL_FALSE); unused slots: bone 0, weight 0
    float weight[4];
    float specExp;      // Blinn exponent, per vertex so one mesh can hold several materials
};
static_assert(sizeof(SkinLitVertex) == 56 && offsetof(SkinLitVertex, bone) == 32 && offsetof(SkinLitVertex, weight) == 36, "SkinLitVertex layout");

// Everything in the space the bones output (model space when the bones do not include the world matrix).
struct SkinLitLight {
    Vector3 toLight = Vector3(0, 1, 0);   // towards the light, any length
    Vector3 eye = Vector3(0, 0, 0);
    Vector3 ambient = Vector3(1, 1, 1), diffuse = Vector3(0, 0, 0), specular = Vector3(0, 0, 0);
    float level = 1.0f;                   // scales all three terms (world light at the model)
    bool specularOn = false;
};

// Uniforms by name: uL uEye uAmb uDif uSpec (float4 each), uMvp (float4[4]).
struct SkinLitUniforms { float L[4], eye[4], amb[4], dif[4], spec[4], mvp[16]; };

struct SkinLitOut { float pos[3], clip[4]; uint8_t col[3], spec[3]; };

// 3 rows per bone for uBones: row k = column k of the row-vector matrix, so out.k = dot(row k, (p, 1)).
inline void SkinLitPalette(const Matrix* bones, int count, float* rows) {
    for (int b = 0; b < count; b++)
        for (int k = 0; k < 3; k++)
            for (int j = 0; j < 4; j++) rows[b * 12 + k * 4 + j] = bones[b].m[j * 4 + k];
}

inline SkinLitUniforms SkinLitSetup(const SkinLitLight& l, const Matrix& worldViewProj) {
    SkinLitUniforms u;
    const float n2 = l.toLight.X * l.toLight.X + l.toLight.Y * l.toLight.Y + l.toLight.Z * l.toLight.Z, inv = n2 > 0 ? 1.0f / std::sqrt(n2) : 0.0f;
    u.L[0] = l.toLight.X * inv; u.L[1] = l.toLight.Y * inv; u.L[2] = l.toLight.Z * inv; u.L[3] = l.level;
    u.eye[0] = l.eye.X; u.eye[1] = l.eye.Y; u.eye[2] = l.eye.Z; u.eye[3] = l.specularOn ? 1.0f : 0.0f;
    u.amb[0] = l.ambient.X; u.amb[1] = l.ambient.Y; u.amb[2] = l.ambient.Z; u.amb[3] = 0;
    u.dif[0] = l.diffuse.X; u.dif[1] = l.diffuse.Y; u.dif[2] = l.diffuse.Z; u.dif[3] = 0;
    u.spec[0] = l.specular.X; u.spec[1] = l.specular.Y; u.spec[2] = l.specular.Z; u.spec[3] = 0;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) u.mvp[c * 4 + r] = worldViewProj.m[r * 4 + c];
    return u;
}

// Attribute names in the order of SkinLitVertex: aPos aNrm aUv aBone aWeight aExp.
static const char* const kSkinLitVs =
    "float3 q8(float3 c) { return floor(saturate(c) * 255.0 + 0.5) / 255.0; }\n"
    "void main(float3 aPos, float3 aNrm, float2 aUv, float4 aBone, float4 aWeight, float aExp,\n"
    "          uniform float4 uBones[162], uniform float4 uMvp[4], uniform float4 uL, uniform float4 uEye,\n"
    "          uniform float4 uAmb, uniform float4 uDif, uniform float4 uSpec,\n"
    "          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float3 vCol : TEXCOORD1, out float3 vSpec : TEXCOORD2) {\n"
    "  int b0 = (int)aBone.x * 3, b1 = (int)aBone.y * 3, b2 = (int)aBone.z * 3, b3 = (int)aBone.w * 3;\n"
    "  float4 r0 = uBones[b0] * aWeight.x + uBones[b1] * aWeight.y + uBones[b2] * aWeight.z + uBones[b3] * aWeight.w;\n"
    "  float4 r1 = uBones[b0 + 1] * aWeight.x + uBones[b1 + 1] * aWeight.y + uBones[b2 + 1] * aWeight.z + uBones[b3 + 1] * aWeight.w;\n"
    "  float4 r2 = uBones[b0 + 2] * aWeight.x + uBones[b1 + 2] * aWeight.y + uBones[b2 + 2] * aWeight.z + uBones[b3 + 2] * aWeight.w;\n"
    "  float4 p = float4(aPos, 1.0);\n"
    "  float4 o = float4(dot(r0, p), dot(r1, p), dot(r2, p), 1.0);\n"
    "  float3 n = float3(dot(r0.xyz, aNrm), dot(r1.xyz, aNrm), dot(r2.xyz, aNrm));\n"
    "  float n2 = max(dot(n, n), 1.0e-20);\n"
    "  float nl = dot(n, uL.xyz);\n"
    "  float d = max(nl / sqrt(n2), 0.0);\n"
    "  vCol = q8((uAmb.xyz + uDif.xyz * d) * uL.w);\n"
    "  float3 e = uEye.xyz - o.xyz;\n"
    "  float3 h = uL.xyz + e / sqrt(max(dot(e, e), 1.0e-20));\n"
    "  float nh = dot(n, h) / sqrt(n2 * max(dot(h, h), 1.0e-12));\n"
    "  float s = (uEye.w > 0.0 && nl > 0.0 && nh > 0.0) ? pow(min(nh, 1.0), aExp) * uL.w : 0.0;\n"
    "  vSpec = q8(uSpec.xyz * s);\n"
    "  vPos = float4(dot(uMvp[0], o), dot(uMvp[1], o), dot(uMvp[2], o), dot(uMvp[3], o));\n"
    "  vUv = aUv;\n"
    "}\n";
// uSpecTex / uGlowTex: masks in red (bind a 1x1 black texture for "none"); uEmis: glow colour.
static const char* const kSkinLitFs =
    "float4 main(float2 vUv : TEXCOORD0, float3 vCol : TEXCOORD1, float3 vSpec : TEXCOORD2,\n"
    "            uniform sampler2D uTex, uniform sampler2D uSpecTex, uniform sampler2D uGlowTex, uniform float4 uEmis) : COLOR {\n"
    "  float4 t = tex2D(uTex, vUv);\n"
    "  float3 c = t.rgb * vCol + tex2D(uSpecTex, vUv).r * vSpec + tex2D(uGlowTex, vUv).r * uEmis.rgb;\n"
    "  return float4(saturate(c), t.a);\n"
    "}\n";

inline uint8_t SkinLitByte(float c) { c = c > 0.0f ? (c < 1.0f ? c : 1.0f) : 0.0f; return (uint8_t)(c * 255.0f + 0.5f); }

// kSkinLitVs line by line; keep the two in step.
inline SkinLitOut SkinLitGpu(const SkinLitVertex& v, const float* rows, const SkinLitUniforms& u) {
    SkinLitOut r;
    float R[3][4], o[4], n[3];
    for (int k = 0; k < 3; k++) {
        for (int j = 0; j < 4; j++) {
            R[k][j] = 0;
            for (int i = 0; i < 4; i++) R[k][j] += rows[v.bone[i] * 12 + k * 4 + j] * v.weight[i];
        }
        o[k] = R[k][0] * v.x + R[k][1] * v.y + R[k][2] * v.z + R[k][3];
        n[k] = R[k][0] * v.nx + R[k][1] * v.ny + R[k][2] * v.nz;
        r.pos[k] = o[k];
    }
    o[3] = 1.0f;
    const float n2 = std::fmax(n[0] * n[0] + n[1] * n[1] + n[2] * n[2], 1.0e-20f);
    const float nl = n[0] * u.L[0] + n[1] * u.L[1] + n[2] * u.L[2];
    const float d = std::fmax(nl / std::sqrt(n2), 0.0f);
    const float e[3] = {u.eye[0] - o[0], u.eye[1] - o[1], u.eye[2] - o[2]};
    const float el = std::sqrt(std::fmax(e[0] * e[0] + e[1] * e[1] + e[2] * e[2], 1.0e-20f));
    const float h[3] = {u.L[0] + e[0] / el, u.L[1] + e[1] / el, u.L[2] + e[2] / el};
    const float nh = (n[0] * h[0] + n[1] * h[1] + n[2] * h[2]) / std::sqrt(n2 * std::fmax(h[0] * h[0] + h[1] * h[1] + h[2] * h[2], 1.0e-12f));
    const float s = (u.eye[3] > 0.0f && nl > 0.0f && nh > 0.0f) ? std::pow(std::fmin(nh, 1.0f), v.specExp) * u.L[3] : 0.0f;
    for (int k = 0; k < 3; k++) { r.col[k] = SkinLitByte((u.amb[k] + u.dif[k] * d) * u.L[3]); r.spec[k] = SkinLitByte(u.spec[k] * s); }
    for (int c = 0; c < 4; c++) r.clip[c] = u.mvp[c * 4] * o[0] + u.mvp[c * 4 + 1] * o[1] + u.mvp[c * 4 + 2] * o[2] + u.mvp[c * 4 + 3] * o[3];
    return r;
}

// The CPU way: blend the 3x4 part of the bone matrices (a single full-weight bone is used as it is), then transform and light.
inline SkinLitOut SkinLitCpu(const SkinLitVertex& v, const Matrix* bones, const SkinLitLight& l, const Matrix& worldViewProj) {
    SkinLitOut r;
    float b[4][3];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) {
        if (v.weight[0] == 1.0f) { b[i][j] = bones[v.bone[0]].m[i * 4 + j]; continue; }
        b[i][j] = 0;
        for (int k = 0; k < 4; k++) if (v.weight[k] > 0) b[i][j] += bones[v.bone[k]].m[i * 4 + j] * v.weight[k];
    }
    float n[3];
    for (int j = 0; j < 3; j++) {
        r.pos[j] = v.x * b[0][j] + v.y * b[1][j] + v.z * b[2][j] + b[3][j];
        n[j] = v.nx * b[0][j] + v.ny * b[1][j] + v.nz * b[2][j];
    }
    Vector3 N(n[0], n[1], n[2]), L = l.toLight, P(r.pos[0], r.pos[1], r.pos[2]);
    const float nn = std::sqrt(Vector3::Dot(N, N)), ln = std::sqrt(Vector3::Dot(L, L));
    if (ln > 0) L = Vector3(L.X / ln, L.Y / ln, L.Z / ln);
    if (nn > 0) N = Vector3(N.X / nn, N.Y / nn, N.Z / nn);
    float d = Vector3::Dot(N, L), s = 0;
    if (d < 0) d = 0;
    if (l.specularOn && d > 0) {
        Vector3 E(l.eye.X - P.X, l.eye.Y - P.Y, l.eye.Z - P.Z);
        const float en = std::sqrt(Vector3::Dot(E, E));
        if (en > 0) E = Vector3(E.X / en, E.Y / en, E.Z / en);
        const Vector3 H(L.X + E.X, L.Y + E.Y, L.Z + E.Z);
        const float hn = std::sqrt(Vector3::Dot(H, H)), nh = hn > 0 ? Vector3::Dot(N, H) / hn : 0;
        if (nh > 0) s = std::pow(nh < 1 ? nh : 1.0f, v.specExp) * l.level;
    }
    const float amb[3] = {l.ambient.X, l.ambient.Y, l.ambient.Z}, dif[3] = {l.diffuse.X, l.diffuse.Y, l.diffuse.Z}, spc[3] = {l.specular.X, l.specular.Y, l.specular.Z};
    for (int k = 0; k < 3; k++) { r.col[k] = SkinLitByte((amb[k] + dif[k] * d) * l.level); r.spec[k] = SkinLitByte(spc[k] * s); }
    for (int c = 0; c < 4; c++) r.clip[c] = P.X * worldViewProj.m[c] + P.Y * worldViewProj.m[4 + c] + P.Z * worldViewProj.m[8 + c] + worldViewProj.m[12 + c];
    return r;
}

}  // namespace xna
