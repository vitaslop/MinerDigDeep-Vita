/* FW: PC content converter (origin: xna-games-collection/convert/xnb.c) */
/* XNB Texture2D reader (Xbox 360). See xnb.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "xnb.h"

typedef XnbStream Src;

static size_t src_read(Src *s, void *dst, size_t n) {
    size_t g = s->z ? lzx_read(s->z, dst, n) : s->rd(s->ud, dst, n);
    if (g != n) s->err = 1;
    return g;
}
static uint32_t rd_u8(Src *s) { uint8_t b = 0; src_read(s, &b, 1); return b; }
static uint32_t rd_u32(Src *s) { uint8_t b[4] = {0}; src_read(s, b, 4); return b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24); }
static uint32_t rd_v7(Src *s) {
    uint32_t v = 0; int sh = 0;
    for (;;) { uint32_t c = rd_u8(s); if (s->err) return 0; v |= (c & 0x7F) << sh; sh += 7; if (!(c & 0x80) || sh > 28) return v; }
}
static void skip(Src *s, uint32_t n) {
    uint8_t tmp[1024];
    while (n && !s->err) { uint32_t k = n < sizeof tmp ? n : (uint32_t)sizeof tmp; src_read(s, tmp, k); n -= k; }
}

const char *xnb_strerror(int c) {
    switch (c) {
    case XNB_OK: return "ok"; case XNB_ERR_IO: return "io/truncated"; case XNB_ERR_FORMAT: return "bad format";
    case XNB_ERR_UNSUPPORTED: return "unsupported"; case XNB_ERR_NOMEM: return "out of memory";
    case XNB_ERR_NOT_TEXTURE: return "primary asset is not Texture2D"; case XNB_ERR_LZX: return "lzx error";
    }
    return "?";
}

static XnbFormat map_format(int version, int32_t f) {
    if (version <= 4) {   /* XNA 3.1 SurfaceFormat */
        switch (f) { case 1: return XNB_FMT_COLOR; case 23: return XNB_FMT_BGR565; case 25: return XNB_FMT_BGRA5551;
                     case 26: return XNB_FMT_BGRA4444; case 28: return XNB_FMT_DXT1; case 30: return XNB_FMT_DXT3;
                     case 32: return XNB_FMT_DXT5; case 40: return XNB_FMT_ALPHA8; }
    } else {              /* XNA 4.0 SurfaceFormat */
        switch (f) { case 0: return XNB_FMT_COLOR; case 1: return XNB_FMT_BGR565; case 2: return XNB_FMT_BGRA5551;
                     case 3: return XNB_FMT_BGRA4444; case 4: return XNB_FMT_DXT1; case 5: return XNB_FMT_DXT3;
                     case 6: return XNB_FMT_DXT5; case 8: return XNB_FMT_NBYTE4; case 12: return XNB_FMT_ALPHA8; }
    }
    return XNB_FMT_UNKNOWN;
}

static int bits_per_block_or_px(XnbFormat f, int *block) {
    *block = 0;
    switch (f) {
    case XNB_FMT_COLOR: case XNB_FMT_NBYTE4: return 4;
    case XNB_FMT_BGR565: case XNB_FMT_BGRA5551: case XNB_FMT_BGRA4444: return 2;
    case XNB_FMT_ALPHA8: return 1;
    case XNB_FMT_DXT1: *block = 1; return 8;
    case XNB_FMT_DXT3: case XNB_FMT_DXT5: *block = 1; return 16;
    default: return 0;
    }
}

/* ---- Xbox 360 surface helpers ---- */
/* XGAddress2DTiledOffset: element index (x,y) -> linear element offset within a tiled surface.
 * w = width in elements aligned to 32, texelPitch = bytes per element (log2 handled by caller). */
static uint32_t tiled_offset(uint32_t x, uint32_t y, uint32_t w, uint32_t log2_bpp) {
    uint32_t macro = ((x >> 5) + (y >> 5) * (w >> 5)) << (log2_bpp + 7);
    uint32_t micro = (((x & 7) + ((y & 6) << 2)) << log2_bpp);
    uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15u) + ((y & 8) << (3 + log2_bpp)) + ((y & 1) << 4);
    return (((offset & ~511u) << 3) + ((offset & 448u) << 2) + (offset & 63u)
            + ((y & 16) << 7) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> log2_bpp;
}

