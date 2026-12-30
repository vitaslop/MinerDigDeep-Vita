/* FW: PC content converter (origin: xna-games-collection/convert/sfont.c) */
/* XNB SpriteFont reader + .xfnt writer. See sfont.h. */
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "sfont.h"

const char *sfont_strerror(int c) { return c == SFONT_ERR_NOT_FONT ? "primary asset is not a SpriteFont" : xnb_strerror(c); }

static int32_t get_i32(XnbStream *s) { return (int32_t)xnb_stream_u32(s); }
static float get_f32(XnbStream *s) { uint32_t u = xnb_stream_u32(s); float f; memcpy(&f, &u, 4); return f; }
/* BinaryReader.ReadChar: UTF-8, 1-3 bytes -> UTF-16 code unit */
static uint32_t get_char(XnbStream *s) {
    uint32_t b = xnb_stream_u8(s);
    if (b < 0x80) return b;
    if ((b & 0xE0) == 0xC0) { uint32_t c = xnb_stream_u8(s); return ((b & 0x1F) << 6) | (c & 0x3F); }
    uint32_t c = xnb_stream_u8(s), d = xnb_stream_u8(s);
    return ((b & 0x0F) << 12) | ((c & 0x3F) << 6) | (d & 0x3F);
}

#define MAX_GLYPHS 65536u

/* List<T> object: type id, count, elements. Returns count or -1 on error/null. */
static int32_t list_head(XnbStream *s) {
    if (xnb_stream_v7(s) == 0) return -1;
    uint32_t n = xnb_stream_u32(s);
    return (xnb_stream_status(s) != XNB_OK || n > MAX_GLYPHS) ? -1 : (int32_t)n;
}

static int read_rects(XnbStream *s, SfRect **out, uint32_t *count) {
    int32_t n = list_head(s);
    if (n < 0) return XNB_ERR_FORMAT;
    *out = (SfRect *)calloc(n ? (size_t)n : 1, sizeof(SfRect));
    if (!*out) return XNB_ERR_NOMEM;
    for (int32_t i = 0; i < n; i++) { (*out)[i].x = get_i32(s); (*out)[i].y = get_i32(s); (*out)[i].w = get_i32(s); (*out)[i].h = get_i32(s); }
    *count = (uint32_t)n;
    return xnb_stream_status(s);
}

int sfont_load(XnbReadFn rd, void *ud, int flags, SpriteFont *f) {
    XnbStream s; int rc; uint32_t n2 = 0, n3 = 0, n4 = 0;
    memset(f, 0, sizeof *f);
    rc = xnb_stream_open(&s, rd, ud);
    if (rc != XNB_OK) return rc;
    f->version = s.version;
    if (s.primary_id != 1 || !strstr(s.reader0, "SpriteFontReader")) { rc = SFONT_ERR_NOT_FONT; goto done; }
    if (xnb_stream_v7(&s) == 0) { rc = XNB_ERR_FORMAT; goto done; }        /* texture object type id */
    s.skip_mips = 1;
    rc = xnb_read_texture_body(&s, flags, &f->tex);
    if (rc != XNB_OK) goto done;
    if ((rc = read_rects(&s, &f->glyph, &f->count)) != XNB_OK) goto done;
    if ((rc = read_rects(&s, &f->crop, &n2)) != XNB_OK) goto done;
    {   /* char map: List<char> */
        int32_t n = list_head(&s);
        if (n < 0) { rc = XNB_ERR_FORMAT; goto done; }
        n3 = (uint32_t)n;
        f->chr = (uint32_t *)calloc(n3 ? n3 : 1, 4);
        if (!f->chr) { rc = XNB_ERR_NOMEM; goto done; }
        for (uint32_t i = 0; i < n3; i++) f->chr[i] = get_char(&s);
    }
    f->line_spacing = get_i32(&s);
    f->spacing = get_f32(&s);
    {   /* kerning: List<Vector3> */
        int32_t n = list_head(&s);
        if (n < 0) { rc = XNB_ERR_FORMAT; goto done; }
        n4 = (uint32_t)n;
        f->kern = (SfKern *)calloc(n4 ? n4 : 1, sizeof(SfKern));
        if (!f->kern) { rc = XNB_ERR_NOMEM; goto done; }
        for (uint32_t i = 0; i < n4; i++) { f->kern[i].a = get_f32(&s); f->kern[i].b = get_f32(&s); f->kern[i].c = get_f32(&s); }
    }
    /* default char: XNA 2.0 files have none; with a NullableReader in the reader list it is a Nullable<char> object (type id, bool, char),
     * otherwise bool hasValue + char inline (seen in v4 and some v5 files) */
    if (s.version > 2 && (!s.has_nullable || xnb_stream_v7(&s) != 0)) {
        if (xnb_stream_u8(&s)) { f->has_default = 1; f->default_char = get_char(&s); }
    }
    rc = xnb_stream_status(&s);
    if (rc == XNB_OK && (n2 != f->count || n3 != f->count || n4 != f->count)) rc = XNB_ERR_FORMAT;
done:
    xnb_stream_close(&s);
    if (rc != XNB_OK) sfont_free(f);
    return rc;
}

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

