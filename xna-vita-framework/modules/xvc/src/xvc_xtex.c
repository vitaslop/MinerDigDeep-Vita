// FW: .xtex writer shared by the texture and sprite sheet kinds (origin: tools/xna_convert/convert_main.c)
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#ifdef XVC_LIBDEFLATE
#include <libdeflate.h>
#endif
#include "xvc_kind.h"
#include "xc_io.h"
#include "xvc_dxt.h"

int xvc_xtex_level = 6; // FW: xvc texture pack level (runtime option, default = old output)

static size_t file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }
/* pc formats only: Color, or DXT blocks as XNB_PASS_DXT keeps them */
static size_t level_bytes(XnbFormat f, uint32_t w, uint32_t h) {
    if (f == XNB_FMT_COLOR) return (size_t)w * h * 4;
    return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (f == XNB_FMT_DXT1 ? 8 : 16);
}
/* FW: FW-XVC-DXT-IN-XTEX: a full Color level 0 the DXT mode encodes (sizes a multiple of 4, as XNA requires of DXT surfaces) */
static int dxt_fits(const XnbTexture* t) {
    return t->format == XNB_FMT_COLOR && t->width && t->height && !(t->width & 3) && !(t->height & 3) &&
           t->pixel_size >= (size_t)t->width * t->height * 4;
}

/* compress2 at level 6 in 64 KB pieces (same bytes, no second copy of the pixels). 1 = written and at least a tenth
 * smaller, 0 = not worth it, -1 = write error */
static int pack(FILE* f, const XnbTexture* tx) {
    size_t limit = tx->pixel_size - tx->pixel_size / 10, total = 0;
    uint32_t h[6] = { 0x315A5458u /* "XTZ1" */, tx->width, tx->height, (uint32_t)tx->format, 0, (uint32_t)tx->pixel_size };
#ifdef XVC_LIBDEFLATE
    /* FW: FW-XVC-LIBDEFLATE: one call into a buffer of limit - 1 bytes; no buffer or compressor = the zlib path below */
    if (limit > 1 && tx->pixel_size <= XVC_LIBDEFLATE_MAX) {
        struct libdeflate_compressor* ld = libdeflate_alloc_compressor(xvc_xtex_level);
        uint8_t* whole = ld ? (uint8_t*)malloc(limit - 1) : NULL;
        if (whole) {
            const size_t n = libdeflate_zlib_compress(ld, tx->pixels, tx->pixel_size, whole, limit - 1);
            h[4] = (uint32_t)n;
            const int r = !n ? 0 : fwrite(h, 4, 6, f) == 6 && fwrite(whole, 1, n, f) == n ? 1 : -1;
            free(whole);
            libdeflate_free_compressor(ld);
            return r;
        }
        libdeflate_free_compressor(ld); /* NULL is allowed */
    }
#endif
    static const size_t CHUNK = 1u << 16;
    z_stream z;
    memset(&z, 0, sizeof z);
    uint8_t* out = (uint8_t*)malloc(CHUNK);
    if (!out || deflateInit(&z, xvc_xtex_level) != Z_OK) { free(out); return 0; }
    z.next_in = (Bytef*)tx->pixels;
    z.avail_in = (uInt)tx->pixel_size;
    int rc = fwrite(h, 4, 6, f) == 6 ? 0 : -1, end = Z_OK;
    while (!rc && end == Z_OK) {
        z.next_out = out;
        z.avail_out = (uInt)CHUNK;
        end = deflate(&z, Z_FINISH);
        size_t n = CHUNK - z.avail_out;
        total += n;
        if (total >= limit) break;
        if (fwrite(out, 1, n, f) != n) rc = -1;
    }
    deflateEnd(&z);
    free(out);
    if (rc) return -1;
    if (end != Z_STREAM_END || total >= limit) return 0;
    h[4] = (uint32_t)total;
    return !fseek(f, 0, SEEK_SET) && fwrite(h, 4, 6, f) == 6 ? 1 : -1;
}

int xvc_mip_levels(uint32_t w, uint32_t h) {
    int n = 1;
    for (uint32_t m = w > h ? w : h; m > 1; m >>= 1) n++;
    return n;
}

/* FW: FW-XVC-DXT-IN-XTEX: 1 when levels 1.. of a Color chain hold no alpha below 255. A second read of the small levels, asked
 * only when level 0 is opaque; unreadable = 0, so the chain is written as DXT5, which keeps any alpha. */
