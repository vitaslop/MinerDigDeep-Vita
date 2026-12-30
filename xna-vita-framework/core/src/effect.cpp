// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/effect.cpp (copied; includes rewritten to <xna/...>).
#include <xna/effect.h>
#include <xna/bloom_shaders.h>
#include <xna/loadtimer.h>  // FW: perf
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
    gen_++;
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
// FW: FW-LIT-SPRITE-SHADER: vertex colour = half the light (lit_sprite.h)
static const char* const kLitSpriteFrag =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR0, uniform sampler2D uTex) : COLOR {\n"
    "  float4 t = tex2D(uTex, vUv);\n"
    "  return float4(t.xyz * vCol.xyz * 2.0, t.w * vCol.w);\n"
    "}\n";
static const char* const kVcFlatFrag =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR0, uniform float4 uDiffuse) : COLOR {\n"
    "  return vCol * uDiffuse;\n"
    "}\n";

using bloomfx::kTaps; using bloomfx::TapName;   // the bloom stages: bloom_shaders.h

bool Effect::SetTaps(const std::string& param, const std::vector<float>& v) {
    const bool off = param == "SampleOffsets";
    if (name_ != "gaussian_blur" || (!off && param != "SampleWeights")) return false;
    FlushDraws();  // FW: N10. queued quads keep the old taps, as SetValue does
    for (int i = 0; i < kTaps; i++) {
        std::vector<float>& t = params_[TapName(i)];
        if (t.size() < 3) t.resize(3, 0.0f);  // FW: N10. an effect made with FromFiles has no pre-sized taps
        if (off && (size_t)i * 2 + 1 < v.size()) { t[0] = v[(size_t)i * 2]; t[1] = v[(size_t)i * 2 + 1]; }
        else if (!off && (size_t)i < v.size()) t[2] = v[(size_t)i];
    }
    return true;
}

Effect* Effect::Builtin(const std::string& kind) {
    const bool tex = kind == "tex_unlit", flat = kind == "vc_flat", ext = kind == "bloom_extract", comb = kind == "bloom_combine",
               blur = kind == "gaussian_blur", lit = kind == "lit_sprite";
    if (!tex && !flat && !ext && !comb && !blur && !lit) return nullptr;
    const std::string frag = lit ? kLitSpriteFrag : tex ? kTexUnlitFrag : flat ? kVcFlatFrag : ext ? bloomfx::kExtractFrag : comb ? bloomfx::kCombineFrag : bloomfx::BlurFrag();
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
    LoadStep step(xk::LoadTimer::kRead);  // FW: perf
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    const bool whole = !ferror(f);  // FW: a read error is a failure, not a shortened file (READ-ERROR-SHORT)
    fclose(f);
    load::Files(1, out->size());
    if (!whole) out->clear();
    return whole;
}

Effect* Effect::FromFiles(const std::string& dir, const std::string& name) {
    std::string base = dir;
    if (!base.empty() && base[base.size() - 1] != '/') base += '/';
    std::string vs, fs;
    if (!slurp(base + name + ".vert.cg", &vs) || !slurp(base + name + ".frag.cg", &fs)) return nullptr;
    return new Effect(name, vs, fs);
}

}  // namespace xna
