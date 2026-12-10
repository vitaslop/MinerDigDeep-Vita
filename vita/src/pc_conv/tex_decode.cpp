// See tex_decode.h. Byte-exact port of vita/tools/convert/tex_decode.py.
#include "tex_decode.h"

#include <string.h>

namespace texdec {

static bool Fail(const char** err, const char* m) {
    if (err) *err = m;
    return false;
}

static unsigned Le16(const uint8_t* p) { return p[0] | (p[1] << 8); }
static uint32_t Le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

// ---------- DXT ----------
static void Rgb565(unsigned d, int* c) {
    c[0] = ((d >> 8) & 0xf8) | (d >> 13);
    c[1] = ((d >> 3) & 0xfc) | ((d >> 9) & 3);
    c[2] = ((d << 3) & 0xff) | ((d >> 2) & 7);
}

static void DxtColors(unsigned q0, unsigned q1, int c[4][3]) {
    Rgb565(q0, c[0]);
    Rgb565(q1, c[1]);
    for (int k = 0; k < 3; k++) {
        if (q0 > q1) {
            c[2][k] = (c[0][k] * 2 + c[1][k]) / 3;
            c[3][k] = (c[0][k] + c[1][k] * 2) / 3;
        } else {
            c[2][k] = (c[0][k] + c[1][k]) / 2;
            c[3][k] = 0;
        }
    }
}

// px: 16 RGBA pixels (row-major in the 4x4 block)
static void Dxt1Block(const uint8_t* b, uint8_t* px) {
    int c[4][3];
    DxtColors(Le16(b), Le16(b + 2), c);
    uint32_t idx = Le32(b + 4);
    for (int i = 0; i < 16; i++) {
        const int* k = c[(idx >> (2 * i)) & 3];
        px[i * 4] = (uint8_t)k[0];
        px[i * 4 + 1] = (uint8_t)k[1];
        px[i * 4 + 2] = (uint8_t)k[2];
        px[i * 4 + 3] = 255;
    }
}

static void Dxt5Block(const uint8_t* b, uint8_t* px) {
    int a[8];
    a[0] = b[0];
    a[1] = b[1];
    if (a[0] > a[1]) {
        for (int k = 1; k < 7; k++) a[k + 1] = (a[0] * (7 - k) + a[1] * k) / 7;
    } else {
        for (int k = 1; k < 5; k++) a[k + 1] = (a[0] * (5 - k) + a[1] * k) / 5;
        a[6] = 0;
        a[7] = 255;
    }
    uint64_t ai = 0;
    for (int i = 5; i >= 0; i--) ai = (ai << 8) | b[2 + i];
    int c[4][3];
    DxtColors(Le16(b + 8), Le16(b + 10), c);
    uint32_t idx = Le32(b + 12);
    for (int i = 0; i < 16; i++) {
        const int* k = c[(idx >> (2 * i)) & 3];
        px[i * 4] = (uint8_t)k[0];
        px[i * 4 + 1] = (uint8_t)k[1];
        px[i * 4 + 2] = (uint8_t)k[2];
        px[i * 4 + 3] = (uint8_t)a[(ai >> (3 * i)) & 7];
    }
}

// ---------- BC7 ----------
static const uint16_t P2[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00,
    0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C,
    0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8,
    0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C,
    0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
static const char* const P3[16] = {
    "0011001102212222", "0001001122112221", "0000200122112211", "0222002200110111", "0000000011221122",
    "0011001100220022", "0022002211111111", "0011001122112211", "0000000011112222", "0000111111112222",
    "0000111122222222", "0012001200120012", "0112011201120112", "0122012201220122", "0011011211221222",
    "0011200122002220"};
static const uint8_t A2[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15,
                               2,  8,  2,  2,  8,  8,  2,  2,  15, 15, 6,  8,  2,  8,  15, 15, 2,  8, 2, 2, 2, 15, 15, 6,
                               6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2,  15};
static const uint8_t A3A[16] = {3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3};
static const uint8_t A3B[16] = {15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8};
static const uint8_t W2[4] = {0, 21, 43, 64};
static const uint8_t W3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
static const uint8_t W4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
static const uint8_t* Weights(int ib) { return ib == 2 ? W2 : ib == 3 ? W3 : W4; }
// NS, PB, RB, ISB, CB, AB, EPB, SPB, IB, IB2
static const uint8_t MODES[8][10] = {{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
                                     {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                                     {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
                                     {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};

struct Bits {
    uint64_t lo, hi;
    int pos;
    unsigned Get(int n) {
        unsigned x = 0;
        for (int i = 0; i < n; i++, pos++) {
            uint64_t w = pos < 64 ? lo : hi;
            x |= (unsigned)((w >> (pos & 63)) & 1) << i;
        }
        return x;
    }
};

// false only for mode 2 (untabled partitions)
static bool Bc7Block(const uint8_t* b, uint8_t* out) {
    Bits br;
    br.lo = (uint64_t)Le32(b) | ((uint64_t)Le32(b + 4) << 32);
    br.hi = (uint64_t)Le32(b + 8) | ((uint64_t)Le32(b + 12) << 32);
    if (!(br.lo & 0xff)) {  // reserved mode 8: transparent black
        memset(out, 0, 64);
        return true;
    }
    int mode = 0;
    while (!((br.lo >> mode) & 1)) mode++;
    if (mode == 2) return false;
    const uint8_t* M = MODES[mode];
    int ns = M[0], pb = M[1], rb = M[2], isb = M[3], cb = M[4], ab = M[5], epb = M[6], spb = M[7], ib = M[8],
        ib2 = M[9];
    br.pos = mode + 1;
    unsigned part = br.Get(pb);
    unsigned rot = br.Get(rb);
    unsigned isel = br.Get(isb);
    int ne = ns * 2;
    int ep[6][4];
    for (int e = 0; e < ne; e++) {
        ep[e][0] = ep[e][1] = ep[e][2] = 0;
        ep[e][3] = 255;
    }
    for (int c = 0; c < 3; c++)
        for (int e = 0; e < ne; e++) ep[e][c] = (int)br.Get(cb);
    if (ab)
        for (int e = 0; e < ne; e++) ep[e][3] = (int)br.Get(ab);
    int cbits = cb, abits = ab;
    int nc = ab ? 4 : 3;
    if (epb) {
        for (int e = 0; e < ne; e++) {
            int p = (int)br.Get(1);
            for (int c = 0; c < nc; c++) ep[e][c] = (ep[e][c] << 1) | p;
        }
        cbits += 1;
        if (ab) abits += 1;
    } else if (spb) {
        for (int s = 0; s < ns; s++) {
            int p = (int)br.Get(1);
            for (int e = 2 * s; e <= 2 * s + 1; e++)
                for (int c = 0; c < nc; c++) ep[e][c] = (ep[e][c] << 1) | p;
        }
        cbits += 1;
        if (ab) abits += 1;
    }
    for (int e = 0; e < ne; e++) {
        for (int c = 0; c < 3; c++) {
            int x = ep[e][c] << (8 - cbits);
            ep[e][c] = x | (x >> cbits);
        }
        if (ab) {
            int x = ep[e][3] << (8 - abits);
            ep[e][3] = x | (x >> abits);
        }
    }
    int sub[16];
    bool anchor[16];
    for (int i = 0; i < 16; i++) anchor[i] = false;
    anchor[0] = true;
    if (ns == 1) {
        for (int i = 0; i < 16; i++) sub[i] = 0;
    } else if (ns == 2) {
        for (int i = 0; i < 16; i++) sub[i] = (P2[part] >> i) & 1;
        anchor[A2[part]] = true;
    } else {
        for (int i = 0; i < 16; i++) sub[i] = P3[part][i] - '0';
        anchor[A3A[part]] = true;
        anchor[A3B[part]] = true;
    }
    unsigned idx[16], idx2[16];
    for (int i = 0; i < 16; i++) idx[i] = br.Get(anchor[i] ? ib - 1 : ib);
    if (ib2)
        for (int i = 0; i < 16; i++) idx2[i] = br.Get(i == 0 ? ib2 - 1 : ib2);
    const unsigned *ci = idx, *ai = idx;
    const uint8_t *wc = Weights(ib), *wa = Weights(ib);
    if (ib2) {
        if (isel) {
            ci = idx2; ai = idx; wc = Weights(ib2); wa = Weights(ib);
        } else {
            ci = idx; ai = idx2; wc = Weights(ib); wa = Weights(ib2);
        }
    }
    for (int i = 0; i < 16; i++) {
        const int* e0 = ep[2 * sub[i]];
        const int* e1 = ep[2 * sub[i] + 1];
        int w = wc[ci[i]];
        int r = ((64 - w) * e0[0] + w * e1[0] + 32) >> 6;
        int g = ((64 - w) * e0[1] + w * e1[1] + 32) >> 6;
        int bb = ((64 - w) * e0[2] + w * e1[2] + 32) >> 6;
        w = wa[ai[i]];
        int a = ((64 - w) * e0[3] + w * e1[3] + 32) >> 6;
        int t;
        if (rot == 1) { t = r; r = a; a = t; }
        else if (rot == 2) { t = g; g = a; a = t; }
        else if (rot == 3) { t = bb; bb = a; a = t; }
        out[i * 4] = (uint8_t)r;
        out[i * 4 + 1] = (uint8_t)g;
        out[i * 4 + 2] = (uint8_t)bb;
        out[i * 4 + 3] = (uint8_t)a;
    }
    return true;
}

bool Decode(int fmt, int w, int h, const uint8_t* data, size_t len, uint8_t* out, const char** err) {
    if (w < 0 || h < 0) return Fail(err, "bad size");
    if (w == 0 || h == 0) return true;  // empty texture (Unity dynamic font placeholder): nothing to write
    size_t W = (size_t)w, H = (size_t)h, n = W * H;
    if (fmt == FMT_RGBA32 || fmt == FMT_ARGB32 || fmt == FMT_RGB24 || fmt == FMT_ALPHA8) {
        size_t bpp = fmt == FMT_RGB24 ? 3 : fmt == FMT_ALPHA8 ? 1 : 4;
        if (len < n * bpp) return Fail(err, "data too short");
        for (size_t y = 0; y < H; y++) {
            const uint8_t* s = data + (H - 1 - y) * W * bpp;
            uint8_t* d = out + y * W * 4;
            for (size_t x = 0; x < W; x++, s += bpp, d += 4) {
                switch (fmt) {
                    case FMT_RGBA32: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; break;
                    case FMT_ARGB32: d[0] = s[1]; d[1] = s[2]; d[2] = s[3]; d[3] = s[0]; break;
                    case FMT_RGB24: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; break;
                    default: d[0] = d[1] = d[2] = 255; d[3] = s[0]; break;
                }
            }
        }
        return true;
    }
    if (fmt != FMT_DXT1 && fmt != FMT_DXT5 && fmt != FMT_BC7) return Fail(err, "texture format not supported");
    size_t bs = fmt == FMT_DXT1 ? 8 : 16;
    size_t bw = (W + 3) / 4, bh = (H + 3) / 4;
    if (len < bw * bh * bs) return Fail(err, "data too short");
    const uint8_t* p = data;
    uint8_t px[64];
    for (size_t by = 0; by < bh; by++) {
        for (size_t bx = 0; bx < bw; bx++, p += bs) {
            if (fmt == FMT_DXT1) Dxt1Block(p, px);
            else if (fmt == FMT_DXT5) Dxt5Block(p, px);
            else if (!Bc7Block(p, px)) return Fail(err, "BC7 mode 2 block not supported");
            // block row 0 is the image bottom: pixel row r of block row `by` lands at output y = H-1 - (by*4 + r)
            for (size_t r = 0; r < 4; r++) {
                size_t sy = by * 4 + r;
                if (sy >= H) break;
                size_t cx = bx * 4;
                size_t cnt = W - cx < 4 ? W - cx : 4;
                memcpy(out + ((H - 1 - sy) * W + cx) * 4, px + r * 16, cnt * 4);
            }
        }
    }
    return true;
}

}  // namespace texdec