int sfont_load_file(const char *path, int flags, SpriteFont *out) {
    FILE *fp = xc_fopen_in(path);
    if (!fp) { memset(out, 0, sizeof *out); return XNB_ERR_IO; }
    int rc = sfont_load(file_rd, fp, flags, out);
    fclose(fp);
    return rc;
}

void sfont_free(SpriteFont *f) {
    xnb_free_texture(&f->tex);
    free(f->glyph); free(f->crop); free(f->chr); free(f->kern);
    memset(f, 0, sizeof *f);
}

int sfont_find(const SpriteFont *f, uint32_t ch) {
    uint32_t lo = 0, hi = f->count;
    while (lo < hi) {   /* XNA keeps the map sorted */
        uint32_t m = (lo + hi) / 2;
        if (f->chr[m] == ch) return (int)m;
        if (f->chr[m] < ch) lo = m + 1; else hi = m;
    }
    for (uint32_t i = 0; i < f->count; i++) if (f->chr[i] == ch) return (int)i;   /* unsorted fallback */
    return -1;
}

static void put32(FILE *fp, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; fwrite(b, 1, 4, fp); }
static void putf(FILE *fp, float f) { uint32_t u; memcpy(&u, &f, 4); put32(fp, u); }

int sfont_write_xfnt(const SpriteFont *f, FILE *fp) {
    uint32_t tex_off = 32 + f->count * 48;
    fwrite("XFN1", 1, 4, fp);
    put32(fp, f->count); put32(fp, (uint32_t)f->line_spacing); putf(fp, f->spacing);
    put32(fp, f->has_default ? f->default_char : 0xFFFFFFFFu); put32(fp, tex_off); put32(fp, 0); put32(fp, 0);
    for (uint32_t i = 0; i < f->count; i++) {
        put32(fp, f->chr[i]);
        put32(fp, (uint32_t)f->glyph[i].x); put32(fp, (uint32_t)f->glyph[i].y); put32(fp, (uint32_t)f->glyph[i].w); put32(fp, (uint32_t)f->glyph[i].h);
        put32(fp, (uint32_t)f->crop[i].x); put32(fp, (uint32_t)f->crop[i].y); put32(fp, (uint32_t)f->crop[i].w); put32(fp, (uint32_t)f->crop[i].h);
        putf(fp, f->kern[i].a); putf(fp, f->kern[i].b); putf(fp, f->kern[i].c);
    }
    fwrite("XTX1", 1, 4, fp);
    put32(fp, f->tex.width); put32(fp, f->tex.height); put32(fp, (uint32_t)f->tex.format); put32(fp, (uint32_t)f->tex.pixel_size);
    fwrite(f->tex.pixels, 1, f->tex.pixel_size, fp);
    return ferror(fp) ? XNB_ERR_IO : 0;
}

int sfont_write_xfnt_file(const SpriteFont *f, const char *path) {
    FILE *fp = xc_fopen_out(path);
    if (!fp) return XNB_ERR_IO;
    int rc = sfont_write_xfnt(f, fp);
    if (fclose(fp) && !rc) rc = XNB_ERR_IO;
    return rc;
}