static void swap16(uint8_t *p, size_t n) { for (size_t i = 0; i + 1 < n; i += 2) { uint8_t t = p[i]; p[i] = p[i + 1]; p[i + 1] = t; } }

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

/* ---- DXT decode ---- */
static void c565(uint32_t c, int *r, int *g, int *b) {
    int R = (c >> 11) & 31, G = (c >> 5) & 63, B = c & 31;
    *r = (R << 3) | (R >> 2); *g = (G << 2) | (G >> 4); *b = (B << 3) | (B >> 2);
}
static void color_block(const uint8_t *d, int dxt1, uint8_t pal[16][4]) {
    uint32_t c0 = d[0] | (d[1] << 8), c1 = d[2] | (d[3] << 8);
    uint32_t bits = d[4] | (d[5] << 8) | (d[6] << 16) | ((uint32_t)d[7] << 24);
    int r0, g0, b0, r1, g1, b1; c565(c0, &r0, &g0, &b0); c565(c1, &r1, &g1, &b1);
    int p[4][4];
    p[0][0] = r0; p[0][1] = g0; p[0][2] = b0; p[0][3] = 255;
    p[1][0] = r1; p[1][1] = g1; p[1][2] = b1; p[1][3] = 255;
    if (c0 > c1 || !dxt1) {
        p[2][0] = (2 * r0 + r1) / 3; p[2][1] = (2 * g0 + g1) / 3; p[2][2] = (2 * b0 + b1) / 3; p[2][3] = 255;
        p[3][0] = (r0 + 2 * r1) / 3; p[3][1] = (g0 + 2 * g1) / 3; p[3][2] = (b0 + 2 * b1) / 3; p[3][3] = 255;
    } else {
        p[2][0] = (r0 + r1) / 2; p[2][1] = (g0 + g1) / 2; p[2][2] = (b0 + b1) / 2; p[2][3] = 255;
        p[3][0] = p[3][1] = p[3][2] = p[3][3] = 0;
    }
    for (int i = 0; i < 16; i++) { int q = (bits >> (2 * i)) & 3; for (int k = 0; k < 4; k++) pal[i][k] = (uint8_t)p[q][k]; }
}
static void decode_dxt(XnbFormat f, uint32_t w, uint32_t h, const uint8_t *d, uint8_t *out) {
    uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, bsz = f == XNB_FMT_DXT1 ? 8 : 16;
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++, d += bsz) {
            uint8_t pal[16][4]; int alpha[16]; int have_a = 0;
            if (f == XNB_FMT_DXT1) color_block(d, 1, pal);
            else {
                color_block(d + 8, 0, pal); have_a = 1;
                if (f == XNB_FMT_DXT3) {
                    for (int i = 0; i < 16; i++) alpha[i] = ((d[i >> 1] >> ((i & 1) * 4)) & 15) * 17;
                } else {
                    int a0 = d[0], a1 = d[1], ap[8];
                    uint64_t ab = 0; for (int i = 0; i < 6; i++) ab |= (uint64_t)d[2 + i] << (8 * i);
                    ap[0] = a0; ap[1] = a1;
                    if (a0 > a1) for (int k = 1; k < 7; k++) ap[1 + k] = ((7 - k) * a0 + k * a1) / 7;
                    else { for (int k = 1; k < 5; k++) ap[1 + k] = ((5 - k) * a0 + k * a1) / 5; ap[6] = 0; ap[7] = 255; }
                    for (int i = 0; i < 16; i++) alpha[i] = ap[(ab >> (3 * i)) & 7];
                }
            }
            for (int i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < w && y < h) {
                    uint8_t *q = out + ((size_t)y * w + x) * 4;
                    q[0] = pal[i][0]; q[1] = pal[i][1]; q[2] = pal[i][2]; q[3] = have_a ? (uint8_t)alpha[i] : pal[i][3];
                }
            }
        }
}

