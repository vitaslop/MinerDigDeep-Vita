// FW: core compat (origin: Artoon request 146990ac, XNA 3.1 API shape; semantics from the XNA 3.1 docs).
// Opt-in XNA 3.1 compatibility layer, namespace xna::xna31. Purely additive: nothing in the existing SpriteBatch / Effect /
// GraphicsDevice API changes; a game that never includes this header is unaffected.
//   - SpriteBatch31::Begin(SpriteBlendMode, SpriteSortMode, SaveStateMode): 3.1 enums over xna::SpriteBatch.
//   - RenderState31: the 3.1 GraphicsDevice.RenderState property bag (one global instance via RenderState()).
//   - Effect31 / EffectPass31: Effect.Begin()/End() and EffectPass.Begin()/End(); inside a pass, SpriteBatch31 draws with that effect
//     (the same effect SpriteBatch::Begin(sort, blend, transform, effect) would get).
// Deviations from XNA 3.1 (core's backend interface cannot express them):
//   - Reaching the backend: only the scissor test (via GraphicsDevice) and, through SpriteBatch31, the blend of the batch
//     (None / Alpha = SrcAlpha,InvSrcAlpha non-premultiplied / Additive = SrcAlpha,One). Depth test/write/function, cull mode,
//     fill mode, alpha test, blend factors/function beyond those three, colour write channels and the reference alpha are STORED
//     and read back but have no effect on 2D drawing (core's 2D backend has no such state); 3D modules own their own state.
//   - Alpha test: core can only discard through the "AlphaTestThreshold" parameter of an Effect; AlphaTestEnable here is a stored flag.
//   - Blend factors that are not one of the three pairs above map to Alpha when ToBlendMode() is asked (documented fallback).
//   - SpriteBatch31::Begin always applies 3.1's SpriteBatch device-state changes to the RenderState31 facade (blend per mode,
//     depth test off, depth write off, cull none); with SaveStateMode::SaveState the facade and scissor are restored at End.
//   - One technique with one pass per Effect31 (core effects are a single vertex+fragment pair).
#pragma once
#include <xna/effect.h>
#include <xna/sprite_batch.h>
#include <xna/texture.h>

namespace xna {
namespace xna31 {

enum class SpriteBlendMode { None, AlphaBlend, Additive };
enum class SaveStateMode { None, SaveState };

enum class Blend { Zero, One, SourceColor, InverseSourceColor, SourceAlpha, InverseSourceAlpha, DestinationAlpha,
                   InverseDestinationAlpha, DestinationColor, InverseDestinationColor, SourceAlphaSaturation,
                   BlendFactor, InverseBlendFactor };
enum class BlendFunction { Add, Subtract, ReverseSubtract, Max, Min };
enum class CompareFunction { Always, Never, Less, LessEqual, Equal, GreaterEqual, Greater, NotEqual };
enum class CullMode { None, CullClockwiseFace, CullCounterClockwiseFace };
enum class FillMode { Solid, WireFrame, Point };

// GraphicsDevice.RenderState of XNA 3.1. Defaults are the 3.1 defaults. Plain value type: copy it to save, assign to restore.
struct RenderState31 {
    bool AlphaBlendEnable = false;
    Blend SourceBlend = Blend::One;
    Blend DestinationBlend = Blend::Zero;
    BlendFunction BlendFunc = BlendFunction::Add;
    bool AlphaTestEnable = false;           // stored only (deviation)
    CompareFunction AlphaFunction = CompareFunction::Always;
    int ReferenceAlpha = 0;
    bool DepthBufferEnable = true;          // stored only
    bool DepthBufferWriteEnable = true;     // stored only
    CompareFunction DepthBufferFunction = CompareFunction::LessEqual;
    CullMode Cull = CullMode::CullCounterClockwiseFace;  // 3.1 default
    FillMode Fill = FillMode::Solid;
    bool ScissorTestEnable = false;         // mirrored to GraphicsDevice (reaches the backend)

    // None when blending is off; Additive for SrcAlpha/One; Alpha for everything else enabled (see deviations).
    BlendMode ToBlendMode() const;
    void SetSpriteBlend(SpriteBlendMode m);
};

// The one device-wide instance. Setting ScissorTestEnable here goes through ApplyScissor(); call it after changing that field.
RenderState31& RenderState();
// Pushes RenderState().ScissorTestEnable to GraphicsDevice (the only RenderState31 field the backend sees).
void ApplyRenderState();
// GraphicsDevice.RenderState.ScissorTestEnable = on, in one call.
void SetScissorTest(bool on);

class EffectPass31 {
public:
    // Begin: flushes pending draws and makes this pass's effect the one SpriteBatch31 uses. End: flushes and clears it.
    void Begin();
    void End();
    bool IsBegun() const { return begun_; }
    Effect* GetEffect() const { return fx_; }
private:
    friend class Effect31;
    Effect* fx_ = nullptr;
    bool begun_ = false;
};

// Effect.Begin()/End() with CurrentTechnique.Passes[0]. fx is borrowed.
class Effect31 {
public:
    explicit Effect31(Effect* fx) { pass_.fx_ = fx; }
    int Begin();   // returns the pass count (1)
    void End();
    int PassCount() const { return 1; }
    EffectPass31& Pass(int i = 0) { (void)i; return pass_; }
    // The effect of the pass currently between Begin and End; nullptr outside.
    static Effect* Current();
private:
    EffectPass31 pass_;
    bool begun_ = false;
};

class SpriteBatch31 {
public:
    // XNA 3.1 SpriteBatch.Begin(blendMode, sortMode, stateMode). transform is the 3.1 overload's Matrix (borrowed until End).
    void Begin(SpriteBlendMode blend = SpriteBlendMode::AlphaBlend, SpriteSortMode sort = SpriteSortMode::Deferred,
               SaveStateMode save = SaveStateMode::None, const Matrix* transform = nullptr);
    void End();
    SpriteBatch& Batch() { return sb_; }  // Draw / DrawString go through the core batch
    BlendMode LastBlend() const { return blend_; }
private:
    SpriteBatch sb_;
    SaveStateMode save_ = SaveStateMode::None;
    BlendMode blend_ = BlendMode::Alpha;
    RenderState31 saved_;
    bool begun_ = false;
};

}  // namespace xna31
}  // namespace xna
