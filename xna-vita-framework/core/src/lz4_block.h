// FW: core. Bounds-checked decoder for one LZ4 block (format: lz4_Block_format.md), used by XDXL textures.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace xna {
namespace detail {

// True only if the block is well formed and fills dst exactly; never reads or writes out of bounds.
inline bool Lz4DecodeBlock(const uint8_t* src, size_t n, uint8_t* dst, size_t dstSize) {
    size_t i = 0, o = 0;
    auto more = [&](size_t* len) {  // 255-run length extension
        uint8_t b;
        do {
            if (i >= n) return false;
            b = src[i++];
            *len += b;
        } while (b == 255);
        return true;
    };
    while (i < n) {
        const unsigned token = src[i++];
        size_t lit = token >> 4;
        if (lit == 15 && !more(&lit)) return false;
        if (lit > n - i || lit > dstSize - o) return false;
        if (lit) std::memcpy(dst + o, src + i, lit);
        i += lit;
        o += lit;
        if (i == n) return o == dstSize;  // last sequence is literals only
        if (n - i < 2) return false;
        const size_t off = (size_t)src[i] | ((size_t)src[i + 1] << 8);
        i += 2;
        size_t len = token & 15;
        if (len == 15 && !more(&len)) return false;
        len += 4;
        if (off == 0 || off > o || len > dstSize - o) return false;
        if (off >= len) std::memcpy(dst + o, dst + o - off, len);
        else for (size_t k = 0; k < len; k++) dst[o + k] = dst[o + k - off];  // overlapping match repeats
        o += len;
    }
    return false;
}

}  // namespace detail
}  // namespace xna
