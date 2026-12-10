// Host-side float reference of the three 360 effects (card K7), written from the Xenos microcode (xenos_dis.py) so tests
// and CPU code can check the .cg versions. No GL here. Constants are the shaders' own literals (c254/c255).
#pragma once
#include <math.h>
#include <algorithm>
#include <utility>
#include <vector>

namespace x360fx {

const int kLanterns = 10;

// lantern.fxo literals: c254 = (0, 0.01, 100, 1), c255.x = 0.4.
const float kRimEps = 0.01f, kRimScale = 100.0f, kPlacedCap = 0.4f;

// Light (= output alpha) at screen uv (0..1, top-left origin) as lantern.fxo computes it. size, dists in screen
// heights; positions in screen uv; aspect = width / height. Placed lanterns with dist <= 0 are skipped (setp_gt).
inline float lantern_light(float u, float v, float size, float aspect, const float playerPos[2],
                           const float pos[kLanterns][2], const float dist[kLanterns]) {
    float ua = u * aspect;  // r1.x
    float placed = 0.0f;    // r2.x
    for (int i = 0; i < kLanterns; i++) {
        if (!(dist[i] > 0.0f)) continue;
        float dy = pos[i][1] - v;
        float dx = pos[i][0] * aspect - ua;
        float len = sqrtf(fabsf(dx * dx + dy * dy + 0.0f));
        bool inside = dist[i] + kRimEps > len;  // sgt
        float f = fmaxf(-(len - dist[i]) * kRimScale + 1.0f, 0.0f) + placed;
        f = fminf(f, kPlacedCap);
        if (inside) placed = f;
    }
    float dy = playerPos[1] - v;
    float dx = playerPos[0] * aspect - ua;
    float len = sqrtf(fabsf(dx * dx + dy * dy + 0.0f));
    bool inside = size + kRimEps >= len;  // sge (the player uses >=, placed lanterns >)
    float f = fmaxf(-(len - size) * kRimScale + 1.0f, 0.0f) + placed;
    return inside ? f : placed;  // not clamped in the shader; the 8-bit target clamps to 1
}

// grass_sway.fxo: texture u is shifted by 0.14 * sin(time_ms * 0.0008 + v * 1.57075) * (1 - v); v unchanged.
// The sin argument is range-reduced exactly as the ucode does (frac(x / 2pi + 0.5) * 2pi - pi).
inline float grass_sway_u(float u, float v, float timeMs) {
    float a = timeMs * 0.00079999998f;
    a = v * 1.57075f + a;
    a = a * 0.159154937f + 0.5f;
    a = a - floorf(a);
    a = a * 6.28318548f + -3.14159274f;
    float s = 0.140000001f * sinf(a);
    return s * (1.0f - v) + u;
}

// empty_parallax.fxo: rgb from the cave texture (texture 1, wrap) at uv + offset, alpha from the drawn sprite (texture 0)
// at uv, times the vertex colour. World.cs 782-785: offset = -cam / ts + cam / ts * 0.93 (XNA divides by multiplying
// with 1 / ts).
inline void empty_parallax_offset(float camX, float camY, float tileSize, float out[2]) {
    float inv = 1.0f / tileSize;
    out[0] = -camX * inv + camX * inv * 0.93f;
    out[1] = -camY * inv + camY * inv * 0.93f;
}


// Minor.cs 2987-3027: the lantern uniforms from game state (positions are world pixels, camera top-left and size in
// world pixels, screenH = getScreenHeight()). The burn-down of lanternsDist (2995-3002) is gameplay, not done here.
struct LanternUniforms {
    float size, aspect, playerPos[2], pos[kLanterns][2], dist[kLanterns];
};
inline void lantern_uniforms(const float lanternPos[kLanterns][2], const float lanternDist[kLanterns], float camX,
                             float camY, float camW, float camH, float screenW, float screenH, float playerCx,
                             float playerCy, float lanternDistance, float oilPercent, float tileSize, float playerW,
                             bool aboveGround, LanternUniforms& o) {
    for (int i = 0; i < kLanterns; i++) {
        o.pos[i][0] = (lanternPos[i][0] - camX) / camW;
        o.pos[i][1] = (lanternPos[i][1] - camY) / camH;
        o.dist[i] = lanternDist[i] / screenH;
    }
    o.playerPos[0] = (playerCx - camX) / camW;
    o.playerPos[1] = (playerCy - camY) / camH;
    o.size = (lanternDistance * oilPercent * tileSize + playerW / 2.0f) / screenH;
    if (aboveGround || oilPercent <= 0.0f) o.size = 0.0f;
    o.aspect = screenW / screenH;
}

// The 40 floats of the "lanterns" parameter (lantern.frag.cg float4[10]): x, y, dist, 0 per lantern.
inline void lantern_pack(const LanternUniforms& u, float out[4 * kLanterns]) {
    for (int i = 0; i < kLanterns; i++) {
        out[4 * i] = u.pos[i][0];
        out[4 * i + 1] = u.pos[i][1];
        out[4 * i + 2] = u.dist[i];
        out[4 * i + 3] = 0.0f;
    }
}

// K16: the back-buffer pixel box (x, y, w, h) holding every pixel to which lantern.fxo can give alpha > 0 (player disc
// |d| <= size + 0.01, placed |d| < dist + 0.01 for dist > 0; x distances are scaled by aspect), plus 2 px for
// rounding; w = h = 0 when no disc reaches the screen. Outside it the alpha-blended pass changes nothing.
inline void lantern_box(float px, float py, float size, const float* lanterns, float aspect, int W, int H, int out[4]) {
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    bool full = !(aspect > 0.0f);
    float c[kLanterns + 1][3];
    int n = 0;
    c[n][0] = px; c[n][1] = py; c[n][2] = size + kRimEps; n++;
    for (int i = 0; i < kLanterns; i++)
        if (lanterns[4 * i + 2] > 0.0f) {
            c[n][0] = lanterns[4 * i]; c[n][1] = lanterns[4 * i + 1]; c[n][2] = lanterns[4 * i + 2] + kRimEps; n++;
        }
    for (int k = 0; k < n && !full; k++) {
        const float cx = c[k][0] * (float)W, cy = c[k][1] * (float)H;
        const float rx = c[k][2] / aspect * (float)W, ry = c[k][2] * (float)H;
        if (!(cx == cx) || !(cy == cy) || !(rx == rx) || !(ry == ry) || rx > 1e6f || ry > 1e6f) { full = true; break; }
        if (rx < 0.0f || ry < 0.0f) continue;
        x0 = cx - rx < x0 ? cx - rx : x0; x1 = cx + rx > x1 ? cx + rx : x1;
        y0 = cy - ry < y0 ? cy - ry : y0; y1 = cy + ry > y1 ? cy + ry : y1;
    }
    if (full) { out[0] = 0; out[1] = 0; out[2] = W; out[3] = H; return; }
    if (x1 < x0 || y1 < y0) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    x0 = x0 < -1e6f ? -1e6f : x0; y0 = y0 < -1e6f ? -1e6f : y0;  // keep the int conversion in range
    x1 = x1 > 1e6f ? 1e6f : x1; y1 = y1 > 1e6f ? 1e6f : y1;
    int ix0 = (int)floorf(x0) - 2, iy0 = (int)floorf(y0) - 2, ix1 = (int)ceilf(x1) + 2, iy1 = (int)ceilf(y1) + 2;
    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (ix1 > W) ix1 = W;
    if (iy1 > H) iy1 = H;
    if (ix1 <= ix0 || iy1 <= iy0) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    out[0] = ix0; out[1] = iy0; out[2] = ix1 - ix0; out[3] = iy1 - iy0;
}

// K23: lantern_box per disc (each disc's box + 2 px, clipped the same way), merged into disjoint rectangles (row bands,
// touching or overlapping spans joined, equal consecutive bands joined). The union holds every pixel with light > 0
// (each disc's own box does) and lies inside lantern_box's box, but leaves out the space between far-apart discs (a
// placed lantern up the shaft and the player). out: x, y, w, h per rectangle. "Full" inputs give the one full box.
inline void lantern_disc_rects(float px, float py, float size, const float* lanterns, float aspect, int W, int H,
                               std::vector<int>& out) {
    out.clear();
    std::vector<int> boxes;  // x0, y0, x1, y1
    float c[kLanterns + 1][3];
    int n = 0;
    c[n][0] = px; c[n][1] = py; c[n][2] = size; n++;
    for (int i = 0; i < kLanterns; i++)
        if (lanterns[4 * i + 2] > 0.0f) {
            c[n][0] = lanterns[4 * i]; c[n][1] = lanterns[4 * i + 1]; c[n][2] = lanterns[4 * i + 2]; n++;
        }
    float none[4 * kLanterns];
    for (int i = 0; i < 4 * kLanterns; i++) none[i] = 0.0f;
    for (int k = 0; k < n; k++) {
        // The player slot alone through lantern_box: the same float steps and rounding as the one-box path. A placed
        // disc is passed as the player with size = dist (its +0.01 rim is the same; > vs >= only matters at |d| = R).
        int b[4];
        lantern_box(c[k][0], c[k][1], c[k][2], none, aspect, W, H, b);
        if (b[2] == W && b[3] == H && b[0] == 0 && b[1] == 0) {  // full (or NaN): one box, as lantern_box
            out.push_back(0); out.push_back(0); out.push_back(W); out.push_back(H);
            return;
        }
        if (b[2] <= 0 || b[3] <= 0) continue;
        boxes.push_back(b[0]); boxes.push_back(b[1]); boxes.push_back(b[0] + b[2]); boxes.push_back(b[1] + b[3]);
    }
    std::vector<int> ys;
    for (size_t i = 0; i < boxes.size(); i += 4) { ys.push_back(boxes[i + 1]); ys.push_back(boxes[i + 3]); }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    std::vector<int> prevSpans;  // spans of the band above (to join equal bands)
    size_t prevStart = 0;        // index in out of the band above's first rect
    int prevY1 = -1;
    for (size_t b = 0; b + 1 < ys.size(); b++) {
        const int y0 = ys[b], y1 = ys[b + 1];
        std::vector<std::pair<int, int> > sp;
        for (size_t i = 0; i < boxes.size(); i += 4)
            if (boxes[i + 1] <= y0 && boxes[i + 3] >= y1) sp.push_back(std::make_pair(boxes[i], boxes[i + 2]));
        std::sort(sp.begin(), sp.end());
        std::vector<int> spans;
        for (size_t i = 0; i < sp.size(); i++) {
            if (!spans.empty() && sp[i].first <= spans.back()) {
                if (sp[i].second > spans.back()) spans.back() = sp[i].second;
            } else {
                spans.push_back(sp[i].first);
                spans.push_back(sp[i].second);
            }
        }
        if (spans.empty()) { prevSpans.clear(); prevY1 = -1; continue; }
        if (prevY1 == y0 && spans == prevSpans) {  // same spans as the band above: grow its rects
            for (size_t i = prevStart; i < out.size(); i += 4) out[i + 3] += y1 - y0;
        } else {
            prevStart = out.size();
            for (size_t i = 0; i < spans.size(); i += 2) {
                out.push_back(spans[i]); out.push_back(y0); out.push_back(spans[i + 1] - spans[i]); out.push_back(y1 - y0);
            }
            prevSpans = spans;
        }
        prevY1 = y1;
    }
}

// ---- K17: the lantern alpha without a per-pixel loop ----
// Each disc's term is f = clamp(1 - 100 * (len - d), 0, 1): 1 inside radius d, a linear ramp to 0 over the 0.01 rim.
// Drawn as geometry with vertex alpha (inner polygon alpha 1, rim ring 1 -> 0, interpolated by the rasteriser), into
// the render target's alpha only: set 0, add the placed discs, min with 0.4, add the player's disc. The placed loop's
// min(placed + f, 0.4) per lantern equals min(sum f, 0.4) for f >= 0, and the player's "inside" test only drops f = 0,
// so the result is the shader's saturate(light) up to the 8-bit target (host test: x360_shaders, <= 2 LSB).
enum { kMaskSet = 0, kMaskAdd = 1, kMaskMin = 2 };
struct MaskQuad { float x[4], y[4], a[4]; };  // back-buffer px (y down), alpha 0..1; triangles 0-1-2 and 0-2-3
struct MaskPass { int op; std::vector<MaskQuad> quads; };

// Ring segments so that the chord error 100 * R * (1 - cos(pi / n)) stays under 0.4 / 255 of alpha.
inline int lantern_mask_segments(float R) {
    int n = 16;
    if (R > 0.0f) {
        const double c = 1.0 - (0.4 / 255.0) / (100.0 * (double)R);
        if (c > -1.0 && c < 1.0) n = (int)ceil(3.14159265358979323846 / acos(c));
    }
    if (n < 16) n = 16;
    if (n > 2048) n = 2048;
    return (n + 1) & ~1;  // even: the inner fan goes two triangles per quad
}

// K22: cos/sin of the n ring angles, computed once per n (the same doubles as computing them per disc: exact) instead
// of up to 2 x 2048 trig calls per disc per frame. Single-threaded use (the game thread).
inline const double* lantern_ring_table(int n) {
    struct T { int n; std::vector<double> cs; };
    static std::vector<T> cache;
    for (size_t i = 0; i < cache.size(); i++)
        if (cache[i].n == n) return &cache[i].cs[0];
    if (cache.size() >= 64) cache.erase(cache.begin());  // the player's n changes with the oil: keep it bounded
    T t;
    t.n = n;
    t.cs.resize((size_t)n * 2);
    for (int k = 0; k < n; k++) {
        const double a = 2.0 * 3.14159265358979323846 * k / n;
        t.cs[(size_t)k * 2] = cos(a);
        t.cs[(size_t)k * 2 + 1] = sin(a);
    }
    cache.push_back(t);
    return &cache.back().cs[0];
}

// One disc (centre in screen uv, d in screen heights, x distances scaled by aspect as the shader does).
inline void lantern_disc_quads(float cu, float cv, float d, float aspect, int W, int H, std::vector<MaskQuad>& out) {
    const double R = (double)d + (double)kRimEps, in = d > 0.0f ? (double)d : 0.0;
    const int n = lantern_mask_segments((float)R);
    const double sx = (double)W / (double)aspect, sy = (double)H, px = (double)cu * W, py = (double)cv * H;
    static std::vector<float> ix, iy, ox, oy;  // K22: reused (no 4 allocations per disc)
    ix.resize(n); iy.resize(n); ox.resize(n); oy.resize(n);
    const double* cs = lantern_ring_table(n);
    for (int k = 0; k < n; k++) {  // every vertex computed once: shared edges stay watertight
        const double c = cs[2 * k], s = cs[2 * k + 1];
        ix[k] = (float)(px + in * c * sx); iy[k] = (float)(py + in * s * sy);
        ox[k] = (float)(px + R * c * sx); oy[k] = (float)(py + R * s * sy);
    }
    for (int k = 0; k < n; k++) {  // rim: inner edge 1, outer edge 0
        const int j = (k + 1) % n;
        MaskQuad q = {{ix[k], ox[k], ox[j], ix[j]}, {iy[k], oy[k], oy[j], iy[j]}, {1.0f, 0.0f, 0.0f, 1.0f}};
        out.push_back(q);
    }
    if (in > 0.0) {  // inner polygon as a fan from the centre, two triangles per quad
        const float fx = (float)px, fy = (float)py;
        for (int k = 0; k < n; k += 2) {
            const int j = (k + 1) % n, l = (k + 2) % n;
            MaskQuad q = {{fx, ix[k], ix[j], ix[l]}, {fy, iy[k], iy[j], iy[l]}, {1.0f, 1.0f, 1.0f, 1.0f}};
            out.push_back(q);
        }
    }
}

inline MaskQuad mask_box_quad(const int box[4], float a) {
    const float x0 = (float)box[0], y0 = (float)box[1], x1 = (float)(box[0] + box[2]), y1 = (float)(box[1] + box[3]);
    MaskQuad q = {{x0, x1, x1, x0}, {y0, y0, y1, y1}, {a, a, a, a}};
    return q;
}

// The passes for one frame (same inputs as lantern_box; box = its result). Empty when the box is empty.
// K22 options (both exact, host test x360_shaders k22_checks):
//  alphaZero: the box's alpha is already 0 (target cleared there and the Full layer drawn without alpha writes), so the
//             "alpha := 0 over the box" pass is left out (saves one box fill).
//  clipCap:   the min-0.4 pass covers only the placed discs' bounding boxes (+2 px) inside the box: elsewhere the alpha
//             is still 0 there, and min(0, 0.4) = 0.
inline void lantern_mask_passes(float px, float py, float size, const float* lanterns, float aspect, int W, int H,
                                const int box[4], std::vector<MaskPass>& out, bool alphaZero = false,
                                bool clipCap = false) {
    out.clear();
    if (box[2] <= 0 || box[3] <= 0 || !(aspect > 0.0f)) return;
    if (!alphaZero) {
        MaskPass clear;
        clear.op = kMaskSet;
        clear.quads.push_back(mask_box_quad(box, 0.0f));
        out.push_back(clear);
    }
    MaskPass placed;
    placed.op = kMaskAdd;
    float cx0 = 1e30f, cy0 = 1e30f, cx1 = -1e30f, cy1 = -1e30f;  // placed discs' extent (clipCap)
    for (int i = 0; i < kLanterns; i++) {
        const float d = lanterns[4 * i + 2];
        if (!(d > 0.0f)) continue;
        const float cx = lanterns[4 * i] * (float)W, cy = lanterns[4 * i + 1] * (float)H;
        const float rx = (d + kRimEps) / aspect * (float)W + 2.0f, ry = (d + kRimEps) * (float)H + 2.0f;
        if (cx + rx < (float)box[0] || cx - rx > (float)(box[0] + box[2]) || cy + ry < (float)box[1] ||
            cy - ry > (float)(box[1] + box[3]))
            continue;  // nothing of it inside the box
        lantern_disc_quads(lanterns[4 * i], lanterns[4 * i + 1], d, aspect, W, H, placed.quads);
        cx0 = fminf(cx0, cx - rx); cx1 = fmaxf(cx1, cx + rx);
        cy0 = fminf(cy0, cy - ry); cy1 = fmaxf(cy1, cy + ry);
    }
    if (!placed.quads.empty()) {
        out.push_back(placed);
        MaskPass cap;
        cap.op = kMaskMin;
        int cb[4] = {box[0], box[1], box[2], box[3]};
        if (clipCap && cx1 >= cx0 && cy1 >= cy0 && cx0 > -1e6f && cy0 > -1e6f && cx1 < 1e6f && cy1 < 1e6f) {
            int x0 = (int)floorf(cx0), y0 = (int)floorf(cy0), x1 = (int)ceilf(cx1), y1 = (int)ceilf(cy1);
            if (x0 < box[0]) x0 = box[0];
            if (y0 < box[1]) y0 = box[1];
            if (x1 > box[0] + box[2]) x1 = box[0] + box[2];
            if (y1 > box[1] + box[3]) y1 = box[1] + box[3];
            cb[0] = x0; cb[1] = y0; cb[2] = x1 > x0 ? x1 - x0 : 0; cb[3] = y1 > y0 ? y1 - y0 : 0;
        }
        if (cb[2] > 0 && cb[3] > 0) {
            cap.quads.push_back(mask_box_quad(cb, kPlacedCap));
            out.push_back(cap);
        }
    }
    MaskPass player;
    player.op = kMaskAdd;
    lantern_disc_quads(px, py, size, aspect, W, H, player.quads);
    out.push_back(player);
}

// ---- perf2 (switch_360_maskreuse): the same passes and rects as above, with storage that survives the frame ----
// GAME: lantern_mask_passes writing into a pool (no per-frame frees/regrowth). pool.passes[0..count) equals `out` of
// lantern_mask_passes for the same inputs (host test x360_shaders perf2_checks).
struct MaskPassPool {
    std::vector<MaskPass> passes;
    size_t count = 0;
    MaskPass scratch;  // the placed pass is built here, then swapped into its slot only when non-empty
    MaskPass& add(int op) {
        if (count == passes.size()) passes.emplace_back();
        MaskPass& p = passes[count++];
        p.op = op;
        p.quads.clear();
        return p;
    }
};

inline void lantern_mask_passes_reuse(float px, float py, float size, const float* lanterns, float aspect, int W, int H,
                                      const int box[4], MaskPassPool& pool, bool alphaZero = false,
                                      bool clipCap = false) {
    pool.count = 0;
    if (box[2] <= 0 || box[3] <= 0 || !(aspect > 0.0f)) return;
    if (!alphaZero) pool.add(kMaskSet).quads.push_back(mask_box_quad(box, 0.0f));
    std::vector<MaskQuad>& placed = pool.scratch.quads;
    placed.clear();
    float cx0 = 1e30f, cy0 = 1e30f, cx1 = -1e30f, cy1 = -1e30f;
    for (int i = 0; i < kLanterns; i++) {
        const float d = lanterns[4 * i + 2];
        if (!(d > 0.0f)) continue;
        const float cx = lanterns[4 * i] * (float)W, cy = lanterns[4 * i + 1] * (float)H;
        const float rx = (d + kRimEps) / aspect * (float)W + 2.0f, ry = (d + kRimEps) * (float)H + 2.0f;
        if (cx + rx < (float)box[0] || cx - rx > (float)(box[0] + box[2]) || cy + ry < (float)box[1] ||
            cy - ry > (float)(box[1] + box[3]))
            continue;
        lantern_disc_quads(lanterns[4 * i], lanterns[4 * i + 1], d, aspect, W, H, placed);
        cx0 = fminf(cx0, cx - rx); cx1 = fmaxf(cx1, cx + rx);
        cy0 = fminf(cy0, cy - ry); cy1 = fmaxf(cy1, cy + ry);
    }
    if (!placed.empty()) {
        pool.add(kMaskAdd).quads.swap(placed);  // the slot's old storage becomes the next frame's scratch
        int cb[4] = {box[0], box[1], box[2], box[3]};
        if (clipCap && cx1 >= cx0 && cy1 >= cy0 && cx0 > -1e6f && cy0 > -1e6f && cx1 < 1e6f && cy1 < 1e6f) {
            int x0 = (int)floorf(cx0), y0 = (int)floorf(cy0), x1 = (int)ceilf(cx1), y1 = (int)ceilf(cy1);
            if (x0 < box[0]) x0 = box[0];
            if (y0 < box[1]) y0 = box[1];
            if (x1 > box[0] + box[2]) x1 = box[0] + box[2];
            if (y1 > box[1] + box[3]) y1 = box[1] + box[3];
            cb[0] = x0; cb[1] = y0; cb[2] = x1 > x0 ? x1 - x0 : 0; cb[3] = y1 > y0 ? y1 - y0 : 0;
        }
        if (cb[2] > 0 && cb[3] > 0) pool.add(kMaskMin).quads.push_back(mask_box_quad(cb, kPlacedCap));
    }
    lantern_disc_quads(px, py, size, aspect, W, H, pool.add(kMaskAdd).quads);
}

// GAME: lantern_disc_rects with persistent temporaries (same output, no per-frame vectors).
struct DiscRectsScratch {
    std::vector<int> boxes, ys, prevSpans, spans;
    std::vector<std::pair<int, int> > sp;
};

inline void lantern_disc_rects_reuse(float px, float py, float size, const float* lanterns, float aspect, int W, int H,
                                     std::vector<int>& out, DiscRectsScratch& s) {
    out.clear();
    std::vector<int>& boxes = s.boxes;
    boxes.clear();
    float c[kLanterns + 1][3];
    int n = 0;
    c[n][0] = px; c[n][1] = py; c[n][2] = size; n++;
    for (int i = 0; i < kLanterns; i++)
        if (lanterns[4 * i + 2] > 0.0f) {
            c[n][0] = lanterns[4 * i]; c[n][1] = lanterns[4 * i + 1]; c[n][2] = lanterns[4 * i + 2]; n++;
        }
    float none[4 * kLanterns];
    for (int i = 0; i < 4 * kLanterns; i++) none[i] = 0.0f;
    for (int k = 0; k < n; k++) {
        int b[4];
        lantern_box(c[k][0], c[k][1], c[k][2], none, aspect, W, H, b);
        if (b[2] == W && b[3] == H && b[0] == 0 && b[1] == 0) {
            out.push_back(0); out.push_back(0); out.push_back(W); out.push_back(H);
            return;
        }
        if (b[2] <= 0 || b[3] <= 0) continue;
        boxes.push_back(b[0]); boxes.push_back(b[1]); boxes.push_back(b[0] + b[2]); boxes.push_back(b[1] + b[3]);
    }
    std::vector<int>& ys = s.ys;
    ys.clear();
    for (size_t i = 0; i < boxes.size(); i += 4) { ys.push_back(boxes[i + 1]); ys.push_back(boxes[i + 3]); }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    std::vector<int>& prevSpans = s.prevSpans;
    prevSpans.clear();
    size_t prevStart = 0;
    int prevY1 = -1;
    for (size_t b = 0; b + 1 < ys.size(); b++) {
        const int y0 = ys[b], y1 = ys[b + 1];
        std::vector<std::pair<int, int> >& sp = s.sp;
        sp.clear();
        for (size_t i = 0; i < boxes.size(); i += 4)
            if (boxes[i + 1] <= y0 && boxes[i + 3] >= y1) sp.push_back(std::make_pair(boxes[i], boxes[i + 2]));
        std::sort(sp.begin(), sp.end());
        std::vector<int>& spans = s.spans;
        spans.clear();
        for (size_t i = 0; i < sp.size(); i++) {
            if (!spans.empty() && sp[i].first <= spans.back()) {
                if (sp[i].second > spans.back()) spans.back() = sp[i].second;
            } else {
                spans.push_back(sp[i].first);
                spans.push_back(sp[i].second);
            }
        }
        if (spans.empty()) { prevSpans.clear(); prevY1 = -1; continue; }
        if (prevY1 == y0 && spans == prevSpans) {
            for (size_t i = prevStart; i < out.size(); i += 4) out[i + 3] += y1 - y0;
        } else {
            prevStart = out.size();
            for (size_t i = 0; i < spans.size(); i += 2) {
                out.push_back(spans[i]); out.push_back(y0); out.push_back(spans[i + 1] - spans[i]); out.push_back(y1 - y0);
            }
            prevSpans = spans;
        }
        prevY1 = y1;
    }
}

}  // namespace x360fx
