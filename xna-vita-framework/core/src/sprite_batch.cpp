// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sprite_batch.cpp (copied; includes rewritten to <xna/...>).
#include "rot_cache.h"
#include <xna/sprite_batch.h>
#include <algorithm>
#include <cmath>
#include <xna/lit_sprite.h>
#include <xna/sprite_font.h>

namespace xna {

namespace {
bool g_merge = false;
bool g_has = false;
BatchInfo g_pend;
std::vector<Vertex> g_pendV;
bool g_prof = false;
SpriteBatchProfData g_profD = {0, 0, 0, 0, 0, 0};

void submit(const BatchInfo& bi, const Vertex* v, int quads) {
    if (!g_merge) { GetBackend()->DrawBatch(bi, v, quads); return; }
    if (g_has && (g_pend.texture != bi.texture || g_pend.blend != bi.blend || g_pend.effect != bi.effect ||
                  g_pend.target != bi.target))
        FlushDraws();
    if (!g_has) { g_pend = bi; g_has = true; }
    g_pendV.insert(g_pendV.end(), v, v + quads * 4);
}
}  // namespace

void SubmitQuads(const BatchInfo& info, const Vertex* quads, int quadCount) {
    if (quadCount > 0) submit(info, quads, quadCount);
}

void SetSpriteBatchProf(bool on) { g_prof = on; g_profD = SpriteBatchProfData{0, 0, 0, 0, 0, 0}; }
SpriteBatchProfData TakeSpriteBatchProf() { SpriteBatchProfData d = g_profD; g_profD = SpriteBatchProfData{0, 0, 0, 0, 0, 0}; return d; }

void SetBatchMerge(bool on) { FlushDraws(); g_merge = on; }
bool BatchMergeOn() { return g_merge; }

void FlushDraws() {
    if (!g_has) return;
    g_has = false;
    GetBackend()->DrawBatch(g_pend, &g_pendV[0], (int)(g_pendV.size() / 4));
    g_pendV.clear();
}

static uint32_t pack(Color c) { return (uint32_t)c.R | ((uint32_t)c.G << 8) | ((uint32_t)c.B << 16) | ((uint32_t)c.A << 24); }

void SpriteBatch::Begin(SpriteSortMode sort, BlendMode blend, const Matrix* transform, Effect* effect) {
    if (begun_) {
        // FW: FW-PASS-N17: XNA throws here; we End the open batch (as before) and say so once per SpriteBatch.
        if (!nestedLogged_) { nestedLogged_ = true; GetBackend()->LogLine("SpriteBatch.Begin while a batch is open: ended the open batch (logged once)"); }
        End();
    }
    begun_ = true;
    sort_ = sort;
    blend_ = blend;
    hasMatrix_ = transform != nullptr;
    if (transform) matrix_ = *transform;
    effect_ = effect;
    lights_ = nullptr;
    seq_ = 0;
    items_.clear();
}

void SpriteBatch::End() {
    if (!begun_) return;
    flush();
    begun_ = false;
    items_.clear();
}

void SpriteBatch::flush() {
    if (items_.empty()) return;
    // FW: sort an index array (4-byte moves, not 96-byte Items) and skip the sort when the items are already in order
    // (is_sorted under a strict weak order means stable_sort would change nothing). Same draw order as before.
    const size_t n = items_.size();
    const uint64_t t0 = g_prof ? GetBackend()->NowMicros() : 0;
    uint64_t copyUs = 0, submitUs = 0, runs = 0;
    bool sorted = true;
    auto order = [&](auto less) {
        if (std::is_sorted(items_.begin(), items_.end(), less)) return;
        idx_.resize(n);
        for (size_t k = 0; k < n; k++) idx_[k] = (uint32_t)k;
        std::stable_sort(idx_.begin(), idx_.end(), [&](uint32_t a, uint32_t b) { return less(items_[a], items_[b]); });
        sorted = false;
    };
    switch (sort_) {
    case SpriteSortMode::Texture:
        order([](const Item& a, const Item& b) { return a.texId < b.texId; });
        break;
    case SpriteSortMode::BackToFront:  // larger depth is farther: drawn first
        order([](const Item& a, const Item& b) { return a.depth > b.depth; });
        break;
    case SpriteSortMode::FrontToBack:
        order([](const Item& a, const Item& b) { return a.depth < b.depth; });
        break;
    default: break;
    }
    auto at = [&](size_t k) -> const Item& { return sorted ? items_[k] : items_[idx_[k]]; };
    BatchInfo bi;
    bi.blend = blend_;
    bi.effect = effect_;
    bi.target = GraphicsDevice::CurrentTargetHandle();
    const uint64_t t1 = g_prof ? GetBackend()->NowMicros() : 0;
    size_t i = 0;
    while (i < n) {
        size_t j = i;
        const uint64_t c0 = g_prof ? GetBackend()->NowMicros() : 0;
        run_.clear();
        const auto th = at(i).texHandle;
        while (j < n && at(j).texHandle == th) {
            run_.insert(run_.end(), at(j).v, at(j).v + 4);
            j++;
        }
        bi.texture = th;
        const uint64_t c1 = g_prof ? GetBackend()->NowMicros() : 0;
        if (!lights_) submit(bi, &run_[0], (int)(j - i));
        else {  // FW: FW-LIT-SPRITE-SHADER: the lit cells instead, at most 4096 quads a draw (16-bit indices)
            lit_.clear();
            LightQuads(*lights_, &run_[0], (int)(j - i), &lit_);
            const size_t cells = lit_.size() / 4;
            for (size_t k = 0; k < cells; k += 4096) submit(bi, &lit_[k * 4], (int)std::min(cells - k, (size_t)4096));
        }
        if (g_prof) { copyUs += c1 - c0; submitUs += GetBackend()->NowMicros() - c1; runs++; }
        i = j;
    }
    if (g_prof) { g_profD.sortUs += t1 - t0; g_profD.copyUs += copyUs; g_profD.submitUs += submitUs; g_profD.flushes++; g_profD.runs += (uint32_t)runs; g_profD.quads += (uint32_t)n; }
    items_.clear();
}

void SpriteBatch::quad(const Texture2D* tex, float dx, float dy, float kx, float ky, const Rectangle& src, Color c, float rot,
                       float ox, float oy, SpriteEffects fx, float depth) {
    if (!begun_ || !tex || tex->Width() <= 0 || tex->Height() <= 0) return;
    Item it;
    it.texHandle = tex->Handle();
    it.texId = tex->Id();
    it.depth = depth;
    it.seq = seq_++;
    verts(tex, dx, dy, kx, ky, src, c, rot, ox, oy, fx, it.v);
    items_.push_back(it);
    if (sort_ == SpriteSortMode::Immediate) flush();
}

bool SpriteBatch::QuadFor(const Texture2D* tex, Rectangle dest, Color c, Vertex out[4]) const {
    if (!tex || tex->Width() <= 0 || tex->Height() <= 0) return false;
    Rectangle r = tex->Bounds();
    float kx = (float)dest.Width / (float)r.Width, ky = (float)dest.Height / (float)r.Height;
    verts(tex, (float)dest.X, (float)dest.Y, kx, ky, r, c, 0.0f, 0.0f, 0.0f, SpriteEffects_None, out);
    return true;
}

void SpriteBatch::DrawVertices(const Texture2D* tex, const Vertex v[4], float depth) {
    if (!begun_ || !tex) return;
    Item it;
    it.texHandle = tex->Handle();
    it.texId = tex->Id();
    it.depth = depth;
    it.seq = seq_++;
    for (int k = 0; k < 4; k++) it.v[k] = v[k];
    items_.push_back(it);
    if (sort_ == SpriteSortMode::Immediate) flush();
}

void SpriteBatch::verts(const Texture2D* tex, float dx, float dy, float kx, float ky, const Rectangle& src, Color c,
                        float rot, float ox, float oy, SpriteEffects fx, Vertex out[4]) const {
    static thread_local RotCache rc; rc.set(rot);   // FW: N15: glyphs and sprites of one angle share cos/sin
    const float cs = rc.cs, sn = rc.sn;
    float sw = (float)src.Width, sh = (float)src.Height;
    float invW = 1.0f / (float)tex->Width(), invH = 1.0f / (float)tex->Height();
    uint32_t col = pack(c);
    for (int k = 0; k < 4; k++) {
        float cx = (k == 1 || k == 2) ? 1.0f : 0.0f;
        float cy = (k >= 2) ? 1.0f : 0.0f;
        float lx = (cx * sw - ox) * kx, ly = (cy * sh - oy) * ky;
        float px = dx + lx * cs - ly * sn, py = dy + lx * sn + ly * cs;
        if (hasMatrix_) { Vector2 t = matrix_.Transform(px, py); px = t.X; py = t.Y; }
        float uc = (fx & SpriteEffects_FlipHorizontally) ? 1.0f - cx : cx;
        float vc = (fx & SpriteEffects_FlipVertically) ? 1.0f - cy : cy;
        out[k].x = px; out[k].y = py;
        out[k].u = ((float)src.X + uc * sw) * invW;
        out[k].v = ((float)src.Y + vc * sh) * invH;
        out[k].rgba = col;
    }
}

void SpriteBatch::Draw(const Texture2D* tex, Vector2 pos, Color c) {
    if (!tex) return;
    quad(tex, pos.X, pos.Y, 1, 1, tex->Bounds(), c, 0, 0, 0, SpriteEffects_None, 0);
}

void SpriteBatch::Draw(const Texture2D* tex, Vector2 pos, const Rectangle* src, Color c, float rot, Vector2 origin, float scale,
                       SpriteEffects fx, float depth) {
    Draw(tex, pos, src, c, rot, origin, Vector2(scale, scale), fx, depth);
}

void SpriteBatch::Draw(const Texture2D* tex, Vector2 pos, const Rectangle* src, Color c, float rot, Vector2 origin, Vector2 scale,
                       SpriteEffects fx, float depth) {
    if (!tex) return;
    Rectangle r = src ? *src : tex->Bounds();
    quad(tex, pos.X, pos.Y, scale.X, scale.Y, r, c, rot, origin.X, origin.Y, fx, depth);
}

void SpriteBatch::Draw(const Texture2D* tex, Rectangle dest, Color c) { Draw(tex, dest, nullptr, c); }

void SpriteBatch::Draw(const Texture2D* tex, Rectangle dest, const Rectangle* src, Color c, float rot, Vector2 origin,
                       SpriteEffects fx, float depth) {
    if (!tex) return;
    Rectangle r = src ? *src : tex->Bounds();
    if (r.Width <= 0 || r.Height <= 0) return;
    float kx = (float)dest.Width / (float)r.Width, ky = (float)dest.Height / (float)r.Height;
    // The dest-rect form puts the origin point at dest.X/Y; origin is in source pixels (XNA).
    quad(tex, (float)dest.X, (float)dest.Y, kx, ky, r, c, rot, origin.X, origin.Y, fx, depth);
}

void SpriteBatch::DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c) {
    DrawString(font, text, pos, c, 0, Vector2(), Vector2(1, 1), SpriteEffects_None, 0);
}

void SpriteBatch::DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c, float rot, Vector2 origin,
                             float scale, SpriteEffects fx, float depth) {
    DrawString(font, text, pos, c, rot, origin, Vector2(scale, scale), fx, depth);
}

void SpriteBatch::DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c, float rot, Vector2 origin,
                             Vector2 scale, SpriteEffects fx, float depth) {
    if (!font || !begun_) return;
    float cs = 1.0f, sn = 0.0f;  // FW: N15: once per string, not per glyph (same values)
    if (rot != 0.0f) { cs = (float)std::cos((double)rot); sn = (float)std::sin((double)rot); }
    font->LayoutT(text, [&](const Rectangle& rect, Vector2 off) {
        // Glyph top-left in text space relative to the string origin, then scaled / rotated about `pos`.
        Vector2 local((off.X - origin.X) * scale.X, (off.Y - origin.Y) * scale.Y);
        Vector2 p(pos.X + local.X * cs - local.Y * sn, pos.Y + local.X * sn + local.Y * cs);
        quad(font->Page(), p.X, p.Y, scale.X, scale.Y, rect, c, rot, 0, 0, fx, depth);
    });
}

}  // namespace xna
