// FW: backend safety (origin: ladxhd-vita gfx_gxm saneXY, reference review 2026-12-01)
// Non-finite or huge (|x|,|y| > 1e7) vertex positions hang the Vita GPU tiler (whole-system hang). GuardQuads copies only the sane
// quads (4 vertices each) into *out and returns true when at least one quad was dropped; false = input is fine, use it as is.
// Switch: SetGpuGuard(false) restores the old behaviour (no filtering). Default on: it only changes data that would hang the GPU.
#pragma once
#include <cmath>
#include <vector>
#include "backend.h"
namespace xna {
inline bool& GpuGuardFlag() { static bool on = true; return on; }
inline void SetGpuGuard(bool on) { GpuGuardFlag() = on; }
inline bool SaneVertexPos(float x, float y) {
    return std::isfinite(x) && std::isfinite(y) && std::fabs(x) <= 1e7f && std::fabs(y) <= 1e7f;
}
inline bool GuardQuads(const Vertex* quads, int quadCount, std::vector<Vertex>* out) {
    if (!GpuGuardFlag()) return false;
    int bad = 0;
    for (int q = 0; q < quadCount; q++)
        for (int i = 0; i < 4; i++) if (!SaneVertexPos(quads[q * 4 + i].x, quads[q * 4 + i].y)) { bad++; break; }
    if (!bad) return false;
    out->clear(); out->reserve((size_t)(quadCount - bad) * 4);
    for (int q = 0; q < quadCount; q++) {
        bool ok = true;
        for (int i = 0; i < 4; i++) if (!SaneVertexPos(quads[q * 4 + i].x, quads[q * 4 + i].y)) { ok = false; break; }
        if (ok) out->insert(out->end(), quads + q * 4, quads + q * 4 + 4);
    }
    return true;
}
}  // namespace xna
