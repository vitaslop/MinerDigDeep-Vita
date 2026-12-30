// FW: xvc DXT encoder and XDXT/XDXL writer, per-file texture override (origin: new)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xvc_dxt.h"
#include "xvc_kind.h"
#include "xvc_lz4.h"

static void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint16_t to565(const int* c) { return (uint16_t)(((c[0] * 31 + 127) / 255) << 11 | ((c[1] * 63 + 127) / 255) << 5 | ((c[2] * 31 + 127) / 255)); }
static void from565(uint16_t v, int* c) {
    int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    c[0] = (r << 3) | (r >> 2);
    c[1] = (g << 2) | (g >> 4);
    c[2] = (b << 3) | (b >> 2);
}

/* 4x4 pixels (px[16][4]) -> 8 bytes, 4-colour mode: bounding box endpoints, nearest palette index */
static void color_block(const int px[16][4], uint8_t* out) {
    int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) {
            if (px[i][k] < lo[k]) lo[k] = px[i][k];
            if (px[i][k] > hi[k]) hi[k] = px[i][k];
        }
    for (int k = 0; k < 3; k++) { /* inset the box a little: the extremes are rare */
        int d = (hi[k] - lo[k]) / 16;
        lo[k] += d;
        hi[k] -= d;
    }
    uint16_t c0 = to565(hi), c1 = to565(lo);
    uint32_t idx = 0;
    if (c0 < c1) { uint16_t t = c0; c0 = c1; c1 = t; }
    if (c0 != c1) {
        int pal[4][3];
        from565(c0, pal[0]);
        from565(c1, pal[1]);
        for (int k = 0; k < 3; k++) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
        }
        for (int i = 0; i < 16; i++) {
            int best = 0, bd = 1 << 30;
            for (int j = 0; j < 4; j++) {
                int d = 0;
                for (int k = 0; k < 3; k++) d += (px[i][k] - pal[j][k]) * (px[i][k] - pal[j][k]);
                if (d < bd) { bd = d; best = j; }
            }
            idx |= (uint32_t)best << (2 * i);
        }
    }
    out[0] = (uint8_t)c0; out[1] = (uint8_t)(c0 >> 8);
    out[2] = (uint8_t)c1; out[3] = (uint8_t)(c1 >> 8);
    put32(out + 4, idx);
}

/* 8 bytes of DXT5 alpha: a0 = max, a1 = min (8-value mode) */
static void alpha_block(const int px[16][4], uint8_t* out) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; i++) {
        if (px[i][3] < lo) lo = px[i][3];
        if (px[i][3] > hi) hi = px[i][3];
    }
    out[0] = (uint8_t)hi;
    out[1] = (uint8_t)lo;
    uint64_t bits = 0;
    if (hi != lo) {
        int pal[8] = { hi, lo };
        for (int j = 1; j < 7; j++) pal[j + 1] = ((7 - j) * hi + j * lo) / 7;
        for (int i = 0; i < 16; i++) {
            int best = 0, bd = 1 << 30;
            for (int j = 0; j < 8; j++) {
                int d = px[i][3] - pal[j];
                if (d < 0) d = -d;
                if (d < bd) { bd = d; best = j; }
            }
            bits |= (uint64_t)best << (3 * i);
        }
    }
    for (int i = 0; i < 6; i++) out[2 + i] = (uint8_t)(bits >> (8 * i));
}

int xvc_dxt_opaque(const uint8_t* rgba, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (rgba[i * 4 + 3] != 255) return 0;
    return 1;
}

uint8_t* xvc_dxt_encode(const uint8_t* rgba, uint32_t w, uint32_t h, int* fmt, size_t* len) {
    if (!w || !h) return NULL;
    const int f = xvc_dxt_opaque(rgba, (size_t)w * h) ? 1 : 5;
    uint8_t* out = xvc_dxt_encode_as(rgba, w, h, f, len);
    if (out) *fmt = f;
    return out;
}

uint8_t* xvc_dxt_encode_as(const uint8_t* rgba, uint32_t w, uint32_t h, int fmt, size_t* len) {
    if (!w || !h || (fmt != 1 && fmt != 5)) return NULL;
    const int opaque = fmt == 1;
    uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
    size_t bs = opaque ? 8 : 16;
    uint8_t* out = (uint8_t*)malloc((size_t)bw * bh * bs);
    if (!out) return NULL;
    uint8_t* o = out;
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++) {
            int px[16][4];
            for (int i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (uint32_t)(i & 3), y = by * 4 + (uint32_t)(i >> 2);
                if (x >= w) x = w - 1;
                if (y >= h) y = h - 1;
                const uint8_t* p = rgba + ((size_t)y * w + x) * 4;
                for (int k = 0; k < 4; k++) px[i][k] = p[k];
            }
            if (!opaque) { alpha_block(px, o); o += 8; }
            color_block(px, o);
            o += 8;
        }
    *len = (size_t)(o - out);
    return out;
}

