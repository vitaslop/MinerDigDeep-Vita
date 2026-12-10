// X1: cheaper exact routes for the 360 lantern shader (rung 4), host-includable (no GL). objectives/X1_report.md.
//  E2 lantern_cull_mask: per lit rect, the placed lanterns whose own box reaches it; the others get dist 0 = the
//     shader's own "off" (they cannot change `placed` inside the rect: |d| >= dist + 0.01 there).
//  E3 lantern_split: each lit rect cut into disjoint rects of three classes, from row bands of B px:
//     one   = inside the player's inner ellipse (radius size - 2 px): light >= 1 -> saturate = 1 exactly;
//     cap   = outside the player's outer ellipse (size + 0.01 + 2 px) and inside a placed inner ellipse
//             (dist - 2 px): placed = min(..., 0.4f) = 0.4f exactly, the player adds nothing;
//     shade = the rest that some outer ellipse reaches (the rims): lantern.frag.cg unchanged, uniforms culled to the
//             lanterns whose outer span reaches the rect. Outside every outer ellipse: not drawn (alpha 0).
//  Spans are conservative per band (inner: the band row farthest from the centre; outer: the nearest), pixel centres at
//  x + 0.5, so every class holds for every pixel of its rect (host test vita/tests/x1_lantern, bit-exact).
#pragma once
#include <math.h>
#include <algorithm>
#include <vector>
#include "shaders360_ref.h"