static void expand_small(XnbFormat f, uint32_t n, const uint8_t *d, uint8_t *o) {
    for (uint32_t i = 0; i < n; i++, o += 4) {
        if (f == XNB_FMT_ALPHA8) { o[0] = o[1] = o[2] = 255; o[3] = d[i]; continue; }
        uint32_t c = d[2 * i] | (d[2 * i + 1] << 8);
        if (f == XNB_FMT_BGR565) { int r, g, b; c565(c, &r, &g, &b); o[0] = (uint8_t)r; o[1] = (uint8_t)g; o[2] = (uint8_t)b; o[3] = 255; }
        else if (f == XNB_FMT_BGRA4444) { o[0] = (uint8_t)(((c >> 8) & 15) * 17); o[1] = (uint8_t)(((c >> 4) & 15) * 17); o[2] = (uint8_t)((c & 15) * 17); o[3] = (uint8_t)((c >> 12) * 17); }
        else { int r = (c >> 10) & 31, g = (c >> 5) & 31, b = c & 31; o[0] = (uint8_t)((r << 3) | (r >> 2)); o[1] = (uint8_t)((g << 3) | (g >> 2)); o[2] = (uint8_t)((b << 3) | (b >> 2)); o[3] = (c >> 15) ? 255 : 0; }
    }
}

/* Stored 360 surface -> linear little-endian data. Measured on 6.5k real files: mip data is stored LINEAR
 * (never tiled), 16-bit words big-endian (DXT blocks, 565/5551/4444), Color as A,R,G,B bytes. XNB_UNTILE is
 * kept only as a debug switch for the Xenos 32x32 tiling. */
static uint8_t *surface_to_linear(uint8_t *raw, size_t rawlen, XnbFormat f, uint32_t w, uint32_t h, int flags, size_t *outlen, int pc, int version) {
    int block; int bpe = bits_per_block_or_px(f, &block);
    uint32_t ew = block ? (w + 3) / 4 : w, eh = block ? (h + 3) / 4 : h;   /* elements */
    size_t linear = (size_t)ew * eh * bpe;
    *outlen = rawlen;
    if (flags & XNB_RAW) return raw;
    if (pc) {   /* Windows XNB: little endian already; Color is B,G,R,A in 3.1, R,G,B,A in 4.0 */
        if (f == XNB_FMT_COLOR && version <= 4) for (size_t i = 0; i + 3 < rawlen; i += 4) { uint8_t t = raw[i]; raw[i] = raw[i + 2]; raw[i + 2] = t; }
        if (*outlen > linear) *outlen = linear;
        return raw;
    }
    if ((f == XNB_FMT_COLOR && version >= 5) || f == XNB_FMT_NBYTE4) {   /* FW: XNA 4.0 360 stores A,B,G,R -> R,G,B,A (NormalizedByte4: W,Z,Y,X) */
        for (size_t i = 0; i + 3 < rawlen; i += 4) { uint8_t a = raw[i], g = raw[i + 2]; raw[i] = raw[i + 3]; raw[i + 2] = raw[i + 1]; raw[i + 1] = g; raw[i + 3] = a; }
    } else if (f == XNB_FMT_COLOR) {   /* 3.1: A,R,G,B -> R,G,B,A */
        for (size_t i = 0; i + 3 < rawlen; i += 4) { uint8_t a = raw[i]; raw[i] = raw[i + 1]; raw[i + 1] = raw[i + 2]; raw[i + 2] = raw[i + 3]; raw[i + 3] = a; }
    } else if (bpe >= 2) swap16(raw, rawlen);
    if (flags & XNB_UNTILE) {
        uint32_t lg = bpe == 1 ? 0 : bpe == 2 ? 1 : bpe == 4 ? 2 : bpe == 8 ? 3 : 4;
        uint32_t aw = align_up(ew, 32), ah = align_up(eh, 32);
        if ((size_t)aw * ah * bpe <= rawlen) {
            uint8_t *lin = (uint8_t *)malloc(linear);
            if (!lin) { free(raw); return NULL; }
            for (uint32_t y = 0; y < eh; y++)
                for (uint32_t x = 0; x < ew; x++) {
                    size_t so = (size_t)tiled_offset(x, y, aw, lg) * bpe;
                    if (so + bpe > rawlen) { free(lin); free(raw); return NULL; }
                    memcpy(lin + ((size_t)y * ew + x) * bpe, raw + so, bpe);
                }
            free(raw); *outlen = linear; return lin;
        }
    }
    if (*outlen > linear) *outlen = linear;
    return raw;
}

