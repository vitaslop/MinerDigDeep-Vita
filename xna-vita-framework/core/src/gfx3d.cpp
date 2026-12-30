// FW: core (FW-H4-CORE-GFX3D, new code). See <xna/gfx3d.h>. Constant formulas: XNA 4.0 stock effects (EffectHelpers.cs, BasicEffect.fx).
#include <xna/gfx3d.h>
#include <cstring>

namespace xna {

// ---- declarations
static int FormatBytes(VertexElementFormat f) {
    switch (f) {
        case VertexElementFormat::Single: return 4;
        case VertexElementFormat::Vector2: return 8;
        case VertexElementFormat::Vector3: return 12;
        case VertexElementFormat::Vector4: return 16;
        case VertexElementFormat::Color: return 4;
    }
    return 0;
}

VertexDeclaration::VertexDeclaration(const std::vector<VertexElement>& e) : elems_(e) {
    for (const VertexElement& x : elems_) {
        const int end = x.Offset + FormatBytes(x.Format);
        if (end > stride_) stride_ = end;
    }
    Build();
}
VertexDeclaration::VertexDeclaration(int stride, const std::vector<VertexElement>& e) : stride_(stride), elems_(e) { Build(); }

void VertexDeclaration::Build() {
    for (const VertexElement& x : elems_) {
        if (x.UsageIndex != 0 || x.Offset < 0 || x.Offset + FormatBytes(x.Format) > stride_) continue;
        VertexAttrib3D a;
        switch (x.Usage) {
            case VertexElementUsage::Position: a.slot = Slot3DPosition; break;
            case VertexElementUsage::TextureCoordinate: a.slot = Slot3DTexCoord; break;
            case VertexElementUsage::Color: a.slot = Slot3DColor; break;
            case VertexElementUsage::Normal: a.slot = Slot3DNormal; break;
            default: continue;
        }
        if (slots_ & (1u << a.slot)) continue;
        a.color = x.Format == VertexElementFormat::Color;
        a.components = (uint8_t)(a.color ? 4 : FormatBytes(x.Format) / 4);
        a.offset = (uint16_t)x.Offset;
        slots_ |= 1u << a.slot;
        attribs_.push_back(a);
    }
}

typedef VertexElementFormat VF;
typedef VertexElementUsage VU;
const VertexDeclaration& VertexPositionColor::Declaration() {
    static const VertexDeclaration d({{0, VF::Vector3, VU::Position, 0}, {12, VF::Color, VU::Color, 0}});
    return d;
}
const VertexDeclaration& VertexPositionTexture::Declaration() {
    static const VertexDeclaration d({{0, VF::Vector3, VU::Position, 0}, {12, VF::Vector2, VU::TextureCoordinate, 0}});
    return d;
}
const VertexDeclaration& VertexPositionColorTexture::Declaration() {
    static const VertexDeclaration d({{0, VF::Vector3, VU::Position, 0}, {12, VF::Color, VU::Color, 0}, {16, VF::Vector2, VU::TextureCoordinate, 0}});
    return d;
}
const VertexDeclaration& VertexPositionNormalTexture::Declaration() {
    static const VertexDeclaration d({{0, VF::Vector3, VU::Position, 0}, {12, VF::Vector3, VU::Normal, 0}, {24, VF::Vector2, VU::TextureCoordinate, 0}});
    return d;
}
static_assert(sizeof(VertexPositionColor) == 16 && sizeof(VertexPositionTexture) == 20 && sizeof(VertexPositionColorTexture) == 24 &&
              sizeof(VertexPositionNormalTexture) == 32, "XNA vertex layouts");

// ---- buffers
VertexBuffer::VertexBuffer(const VertexDeclaration& decl, int vertexCount) : decl_(decl), count_(vertexCount > 0 ? vertexCount : 0), handle_(0) {
    const size_t bytes = (size_t)count_ * (size_t)decl_.VertexStride();
    if (bytes) handle_ = GetBackend()->CreateBuffer3D(false, bytes);
}
VertexBuffer::~VertexBuffer() {
    if (GraphicsDevice3D::vb_ == this) GraphicsDevice3D::vb_ = nullptr;
    if (handle_) GetBackend()->DestroyBuffer3D(handle_);
}
bool VertexBuffer::SetData(const void* v, int n, int start) {
    if (!handle_ || !v || n <= 0 || start < 0 || start > count_ - n) return false;
    const size_t st = (size_t)decl_.VertexStride();
    return GetBackend()->UpdateBuffer3D(handle_, (size_t)start * st, v, (size_t)n * st);
}

IndexBuffer::IndexBuffer(int indexCount) : count_(indexCount > 0 ? indexCount : 0), handle_(0) {
    if (count_) handle_ = GetBackend()->CreateBuffer3D(true, (size_t)count_ * 2);
}
IndexBuffer::~IndexBuffer() {
    if (GraphicsDevice3D::ib_ == this) GraphicsDevice3D::ib_ = nullptr;
    if (handle_) GetBackend()->DestroyBuffer3D(handle_);
}
bool IndexBuffer::SetData(const uint16_t* v, int n, int start) {
    if (!handle_ || !v || n <= 0 || start < 0 || start > count_ - n) return false;
    return GetBackend()->UpdateBuffer3D(handle_, (size_t)start * 2, v, (size_t)n * 2);
}

// ---- BasicEffect
void BasicEffect::EnableDefaultLighting() {
    LightingEnabled = true;
    AmbientLightColor = Vector3(0.05333332f, 0.09882354f, 0.1819608f);
    DirectionalLight0.Enabled = DirectionalLight1.Enabled = DirectionalLight2.Enabled = true;
    DirectionalLight0.Direction = Vector3(-0.5265408f, -0.5735765f, -0.6275069f);
    DirectionalLight0.DiffuseColor = DirectionalLight0.SpecularColor = Vector3(1.0f, 0.9607844f, 0.8078432f);
    DirectionalLight1.Direction = Vector3(0.7198464f, 0.3420201f, 0.6040227f);
    DirectionalLight1.DiffuseColor = Vector3(0.9647059f, 0.7607844f, 0.4078432f);
    DirectionalLight1.SpecularColor = Vector3(0, 0, 0);
    DirectionalLight2.Direction = Vector3(0.4545195f, -0.7660444f, 0.4545195f);
    DirectionalLight2.DiffuseColor = DirectionalLight2.SpecularColor = Vector3(0.3231373f, 0.3607844f, 0.3937255f);
}

static void Put(float* d, const Vector3& v) { d[0] = v.X; d[1] = v.Y; d[2] = v.Z; }

BasicParams3D BasicEffect::Params() const {
    BasicParams3D p;
    p.lighting = LightingEnabled; p.vertexColor = VertexColorEnabled; p.textured = TextureEnabled;
    p.texture = TextureEnabled ? tex_ : 0;
    p.flipV = target_ && GetBackend()->RenderTargetFlipsV();
    const Matrix wv = World * View, wvp = wv * Projection;
    std::memcpy(p.world, World.m, sizeof p.world);
    std::memcpy(p.worldViewProj, wvp.m, sizeof p.worldViewProj);
    if (LightingEnabled) {
        const Matrix n = Matrix::Transpose(Matrix::Invert(World));
        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) p.normal[r * 4 + c] = n.m[r * 4 + c];
        Put(p.eye, Matrix::Invert(View).Translation());
        Put(p.diffuse, DiffuseColor * Alpha);
        Put(p.emissive, (EmissiveColor + AmbientLightColor * DiffuseColor) * Alpha);
        Put(p.specular, SpecularColor);
        p.specular[3] = SpecularPower;
        const DirectionalLight* l[3] = {&DirectionalLight0, &DirectionalLight1, &DirectionalLight2};
        for (int i = 0; i < 3; i++) {
            Put(p.lightDir + i * 4, l[i]->Direction);
            if (!l[i]->Enabled) continue;  // a disabled light is black
            Put(p.lightDiffuse + i * 4, l[i]->DiffuseColor);
            Put(p.lightSpecular + i * 4, l[i]->SpecularColor);
        }
    } else {
        Put(p.diffuse, (DiffuseColor + EmissiveColor) * Alpha);
    }
    p.diffuse[3] = Alpha;
    if (FogEnabled) {  // fog amount = saturate(dot(position, fogVector))
        Put(p.fogColor, FogColor);
        if (FogStart == FogEnd) p.fogVector[3] = 1.0f;
        else {
            const float s = 1.0f / (FogStart - FogEnd);
            p.fogVector[0] = wv.M13 * s; p.fogVector[1] = wv.M23 * s; p.fogVector[2] = wv.M33 * s; p.fogVector[3] = (wv.M43 + FogStart) * s;
        }
    }
    return p;
}