namespace x360fx {

// GAME: X1 E2. Bit i set = placed lantern i (dist > 0) has a lantern_box (as K23's per-disc box) touching the rect.
inline unsigned lantern_cull_mask(const float* lanterns, float aspect, int W, int H, int rx, int ry, int rw, int rh) {
    float none[4 * kLanterns];
    for (int i = 0; i < 4 * kLanterns; i++) none[i] = 0.0f;
    unsigned m = 0;
    for (int i = 0; i < kLanterns; i++) {
        if (!(lanterns[4 * i + 2] > 0.0f)) continue;
        int b[4];
        lantern_box(lanterns[4 * i], lanterns[4 * i + 1], lanterns[4 * i + 2], none, aspect, W, H, b);
        if (b[2] > 0 && b[3] > 0 && b[0] < rx + rw && b[0] + b[2] > rx && b[1] < ry + rh && b[1] + b[3] > ry)
            m |= 1u << i;
    }
    return m;
}

// GAME: the 40 lantern floats with every lantern not in mask switched off (dist 0).
inline void lantern_masked(const float* lanterns, unsigned mask, float out[4 * kLanterns]) {
    for (int i = 0; i < 4 * kLanterns; i++) out[i] = lanterns[i];
    for (int i = 0; i < kLanterns; i++)
        if (!(mask & (1u << i))) out[4 * i + 2] = 0.0f;
}

enum { kSplitOne = 0, kSplitCap = 1, kSplitShade = 2 };
struct SplitRect {
    int x, y, w, h, cls;
    unsigned mask;  // shade: placed lanterns left on
    int lantern;    // cap: a placed lantern whose inner ellipse holds the rect (fallback draw)
    // X1 E4 (shade only): player = the player's outer ellipse reaches the rect (0 = the shader's player term is
    // exactly `light = placed`); base = the rect lies inside a placed inner ellipse, so placed = 0.4f exactly
    // whatever the other lanterns do (mask is then 0 and `lantern` names that lantern).
    int player, base;
};
struct SplitScratch {
    std::vector<int> xs;
    std::vector<SplitRect> band, prev;
};

namespace split_detail {
struct Ell { double cx, cy, irx, iry, orx, ory; bool inner, outer; };
// Inner span [lo, hi) of the band rows [y0, y1): pixels whose centre lies in the inner ellipse on every band row.
inline bool inner_span(const Ell& e, int y0, int y1, int& lo, int& hi) {
    if (!e.inner) return false;
    const double d = std::max(fabs(y0 + 0.5 - e.cy), fabs(y1 - 0.5 - e.cy));
    if (!(d < e.iry)) return false;
    const double t = d / e.iry, hw = e.irx * sqrt(1.0 - t * t);
    lo = (int)ceil(e.cx - hw - 0.5);
    hi = (int)floor(e.cx + hw - 0.5) + 1;
    return hi > lo;
}
// Outer span: every pixel whose centre lies in the outer ellipse on some band row is inside [lo, hi).
inline bool outer_span(const Ell& e, int y0, int y1, int& lo, int& hi) {
    if (!e.outer) return false;
    double d = 0.0;
    if (e.cy < y0 + 0.5) d = y0 + 0.5 - e.cy;
    else if (e.cy > y1 - 0.5) d = e.cy - (y1 - 0.5);
    if (d > e.ory) return false;
    const double t = d / e.ory, hw = e.orx * sqrt(std::max(0.0, 1.0 - t * t));
    lo = (int)floor(e.cx - hw - 0.5);
    hi = (int)ceil(e.cx + hw - 0.5) + 1;
    return hi > lo;
}
}  // namespace split_detail

// GAME: X1 E3. rects: x, y, w, h per lit rect (K23 lantern_disc_rects). band = rows per band (>= 1). out: disjoint
// rects (never outside the given rects). false = a non-finite or huge input: draw E2 instead (out is empty).
// margin = px between the ellipses and the true disc edges (2; the host test's teeth pass a negative one).
inline bool lantern_split(float px, float py, float size, const float* lanterns, float aspect, int W, int H,
                          const int* rects, int nRects, int band, std::vector<SplitRect>& out, SplitScratch& s,
                          double margin = 2.0, bool e4 = false) {
    using split_detail::Ell;
    out.clear();
    if (band < 1) band = 1;
    if (!(aspect > 0.0f)) return false;
    const double sx = (double)W / aspect, sy = (double)H, m = margin;
    Ell e[kLanterns + 1];
    int idx[kLanterns + 1];  // placed lantern index per ellipse (-1 = the player)
    int n = 0;
    for (int k = -1; k < kLanterns; k++) {
        const float cu = k < 0 ? px : lanterns[4 * k], cv = k < 0 ? py : lanterns[4 * k + 1];
        const float R = k < 0 ? size : lanterns[4 * k + 2];
        if (k >= 0 && !(R > 0.0f)) continue;  // the shader skips dist <= 0
        Ell& el = e[n];
        el.cx = (double)cu * W; el.cy = (double)cv * H;
        el.irx = (double)R * sx - m; el.iry = (double)R * sy - m;
        el.inner = R > 0.0f && el.irx > 0.0 && el.iry > 0.0;
        const double Ro = (double)R + (double)kRimEps;
        el.orx = Ro * sx + m; el.ory = Ro * sy + m;
        el.outer = Ro >= 0.0;
        const double big = 1e6;
        if (!(fabs(el.cx) < big) || !(fabs(el.cy) < big) || !(fabs(el.orx) < big) || !(fabs(el.ory) < big)) return false;
        idx[n++] = k;
    }
    int ilo[kLanterns + 1], ihi[kLanterns + 1], olo[kLanterns + 1], ohi[kLanterns + 1];
    bool hasI[kLanterns + 1], hasO[kLanterns + 1];
    for (int r = 0; r < nRects; r++) {
        const int rx0 = rects[4 * r], ry0 = rects[4 * r + 1], rx1 = rx0 + rects[4 * r + 2], ry1 = ry0 + rects[4 * r + 3];
        s.prev.clear();
        size_t prevStart = out.size();
        for (int y0 = ry0; y0 < ry1; y0 += band) {
            const int y1 = std::min(y0 + band, ry1);
            s.xs.clear();
            s.xs.push_back(rx0);
            s.xs.push_back(rx1);
            for (int k = 0; k < n; k++) {
                hasI[k] = split_detail::inner_span(e[k], y0, y1, ilo[k], ihi[k]);
                hasO[k] = split_detail::outer_span(e[k], y0, y1, olo[k], ohi[k]);
                if (hasI[k]) { s.xs.push_back(ilo[k]); s.xs.push_back(ihi[k]); }
                if (hasO[k]) { s.xs.push_back(olo[k]); s.xs.push_back(ohi[k]); }
            }
            std::sort(s.xs.begin(), s.xs.end());
            s.xs.erase(std::unique(s.xs.begin(), s.xs.end()), s.xs.end());
            s.band.clear();
            for (size_t j = 0; j + 1 < s.xs.size(); j++) {
                const int a = s.xs[j], b = s.xs[j + 1];
                if (a < rx0 || b > rx1) continue;
                // Elementary segment: inside a span or wholly outside it.
                auto inI = [&](int k) { return hasI[k] && a >= ilo[k] && b <= ihi[k]; };
                auto inO = [&](int k) { return hasO[k] && a >= olo[k] && b <= ohi[k]; };
                int cls = -1, lantern = -1, plr = 0, base = 0;
                unsigned mask = 0;
                const bool player = idx[0] < 0;
                if (player && inI(0)) cls = kSplitOne;
                else {
                    const bool pOut = player && inO(0);
                    int capK = -1;
                    bool anyO = pOut;
                    for (int k = player ? 1 : 0; k < n; k++) {
                        if (inO(k)) { anyO = true; mask |= 1u << idx[k]; }
                        if (capK < 0 && inI(k)) capK = k;
                    }
                    if (!pOut && capK >= 0) { cls = kSplitCap; lantern = idx[capK]; mask = 0; }
                    else if (anyO) {
                        cls = kSplitShade;
                        plr = (e4 && pOut) ? 1 : 0;  // e4 off: fields stay 0, E3 output unchanged
                        if (e4 && capK >= 0) { base = 1; lantern = idx[capK]; mask = 0; }  // pOut holds here
                    }
                }
                if (cls < 0) continue;
                if (!s.band.empty()) {
                    SplitRect& l = s.band.back();
                    if (l.x + l.w == a && l.cls == cls && l.mask == mask && l.lantern == lantern && l.player == plr &&
                        l.base == base) { l.w += b - a; continue; }
                }
                SplitRect sr = {a, y0, b - a, y1 - y0, cls, mask, lantern, plr, base};
                s.band.push_back(sr);
            }
            // Equal consecutive bands (same spans and classes) are joined, as lantern_disc_rects does.
            bool same = !s.prev.empty() && s.prev.size() == s.band.size();
            for (size_t j = 0; same && j < s.band.size(); j++) {
                const SplitRect &p = s.prev[j], &q = s.band[j];
                same = p.x == q.x && p.w == q.w && p.cls == q.cls && p.mask == q.mask && p.lantern == q.lantern &&
                       p.player == q.player && p.base == q.base;
            }
            if (same) {
                for (size_t j = prevStart; j < out.size(); j++) out[j].h += y1 - y0;
            } else {
                prevStart = out.size();
                out.insert(out.end(), s.band.begin(), s.band.end());
                s.prev.swap(s.band);
            }
        }
    }
    return true;
}

}  // namespace x360fx