/* one stored surface (msz bytes follow in the stream) -> out->pixels; out has version, src_format, width, height set */
static int read_surface(Src *s, uint32_t msz, int flags, XnbTexture *out) {
    int rc = XNB_OK;
    uint8_t *raw = (uint8_t *)malloc(msz ? msz : 1);
    if (!raw) return XNB_ERR_NOMEM;
    src_read(s, raw, msz);
    if (s->skip_mips) for (uint32_t m = 1; m < out->mips && !s->err; m++) skip(s, rd_u32(s));
    if (s->err) { rc = s->z && lzx_failed(s->z) ? XNB_ERR_LZX : XNB_ERR_IO; goto done; }
    out->peak_bytes += msz;
    int block; bits_per_block_or_px(out->src_format, &block);
    size_t lin_len;
    raw = surface_to_linear(raw, msz, out->src_format, out->width, out->height, flags, &lin_len, s->platform != 'x', s->version);
    if (!raw) { rc = XNB_ERR_NOMEM; goto done; }
    uint32_t ew = block ? (out->width + 3) / 4 : out->width, eh = block ? (out->height + 3) / 4 : out->height;
    int bpe = bits_per_block_or_px(out->src_format, &block);
    if (lin_len < (size_t)ew * eh * bpe) { rc = XNB_ERR_FORMAT; goto done; }
    if (block && (flags & XNB_PASS_DXT)) {
        out->format = out->src_format; out->pixels = raw; out->pixel_size = (size_t)ew * eh * bpe; raw = NULL;
    } else if (out->src_format == XNB_FMT_COLOR || out->src_format == XNB_FMT_NBYTE4) {
        /* FW: XNB5-NBYTE4: the runtime has no signed texture format: each signed byte s becomes (s / 127 + 1) / 2 of 255 */
        if (out->src_format == XNB_FMT_NBYTE4 && !(flags & XNB_RAW))
            for (size_t i = 0; i < (size_t)ew * eh * 4; i++) {
                int v = (int8_t)raw[i];
                if (v < -127) v = -127;
                raw[i] = (uint8_t)(((v + 127) * 255 + 127) / 254);
            }
        out->format = XNB_FMT_COLOR; out->pixels = raw; out->pixel_size = (size_t)ew * eh * 4; raw = NULL;
    } else {
        size_t on = (size_t)out->width * out->height * 4;
        uint8_t *px = (uint8_t *)malloc(on);
        if (!px) { rc = XNB_ERR_NOMEM; goto done; }
        if (block) decode_dxt(out->src_format, out->width, out->height, raw, px);
        else expand_small(out->src_format, out->width * out->height, raw, px);
        out->format = XNB_FMT_COLOR; out->pixels = px; out->pixel_size = on;
        out->peak_bytes += (uint32_t)on;
    }
done:
    free(raw);
    if (rc != XNB_OK) { free(out->pixels); out->pixels = NULL; }
    return rc;
}

/* Texture2D body (after the object type id): format, w, h, mips, then mip 0 size + data (mips 1.. are left unread
 * unless skip_mips; xnb_read_texture_level reads them). Shared by xnb_load_texture and sfont.c (SpriteFont texture). */
