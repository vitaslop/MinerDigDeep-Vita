// FW: core (origin: core/src/effect.cpp, moved here unchanged so native vitaGL games share the text: platform/vita/xna_gl_bloom.h)
// Cg pixel stages of the XNA Bloom sample. Uniforms: extract uTex, BloomThreshold; blur uTex, uTap0..14 = (offset x, offset y, weight);
// combine uTex = bloom, uTex1 = scene, Bloom/BaseIntensity, Bloom/BaseSaturation. Input: vUv in TEXCOORD0.
#pragma once
#include <cstdio>
#include <string>

namespace xna { namespace bloomfx {

inline constexpr int kTaps = 15;
inline constexpr const char* kExtractFrag =
    "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform float BloomThreshold) : COLOR {\n"
    "  return saturate((tex2D(uTex, vUv) - BloomThreshold) / (1.0 - BloomThreshold));\n"
    "}\n";
inline constexpr const char* kCombineFrag =
    "float4 sat4(float4 c, float s) { float g = dot(c.rgb, float3(0.3, 0.59, 0.11)); return lerp(float4(g, g, g, g), c, s); }\n"
    "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform sampler2D uTex1, uniform float BloomIntensity,\n"
    "            uniform float BaseIntensity, uniform float BloomSaturation, uniform float BaseSaturation) : COLOR {\n"
    "  float4 bloom = sat4(tex2D(uTex, vUv), BloomSaturation) * BloomIntensity;\n"
    "  float4 base = sat4(tex2D(uTex1, vUv), BaseSaturation) * BaseIntensity;\n"
    "  base *= (1.0 - saturate(bloom));\n"
    "  return base + bloom;\n"
    "}\n";
// The bloom half of combine; the scene half is done by blending ONE, ONE_MINUS_SRC_COLOR over the scene already in the target.
inline constexpr const char* kOverlayFrag =
    "float4 sat4(float4 c, float s) { float g = dot(c.rgb, float3(0.3, 0.59, 0.11)); return lerp(float4(g, g, g, g), c, s); }\n"
    "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform float BloomIntensity, uniform float BloomSaturation) : COLOR {\n"
    "  return saturate(sat4(tex2D(uTex, vUv), BloomSaturation) * BloomIntensity);\n"
    "}\n";

inline std::string TapName(int i) { char b[16]; snprintf(b, sizeof b, "uTap%d", i); return b; }
inline std::string BlurFrag() {
    std::string s = "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex";
    for (int i = 0; i < kTaps; i++) s += ", uniform float3 " + TapName(i);
    s += ") : COLOR {\n  float4 c = float4(0.0, 0.0, 0.0, 0.0);\n";
    for (int i = 0; i < kTaps; i++) s += "  c += tex2D(uTex, vUv + " + TapName(i) + ".xy) * " + TapName(i) + ".z;\n";
    return s + "  return c;\n}\n";
}

}}  // namespace xna::bloomfx
