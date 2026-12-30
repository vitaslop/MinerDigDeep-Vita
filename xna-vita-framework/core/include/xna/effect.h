// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/effect.h (copied; includes rewritten to <xna/...>).
// Effect: a CG vertex+fragment pair with named float parameters (set by the game, read by the backend at draw time).
// K7 ships the shaders as vita/src/x360/shaders/<name>.vert.cg and <name>.frag.cg.
#pragma once
#include <map>
#include <string>
#include <vector>
#include <xna/backend.h>

namespace xna {

class Effect {
public:
    Effect(const std::string& name, const std::string& vsrc, const std::string& fsrc);
    ~Effect();
    Effect(const Effect&) = delete;
    Effect& operator=(const Effect&) = delete;
    // Loads <dir>/<name>.vert.cg + .frag.cg; nullptr if either is missing.
    static Effect* FromFiles(const std::string& dir, const std::string& name);
    // FW: effects. Built-in 2D replacement shaders for games whose own .xnb effects cannot load: "tex_unlit" (texture * vertex
    // colour * Diffuse, AlphaTest threshold, OffsetUV; UVs clamp unless the texture wraps) and "vc_flat" (vertex colour * Diffuse).
    // Postfx (XNA Bloom sample maths): "bloom_extract" (BloomThreshold), "gaussian_blur" (SampleOffsets = 30 floats, SampleWeights = 15),
    // "bloom_combine" (draw the blurred texture, SetTexture1(scene, false); Bloom/Base Intensity/Saturation).
    // "lit_sprite": texture * vertex colour * 2, for SpriteBatch::SetLights (<xna/lit_sprite.h>).
    // Common game parameter names (DiffuseColor, Color, AlphaTestThreshold, UVOffset ...) map onto them. nullptr = unknown kind or compile failed.
    static Effect* Builtin(const std::string& kind);
    const std::string& Name() const { return name_; }
    uint32_t Handle() const { return handle_; }
    // Setters flush merged batches first: a pending batch must draw with the values it was queued with.
    void SetValue(const std::string& param, float v) { FlushDraws(); gen_++; params_[Key(param)].assign(1, v); }  // assign: reuses the entry's storage (no per-call vector)
    void SetValue(const std::string& param, const Vector2& v);
    void SetValue(const std::string& param, const std::vector<float>& v) {
        FlushDraws();
        gen_++;
        if (builtin_ && SetTaps(param, v)) return;
        const std::string& k = Key(param);
        std::vector<float>& f = params_[k];
        f.assign(v.begin(), v.end());
        if (builtin_ && f.size() == 3 && k == "uDiffuse") f.push_back(1.0f);  // Vector3 colour on a float4 uniform
    }
    const std::vector<float>* GetValue(const std::string& param) const;
    const std::map<std::string, std::vector<float> >& Params() const { return params_; }
    uint32_t ParamGeneration() const { return gen_; }  // FW: N9. bumped by every parameter setter; a backend may skip re-uploading unchanged values
    // GraphicsDevice.Textures[1] while this effect draws (empty_parallax: tiles/empty, sampled with wrap). 0 = none.
    // wrap = false keeps the texture's own sampling (needed for non-power-of-two render targets).
    void SetTexture1(uint32_t backendHandle, bool wrap = true) { FlushDraws(); tex1_ = backendHandle; tex1Wrap_ = wrap; }
    bool Texture1Wraps() const { return tex1Wrap_; }
    uint32_t Texture1() const { return tex1_; }
private:
    const std::string& Key(const std::string& param) const;  // built-ins: game parameter name -> uniform
    bool builtin_ = false, tex1Wrap_ = true;
    bool SetTaps(const std::string& param, const std::vector<float>& v);  // gaussian_blur arrays -> uTapN (offset.xy, weight)
    uint32_t tex1_ = 0;
    uint32_t gen_ = 0;
    std::string name_;
    uint32_t handle_ = 0;
    std::map<std::string, std::vector<float> > params_;
};

}  // namespace xna