int xnb_read_texture_body(XnbStream *sp, int flags, XnbTexture *out) {
    Src *s = sp; int rc = XNB_OK;
    int32_t fmt = (int32_t)rd_u32(s);
    out->width = rd_u32(s); out->height = rd_u32(s); out->mips = rd_u32(s);
    uint32_t msz = rd_u32(s);
    if (s->err) { rc = s->z && lzx_failed(s->z) ? XNB_ERR_LZX : XNB_ERR_IO; return rc; }
    out->version = s->version; out->platform = s->platform; out->compressed = s->compressed;
    out->src_format = map_format(out->version, fmt);
    /* FW: XNB5-FLOAT: an Xbox 360 Single / Vector2 / Vector4 texture is not converted: the XNB is kept, the runtime's Texture2D reader loads it */
    if (out->src_format == XNB_FMT_UNKNOWN && s->platform == 'x' && s->version >= 5 && fmt >= 13 && fmt <= 15) return XNB_ERR_NOT_TEXTURE;
    if (out->src_format == XNB_FMT_UNKNOWN) { rc = XNB_ERR_UNSUPPORTED; return rc; }
    if (!out->width || !out->height || out->width > 16384 || out->height > 16384 || !out->mips || msz > (1u << 28)) { rc = XNB_ERR_FORMAT; return rc; }
    out->stored_size = msz;
    return read_surface(s, msz, flags, out);
}

/* format, size (cube: one edge) and mip count; reads nothing of the surfaces. Levels follow via xnb_read_texture_level. */
int xnb_read_surface_desc(XnbStream *sp, int is_cube, XnbTexture *top) {
    Src *s = sp;
    memset(top, 0, sizeof *top);
    int32_t fmt = (int32_t)rd_u32(s);
    top->width = rd_u32(s); top->height = is_cube ? top->width : rd_u32(s); top->mips = rd_u32(s);
    if (s->err) return xnb_stream_status(sp);
    top->version = s->version; top->platform = s->platform; top->compressed = s->compressed;
    top->src_format = map_format(top->version, fmt);
    if (top->src_format == XNB_FMT_UNKNOWN) return XNB_ERR_UNSUPPORTED;
    if (!top->width || !top->height || top->width > 16384 || top->height > 16384 || !top->mips || top->mips > 16) return XNB_ERR_FORMAT;
    return XNB_OK;
}

int xnb_read_texture_level(XnbStream *sp, int flags, const XnbTexture *top, uint32_t level, XnbTexture *out) {
    Src *s = sp;
    *out = *top;
    out->pixels = NULL; out->pixel_size = 0;
    out->width = top->width >> level ? top->width >> level : 1;
    out->height = top->height >> level ? top->height >> level : 1;
    uint32_t msz = rd_u32(s);
    if (s->err) return xnb_stream_status(sp);
    if (msz > (1u << 28)) return XNB_ERR_FORMAT;
    out->stored_size = msz;
    return read_surface(s, msz, flags, out);
}

/* ---- generic XNB stream: header, (LZX) body, type reader list, primary type id ---- */
uint32_t xnb_stream_u8(XnbStream *s) { return rd_u8(s); }
uint32_t xnb_stream_u32(XnbStream *s) { return rd_u32(s); }
uint32_t xnb_stream_v7(XnbStream *s) { return rd_v7(s); }
size_t xnb_stream_read(XnbStream *s, void *dst, size_t n) { return src_read(s, dst, n); }
int xnb_stream_status(const XnbStream *s) { return s->err ? (s->z && lzx_failed(s->z) ? XNB_ERR_LZX : XNB_ERR_IO) : XNB_OK; }

void xnb_stream_close(XnbStream *s) { if (s->z) lzx_close(s->z); s->z = NULL; free(s->names); s->names = NULL; }

const char *xnb_stream_name(const XnbStream *s, uint32_t i) { return s->names ? s->names + s->name_at[i] : s->rn[i]; }

/* FW: FW-XVC-KODU-UIMESH2: append name i (take bytes read, the rest still in the stream) to s->names */
static int keep_name(XnbStream *s, uint32_t i, const char *name, uint32_t take, uint32_t len) {
    char *p = (char *)realloc(s->names, s->nnames + len + 1);
    if (!p) return XNB_ERR_NOMEM;
    s->names = p; p += s->nnames;
    memcpy(p, name, take);
    if (len > take) src_read(s, p + take, len - take);
    p[len] = 0;
    s->name_at[i] = (uint32_t)s->nnames; s->nnames += (size_t)len + 1;
    return XNB_OK;
}

