// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/texture.h (copied; includes rewritten to <xna/...>).
// Texture2D / RenderTarget2D / GraphicsDevice subset used by the 360 game.
#pragma once
#include <cstdint>
#include <xna/backend.h>

namespace xna {

class Texture2D {
public:
    Texture2D(int w, int h, const uint8_t* rgba = nullptr);
    // FW: BME2-TEXTURE-PRELOAD. Same, but the caller already scanned the alpha (Opaque() = all alpha 255): skips the per-pixel scan.
    Texture2D(int w, int h, const uint8_t* rgba, bool opaque);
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
    // FW: tex-upload-budget. Chunked upload spread over frames. Budget 0 (default) = off = old behaviour: CreateDeferred uploads at once.
    static void SetUploadBudgetMs(float ms);  // FW: tex-upload-budget
    static float UploadBudgetMs();  // FW: tex-upload-budget
    static void SetUploadBandKB(int kb);  // FW: tex-upload-budget. Max KB per band (0 = off, rows only); wide atlases use fewer rows.
    static int UploadBandKB();  // FW: tex-upload-budget
    // FW: tex-upload-budget. Uploads queued row bands within the budget (at least one band per call); budget 0 finishes everything queued.
    static void PumpUploads();  // FW: tex-upload-budget
    static int PendingUploadCount();  // FW: tex-upload-budget
    // FW: tex-upload-budget. Budget 0: same as Texture2D(w,h,rgba,opaque). Budget > 0: UninitTag texture, pixels copied and
    // uploaded by PumpUploads; texels not yet uploaded are undefined. Caller deletes it like any Texture2D.
    static Texture2D* CreateDeferred(int w, int h, const uint8_t* rgba, bool opaque);  // FW: tex-upload-budget
    // FW: TEX-BUDGET-DXT. DXT form of CreateDeferred, one mip level per step. Budget 0, a backend without BeginCompressedTexture or short data:
    // same as the DXT constructor (check Handle() != 0).
    static Texture2D* CreateDeferredCompressed(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips);
    bool UploadPending() const { return def_ != nullptr; }  // FW: tex-upload-budget
protected:
    struct Deferred;  // FW: tex-upload-budget
    Deferred* def_ = nullptr;  // FW: tex-upload-budget
    Texture2D() {}
    bool opaque_ = false;
    int w_ = 0, h_ = 0;
    uint32_t handle_ = 0, id_ = 0;
    bool owns_ = true;
    void assignId();
    void uploadLevel();  // FW: TEX-BUDGET-DXT: next queued mip level; frees def_ after the last one
};

class RenderTarget2D : public Texture2D {
public:
    // FW: FW-RT-DEPTH. XNA 4.0's preferredDepthFormat (no device / mipMap / SurfaceFormat parameters here).
    RenderTarget2D(int w, int h, DepthFormat depth = DepthFormat::None);
    ~RenderTarget2D() override;
    uint32_t TargetHandle() const { return target_; }
    bool IsValid() const { return target_ != 0; }  // FW: N12. false = the backend failed to make the target (draws would go to the back buffer)
    // XNA DepthStencilFormat: what the target really has (None if the backend could not attach one).
    DepthFormat DepthStencilFormat() const { return depth_; }
private:
    uint32_t target_ = 0;
    DepthFormat depth_ = DepthFormat::None;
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
    // FW: FW-SCISSOR-RECT. XNA RasterizerState.ScissorTestEnable / GraphicsDevice.ScissorRectangle. Off by default; opt-in.
    // Pending draws are flushed first so the old state applies to them.
    static void SetScissorTestEnable(bool on) { FlushDraws(); scissorOn_ = on; ApplyScissor(); }
    static bool ScissorTestEnable() { return scissorOn_; }
    static void SetScissorRectangle(const Rectangle& r) { FlushDraws(); scissorRect_ = r; ApplyScissor(); }
    static Rectangle ScissorRectangle() { return scissorRect_; }
private:
    static void ApplyScissor() { GetBackend()->SetScissor(scissorOn_, scissorRect_.X, scissorRect_.Y, scissorRect_.Width, scissorRect_.Height); }
    static bool scissorOn_;
    static Rectangle scissorRect_;
    static RenderTarget2D* current_;
};

}  // namespace xna