void BasicEffect::Apply() const {
    GraphicsDevice3D::effect_ = Params();
    GraphicsDevice3D::applied_ = true;
}

// ---- device
const VertexBuffer* GraphicsDevice3D::vb_ = nullptr;
const IndexBuffer* GraphicsDevice3D::ib_ = nullptr;
BlendState GraphicsDevice3D::blend_;
DepthStencilState GraphicsDevice3D::depth_;
RasterizerState GraphicsDevice3D::raster_;
SamplerState GraphicsDevice3D::sampler_;
BasicParams3D GraphicsDevice3D::effect_;
bool GraphicsDevice3D::applied_ = false;

void GraphicsDevice3D::Reset() {
    vb_ = nullptr; ib_ = nullptr; applied_ = false;
    blend_ = BlendState(); depth_ = DepthStencilState(); raster_ = RasterizerState(); sampler_ = SamplerState(); effect_ = BasicParams3D();
}

void GraphicsDevice3D::Clear(ClearOptions what, Color c, float depth, int stencil) {
    (void)stencil;
    FlushDraws();
    if ((int)what & (int)ClearOptions::Target) GraphicsDevice::Clear(c);
    if ((int)what & (int)ClearOptions::DepthBuffer) GetBackend()->ClearDepth(GraphicsDevice::CurrentTargetHandle(), depth);
}

