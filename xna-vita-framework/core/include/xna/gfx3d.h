// FW: core (FW-H4-CORE-GFX3D, new code). XNA 3D drawing for native ports: vertex declarations, VertexBuffer / IndexBuffer,
// Draw(Indexed)(User)Primitives, blend / depth / cull / sampler state and BasicEffect. Opt-in: only code that includes this header uses it;
// SpriteBatch and the 2D backend calls do not change.
// Names follow XNA 4.0; the enums that 3.1 and 4.0 share are the ones of <xna/xna31.h>, so ApplyRenderState3D() can send a 3.1 RenderState here.
// Deviations from XNA:
//   - The device is the static class GraphicsDevice3D (render target, scissor and back buffer size stay on GraphicsDevice).
//   - Where XNA throws (bad range, no effect applied, the declaration lacks an element the effect reads) a draw returns false and draws nothing.
//   - One vertex stream, 16-bit indices, BasicEffect only. No stencil, fill mode, depth bias, viewport, instancing or occlusion query.
//   - Vertex elements: Position0, Normal0, Color0, TextureCoordinate0 reach the shader; others are allowed in the declaration and skipped.
//   - BasicEffect lights per vertex always (XNA's default, PreferPerPixelLighting = false).
//   - SamplerState: only the U/V address mode (Wrap / Clamp); filtering stays the texture's own.
//   - State set here is not touched by SpriteBatch (XNA's SpriteBatch changes the device state; ports need no restore code).
#pragma once
#include <cstdint>
#include <vector>
#include <xna/texture.h>
#include <xna/xna31.h>
#include <xna/xna_math3d.h>

