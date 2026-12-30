// FW: core sprites (origin: FW-PASS N15): cos/sin of the last sprite rotation, so glyphs and sprites of one angle compute them once.
#pragma once
#include <cmath>

namespace xna {
struct RotCache {
    float rot = 0.0f, cs = 1.0f, sn = 0.0f;
    void set(float r) {   // NaN never compares equal: computed each time, as before
        if (r == rot) return;
        rot = r; cs = 1.0f; sn = 0.0f;
        if (r != 0.0f) { cs = (float)std::cos((double)r); sn = (float)std::sin((double)r); }
    }
};
}
