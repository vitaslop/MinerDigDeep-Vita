// FW: L2k exactness guards for the renderer speed-ups (plain C++, no GL, host-tested in vita/tests/l2k_fast).
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace mdd_render {

// True when every texel of the rect [x, x+rw) x [y, y+rh) plus `border` texels around it (clipped to the image, as
// CLAMP_TO_EDGE does) has alpha 255. Bilinear taps inside the sprite's uv rect reach at most one texel outside it, so with
// vertex alpha 1 the SRC_ALPHA / ONE_MINUS_SRC_ALPHA blend returns the source exactly: drawing it unblended is identical.
inline bool rect_opaque(const uint8_t* rgba, int w, int h, int x, int y, int rw, int rh, int border = 1) {
    if (!rgba || w <= 0 || h <= 0 || rw <= 0 || rh <= 0) return false;
    int x0 = x - border, y0 = y - border, x1 = x + rw + border, y1 = y + rh + border;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    if (x0 >= x1 || y0 >= y1) return false;
    for (int yy = y0; yy < y1; yy++) {
        const uint8_t* p = rgba + ((size_t)yy * w + x0) * 4 + 3;
        for (int xx = x0; xx < x1; xx++, p += 4)
            if (*p != 255) return false;
    }
    return true;
}

inline bool is_pow2(int v) { return v > 0 && (v & (v - 1)) == 0; }

// Textures re-laid as GXM swizzled: power-of-two sides only (non-POT swizzled memory is padded, not worth the risk),
// width a multiple of 8 so vitaGL's linear stride equals w * 4, at most 4096 (GXM limit).
inline bool swizzle_eligible(int w, int h) { return is_pow2(w) && is_pow2(h) && w >= 8 && w <= 4096 && h <= 4096; }

// FW: P7 GXM swizzled texel index (vitaGL texture_swizzler.cpp Part1By1 walk): y in bit 0, x in bit 1; a non-square
// pow2 surface is squares of side min(w,h) one after another. Host-tested against vitaGL's walk in vita/tests/swizzle.
inline uint32_t part1by1(uint32_t v) {
    v &= 0xffff; v = (v | (v << 8)) & 0x00ff00ff; v = (v | (v << 4)) & 0x0f0f0f0f;
    v = (v | (v << 2)) & 0x33333333; return (v | (v << 1)) & 0x55555555;
}
inline uint32_t gxm_swz_index(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const uint32_t T = w < h ? w : h;
    return ((part1by1(x & (T - 1)) << 1) | part1by1(y & (T - 1))) + (x / T + y / T) * T * T;
}
// Tile side for the transfer: min(w,h) capped at `cap` (pow2, 0 = no cap). Each T x T tile aligned to T is one contiguous
// run of T*T texels starting at gxm_swz_index(tx, ty, w, h), laid out as a standalone swizzled T x T surface.
inline uint32_t swz_tile_side(uint32_t w, uint32_t h, uint32_t cap) {
    uint32_t T = w < h ? w : h;
    if (cap && cap < T) T = cap;
    return T;
}
// The 64 spot-check texels: both corners, then an LCG (deterministic, same on host and Vita).
inline void swz_check_texel(uint32_t i, uint32_t w, uint32_t h, uint32_t* x, uint32_t* y) {
    if (i == 0) { *x = 0; *y = 0; return; }
    if (i == 1) { *x = w - 1; *y = h - 1; return; }
    uint32_t s = 12345u + i * 2654435761u;
    s = s * 1103515245u + 12345u;
    *x = (s >> 4) % w;
    s = s * 1103515245u + 12345u;
    *y = (s >> 4) % h;
}

}  // namespace mdd_render
