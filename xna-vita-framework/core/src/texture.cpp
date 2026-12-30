// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/texture.cpp (copied; includes rewritten to <xna/...>).
#include <xna/texture.h>
#include <xna/loadtimer.h>  // FW: perf
#include <cstring>  // FW: tex-upload-budget (N16)
#include <deque>  // FW: tex-upload-budget (N16: front pops are O(1))
#include <vector>  // FW: tex-upload-budget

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
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    load::Textures(1);
    handle_ = GetBackend()->CreateTexture(w, h, rgba);
    assignId();
}

Texture2D::Texture2D(int w, int h, const uint8_t* rgba, bool opaque) : opaque_(opaque), w_(w), h_(h) {  // declaration order (-Wreorder)
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    load::Textures(1);
    handle_ = GetBackend()->CreateTexture(w, h, rgba);
    assignId();
}

// FW: WEAR-ALLOC. Same as the nullptr constructor except the backend call (opaque_, then handle, then assignId: same order).
Texture2D::Texture2D(int w, int h, UninitTag) : w_(w), h_(h) {
    opaque_ = headlessOpaque && GetBackend()->IsHeadless();
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    load::Textures(1);
    handle_ = GetBackend()->CreateTextureUninit(w, h);
    assignId();
}

// FW: tex-upload-budget
struct Texture2D::Deferred {  // FW: tex-upload-budget
    std::vector<uint8_t> px;  // FW: tex-upload-budget
    int nextRow = 0;  // FW: tex-upload-budget
    int fmt = 0, level = 0, levels = 0;  // FW: TEX-BUDGET-DXT (fmt 0 = RGBA rows)
    size_t offset = 0;
};
static float g_uploadBudgetMs = 0;  // FW: tex-upload-budget
static std::deque<Texture2D*> g_pendingUploads;  // FW: tex-upload-budget
static const int kUploadBandRows = 32;  // FW: tex-upload-budget
static int g_uploadBandKB = 0;  // FW: tex-upload-budget (0 = rows only; >0 also caps bytes per band)
void Texture2D::SetUploadBandKB(int kb) { g_uploadBandKB = kb > 0 ? kb : 0; }  // FW: tex-upload-budget
int Texture2D::UploadBandKB() { return g_uploadBandKB; }  // FW: tex-upload-budget

void Texture2D::SetUploadBudgetMs(float ms) { g_uploadBudgetMs = ms > 0 ? ms : 0; }  // FW: tex-upload-budget
float Texture2D::UploadBudgetMs() { return g_uploadBudgetMs; }  // FW: tex-upload-budget
int Texture2D::PendingUploadCount() { return (int)g_pendingUploads.size(); }  // FW: tex-upload-budget

Texture2D* Texture2D::CreateDeferred(int w, int h, const uint8_t* rgba, bool opaque) {  // FW: tex-upload-budget
    if (g_uploadBudgetMs <= 0 || !rgba || w <= 0 || h <= 0) return new Texture2D(w, h, rgba, opaque);  // FW: tex-upload-budget
    Texture2D* t = new Texture2D(w, h, UninitTag());  // FW: tex-upload-budget
    t->opaque_ = opaque;  // FW: tex-upload-budget
    t->def_ = new Deferred();  // FW: tex-upload-budget
    t->def_->px.assign(rgba, rgba + (size_t)w * h * 4);  // FW: tex-upload-budget
    g_pendingUploads.push_back(t);  // FW: tex-upload-budget
    return t;  // FW: tex-upload-budget
}

// FW: TEX-BUDGET-DXT
static size_t dxtLevelBytes(int w, int h, int fmt, int level, int* lw, int* lh) {
    *lw = (w >> level) > 0 ? (w >> level) : 1; *lh = (h >> level) > 0 ? (h >> level) : 1;
    return (size_t)((*lw + 3) / 4) * (size_t)((*lh + 3) / 4) * (fmt == 1 ? 8 : 16);
}

Texture2D* Texture2D::CreateDeferredCompressed(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips) {
    if (g_uploadBudgetMs > 0 && data && (fmt == 1 || fmt == 5) && w > 0 && h > 0 && mips > 0) {
        LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
        int levels = mips, lw, lh;
        const uint32_t handle = GetBackend()->BeginCompressedTexture(w, h, fmt, &levels);
        if (handle) {
            size_t need = 0;
            for (int l = 0; l < levels; l++) need += dxtLevelBytes(w, h, fmt, l, &lw, &lh);
            if (levels > 0 && need <= bytes) {
                Texture2D* t = new Texture2D();
                t->w_ = w; t->h_ = h; t->handle_ = handle;
                t->assignId();
                load::Textures(1);
                t->def_ = new Deferred();
                t->def_->px.assign(data, data + need);
                t->def_->fmt = fmt; t->def_->levels = levels;
                g_pendingUploads.push_back(t);
                return t;
            }
            GetBackend()->DestroyTexture(handle);  // truncated file: the constructor below reports it
        }
    }
    return new Texture2D(w, h, fmt, data, bytes, mips);
}