namespace xna {

using xna31::Blend;
using xna31::BlendFunction;
using xna31::CompareFunction;
using xna31::CullMode;

enum class PrimitiveType { TriangleList, TriangleStrip, LineList, LineStrip };
enum class VertexElementFormat { Single, Vector2, Vector3, Vector4, Color };
enum class VertexElementUsage { Position, Color, TextureCoordinate, Normal, Binormal, Tangent, BlendIndices, BlendWeight };
enum class TextureAddressMode { Wrap, Clamp };
enum class ClearOptions { Target = 1, DepthBuffer = 2, Stencil = 4 };
inline ClearOptions operator|(ClearOptions a, ClearOptions b) { return (ClearOptions)((int)a | (int)b); }

struct VertexElement {
    int Offset = 0;
    VertexElementFormat Format = VertexElementFormat::Vector3;
    VertexElementUsage Usage = VertexElementUsage::Position;
    int UsageIndex = 0;
};

class VertexDeclaration {
public:
    explicit VertexDeclaration(const std::vector<VertexElement>& e);          // stride = end of the last element, as XNA 4.0
    VertexDeclaration(int stride, const std::vector<VertexElement>& e);
    int VertexStride() const { return stride_; }
    const std::vector<VertexElement>& GetVertexElements() const { return elems_; }
    // Elements the shader can read, in backend form; slots() has bit VertexSlot3D set for each.
    const std::vector<VertexAttrib3D>& Attribs() const { return attribs_; }
    unsigned Slots() const { return slots_; }
private:
    void Build();
    int stride_ = 0;
    std::vector<VertexElement> elems_;
    std::vector<VertexAttrib3D> attribs_;
    unsigned slots_ = 0;
};

// XNA's built-in vertex types (same memory layout).
struct VertexPositionColor { Vector3 Position; xna::Color Color; static const VertexDeclaration& Declaration(); };
struct VertexPositionTexture { Vector3 Position; Vector2 TextureCoordinate; static const VertexDeclaration& Declaration(); };
struct VertexPositionColorTexture { Vector3 Position; xna::Color Color; Vector2 TextureCoordinate; static const VertexDeclaration& Declaration(); };
struct VertexPositionNormalTexture { Vector3 Position, Normal; Vector2 TextureCoordinate; static const VertexDeclaration& Declaration(); };

class VertexBuffer {
public:
    VertexBuffer(const VertexDeclaration& decl, int vertexCount);
    ~VertexBuffer();
    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;
    // vertexCount vertices from startVertex on; false = out of range or refused by the backend.
    bool SetData(const void* vertices, int vertexCount, int startVertex = 0);
    template <class T> bool SetData(const std::vector<T>& v) {
        return (int)sizeof(T) == decl_.VertexStride() && SetData(static_cast<const void*>(v.data()), (int)v.size());
    }
    int VertexCount() const { return count_; }
    const VertexDeclaration& Declaration() const { return decl_; }
    uint32_t Handle() const { return handle_; }  // 0 = the backend has no 3D buffers
private:
    VertexDeclaration decl_;
    int count_;
    uint32_t handle_;
};

class IndexBuffer {
public:
    explicit IndexBuffer(int indexCount);
    ~IndexBuffer();
    IndexBuffer(const IndexBuffer&) = delete;
    IndexBuffer& operator=(const IndexBuffer&) = delete;
    bool SetData(const uint16_t* indices, int indexCount, int startIndex = 0);
    bool SetData(const std::vector<uint16_t>& v) { return SetData(v.data(), (int)v.size()); }
    int IndexCount() const { return count_; }
    uint32_t Handle() const { return handle_; }
private:
    int count_;
    uint32_t handle_;
};

struct BlendState {
    Blend ColorSourceBlend = Blend::One, ColorDestinationBlend = Blend::Zero;
    Blend AlphaSourceBlend = Blend::One, AlphaDestinationBlend = Blend::Zero;
    BlendFunction ColorBlendFunction = BlendFunction::Add, AlphaBlendFunction = BlendFunction::Add;
    uint8_t ColorWriteChannels = 15;  // R 1, G 2, B 4, A 8
    static BlendState Opaque() { return BlendState(); }
    static BlendState AlphaBlend() { return Make(Blend::One, Blend::InverseSourceAlpha); }  // premultiplied
    static BlendState Additive() { return Make(Blend::SourceAlpha, Blend::One); }
    static BlendState NonPremultiplied() { return Make(Blend::SourceAlpha, Blend::InverseSourceAlpha); }
    static BlendState Make(Blend src, Blend dst) {
        BlendState b;
        b.ColorSourceBlend = b.AlphaSourceBlend = src; b.ColorDestinationBlend = b.AlphaDestinationBlend = dst;
        return b;
    }
};

struct DepthStencilState {
    bool DepthBufferEnable = true, DepthBufferWriteEnable = true;
    CompareFunction DepthBufferFunction = CompareFunction::LessEqual;
    static DepthStencilState Default() { return DepthStencilState(); }
    static DepthStencilState DepthRead() { DepthStencilState d; d.DepthBufferWriteEnable = false; return d; }
    static DepthStencilState None() { DepthStencilState d; d.DepthBufferEnable = d.DepthBufferWriteEnable = false; return d; }
};

struct RasterizerState {
    xna31::CullMode CullMode = xna31::CullMode::CullCounterClockwiseFace;
    static RasterizerState Make(xna31::CullMode c) { RasterizerState r; r.CullMode = c; return r; }
    static RasterizerState CullCounterClockwise() { return RasterizerState(); }
    static RasterizerState CullClockwise() { return Make(xna31::CullMode::CullClockwiseFace); }
    static RasterizerState CullNone() { return Make(xna31::CullMode::None); }
};

struct SamplerState {
    TextureAddressMode AddressU = TextureAddressMode::Wrap, AddressV = TextureAddressMode::Wrap;
    static SamplerState LinearWrap() { return SamplerState(); }
    static SamplerState LinearClamp() { SamplerState s; s.AddressU = s.AddressV = TextureAddressMode::Clamp; return s; }
};

struct DirectionalLight {
    bool Enabled = false;
    Vector3 Direction = Vector3(0, -1, 0), DiffuseColor = Vector3(1, 1, 1), SpecularColor = Vector3(0, 0, 0);
};

class BasicEffect {
public:
    Matrix World, View, Projection;
    Vector3 DiffuseColor = Vector3(1, 1, 1), EmissiveColor, SpecularColor = Vector3(1, 1, 1), AmbientLightColor, FogColor;
    float SpecularPower = 16.0f, Alpha = 1.0f, FogStart = 0.0f, FogEnd = 1.0f;
    bool LightingEnabled = false, VertexColorEnabled = false, TextureEnabled = false, FogEnabled = false;
    DirectionalLight DirectionalLight0, DirectionalLight1, DirectionalLight2;
    BasicEffect() { DirectionalLight0.Enabled = true; }
    void EnableDefaultLighting();
    // A render target needs the second overload: the Vita stores targets bottom-up and the effect corrects the V coordinate.
    void SetTexture(const Texture2D* t) { tex_ = t ? t->Handle() : 0; target_ = false; }
    void SetTexture(const RenderTarget2D* t) { tex_ = t ? t->Handle() : 0; target_ = t != nullptr; }
    void SetTexture(std::nullptr_t) { tex_ = 0; target_ = false; }
    // CurrentTechnique.Passes[0].Apply(): the values are copied, later changes need another Apply (as in XNA).
    void Apply() const;
    // The shader constants XNA's EffectHelpers would compute.
    BasicParams3D Params() const;
private:
    uint32_t tex_ = 0;
    bool target_ = false;
};

class GraphicsDevice3D {
public:
    static void SetVertexBuffer(const VertexBuffer* vb) { vb_ = vb; }  // borrowed; a destroyed buffer unsets itself
    static void SetIndices(const IndexBuffer* ib) { ib_ = ib; }
    static void SetBlendState(const BlendState& s) { blend_ = s; }
    static void SetDepthStencilState(const DepthStencilState& s) { depth_ = s; }
    static void SetRasterizerState(const RasterizerState& s) { raster_ = s; }
    static void SetSamplerState(const SamplerState& s) { sampler_ = s; }  // SamplerStates[0]
    static const BlendState& GetBlendState() { return blend_; }
    static const DepthStencilState& GetDepthStencilState() { return depth_; }
    static const RasterizerState& GetRasterizerState() { return raster_; }
    // XNA Clear(color) = target and depth (1). Stencil is ignored. Target alone also resets the depth of a RenderTarget2D that has one.
    static void Clear(Color c) { Clear(ClearOptions::Target | ClearOptions::DepthBuffer, c, 1.0f, 0); }
    static void Clear(ClearOptions what, Color c, float depth, int stencil);

