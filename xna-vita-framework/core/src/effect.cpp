// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/effect.cpp (copied; includes rewritten to <xna/...>).
#include <xna/effect.h>
#include <cstdio>

namespace xna {

Effect::Effect(const std::string& name, const std::string& vsrc, const std::string& fsrc) : name_(name) {
    handle_ = GetBackend()->CreateEffect(name, vsrc, fsrc);
}

Effect::~Effect() {
    FlushDraws();
    if (handle_) GetBackend()->DestroyEffect(handle_);
}

void Effect::SetValue(const std::string& param, const Vector2& v) {
    FlushDraws();
    std::vector<float>& f = params_[Key(param)];
    f.resize(2);
    f[0] = v.X; f[1] = v.Y;
}

const std::vector<float>* Effect::GetValue(const std::string& param) const {
    std::map<std::string, std::vector<float> >::const_iterator it = params_.find(Key(param));
    return it == params_.end() ? nullptr : &it->second;
}

const std::string& Effect::Key(const std::string& param) const {
    if (!builtin_) return param;
    static const std::string diffuse = "uDiffuse", alpha = "uAlphaRef", uv = "uOffsetUV";
    if (param == "Diffuse" || param == "DiffuseColor" || param == "Color" || param == "HColor" || param == "MaterialDiffuse") return diffuse;
    if (param == "AlphaTest" || param == "AlphaTestThreshold" || param == "AlphaThreshold") return alpha;
    if (param == "OffsetUV" || param == "UVOffset") return uv;
    return param;
}

static const char* const kBuiltinVert =
    "void main(float2 aPos, float2 aUv, float4 aCol, uniform float4 uXform,\n"
    "          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float4 vCol : COLOR0) {\n"
    "  vPos = float4(aPos.x * uXform.x + uXform.z, aPos.y * uXform.y + uXform.w, 0.0, 1.0);\n"
    "  vUv = aUv; vCol = aCol;\n"
    "}\n";
static const char* const kTexUnlitFrag =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR0, uniform sampler2D uTex, uniform float4 uDiffuse,\n"
    "            uniform float uAlphaRef, uniform float2 uOffsetUV) : COLOR {\n"
    "  float4 c = tex2D(uTex, vUv + uOffsetUV) * vCol * uDiffuse;\n"
    "  if (c.a < uAlphaRef) discard;\n"
    "  return c;\n"
    "}\n";
static const char* const kVcFlatFrag =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR0, uniform float4 uDiffuse) : COLOR {\n"
    "  return vCol * uDiffuse;\n"
    "}\n";

static const char* const kBloomExtractFrag =
    "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform float BloomThreshold) : COLOR {\n"
    "  return saturate((tex2D(uTex, vUv) - BloomThreshold) / (1.0 - BloomThreshold));\n"
    "}\n";
static const char* const kBloomCombineFrag =
    "float4 sat4(float4 c, float s) { float g = dot(c.rgb, float3(0.3, 0.59, 0.11)); return lerp(float4(g, g, g, g), c, s); }\n"
    "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform sampler2D uTex1, uniform float BloomIntensity,\n"
    "            uniform float BaseIntensity, uniform float BloomSaturation, uniform float BaseSaturation) : COLOR {\n"
    "  float4 bloom = sat4(tex2D(uTex, vUv), BloomSaturation) * BloomIntensity;\n"
    "  float4 base = sat4(tex2D(uTex1, vUv), BaseSaturation) * BaseIntensity;\n"
    "  base *= (1.0 - saturate(bloom));\n"
    "  return base + bloom;\n"
    "}\n";

static const int kTaps = 15;
static std::string TapName(int i) { char b[8]; snprintf(b, sizeof b, "uTap%d", i); return b; }

static std::string BlurFrag() {
    std::string s = "float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex";
    for (int i = 0; i < kTaps; i++) s += ", uniform float3 " + TapName(i);
    s += ") : COLOR {\n  float4 c = float4(0.0, 0.0, 0.0, 0.0);\n";
    for (int i = 0; i < kTaps; i++) s += "  c += tex2D(uTex, vUv + " + TapName(i) + ".xy) * " + TapName(i) + ".z;\n";
    return s + "  return c;\n}\n";
}

bool Effect::SetTaps(const std::string& param, const std::vector<float>& v) {
    const bool off = param == "SampleOffsets";
    if (name_ != "gaussian_blur" || (!off && param != "SampleWeights")) return false;
    for (int i = 0; i < kTaps; i++) {
        std::vector<float>& t = params_[TapName(i)];
        if (off && (size_t)i * 2 + 1 < v.size()) { t[0] = v[(size_t)i * 2]; t[1] = v[(size_t)i * 2 + 1]; }
        else if (!off && (size_t)i < v.size()) t[2] = v[(size_t)i];
    }
    return true;
}

Effect* Effect::Builtin(const std::string& kind) {
    const bool tex = kind == "tex_unlit", flat = kind == "vc_flat", ext = kind == "bloom_extract", comb = kind == "bloom_combine",
               blur = kind == "gaussian_blur";
    if (!tex && !flat && !ext && !comb && !blur) return nullptr;
    const std::string frag = tex ? kTexUnlitFrag : flat ? kVcFlatFrag : ext ? kBloomExtractFrag : comb ? kBloomCombineFrag : BlurFrag();
    Effect* e = new Effect(kind, kBuiltinVert, frag);
    if (!e->handle_) { delete e; return nullptr; }
    e->builtin_ = true;
    // uniforms start at 0 on the GPU
    if (tex || flat) e->params_["uDiffuse"].assign(4, 1.0f);
    if (tex) { e->params_["uAlphaRef"].assign(1, 0.0f); e->params_["uOffsetUV"].assign(2, 0.0f); }
    if (ext) e->params_["BloomThreshold"].assign(1, 0.25f);
    if (comb) {  // XNA Bloom sample "Default" preset
        e->params_["BloomIntensity"].assign(1, 1.25f); e->params_["BaseIntensity"].assign(1, 1.0f);
        e->params_["BloomSaturation"].assign(1, 1.0f); e->params_["BaseSaturation"].assign(1, 1.0f);
    }
    if (blur) for (int i = 0; i < kTaps; i++) { std::vector<float>& t = e->params_[TapName(i)]; t.assign(3, 0.0f); if (!i) t[2] = 1.0f; }  // identity
    return e;
}

static bool slurp(const std::string& p, std::string* out) {
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    fclose(f);
    return true;
}

Effect* Effect::FromFiles(const std::string& dir, const std::string& name) {
    std::string base = dir;
    if (!base.empty() && base[base.size() - 1] != '/') base += '/';
    std::string vs, fs;
    if (!slurp(base + name + ".vert.cg", &vs) || !slurp(base + name + ".frag.cg", &fs)) return nullptr;
    return new Effect(name, vs, fs);
}

}  // namespace xna
