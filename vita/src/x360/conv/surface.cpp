#include "surface.h"

namespace x360conv {

namespace {
struct Px { uint8_t r, g, b, a; };
Px rgb565(unsigned c) {
    unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    Px p = {(uint8_t)((r << 3) | (r >> 2)), (uint8_t)((g << 2) | (g >> 4)), (uint8_t)((b << 3) | (b >> 2)), 255};
    return p;
}
}  // namespace

bool DxtToRgba(const uint8_t* src, size_t n, uint32_t w, uint32_t h, int32_t format, std::vector<uint8_t>* out) {
    const bool dxt1 = format == 28, dxt23 = format == 29 || format == 30, dxt45 = format == 31 || format == 32;
    if (!dxt1 && !dxt23 && !dxt45) return false;
    if (n & 1) return false;  // python's pair swap fails on an odd length too
    std::vector<uint8_t> d(n);
    for (size_t i = 0; i < n; i += 2) { d[i] = src[i + 1]; d[i + 1] = src[i]; }
    out->assign((size_t)w * h * 4, 0);
    const size_t bsz = dxt1 ? 8 : 16;
    const uint32_t bw = (w + 3) / 4;
    for (size_t bi = 0; bi < n / bsz; bi++) {
        uint32_t bx = (uint32_t)(bi % bw) * 4, by = (uint32_t)(bi / bw) * 4;
        if (by >= h) break;
        const uint8_t* blk = &d[bi * bsz];
        const uint8_t* col = blk + bsz - 8;
        unsigned c0 = col[0] | (col[1] << 8), c1 = col[2] | (col[3] << 8);
        uint32_t bits = col[4] | ((uint32_t)col[5] << 8) | ((uint32_t)col[6] << 16) | ((uint32_t)col[7] << 24);
        Px p0 = rgb565(c0), p1 = rgb565(c1), pal[4];
        pal[0] = p0;
        pal[1] = p1;
        if (c0 > c1 || !dxt1) {
            pal[2] = {(uint8_t)((2 * p0.r + p1.r) / 3), (uint8_t)((2 * p0.g + p1.g) / 3), (uint8_t)((2 * p0.b + p1.b) / 3), 255};
            pal[3] = {(uint8_t)((p0.r + 2 * p1.r) / 3), (uint8_t)((p0.g + 2 * p1.g) / 3), (uint8_t)((p0.b + 2 * p1.b) / 3), 255};
        } else {
            pal[2] = {(uint8_t)((p0.r + p1.r) / 2), (uint8_t)((p0.g + p1.g) / 2), (uint8_t)((p0.b + p1.b) / 2), 255};
            pal[3] = {0, 0, 0, 0};
        }
        int alpha[16];
        bool has_alpha = false;
        if (dxt23) {
            uint64_t ab = 0;
            for (int k = 7; k >= 0; k--) ab = (ab << 8) | blk[k];
            for (int i = 0; i < 16; i++) alpha[i] = (int)((ab >> (4 * i)) & 15) * 17;
            has_alpha = true;
        } else if (dxt45) {
            int a0 = blk[0], a1 = blk[1], ap[8];
            uint64_t ai = 0;
            for (int k = 7; k >= 2; k--) ai = (ai << 8) | blk[k];
            ap[0] = a0;
            ap[1] = a1;
            if (a0 > a1) {
                for (int i = 1; i <= 6; i++) ap[i + 1] = ((7 - i) * a0 + i * a1) / 7;
            } else {
                for (int i = 1; i <= 4; i++) ap[i + 1] = ((5 - i) * a0 + i * a1) / 5;
                ap[6] = 0;
                ap[7] = 255;
            }
            for (int i = 0; i < 16; i++) alpha[i] = ap[(ai >> (3 * i)) & 7];
            has_alpha = true;
        }
        for (int i = 0; i < 16; i++) {
            uint32_t x = bx + (i & 3), y = by + (i >> 2);
            if (x >= w || y >= h) continue;
            const Px& px = pal[(bits >> (2 * i)) & 3];
            uint8_t* o = &(*out)[((size_t)y * w + x) * 4];
            o[0] = px.r;
            o[1] = px.g;
            o[2] = px.b;
            o[3] = has_alpha ? (uint8_t)alpha[i] : px.a;
        }
    }
    return true;
}

bool TextureToRgba(const XnbTexture& t, std::vector<uint8_t>* out, std::string* err) {
    if (t.levels.empty()) { if (err) *err = "texture without levels"; return false; }
    const std::vector<uint8_t>& d = t.levels[0];
    if (t.format >= 28 && t.format <= 32) {
        if (!DxtToRgba(d.empty() ? nullptr : &d[0], d.size(), t.w, t.h, t.format, out)) {
            if (err) *err = "bad DXT data";
            return false;
        }
        return true;
    }
    if (t.format != 1) {
        const char* n = SurfaceFormatName(t.format);
        if (err) *err = std::string("surface format ") + (n ? n : std::to_string(t.format)) + " not handled";
        return false;
    }
    // Python keeps the level's own length (not w*h*4): same here. A,R,G,B -> R,G,B,A.
    out->resize(d.size() & ~(size_t)3);
    for (size_t i = 0; i + 3 < d.size(); i += 4) {
        (*out)[i] = d[i + 1];
        (*out)[i + 1] = d[i + 2];
        (*out)[i + 2] = d[i + 3];
        (*out)[i + 3] = d[i];
    }
    return true;
}

}  // namespace x360conv