static int lower_levels_opaque(const char* in, uint32_t levels) {
    FILE* src = xc_fopen_in(in);
    if (!src) return 0;
    XnbStream s;
    XnbTexture top, lv;
    memset(&top, 0, sizeof top);
    int opened = xnb_stream_open(&s, file_rd, src) == XNB_OK;
    int ok = opened && s.primary_id == 1 && xnb_read_texture_body(&s, XNB_PASS_DXT, &top) == XNB_OK;
    for (uint32_t l = 1; ok && l < levels; l++) {
        if (xnb_read_texture_level(&s, XNB_PASS_DXT, &top, l, &lv) != XNB_OK) { ok = 0; break; }
        ok = lv.pixel_size >= (size_t)lv.width * lv.height * 4 && xvc_dxt_opaque(lv.pixels, (size_t)lv.width * lv.height);
        xnb_free_texture(&lv);
    }
    xnb_free_texture(&top);
    if (opened) xnb_stream_close(&s);
    fclose(src);
    return ok;
}

/* one pass over the XNB, one level in memory: 0 written, 1 chain unreadable, 2 (packed only) not worth it, -1 write error */
/* FW: FW-PASS-D17: pre != NULL = the caller already opened the stream and read level 0 into *pretop (same flags); its pixels are
 * freed here and the stream is left open for the caller to close. */
