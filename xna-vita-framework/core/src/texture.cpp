// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/texture.cpp (copied; includes rewritten to <xna/...>).
#include <xna/texture.h>

namespace xna {

static uint32_t g_nextTexId = 1;
RenderTarget2D* GraphicsDevice::current_ = nullptr;
bool GraphicsDevice::scissorOn_ = false;  // FW: FW-SCISSOR-RECT
Rectangle GraphicsDevice::scissorRect_;

void Texture2D::assignId() { id_ = g_nextTexId++; }

bool Texture2D::headlessOpaque = false;

Texture2D::Texture2D(int w, int h, const uint8_t* rgba) : w_(w), h_(h) {
    if (rgba) {
        opaque_ = w > 0 && h > 0;
        for (size_t i = 3, n = (size_t)w * h * 4; i < n && opaque_; i += 4) opaque_ = rgba[i] == 255;
    } else {
        opaque_ = headlessOpaque && GetBackend()->IsHeadless();
    }
    handle_ = GetBackend()->CreateTexture(w, h, rgba);
    assignId();
}

Texture2D::Texture2D(int w, int h, const uint8_t* rgba, bool opaque) : w_(w), h_(h), opaque_(opaque) {
    handle_ = GetBackend()->CreateTexture(w, h, rgba);
    assignId();
}

// FW: WEAR-ALLOC. Same as the nullptr constructor except the backend call (opaque_, then handle, then assignId: same order).
Texture2D::Texture2D(int w, int h, UninitTag) : w_(w), h_(h) {
    opaque_ = headlessOpaque && GetBackend()->IsHeadless();
    handle_ = GetBackend()->CreateTextureUninit(w, h);
    assignId();
}

Texture2D::~Texture2D() {
    FlushDraws();  // a merged batch may still use this handle
    if (owns_ && handle_) GetBackend()->DestroyTexture(handle_);
}

RenderTarget2D::RenderTarget2D(int w, int h, DepthFormat depth) {
    w_ = w; h_ = h;
    owns_ = false;  // the target owns its colour texture
    target_ = GetBackend()->CreateRenderTarget(w, h, &handle_);
    if (depth != DepthFormat::None && target_ && GetBackend()->AttachRenderTargetDepth(target_, depth)) depth_ = depth;
    assignId();
}

RenderTarget2D::~RenderTarget2D() {
    if (GraphicsDevice::GetRenderTarget() == this) GraphicsDevice::SetRenderTarget(nullptr);
    FlushDraws();
    if (target_) GetBackend()->DestroyRenderTarget(target_);
}

}  // namespace xna

namespace xna {
void Texture2D::SetData(const Rectangle& r, const uint8_t* rgba) {
    if (!rgba || r.Width <= 0 || r.Height <= 0 || r.X < 0 || r.Y < 0 || r.X + r.Width > w_ || r.Y + r.Height > h_) return;
    FlushDraws();  // a merged batch may still sample the old texels
    GetBackend()->UpdateTexture(handle_, r.X, r.Y, r.Width, r.Height, rgba);
    if (opaque_) for (size_t i = 3, n = (size_t)r.Width * r.Height * 4; i < n; i += 4) if (rgba[i] != 255) { opaque_ = false; break; }
}
}

namespace xna {
Texture2D::Texture2D(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips) : w_(w), h_(h) {
    opaque_ = false;  // DXT1 may carry 1-bit alpha; treat as translucent
    handle_ = GetBackend()->CreateCompressedTexture(w, h, fmt, data, bytes, mips);
    assignId();
}
}
