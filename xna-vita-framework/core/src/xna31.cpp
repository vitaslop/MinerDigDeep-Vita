// FW: core compat (origin: Artoon request 146990ac). XNA 3.1 compatibility layer, see <xna/xna31.h> for deviations.
#include <xna/xna31.h>

namespace xna {
namespace xna31 {

static RenderState31 g_rs;
static Effect* g_currentFx = nullptr;

RenderState31& RenderState() { return g_rs; }

void ApplyRenderState() {
    if (GraphicsDevice::ScissorTestEnable() != g_rs.ScissorTestEnable) GraphicsDevice::SetScissorTestEnable(g_rs.ScissorTestEnable);
}

void SetScissorTest(bool on) {
    g_rs.ScissorTestEnable = on;
    ApplyRenderState();
}

BlendMode RenderState31::ToBlendMode() const {
    if (!AlphaBlendEnable) return BlendMode::None;
    if (SourceBlend == Blend::SourceAlpha && DestinationBlend == Blend::One) return BlendMode::Additive;
    return BlendMode::Alpha;
}

void RenderState31::SetSpriteBlend(SpriteBlendMode m) {
    switch (m) {
    case SpriteBlendMode::None:
        AlphaBlendEnable = false;
        break;
    case SpriteBlendMode::AlphaBlend:  // 3.1: non-premultiplied
        AlphaBlendEnable = true; SourceBlend = Blend::SourceAlpha; DestinationBlend = Blend::InverseSourceAlpha;
        BlendFunc = BlendFunction::Add;
        break;
    case SpriteBlendMode::Additive:
        AlphaBlendEnable = true; SourceBlend = Blend::SourceAlpha; DestinationBlend = Blend::One;
        BlendFunc = BlendFunction::Add;
        break;
    }
}

void EffectPass31::Begin() {
    FlushDraws();
    begun_ = true;
    g_currentFx = fx_;
}

void EffectPass31::End() {
    FlushDraws();
    begun_ = false;
    if (g_currentFx == fx_) g_currentFx = nullptr;
}

int Effect31::Begin() {
    FlushDraws();
    begun_ = true;
    return 1;
}

void Effect31::End() {
    if (pass_.begun_) pass_.End();
    begun_ = false;
}

Effect* Effect31::Current() { return g_currentFx; }

void SpriteBatch31::Begin(SpriteBlendMode blend, SpriteSortMode sort, SaveStateMode save, const Matrix* transform) {
    save_ = save;
    if (save == SaveStateMode::SaveState) saved_ = g_rs;
    g_rs.SetSpriteBlend(blend);
    g_rs.DepthBufferEnable = false;
    g_rs.DepthBufferWriteEnable = false;
    g_rs.Cull = CullMode::None;
    blend_ = g_rs.ToBlendMode();
    sb_.Begin(sort, blend_, transform, Effect31::Current());
    begun_ = true;
}

void SpriteBatch31::End() {
    if (!begun_) return;
    sb_.End();
    begun_ = false;
    if (save_ == SaveStateMode::SaveState) {
        g_rs = saved_;
        ApplyRenderState();
    }
}

}  // namespace xna31
}  // namespace xna