static int write_chain_x(const char* in, const char* out, int packed, int enc, XnbStream* pre, XnbTexture* pretop) {
    FILE* src = pre ? NULL : xc_fopen_in(in);
    if (!pre && !src) return 1;
    XnbStream s;
    XnbTexture top, lv;
    memset(&top, 0, sizeof top);
    int rc = 1, opened = 1;
    if (pre) { s = *pre; top = *pretop; } else opened = xnb_stream_open(&s, file_rd, src) == XNB_OK;
    static const size_t CHUNK = 1u << 16;
    z_stream z;
    memset(&z, 0, sizeof z);
    uint8_t* buf = NULL;
    FILE* f = NULL;
    int zopen = 0;
#ifdef XVC_LIBDEFLATE
    /* FW: FW-XVC-LIBDEFLATE: the levels are gathered in chain_w and packed in one call into pack_w */
    struct libdeflate_compressor* ld = NULL;
    uint8_t *chain_w = NULL, *pack_w = NULL;
    size_t at = 0;
#endif
    if (!opened || (!pre && (s.primary_id != 1 || xnb_read_texture_body(&s, XNB_PASS_DXT, &top) != XNB_OK))) goto done;
    uint32_t levels = top.mips;
    /* FW: FW-XVC-DXT-IN-XTEX: enc = a Color chain is written as blocks, every level in the format level 0 picks */
    /* DXT1 only when EVERY level is opaque: authored alpha below an opaque level 0 would be lost */
    const int efmt = enc && dxt_fits(&top)
        ? (xvc_dxt_opaque(top.pixels, (size_t)top.width * top.height) && lower_levels_opaque(in, top.mips) ? 1 : 5) : 0;
    const XnbFormat of = efmt == 1 ? XNB_FMT_DXT1 : efmt == 5 ? XNB_FMT_DXT5 : top.format;
    size_t raw = efmt ? level_bytes(of, top.width, top.height) : top.pixel_size, total = 0;
    for (uint32_t l = 1; l < levels; l++) { /* sizes as the runtime computes them */
        uint32_t w = top.width >> l ? top.width >> l : 1, h = top.height >> l ? top.height >> l : 1;
        raw += level_bytes(of, w, h);
    }
    if (top.pixel_size != level_bytes(top.format, top.width, top.height)) goto done;
#ifdef XVC_LIBDEFLATE
    if (packed && raw > 10 && raw <= XVC_LIBDEFLATE_MAX / 2) {
        ld = libdeflate_alloc_compressor(xvc_xtex_level);
        chain_w = ld ? (uint8_t*)malloc(raw) : NULL;
        pack_w = chain_w ? (uint8_t*)malloc(raw - raw / 10 - 1) : NULL;
        if (!pack_w) { free(chain_w); chain_w = NULL; } /* no memory: stream with zlib */
    }
    if (packed && !chain_w)
#else
    if (packed)
#endif
    {
        buf = (uint8_t*)malloc(CHUNK);
        if (!buf || !(zopen = deflateInit(&z, xvc_xtex_level) == Z_OK)) { rc = 2; goto done; }
    }
    uint32_t hd[7] = { packed ? 0x4D5A5458u /* "XTZM" */ : 0x314D5458u /* "XTM1" */, top.width, top.height, (uint32_t)of,
                       levels, packed ? 0 : (uint32_t)raw, (uint32_t)raw };
    size_t nh = packed ? 7 : 6;
    if (!packed) hd[5] = (uint32_t)raw; /* XTM1 has no compSize */
    f = xvc_fopen_out(out, "wb");
    if (!f || fwrite(hd, 4, nh, f) != nh) { rc = -1; goto done; }
    size_t limit = raw - raw / 10;
    for (uint32_t l = 0; l < levels; l++) {
        if (l && (xnb_read_texture_level(&s, XNB_PASS_DXT, &top, l, &lv) != XNB_OK)) goto done;
        const XnbTexture* t = l ? &lv : &top;
        size_t n = level_bytes(t->format, t->width, t->height);
        int bad = t->pixel_size < n ? 1 : 0;
        const uint8_t* data = t->pixels;
        uint8_t* blk = NULL;
        if (!bad && efmt) { /* this level's blocks (a quarter or an eighth of its pixels); n becomes their size */
            size_t bl = 0;
            blk = xvc_dxt_encode_as(t->pixels, t->width, t->height, efmt, &bl);
            n = level_bytes(of, t->width, t->height);
            if (!blk || bl != n) bad = -1;
            else data = blk;
        }
        if (!bad && !packed && fwrite(data, 1, n, f) != n) bad = -1;
#ifdef XVC_LIBDEFLATE
        if (!bad && chain_w) {
            if (n > raw - at) bad = -1;
            else { memcpy(chain_w + at, data, n); at += n; }
        }
        if (!bad && packed && !chain_w) {
#else
        if (!bad && packed) {
#endif
            z.next_in = (Bytef*)data;
            z.avail_in = (uInt)n;
            int end = Z_OK;
            do {
                z.next_out = buf;
                z.avail_out = (uInt)CHUNK;
                end = deflate(&z, l + 1 == levels ? Z_FINISH : Z_NO_FLUSH);
                size_t got = CHUNK - z.avail_out;
                total += got;
                if (total >= limit) bad = 2;
                else if (fwrite(buf, 1, got, f) != got) bad = -1;
            } while (!bad && end != Z_STREAM_END && (z.avail_in || !z.avail_out || l + 1 == levels));
        }
        free(blk);
        if (l) xnb_free_texture(&lv); else xnb_free_texture(&top);
        if (bad) { rc = bad; goto done; }
    }
#ifdef XVC_LIBDEFLATE
    if (chain_w) {
        total = libdeflate_zlib_compress(ld, chain_w, at, pack_w, raw - raw / 10 - 1);
        if (!total) { rc = 2; goto done; }
        if (fwrite(pack_w, 1, total, f) != total) { rc = -1; goto done; }
    }
#endif
    if (packed) {
        hd[5] = (uint32_t)total;
        if (fseek(f, 0, SEEK_SET) || fwrite(hd, 4, nh, f) != nh) { rc = -1; goto done; }
    }
    rc = 0;
done:
    if (f && fclose(f) && !rc) rc = -1;
    if (zopen) deflateEnd(&z);
    free(buf);
#ifdef XVC_LIBDEFLATE
    libdeflate_free_compressor(ld);
    free(chain_w);
    free(pack_w);
#endif
    xnb_free_texture(&top);
    if (pre) { *pre = s; pretop->pixels = NULL; }
    else if (opened) xnb_stream_close(&s);
    if (src) fclose(src);
    return rc;
}
static int write_chain(const char* in, const char* out, int packed, int enc) { return write_chain_x(in, out, packed, enc, NULL, NULL); }

static int chain_pre(const char* in, const char* out, int enc, XnbStream* pre, XnbTexture* top) {
    if (!out) { if (top) xnb_free_texture(top); return -1; }
    int rc = write_chain_x(in, out, 1, enc, pre, top);
    return rc == 2 ? write_chain(in, out, 0, enc) : rc;
}
static int chain(const char* in, const char* out, int enc) { return chain_pre(in, out, enc, NULL, NULL); }

/* FW: FW-PASS-D17: xnb_load_texture_file (XNB_PASS_DXT) and, when try_chain is set and level 0 heads a full chain, xvc_write_xtex_mips[_dxt]
 * over the SAME stream (try_chain 2 = only for a DXT1/DXT5 texture): level 0 is decoded once, not twice. Returns the xnb code of the load (< 0 = failed, *t unset). On XNB_OK
 * *w = the chain result (0 written, -1 write error: *t has dimensions only) or 1 = not written, *t holds level 0 (a chain
 * unreadable below level 0 re-reads it as before). Output bytes are those of the old two-step path. */
int xvc_load_texture_chain(XvcCtx* c, int enc, int try_chain, XnbTexture* t, int* w) {
    const char* in = xvc_in(c);
    FILE* src = xc_fopen_in(in);
    XnbStream s;
    memset(t, 0, sizeof *t);
    *w = 1;
    if (!src) return XNB_ERR_IO;
    int rc = xnb_stream_open(&s, file_rd, src);
    t->platform = s.platform; t->version = s.version; t->compressed = s.compressed;
    if (rc != XNB_OK) { fclose(src); return rc; }
    if (s.compressed) t->peak_bytes = 65536 + 65568 + 16384;
    if (s.primary_id != 1 || !strstr(s.reader0, "Texture2DReader")) rc = XNB_ERR_NOT_TEXTURE;
    else rc = xnb_read_texture_body(&s, XNB_PASS_DXT, t);
    if (rc == XNB_OK && try_chain && (try_chain != 2 || t->format == XNB_FMT_DXT1 || t->format == XNB_FMT_DXT5) &&
        t->mips > 1 && t->mips == (uint32_t)xvc_mip_levels(t->width, t->height)) {
        *w = chain_pre(in, xvc_out(c, ".xtex"), enc, &s, t); /* xvc_out claims a temp slot: only when a chain is written, as before */
        if (*w == 1) { /* damaged below level 0: level 0 again, as the default path does */
            xnb_stream_close(&s);
            fclose(src);
            return xnb_load_texture_file(in, XNB_PASS_DXT, t);
        }
    }
    xnb_stream_close(&s);
    fclose(src);
    return rc;
}
int xvc_write_xtex_mips(const char* in, const char* out) { return chain(in, out, 0); }
int xvc_write_xtex_mips_dxt(const char* in, const char* out) { return chain(in, out, 1); }

/* FW: FW-TEXMIP-DXT: half size, 2x2 box in place (a side of 1 stays 1). weigh = colours count by their alpha, so the black of
 * punch-through pixels does not darken the edges; else a plain average (XNA textures are premultiplied) */
static void halve(uint8_t* p, uint32_t* w, uint32_t* h, int weigh) {
    const uint32_t sw = *w, sh = *h, dw = sw > 1 ? sw / 2 : 1, dh = sh > 1 ? sh / 2 : 1;
    for (uint32_t y = 0; y < dh; y++)
        for (uint32_t x = 0; x < dw; x++) {
            unsigned sum[4] = { 0 }, total = 0;
            for (int i = 0; i < 4; i++) {
                uint32_t sx = 2 * x + (i & 1), sy = 2 * y + (i >> 1);
                if (sx >= sw) sx = sw - 1;
                if (sy >= sh) sy = sh - 1;
                const uint8_t* s = p + ((size_t)sy * sw + sx) * 4;
                const unsigned a = weigh ? s[3] : 1;
                for (int k = 0; k < 3; k++) sum[k] += s[k] * a;
                sum[3] += s[3];
                total += a;
            }
            uint8_t* d = p + ((size_t)y * dw + x) * 4; /* never ahead of the pixels still to be read */
            for (int k = 0; k < 3; k++) d[k] = (uint8_t)(total ? (sum[k] + total / 2) / total : 0);
            d[3] = (uint8_t)((sum[3] + 2) / 4);
        }
    *w = dw;
    *h = dh;
}

int xvc_write_xtex_dxtmips(XvcCtx* c, const XnbTexture* top) {
    uint32_t w = top->width, h = top->height;
    const XnbFormat fm = top->format;
    if (top->mips != 1 || (fm != XNB_FMT_DXT1 && fm != XNB_FMT_DXT5) || !w || !h || (w & (w - 1)) || (h & (h - 1)) ||
        w > 4096 || h > 4096 || (w == 1 && h == 1) || top->pixel_size < level_bytes(fm, w, h))
        return 1;
    XnbTexture rgba;
    if (xnb_load_texture_file(xvc_in(c), 0, &rgba) != XNB_OK) return 1;
    if (rgba.format != XNB_FMT_COLOR || rgba.width != w || rgba.height != h || rgba.pixel_size < (size_t)w * h * 4) {
        xnb_free_texture(&rgba);
        return 1;
    }
    const uint32_t levels = (uint32_t)xvc_mip_levels(w, h);
    size_t raw = 0;
    for (uint32_t l = 0; l < levels; l++) raw += level_bytes(fm, w >> l ? w >> l : 1, h >> l ? h >> l : 1);
    const int punch = fm == XNB_FMT_DXT1 && !xvc_dxt_opaque(rgba.pixels, (size_t)w * h);
    uint8_t* chain_b = (uint8_t*)malloc(raw);
    int ok = chain_b != NULL;
    size_t at = 0;
    if (ok) {
        at = level_bytes(fm, w, h);
        memcpy(chain_b, top->pixels, at); /* level 0 = the authored blocks, untouched */
    }
    uint32_t lw = w, lh = h;
    for (uint32_t l = 1; ok && l < levels; l++) {
        halve(rgba.pixels, &lw, &lh, punch);
        size_t n = 0;
        uint8_t* b = punch ? xvc_dxt_encode_punch(rgba.pixels, lw, lh, &n)
                           : xvc_dxt_encode_as(rgba.pixels, lw, lh, fm == XNB_FMT_DXT1 ? 1 : 5, &n);
        ok = b && n == level_bytes(fm, lw, lh) && at + n <= raw;
        if (ok) { memcpy(chain_b + at, b, n); at += n; }
        free(b);
    }
    xnb_free_texture(&rgba);
    uLongf zn = ok ? compressBound((uLong)raw) : 0;
    uint8_t* z = ok ? (uint8_t*)malloc(zn) : NULL;
#ifdef XVC_LIBDEFLATE
    /* FW: FW-XVC-LIBDEFLATE: the chain is already whole here; z (compressBound) takes the output */
    struct libdeflate_compressor* ld = z && raw > 10 && raw <= XVC_LIBDEFLATE_MAX ? libdeflate_alloc_compressor(xvc_xtex_level) : NULL;
    if (ld) zn = (uLongf)libdeflate_zlib_compress(ld, chain_b, raw, z, raw - raw / 10 - 1);
    const int packed = ld ? zn != 0 : z && compress2(z, &zn, chain_b, (uLong)raw, xvc_xtex_level) == Z_OK && zn < raw - raw / 10;
    libdeflate_free_compressor(ld);
#else
    const int packed = z && compress2(z, &zn, chain_b, (uLong)raw, xvc_xtex_level) == Z_OK && zn < raw - raw / 10;
#endif
    const char* out = ok ? xvc_out(c, ".xtex") : NULL;
    FILE* f = out ? xvc_fopen_out(out, "wb") : NULL;
    ok = f != NULL;
    if (ok) {
        uint32_t hd[7] = { 0x4D5A5458u /* "XTZM" */, w, h, (uint32_t)fm, levels, (uint32_t)zn, (uint32_t)raw };
        if (!packed) { hd[0] = 0x314D5458u /* "XTM1" */; hd[5] = (uint32_t)raw; }
        const size_t nh = packed ? 7 : 6, n = packed ? (size_t)zn : raw;
        ok = fwrite(hd, 4, nh, f) == nh && fwrite(packed ? z : chain_b, 1, n, f) == n;
        if (fclose(f)) ok = 0;
    }
    free(z);
    free(chain_b);
    return ok ? 0 : -1;
}

int xvc_write_xtex(const XnbTexture* tx, const char* out) {
    FILE* f = out ? xvc_fopen_out(out, "wb") : NULL;
    if (!f) return -1;
    int packed = pack(f, tx), ok = packed > 0;
    if (!packed) {
        uint32_t h[5] = { 0x31585458u /* "XTX1" */, tx->width, tx->height, (uint32_t)tx->format, (uint32_t)tx->pixel_size };
        ok = !fclose(f) && (f = xvc_fopen_out(out, "wb")) != NULL;
        if (!ok) return -1;
        ok = fwrite(h, 4, 5, f) == 5 && fwrite(tx->pixels, 1, tx->pixel_size, f) == tx->pixel_size;
    }
    if (fclose(f)) ok = 0;
    return ok ? 0 : -1;
}

int xvc_write_xtex_dxt(const XnbTexture* tx, const char* out) {
    if (!dxt_fits(tx)) return xvc_write_xtex(tx, out);
    int fmt = 0;
    size_t len = 0;
    uint8_t* b = xvc_dxt_encode(tx->pixels, tx->width, tx->height, &fmt, &len);
    if (!b) return -1;
    XnbTexture d = *tx; /* header fields only; the pixels stay the caller's */
    d.format = fmt == 1 ? XNB_FMT_DXT1 : XNB_FMT_DXT5;
    d.pixels = b;
    d.pixel_size = len;
    int rc = xvc_write_xtex(&d, out);
    free(b);
    return rc;
}