void Texture2D::uploadLevel() {
    Deferred* d = def_;
    int lw, lh;
    const size_t n = dxtLevelBytes(w_, h_, d->fmt, d->level, &lw, &lh);
    FlushDraws();  // a merged batch may still sample the old level
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    GetBackend()->UploadCompressedLevel(handle_, d->fmt, d->level, lw, lh, d->px.data() + d->offset, n);
    d->offset += n;
    if (++d->level >= d->levels) { delete d; def_ = nullptr; }
}

void Texture2D::PumpUploads() {  // FW: tex-upload-budget
    if (g_pendingUploads.empty()) return;  // FW: tex-upload-budget
    Backend* b = GetBackend();  // FW: tex-upload-budget
    const bool all = g_uploadBudgetMs <= 0;  // FW: tex-upload-budget
    const uint64_t start = b->NowMicros();  // FW: tex-upload-budget
    const uint64_t limit = (uint64_t)(g_uploadBudgetMs * 1000.0f);  // FW: tex-upload-budget
    bool first = true;  // FW: tex-upload-budget
    while (!g_pendingUploads.empty()) {  // FW: tex-upload-budget
        if (!all && !first && b->NowMicros() - start >= limit) break;  // FW: tex-upload-budget
        first = false;  // FW: tex-upload-budget
        Texture2D* t = g_pendingUploads.front();  // FW: tex-upload-budget
        Deferred* d = t->def_;  // FW: tex-upload-budget
        if (d->fmt) {  // FW: TEX-BUDGET-DXT
            t->uploadLevel();
            if (!t->def_) g_pendingUploads.pop_front();
            continue;
        }
        int rows = t->h_ - d->nextRow;  // FW: tex-upload-budget
        if (!all && rows > kUploadBandRows) rows = kUploadBandRows;  // FW: tex-upload-budget
        if (!all && g_uploadBandKB > 0) { int cap = (int)((size_t)g_uploadBandKB * 1024 / ((size_t)t->w_ * 4)); if (cap < 1) cap = 1; if (rows > cap) rows = cap; }  // FW: tex-upload-budget
        t->SetData(Rectangle(0, d->nextRow, t->w_, rows), d->px.data() + (size_t)d->nextRow * t->w_ * 4);  // FW: tex-upload-budget
        d->nextRow += rows;  // FW: tex-upload-budget
        if (d->nextRow >= t->h_) {  // FW: tex-upload-budget
            delete d; t->def_ = nullptr;  // FW: tex-upload-budget
            g_pendingUploads.pop_front();  // FW: tex-upload-budget
        }
    }
}

Texture2D::~Texture2D() {
    if (def_) {  // FW: tex-upload-budget
        for (size_t i = 0; i < g_pendingUploads.size(); i++) if (g_pendingUploads[i] == this) { g_pendingUploads.erase(g_pendingUploads.begin() + i); break; }  // FW: tex-upload-budget
        delete def_; def_ = nullptr;  // FW: tex-upload-budget
    }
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
    if (def_ && def_->fmt) {  // FW: TEX-BUDGET-DXT: RGBA cannot be merged into queued blocks, so finish them first
        while (def_) uploadLevel();
        for (size_t i = 0; i < g_pendingUploads.size(); i++) if (g_pendingUploads[i] == this) { g_pendingUploads.erase(g_pendingUploads.begin() + (long)i); break; }
    }
    if (def_ && (rgba < def_->px.data() || rgba >= def_->px.data() + def_->px.size()))  // FW: N16: a game SetData on a queued texture
        for (int y = 0; y < r.Height; y++)                                                // lands in the queued copy too, so later bands keep it
            std::memcpy(&def_->px[((size_t)(r.Y + y) * w_ + r.X) * 4], rgba + (size_t)y * r.Width * 4, (size_t)r.Width * 4);
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    GetBackend()->UpdateTexture(handle_, r.X, r.Y, r.Width, r.Height, rgba);
    if (opaque_) for (size_t i = 3, n = (size_t)r.Width * r.Height * 4; i < n; i += 4) if (rgba[i] != 255) { opaque_ = false; break; }
}
}

namespace xna {
Texture2D::Texture2D(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips) : w_(w), h_(h) {
    opaque_ = false;  // DXT1 may carry 1-bit alpha; treat as translucent
    LoadStep step(xk::LoadTimer::kTexture);  // FW: perf
    load::Textures(1);
    handle_ = GetBackend()->CreateCompressedTexture(w, h, fmt, data, bytes, mips);
    assignId();
}
}
