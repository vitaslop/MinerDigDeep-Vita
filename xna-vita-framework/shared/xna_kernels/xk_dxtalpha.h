// FW: textures (origin: xna-vita-framework). Alpha of DXT1 / DXT3 / DXT5 blocks without decoding colours: smallest alpha of a whole texture (every
// mip) or of a texel rectangle, and the 16 alphas of one block. Answers "may this texture be drawn without blending or clip()?" (the-4th-wall).
// 255 is exact: it means every texel the GPU reads there is fully opaque. Values below 255 may be one off a GPU's own rounding in DXT5.
// Header only, no allocation, C++11. Test: core/tests/kernels/test_dxtalpha.cpp.
#pragma once
#include <cstddef>
#include <cstdint>

namespace xk {

inline int dxtBlockBytes(int fmt) { return fmt == 1 ? 8 : fmt == 3 || fmt == 5 ? 16 : 0; }
inline size_t dxtLevelSize(int fmt, int w, int h) { return (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * (size_t)dxtBlockBytes(fmt); }

// the 16 alphas of one block, row by row; fmt 1, 3 or 5
inline void dxtBlockAlpha(int fmt, const uint8_t* b, uint8_t out[16]) {
    if (fmt == 1) {
        const bool cut = (b[0] | b[1] << 8) <= (b[2] | b[3] << 8);  // three-colour block: index 3 is transparent
        for (int i = 0; i < 16; i++) out[i] = cut && (b[4 + i / 4] >> (i % 4 * 2) & 3) == 3 ? 0 : 255;
    } else if (fmt == 3) {
        for (int i = 0; i < 16; i++) out[i] = (uint8_t)((b[i / 2] >> (i % 2 * 4) & 15) * 17);
    } else {
        const int a0 = b[0], a1 = b[1];
        int v[8] = {a0, a1, 0, 0, 0, 0, 0, 255};
        const int n = a0 > a1 ? 7 : 5;  // steps between the ends; the short form keeps 6 = 0 and 7 = 255
        for (int i = 1; i < n; i++) v[i + 1] = ((n - i) * a0 + i * a1) / n;
        uint64_t bits = 0;
        for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
        for (int i = 0; i < 16; i++) out[i] = (uint8_t)v[bits >> (3 * i) & 7];
    }
}

// true when no texel of the block can be below 255; the quick look that settles nearly every block of an opaque texture
inline bool dxtBlockOpaque(int fmt, const uint8_t* b) {
    if (fmt == 1) {
        if ((b[0] | b[1] << 8) > (b[2] | b[3] << 8)) return true;
        const uint32_t i = (uint32_t)b[4] | (uint32_t)b[5] << 8 | (uint32_t)b[6] << 16 | (uint32_t)b[7] << 24;
        return (i & i >> 1 & 0x55555555u) == 0;
    }
    uint8_t a[16];
    dxtBlockAlpha(fmt, b, a);
    for (int i = 0; i < 16; i++) if (a[i] != 255) return false;
    return true;
}

// Smallest alpha of one level's texels x0..x1-1, y0..y1-1 (clamped to the level; the padding of edge blocks never counts).
// -1 = cannot tell: other format, short data or an empty rectangle.
inline int dxtMinAlpha(int fmt, const uint8_t* data, size_t bytes, int w, int h, int x0, int y0, int x1, int y1) {
    if (!data || !dxtBlockBytes(fmt) || w <= 0 || h <= 0 || bytes < dxtLevelSize(fmt, w, h)) return -1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    if (x0 >= x1 || y0 >= y1) return -1;
    const int size = dxtBlockBytes(fmt), across = (w + 3) / 4;
    int least = 255;
    for (int by = y0 / 4; by * 4 < y1; by++)
        for (int bx = x0 / 4; bx * 4 < x1; bx++) {
            const uint8_t* b = data + ((size_t)by * (size_t)across + (size_t)bx) * (size_t)size;
            if (dxtBlockOpaque(fmt, b)) continue;
            uint8_t a[16];
            dxtBlockAlpha(fmt, b, a);
            for (int i = 0; i < 16; i++) {
                const int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x >= x0 && x < x1 && y >= y0 && y < y1 && a[i] < least) least = a[i];
            }
            if (least == 0) return 0;
        }
    return least;
}

// Smallest alpha of a whole chain: `mips` levels tightly packed, largest first. -1 = cannot tell (also when the data ends early).
inline int dxtMinAlphaChain(int fmt, const uint8_t* data, size_t bytes, int w, int h, int mips) {
    int least = mips > 0 ? 255 : -1;
    for (int l = 0; l < mips; l++) {
        const int a = dxtMinAlpha(fmt, data, bytes, w, h, 0, 0, w, h);
        if (a < 0) return -1;
        if (a < least) least = a;
        const size_t n = dxtLevelSize(fmt, w, h);
        data += n; bytes -= n;
        w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
    }
    return least;
}

}  // namespace xk
