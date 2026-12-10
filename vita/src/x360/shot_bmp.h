// 24-bit BMP of a glReadPixels RGBA frame (row 0 = bottom, as BMP stores it), into one buffer so the screenshot thread
// writes it with a single call (K22: the game thread no longer writes 1.5 MB to the card). Same bytes as the old
// row-by-row writer for widths whose rows need no padding (960: 2880 bytes a row).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace x360 {

inline size_t bmpRowBytes(int w) { return ((size_t)w * 3 + 3) & ~(size_t)3; }
inline size_t bmpSize(int w, int h) { return 54 + bmpRowBytes(w) * (size_t)h; }

// out must hold bmpSize(w, h) bytes. Returns the byte count.
inline size_t bmpEncodeRgba(const uint8_t* px, int w, int h, uint8_t* out) {
    const size_t row = bmpRowBytes(w);
    const unsigned int sz = (unsigned int)bmpSize(w, h), off = 54, dib = 40;
    const unsigned short pl = 1, bpp = 24;
    std::memset(out, 0, 54);
    out[0] = 'B';
    out[1] = 'M';
    std::memcpy(out + 2, &sz, 4);
    std::memcpy(out + 10, &off, 4);
    std::memcpy(out + 14, &dib, 4);
    std::memcpy(out + 18, &w, 4);
    std::memcpy(out + 22, &h, 4);
    std::memcpy(out + 26, &pl, 2);
    std::memcpy(out + 28, &bpp, 2);
    for (int y = 0; y < h; y++) {
        const uint8_t* s = px + (size_t)y * w * 4;
        uint8_t* d = out + 54 + row * (size_t)y;
        for (int x = 0; x < w; x++) {
            d[x * 3] = s[x * 4 + 2];
            d[x * 3 + 1] = s[x * 4 + 1];
            d[x * 3 + 2] = s[x * 4];
        }
        for (size_t p = (size_t)w * 3; p < row; p++) d[p] = 0;
    }
    return sz;
}

}  // namespace x360