int GraphicsDevice3D::ElementCount(PrimitiveType t, int n) {
    if (n <= 0 || n > 0x20000000) return 0;
    switch (t) {
        case PrimitiveType::TriangleList: return n * 3;
        case PrimitiveType::TriangleStrip: return n + 2;
        case PrimitiveType::LineList: return n * 2;
        case PrimitiveType::LineStrip: return n + 1;
    }
    return 0;
}

bool GraphicsDevice3D::Submit(Draw3D& d, PrimitiveType type, const VertexDeclaration& decl) {
    if (!applied_) return false;
    unsigned need = 1u << Slot3DPosition;
    if (effect_.lighting) need |= 1u << Slot3DNormal;
    if (effect_.vertexColor) need |= 1u << Slot3DColor;
    if (effect_.textured) need |= 1u << Slot3DTexCoord;
    if ((decl.Slots() & need) != need) return false;
    d.primitive = (uint8_t)type;
    d.target = GraphicsDevice::CurrentTargetHandle();
    d.stride = decl.VertexStride();
    d.attribs = decl.Attribs().data();
    d.attribCount = (int)decl.Attribs().size();
    d.basic = &effect_;
    State3D& s = d.state;
    s.srcColor = (uint8_t)blend_.ColorSourceBlend; s.dstColor = (uint8_t)blend_.ColorDestinationBlend;
    s.srcAlpha = (uint8_t)blend_.AlphaSourceBlend; s.dstAlpha = (uint8_t)blend_.AlphaDestinationBlend;
    s.funcColor = (uint8_t)blend_.ColorBlendFunction; s.funcAlpha = (uint8_t)blend_.AlphaBlendFunction;
    s.colorWrite = blend_.ColorWriteChannels;
    s.depthTest = depth_.DepthBufferEnable;
    s.depthWrite = depth_.DepthBufferEnable && depth_.DepthBufferWriteEnable;  // D3D: no depth write with the depth buffer off
    s.depthFunc = (uint8_t)depth_.DepthBufferFunction;
    s.cull = (uint8_t)raster_.CullMode;
    s.wrapU = sampler_.AddressU == TextureAddressMode::Wrap; s.wrapV = sampler_.AddressV == TextureAddressMode::Wrap;
    FlushDraws();  // sprites queued before this draw go first
    return GetBackend()->DrawPrimitives3D(d);
}

