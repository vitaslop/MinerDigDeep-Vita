// FW: FW-SKIN-UVCLAMP (origin: xna-vita-framework). Per-vertex texture rectangles for Backend::SetSkinMeshUvRects, from an atlas mesh.
#pragma once
#include <stdint.h>
#include <vector>
#include "backend.h"

namespace xna {

// tex: the textures' rectangles in the sampled texture (full extent, UV units); halfU/halfV: half a texel of it (the inset).
// A triangle belongs to the rectangle holding its UV centroid and all three vertices get that rectangle inset, so extrapolated MSAA
// samples cannot leave it. A triangle in no rectangle (untextured) is left unclamped. A rectangle narrower than a texel collapses to its middle.
// false (out empty): bad arguments, an index out of range, or a vertex shared by triangles of two rectangles.
inline bool SkinUvRects(const SkinVertex3* v, int nv, const uint16_t* idx, int ni, const SkinUvRect* tex, int nTex, float halfU, float halfV,
                        std::vector<SkinUvRect>* out) {
    if (!out) return false;
    out->clear();
    if (!v || !idx || nv <= 0 || ni <= 0 || ni % 3 || nTex < 0 || (nTex && !tex)) return false;
    const SkinUvRect open = {-16384.0f, -16384.0f, 16384.0f, 16384.0f};
    out->assign((size_t)nv, open);
    std::vector<int> owner((size_t)nv, -2);   // -2 unused, -1 no rectangle
    for (int t = 0; t < ni; t += 3) {
        if (idx[t] >= nv || idx[t + 1] >= nv || idx[t + 2] >= nv) { out->clear(); return false; }
        const float cu = (v[idx[t]].u + v[idx[t + 1]].u + v[idx[t + 2]].u) / 3.0f;
        const float cv = (v[idx[t]].v + v[idx[t + 1]].v + v[idx[t + 2]].v) / 3.0f;
        int r = -1;
        for (int i = 0; i < nTex && r < 0; i++)
            if (cu >= tex[i].u0 && cu <= tex[i].u1 && cv >= tex[i].v0 && cv <= tex[i].v1) r = i;
        for (int k = 0; k < 3; k++) {
            const int vi = idx[t + k];
            if (owner[(size_t)vi] != -2 && owner[(size_t)vi] != r) { out->clear(); return false; }
            owner[(size_t)vi] = r;
            if (r < 0) continue;
            SkinUvRect q = {tex[r].u0 + halfU, tex[r].v0 + halfV, tex[r].u1 - halfU, tex[r].v1 - halfV};
            if (q.u0 > q.u1) q.u0 = q.u1 = (tex[r].u0 + tex[r].u1) * 0.5f;
            if (q.v0 > q.v1) q.v0 = q.v1 = (tex[r].v0 + tex[r].v1) * 0.5f;
            (*out)[(size_t)vi] = q;
        }
    }
    return true;
}

}  // namespace xna
