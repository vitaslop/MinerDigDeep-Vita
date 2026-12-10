// FW: render test (origin: this repo, FW-FRAMEPAIR). Compare two RGBA frames; out (RGB, same size) shows changes in red
// over a dimmed copy of the first frame. Used to see flicker that screenshots taken minutes apart cannot show.
#pragma once
#include <cstddef>
#include <cstdint>

namespace xna {

struct FrameDiff { size_t changed; int x0, y0, x1, y1; };  // bounding box inclusive; all -1 when nothing changed

inline FrameDiff DiffFrames(const uint8_t* a, const uint8_t* b, int w, int h, uint8_t* outRgb) {
    FrameDiff d = {0, -1, -1, -1, -1};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            const uint8_t* p = a + i * 4;
            const uint8_t* q = b + i * 4;
            const bool diff = p[0] != q[0] || p[1] != q[1] || p[2] != q[2];
            if (diff) {
                d.changed++;
                if (d.x0 < 0 || x < d.x0) d.x0 = x;
                if (d.y0 < 0) d.y0 = y;
                if (x > d.x1) d.x1 = x;
                d.y1 = y;
            }
            if (outRgb) {
                uint8_t* o = outRgb + i * 3;
                o[0] = diff ? 255 : (uint8_t)(p[0] / 4);
                o[1] = diff ? 0 : (uint8_t)(p[1] / 4);
                o[2] = diff ? 0 : (uint8_t)(p[2] / 4);
            }
        }
    return d;
}

}  // namespace xna