/* 4x4 pixels with transparency -> 8 bytes, 3-colour mode (c0 <= c1): index 3 = transparent for alpha below 128 */
static void punch_block(const int px[16][4], uint8_t* out) {
    int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 }, seen = 0;
    for (int i = 0; i < 16; i++) {
        if (px[i][3] < 128) continue;
        seen = 1;
        for (int k = 0; k < 3; k++) {
            if (px[i][k] < lo[k]) lo[k] = px[i][k];
            if (px[i][k] > hi[k]) hi[k] = px[i][k];
        }
    }
    uint16_t c0 = seen ? to565(lo) : 0, c1 = seen ? to565(hi) : 0;
    if (c0 > c1) { uint16_t t = c0; c0 = c1; c1 = t; }
    int pal[3][3];
    from565(c0, pal[0]);
    from565(c1, pal[1]);
    for (int k = 0; k < 3; k++) pal[2][k] = (pal[0][k] + pal[1][k]) / 2;
    uint32_t idx = 0;
    for (int i = 0; i < 16; i++) {
        int best = 3, bd = 1 << 30;
        if (px[i][3] >= 128)
            for (int j = 0; j < 3; j++) {
                int d = 0;
                for (int k = 0; k < 3; k++) d += (px[i][k] - pal[j][k]) * (px[i][k] - pal[j][k]);
                if (d < bd) { bd = d; best = j; }
            }
        idx |= (uint32_t)best << (2 * i);
    }
    out[0] = (uint8_t)c0; out[1] = (uint8_t)(c0 >> 8);
    out[2] = (uint8_t)c1; out[3] = (uint8_t)(c1 >> 8);
    put32(out + 4, idx);
}

uint8_t* xvc_dxt_encode_punch(const uint8_t* rgba, uint32_t w, uint32_t h, size_t* len) {
    uint8_t* out = xvc_dxt_encode_as(rgba, w, h, 1, len);
    if (!out) return NULL;
    uint8_t* o = out;
    for (uint32_t by = 0; by < (h + 3) / 4; by++)
        for (uint32_t bx = 0; bx < (w + 3) / 4; bx++, o += 8) {
            int px[16][4], clear = 0;
            for (int i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (uint32_t)(i & 3), y = by * 4 + (uint32_t)(i >> 2);
                if (x >= w) x = w - 1;
                if (y >= h) y = h - 1;
                const uint8_t* p = rgba + ((size_t)y * w + x) * 4;
                for (int k = 0; k < 4; k++) px[i][k] = p[k];
                clear |= p[3] < 128;
            }
            if (clear) punch_block(px, o);
        }
    return out;
}

uint8_t* xvc_dxt_pack(uint32_t w,uint32_t h, int fmt, const uint8_t* blocks, size_t len, int lz4, size_t* out_len, int* is_xdxl) {
    *is_xdxl = 0;
    uint8_t* f = (uint8_t*)malloc(24 + xvc_lz4_bound(len));
    if (!f) return NULL;
    put32(f, XVC_XDXT_MAGIC);
    put32(f + 4, w);
    put32(f + 8, h);
    put32(f + 12, (uint32_t)fmt);
    put32(f + 16, 1);
    if (lz4) {
        size_t n = xvc_lz4_compress(blocks, len, f + 24, xvc_lz4_bound(len));
        if (n && 24 + n < 20 + len) {
            put32(f, XVC_XDXL_MAGIC);
            put32(f + 20, (uint32_t)len);
            *out_len = 24 + n;
            *is_xdxl = 1;
            return f;
        }
    }
    memcpy(f + 20, blocks, len);
    *out_len = 20 + len;
    return f;
}

/* 0 written, 1 format not handled (caller writes .xtex), -1 write error. Decoded (Color) or pass-through DXT1/DXT5 blocks. */
int xvc_write_dxt(XvcCtx* c, const XnbTexture* t, int lz4) {
    uint8_t* blocks = NULL;
    const uint8_t* b = t->pixels;
    size_t len = t->pixel_size;
    int fmt;
    if (t->format == XNB_FMT_DXT1) fmt = 1;
    else if (t->format == XNB_FMT_DXT5) fmt = 5;
    else if (t->format == XNB_FMT_COLOR) {
        if (t->pixel_size < (size_t)t->width * t->height * 4) return 1;
        blocks = xvc_dxt_encode(t->pixels, t->width, t->height, &fmt, &len);
        if (!blocks) return -1;
        b = blocks;
    } else return 1;
    size_t want = (size_t)((t->width + 3) / 4) * ((t->height + 3) / 4) * (fmt == 1 ? 8 : 16);
    if (len < want) { free(blocks); return 1; }
    size_t n;
    int xdxl;
    uint8_t* img = xvc_dxt_pack(t->width, t->height, fmt, b, want, lz4, &n, &xdxl);
    free(blocks);
    if (!img) return -1;
    const char* out = xvc_out(c, xdxl ? ".dxl" : ".dxt");
    FILE* f = out ? xvc_fopen_out(out, "wb") : NULL;
    int ok = f && fwrite(img, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    free(img);
    return ok ? 0 : -1;
}

/* Copies override_dir/<source path without extension>.{xtex,dxt,dxl} over the output. 0 copied, 1 none there, -1 error */
int xvc_texture_override(XvcCtx* c) {
    const XvcTexOpt* o = xvc_texopt(c);
    if (!o || !o->override_dir || !*o->override_dir) return 1;
    char p[1100];
    snprintf(p, sizeof p, "%s/%s", o->override_dir, xvc_out_rel(c)); // FW: FW-XVC-STRIP-PREFIX: the output path (= xvc_rel when off)
    char *dot = strrchr(p, '.'), *sl = strrchr(p, '/');
    if (dot && dot > sl) *dot = 0;
    size_t base = strlen(p);
    static const char* const ext[3] = { ".xtex", ".dxt", ".dxl" };
    for (int i = 0; i < 3; i++) {
        snprintf(p + base, sizeof p - base, "%s", ext[i]);
        FILE* in = fopen(p, "rb");
        if (!in) continue;
        const char* out = xvc_out(c, ext[i]);
        FILE* f = out ? xvc_fopen_out(out, "wb") : NULL;
        int ok = f != NULL;
        char buf[4096];
        size_t n;
        while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, f) == n;
        if (f && fclose(f)) ok = 0;
        fclose(in);
        return ok ? 0 : -1;
    }
    return 1;
}