static int stream_open(XnbStream *s, XnbReadFn rd, void *ud, int keep) {
    uint8_t h[10];
    memset(s, 0, sizeof *s); s->rd = rd; s->ud = ud;
    if (rd(ud, h, 10) != 10) return XNB_ERR_IO;
    if (h[0] != 'X' || h[1] != 'N' || h[2] != 'B') return XNB_ERR_FORMAT;
    s->platform = h[3]; s->version = h[4];
    if (h[4] < 2 || h[4] > 5) return XNB_ERR_UNSUPPORTED;   /* v2 = XNA 2.0 (PC fonts), v4 = 3.1, v5 = 4.0 */
    if (h[3] != 'x' && h[3] != 'w' && h[3] != 'm') return XNB_ERR_FORMAT;
    if (h[5] & 0x40) return XNB_ERR_UNSUPPORTED;   /* LZ4 (MonoGame), not XNA */
    if (h[5] & 0x80) {
        uint8_t b[4]; if (rd(ud, b, 4) != 4) return XNB_ERR_IO;
        uint32_t dsz = b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24);
        s->compressed = 1;
        s->z = lzx_open(rd, ud, dsz);
        if (!s->z) return XNB_ERR_NOMEM;
    }
    s->nreaders = rd_v7(s);
    for (uint32_t i = 0; i < s->nreaders && !s->err; i++) {
        uint32_t len = rd_v7(s);
        char name[sizeof s->rn[0]]; uint32_t take = len < sizeof name - 1 ? len : (uint32_t)sizeof name - 1;
        if (len > 4096) { xnb_stream_close(s); return XNB_ERR_FORMAT; }
        src_read(s, name, take); name[take] = 0;
        if (keep && i < 32) { if (keep_name(s, i, name, take, len)) { xnb_stream_close(s); return XNB_ERR_NOMEM; } }
        else skip(s, len - take);
        rd_u32(s);
        if (i == 0) { size_t k = take < sizeof s->reader0 - 1 ? take : sizeof s->reader0 - 1; memcpy(s->reader0, name, k); s->reader0[k] = 0; }
        if (i < 32) { memcpy(s->rn[i], name, take + 1); s->nrn = i + 1; }
        if (strstr(name, "NullableReader")) s->has_nullable = 1;
    }
    s->nshared = rd_v7(s);           /* shared resource count */
    s->primary_id = rd_v7(s);        /* primary object type id */
    if (s->err) { int rc = xnb_stream_status(s); xnb_stream_close(s); return rc; }
    return XNB_OK;
}
int xnb_stream_open(XnbStream *s, XnbReadFn rd, void *ud) { return stream_open(s, rd, ud, 0); }
int xnb_stream_open_names(XnbStream *s, XnbReadFn rd, void *ud) { return stream_open(s, rd, ud, 1); }

int xnb_load_texture(XnbReadFn rd, void *ud, int flags, XnbTexture *out) {
    XnbStream s; int rc;
    memset(out, 0, sizeof *out);
    rc = xnb_stream_open(&s, rd, ud);
    out->platform = s.platform; out->version = s.version; out->compressed = s.compressed;
    if (rc != XNB_OK) return rc;
    if (s.compressed) out->peak_bytes = 65536 + 65568 + 16384;
    if (s.primary_id != 1 || !strstr(s.reader0, "Texture2DReader")) rc = XNB_ERR_NOT_TEXTURE;
    else rc = xnb_read_texture_body(&s, flags, out);
    xnb_stream_close(&s);
    return rc;
}

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

int xnb_load_texture_file(const char *path, int flags, XnbTexture *out) {
    FILE *f = xc_fopen_in(path);
    if (!f) return XNB_ERR_IO;
    int rc = xnb_load_texture(file_rd, f, flags, out);
    fclose(f);
    return rc;
}

void xnb_free_texture(XnbTexture *t) { free(t->pixels); t->pixels = NULL; }