bool GraphicsDevice3D::DrawPrimitives(PrimitiveType type, int startVertex, int primitiveCount) {
    const int n = ElementCount(type, primitiveCount);
    if (!vb_ || !vb_->Handle() || !n || startVertex < 0 || startVertex > vb_->VertexCount() - n) return false;
    Draw3D d;
    d.vertexBuffer = vb_->Handle(); d.baseVertex = startVertex; d.vertexCount = n;
    return Submit(d, type, vb_->Declaration());
}

bool GraphicsDevice3D::DrawIndexedPrimitives(PrimitiveType type, int baseVertex, int minVertexIndex, int numVertices, int startIndex, int primitiveCount) {
    const int n = ElementCount(type, primitiveCount);
    if (!vb_ || !vb_->Handle() || !ib_ || !ib_->Handle() || !n) return false;
    if (startIndex < 0 || startIndex > ib_->IndexCount() - n || baseVertex < 0 || minVertexIndex < 0 || numVertices <= 0) return false;
    if ((int64_t)baseVertex + minVertexIndex + numVertices > vb_->VertexCount()) return false;
    Draw3D d;
    d.vertexBuffer = vb_->Handle(); d.indexBuffer = ib_->Handle();
    d.baseVertex = baseVertex; d.vertexCount = minVertexIndex + numVertices; d.startIndex = startIndex; d.indexCount = n;
    return Submit(d, type, vb_->Declaration());
}

bool GraphicsDevice3D::DrawUserPrimitives(PrimitiveType type, const void* v, int vertexOffset, int primitiveCount, const VertexDeclaration& decl) {
    const int n = ElementCount(type, primitiveCount);
    if (!v || !n || vertexOffset < 0) return false;
    Draw3D d;
    d.userVertices = v; d.baseVertex = vertexOffset; d.vertexCount = n;
    return Submit(d, type, decl);
}

bool GraphicsDevice3D::DrawUserIndexedPrimitives(PrimitiveType type, const void* v, int vertexOffset, int numVertices,
                                                 const uint16_t* idx, int indexOffset, int primitiveCount, const VertexDeclaration& decl) {
    const int n = ElementCount(type, primitiveCount);
    if (!v || !idx || !n || vertexOffset < 0 || numVertices <= 0 || indexOffset < 0) return false;
    Draw3D d;
    d.userVertices = v; d.userIndices = idx;
    d.baseVertex = vertexOffset; d.vertexCount = numVertices; d.startIndex = indexOffset; d.indexCount = n;
    return Submit(d, type, decl);
}

void ApplyRenderState3D(const xna31::RenderState31& rs) {
    BlendState b;
    if (rs.AlphaBlendEnable) {
        b = BlendState::Make(rs.SourceBlend, rs.DestinationBlend);
        b.ColorBlendFunction = b.AlphaBlendFunction = rs.BlendFunc;
    }
    GraphicsDevice3D::SetBlendState(b);
    DepthStencilState d;
    d.DepthBufferEnable = rs.DepthBufferEnable; d.DepthBufferWriteEnable = rs.DepthBufferWriteEnable; d.DepthBufferFunction = rs.DepthBufferFunction;
    GraphicsDevice3D::SetDepthStencilState(d);
    GraphicsDevice3D::SetRasterizerState(RasterizerState::Make(rs.Cull));
}

}  // namespace xna
