// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/texture.h (copied; includes rewritten to <xna/...>).
// Texture2D / RenderTarget2D / GraphicsDevice subset used by the 360 game.
#pragma once
#include <cstdint>
#include <xna/backend.h>

namespace xna {

class Texture2D {
public:
    Texture2D(int w, int h, const uint8_t* rgba = nullptr);
    // FW: precompressed DXT (fmt 1 = DXT1, 5 = DXT5; bytes = all mips packed, largest first). Check Handle() != 0 (backend may not support it).
    Texture2D(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips);
    // FW: WEAR-ALLOC. No pixels and no zero fill (Backend::CreateTextureUninit): contents are undefined until SetData covers every texel.
    // Same Opaque()/Id() rules as Texture2D(w, h, nullptr).
    struct UninitTag {};
    Texture2D(int w, int h, UninitTag);
    virtual ~Texture2D();
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    int Width() const { return w_; }
    int Height() const { return h_; }
    Rectangle Bounds() const { return Rectangle(0, 0, w_, h_); }
    // XNA SetData: whole texture, or a sub-rectangle (RGBA8, tightly packed). Opaque() becomes false unless every alpha is 255.
    void SetData(const uint8_t* rgba) { SetData(Rectangle(0, 0, w_, h_), rgba); }
    void SetData(const Rectangle& r, const uint8_t* rgba);
    uint32_t Handle() const { return handle_; }
    uint32_t Id() const { return id_; }  // unique, creation order (SpriteSortMode.Texture sorts by it)
    // K23: every texel has alpha 255 (known from the pixels at creation; no pixels = headlessOpaque, a host-test knob).
    bool Opaque() const { return opaque_; }
    static bool headlessOpaque;
protected:
    Texture2D() {}
    bool opaque_ = false;
    int w_ = 0, h_ = 0;
    uint32_t handle_ = 0, id_ = 0;
    bool owns_ = true;
    void assignId();
};

class RenderTarget2D : public Texture2D {
public:
    RenderTarget2D(int w, int h);
    ~RenderTarget2D() override;
    uint32_t TargetHandle() const { return target_; }
private:
    uint32_t target_ = 0;
};

// GraphicsDevice subset: current render target, clear, back buffer size.
class GraphicsDevice {
public:
    static void SetRenderTarget(RenderTarget2D* rt) { FlushDraws(); current_ = rt; }  // nullptr = back buffer
    static RenderTarget2D* GetRenderTarget() { return current_; }
    static uint32_t CurrentTargetHandle() { return current_ ? current_->TargetHandle() : 0; }
    static void Clear(Color c) { FlushDraws(); GetBackend()->Clear(CurrentTargetHandle(), c); }
    static void ClearRect(Color c, const Rectangle& r) {  // K22 (port only)
        FlushDraws();
        GetBackend()->ClearRect(CurrentTargetHandle(), c, r.X, r.Y, r.Width, r.Height);
    }
    static int BackBufferWidth() { return GetBackend()->BackBufferWidth(); }
    static int BackBufferHeight() { return GetBackend()->BackBufferHeight(); }
private:
    static RenderTarget2D* current_;
};

}  // namespace xna