    static bool DrawPrimitives(PrimitiveType type, int startVertex, int primitiveCount);
    static bool DrawIndexedPrimitives(PrimitiveType type, int baseVertex, int minVertexIndex, int numVertices, int startIndex, int primitiveCount);
    template <class T> static bool DrawUserPrimitives(PrimitiveType type, const T* v, int vertexOffset, int primitiveCount) {
        return DrawUserPrimitives(type, static_cast<const void*>(v), vertexOffset, primitiveCount, T::Declaration());
    }
    static bool DrawUserPrimitives(PrimitiveType type, const void* v, int vertexOffset, int primitiveCount, const VertexDeclaration& d);
    template <class T> static bool DrawUserIndexedPrimitives(PrimitiveType type, const T* v, int vertexOffset, int numVertices,
                                                             const uint16_t* idx, int indexOffset, int primitiveCount) {
        return DrawUserIndexedPrimitives(type, static_cast<const void*>(v), vertexOffset, numVertices, idx, indexOffset, primitiveCount, T::Declaration());
    }
    static bool DrawUserIndexedPrimitives(PrimitiveType type, const void* v, int vertexOffset, int numVertices,
                                          const uint16_t* idx, int indexOffset, int primitiveCount, const VertexDeclaration& d);
    // Vertices (or indices) a primitive count needs; 0 for a count below 1.
    static int ElementCount(PrimitiveType type, int primitiveCount);
    // Forgets buffers, effect and state (XNA defaults: Opaque, Default, CullCounterClockwise, LinearWrap).
    static void Reset();
private:
    friend class BasicEffect;
    friend class VertexBuffer;
    friend class IndexBuffer;
    static bool Submit(Draw3D& d, PrimitiveType type, const VertexDeclaration& decl);
    static const VertexBuffer* vb_;
    static const IndexBuffer* ib_;
    static BlendState blend_;
    static DepthStencilState depth_;
    static RasterizerState raster_;
    static SamplerState sampler_;
    static BasicParams3D effect_;
    static bool applied_;
};

// XNA 3.1: sends the blend, depth and cull fields of a RenderState31 (stored-only in <xna/xna31.h>) to GraphicsDevice3D, for the next 3D draws.
// Alpha test and fill mode still have no effect; ScissorTestEnable keeps going through xna31::ApplyRenderState().
void ApplyRenderState3D(const xna31::RenderState31& rs);

}  // namespace xna
