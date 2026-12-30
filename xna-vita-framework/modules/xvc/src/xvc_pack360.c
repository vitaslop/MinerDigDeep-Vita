// FW: xvc pack360-native-1 layout post step (origin: modules/x360conv pack_native.cpp output format; reads the finished xvc tree)
// Turns out_dir (.xtex, .xfnt, .wav/.wma, loose .txt/.xml/.mod) into manifest.json + textures/*.png + fonts/*.png|json +
// sound/* + data/* for xna::ContentManager. The converted originals stay where they are (xvc.manifest still verifies).
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <dirent.h>
#include <zlib.h>
#ifdef XVC_ZRGBA
#include <zstd.h>
#endif
#include "xvc_layout.h"

typedef struct { char** v; size_t n, cap; } PList;
static int padd(PList* l, const char* s) {
    if (l->n == l->cap) {
        size_t c = l->cap ? l->cap * 2 : 64;
        char** v = (char**)realloc(l->v, c * sizeof *v);
        if (!v) return -1;
        l->v = v;
        l->cap = c;
    }
    l->v[l->n] = strdup(s);
    return l->v[l->n++] ? 0 : -1;
}
static void pfree(PList* l) {
    for (size_t i = 0; i < l->n; i++) free(l->v[i]);
    free(l->v);
}
static int pcmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }
/* 1 when rel was seen before (output names of fonts/data are flat, so two folders can collide); records it otherwise */
static int pseen(PList* l, const char* rel) {
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], rel)) return 1;
    padd(l, rel);
    return 0;
}

/* files below root/rel; at the top level our own output folders, the manifest, audio and fxlib are not inputs */
static int pwalk(const char* root, const char* rel, PList* out) {
    char p[1100];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    DIR* d = opendir(rel[0] ? p : root);
    if (!d) return -1;
    struct dirent* e;
    int rc = 0;
    while (!rc && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char r[1100];
        snprintf(r, sizeof r, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name);
        if (!rel[0] && (!strcmp(r, "audio") || !strcmp(r, "manifest.json") || !strcmp(r, "fxlib") || !strcmp(r, "textures") ||
                        !strcmp(r, "fonts") || !strcmp(r, "sound") || !strcmp(r, "data")))
            continue;
        char f[1200];
        snprintf(f, sizeof f, "%s/%s", root, r);
        struct stat st;
        if (stat(f, &st)) continue;
        if (S_ISDIR(st.st_mode)) rc = pwalk(root, r, out);
        else rc = padd(out, r);
    }
    closedir(d);
    return rc;
}

static int ext_is(const char* s, const char* ext) {
    size_t n = strlen(s), m = strlen(ext);
    return n > m && !strcasecmp(s + n - m, ext);
}
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint8_t* read_all(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t* b = NULL;
    long sz;
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
    b = (uint8_t*)malloc((size_t)sz + 1);
    if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)sz;
    return b;
}

static int mkdirs_for(const char* path) {
    char p[1300];
    snprintf(p, sizeof p, "%s", path);
    for (char* q = p + 1; *q; q++)
        if (*q == '/') {
            *q = 0;
            if (mkdir(p, 0777) && errno != EEXIST) return -1;
            *q = '/';
        }
    return 0;
}

static int copy_to(const char* from, const char* to) {
    if (mkdirs_for(to)) return -1;
    FILE *i = fopen(from, "rb"), *o = i ? fopen(to, "wb") : NULL;
    int ok = o != NULL;
    char buf[8192];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, i)) > 0) ok = fwrite(buf, 1, n, o) == n;
    if (o && fclose(o)) ok = 0;
    if (i) fclose(i);
    return ok ? 0 : -1;
}

/* ---- DXT -> RGBA (same arithmetic as tools/xna_convert/xnb.c) ---- */
static void c565(uint32_t c, int* r, int* g, int* b) {
    int R = (c >> 11) & 31, G = (c >> 5) & 63, B = c & 31;
    *r = (R << 3) | (R >> 2); *g = (G << 2) | (G >> 4); *b = (B << 3) | (B >> 2);
}
static void color_block(const uint8_t* d, int dxt1, uint8_t pal[16][4]) {
    uint32_t c0 = d[0] | (d[1] << 8), c1 = d[2] | (d[3] << 8);
    uint32_t bits = d[4] | (d[5] << 8) | (d[6] << 16) | ((uint32_t)d[7] << 24);
    int r0, g0, b0, r1, g1, b1, p[4][4];
    c565(c0, &r0, &g0, &b0); c565(c1, &r1, &g1, &b1);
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
enum { F_COLOR = 1, F_DXT1 = 2, F_DXT3 = 3, F_DXT5 = 4 }; /* XnbFormat values of the .xtex header */
static void decode_dxt(int f, uint32_t w, uint32_t h, const uint8_t* d, uint8_t* out) {
    uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, bsz = f == F_DXT1 ? 8 : 16;
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++, d += bsz) {
            uint8_t pal[16][4];
            int alpha[16], have_a = 0;
            if (f == F_DXT1) color_block(d, 1, pal);
            else {
                color_block(d + 8, 0, pal);
                have_a = 1;
                if (f == F_DXT3) {
                    for (int i = 0; i < 16; i++) alpha[i] = ((d[i >> 1] >> ((i & 1) * 4)) & 15) * 17;
                } else {
                    int a0 = d[0], a1 = d[1], ap[8];
                    uint64_t ab = 0;
                    for (int i = 0; i < 6; i++) ab |= (uint64_t)d[2 + i] << (8 * i);
                    ap[0] = a0; ap[1] = a1;
                    if (a0 > a1) for (int k = 1; k < 7; k++) ap[1 + k] = ((7 - k) * a0 + k * a1) / 7;
                    else { for (int k = 1; k < 5; k++) ap[1 + k] = ((5 - k) * a0 + k * a1) / 5; ap[6] = 0; ap[7] = 255; }
                    for (int i = 0; i < 16; i++) alpha[i] = ap[(ab >> (3 * i)) & 7];
                }
            }
            for (int i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < w && y < h) {
                    uint8_t* q = out + ((size_t)y * w + x) * 4;
                    q[0] = pal[i][0]; q[1] = pal[i][1]; q[2] = pal[i][2]; q[3] = have_a ? (uint8_t)alpha[i] : pal[i][3];
                }
            }
        }
}

static size_t level_bytes(int f, uint32_t w, uint32_t h) {
    if (f == F_COLOR) return (size_t)w * h * 4;
    return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (f == F_DXT1 ? 8 : 16);
}

/* the first `want` bytes of a zlib stream */
static int inflate_prefix(const uint8_t* src, size_t n, uint8_t* dst, size_t want) {
    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit(&z) != Z_OK) return -1;
    z.next_in = (Bytef*)src;
    z.avail_in = (uInt)n;
    z.next_out = dst;
    z.avail_out = (uInt)want;
    int rc = inflate(&z, Z_NO_FLUSH);
    size_t got = z.total_out;
    inflateEnd(&z);
    return (rc == Z_OK || rc == Z_STREAM_END || rc == Z_BUF_ERROR) && got == want ? 0 : -1;
}

/* RGBA pixels of level 0 of an .xtex image (XTX1, XTZ1, XTM1, XTZM) at b. *own = buffer to free (or NULL), *px = pixels
 * (Color: points into b or *own; DXT: decoded into *own). 0 = ok. */
static int xtex_rgba(const uint8_t* b, size_t n, uint32_t* w, uint32_t* h, int* fmt, uint8_t** own, const uint8_t** px) {
    *own = NULL;
    if (n < 20) return -1;
    uint32_t magic = rd32(b);
    *w = rd32(b + 4); *h = rd32(b + 8); *fmt = (int)rd32(b + 12);
    if (!*w || !*h || *w > 16384 || *h > 16384 || *fmt < F_COLOR || *fmt > F_DXT5) return -1;
    size_t l0 = level_bytes(*fmt, *w, *h), hdr;
    const uint8_t* data;
    uint8_t* raw = NULL;
    if (magic == 0x31585458u /* XTX1 */ || magic == 0x314D5458u /* XTM1 */) {
        hdr = magic == 0x31585458u ? 20 : 24;
        if (n < hdr + l0) return -1;
        data = b + hdr;
    } else if (magic == 0x315A5458u /* XTZ1 */ || magic == 0x4D5A5458u /* XTZM */) {
        hdr = magic == 0x315A5458u ? 24 : 28;
        uint32_t comp = rd32(b + (magic == 0x315A5458u ? 16 : 20));
        if (n < hdr || comp > n - hdr) return -1;
        raw = (uint8_t*)malloc(l0);
        if (!raw || inflate_prefix(b + hdr, comp, raw, l0)) { free(raw); return -1; }
        data = raw;
    } else return -1;
    if (*fmt == F_COLOR) {
        *own = raw;
        *px = data;
        return 0;
    }
    uint8_t* rgba = (uint8_t*)malloc((size_t)*w * *h * 4);
    if (!rgba) { free(raw); return -1; }
    decode_dxt(*fmt, *w, *h, data, rgba);
    free(raw);
    *own = rgba;
    *px = rgba;
    return 0;
}

/* ---- PNG (RGBA8, filter 0, rows fed to deflate: no second copy of the image) ---- */
static void be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static int chunk(FILE* f, const char* type, const uint8_t* d, size_t n) {
    uint8_t h[8];
    be32(h, (uint32_t)n);
    memcpy(h + 4, type, 4);
    uLong c = crc32(0, h + 4, 4);
    if (n) c = crc32(c, d, (uInt)n);
    uint8_t t[4];
    be32(t, (uint32_t)c);
    return fwrite(h, 1, 8, f) == 8 && (!n || fwrite(d, 1, n, f) == n) && fwrite(t, 1, 4, f) == 4 ? 0 : -1;
}
/* FW: deflate level of the PNGs this pass writes; default 6 = old output bytes, 1 is faster (setter below, unset by default) */
static int g_png_level = 6;
void xvc_pack360_set_png_level(int level) { g_png_level = level >= 0 && level <= 9 ? level : 6; }
static int write_png(const char* path, uint32_t w, uint32_t h, const uint8_t* rgba) {
    if (mkdirs_for(path)) return -1;
    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    enum { CH = 1 << 16 };
    uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }, ih[13];
    uint8_t* row = (uint8_t*)malloc((size_t)w * 4 + 1);
    uint8_t* out = (uint8_t*)malloc(CH);
    z_stream z;
    memset(&z, 0, sizeof z);
    int rc = -1, zopen = 0;
    if (!row || !out || deflateInit(&z, g_png_level) != Z_OK) goto done;
    zopen = 1;
    be32(ih, w); be32(ih + 4, h);
    ih[8] = 8; ih[9] = 6; ih[10] = ih[11] = ih[12] = 0;
    if (fwrite(sig, 1, 8, f) != 8 || chunk(f, "IHDR", ih, 13)) goto done;
    row[0] = 0;
    for (uint32_t y = 0; y < h; y++) {
        memcpy(row + 1, rgba + (size_t)y * w * 4, (size_t)w * 4);
        int flush = y + 1 == h ? Z_FINISH : Z_NO_FLUSH, r;
        z.next_in = row;
        z.avail_in = (uInt)(w * 4 + 1);
        do {
            z.next_out = out;
            z.avail_out = CH;
            r = deflate(&z, flush);
            if (r == Z_STREAM_ERROR) goto done;
            size_t k = CH - z.avail_out;
            if (k && chunk(f, "IDAT", out, k)) goto done;
        } while (z.avail_out == 0 || (flush == Z_FINISH && r != Z_STREAM_END));
    }
    if (chunk(f, "IEND", NULL, 0)) goto done;
    rc = 0;
done:
    if (zopen) deflateEnd(&z);
    free(row);
    free(out);
    if (fclose(f)) rc = -1;
    if (rc) remove(path);
    return rc;
}

/* FW: FW-XVC-MANIFEST-FONTS: glyph page PNG of an .xfnt for the manifest layout (header checks as xfnt_json) */
int xvc_pack360_font_page(const char* xfnt, const char* png, uint32_t* w, uint32_t* h) {
    size_t n = 0;
    uint8_t *b = read_all(xfnt, &n), *own = NULL;
    const uint8_t* px;
    int fmt, rc = 1;
    uint32_t toff;
    char tmp[1400];
    if (!b || n < 32 || memcmp(b, "XFN1", 4)) goto done;
    toff = rd32(b + 20);
    if ((uint64_t)rd32(b + 4) * 48 + 32 > n || toff > n || xtex_rgba(b + toff, n - toff, w, h, &fmt, &own, &px)) goto done;
    snprintf(tmp, sizeof tmp, "%s.tmp", png);
    if (write_png(tmp, *w, *h, px)) { rc = -1; goto done; }
    remove(png);
    if (rename(tmp, png)) { remove(tmp); rc = -1; goto done; }
    rc = 0;
done:
    free(own);
    free(b);
    return rc;
}

/* ---- FW: FW-XVC-MDD-ADOPT sound options (XvcLayout.pack360_sound_nodup, XvcJob.sound_loop) ---- */
static int g_snd_nodup, g_snd_loop;
void xvc_pack360_set_sound(int nodup, int loop) { g_snd_nodup = nodup; g_snd_loop = loop; }
/* <path without extension>.loop = "loop_start loop_length duration_ms"; 1 = read */
static int read_loop(const char* path, uint32_t* ls, uint32_t* ll, uint32_t* dur) {
    char p[1400];
    snprintf(p, sizeof p, "%s", path);
    char *d = strrchr(p, '.'), *s = strrchr(p, '/');
    if (!d || (s && d < s) || (size_t)(d - p) + 6 > sizeof p) return 0;
    strcpy(d, ".loop");
    FILE* f = fopen(p, "rb");
    if (!f) return 0;
    unsigned a = 0, b = 0, c = 0;
    int ok = fscanf(f, "%u %u %u", &a, &b, &c) == 3;
    fclose(f);
    if (ok) { *ls = a; *ll = b; *dur = c; }
    return ok;
}

/* ---- FW: first-boot ".zrgba" (reader: xna_content.cpp zrgba_read, -DXNA_HAVE_ZSTD) ---- */
static int g_zrgba_min_dim; /* 0 = off */
void xvc_pack360_set_zrgba(int min_dim) { g_zrgba_min_dim = min_dim; }
#ifdef XVC_ZRGBA
/* "ZRGB", u32 w, u32 h, u32 size of the PNG file just written (all native LE), then one zstd frame of the RGBA pixels. */
static void write_zrgba(const char* png_path, uint32_t w, uint32_t h, const uint8_t* rgba) {
    size_t pl = strlen(png_path);
    struct stat st;
    if (g_zrgba_min_dim <= 0 || (w < (uint32_t)g_zrgba_min_dim && h < (uint32_t)g_zrgba_min_dim) || pl < 4 || stat(png_path, &st) != 0) return;
    size_t n = (size_t)w * h * 4, cap = ZSTD_compressBound(n);
    uint8_t* z = (uint8_t*)malloc(16 + cap);
    char* zp = (char*)malloc(pl + 4);
    if (z && zp) {
        size_t k = ZSTD_compress(z + 16, cap, rgba, n, 3);
        uint32_t v[3] = { w, h, (uint32_t)st.st_size };
        memcpy(z, "ZRGB", 4); memcpy(z + 4, v, 12);
        memcpy(zp, png_path, pl - 4); strcpy(zp + pl - 4, ".zrgba");
        FILE* f = ZSTD_isError(k) ? NULL : fopen(zp, "wb");
        if (f) { if (fwrite(z, 1, 16 + k, f) != 16 + k || fclose(f)) remove(zp); }
    }
    free(z); free(zp);
}
#endif

/* ---- JSON text ---- */
static void jstr(FILE* f, const char* s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}
static void jnum(FILE* f, float v) { fprintf(f, "%.9g", isfinite(v) ? (double)v : 0.0); }
/* UTF-8 of one UTF-16 code unit (a lone surrogate stays a 3-byte sequence, as the reader's Utf8Next takes it) */
static void utf8_of(uint32_t c, char* o) {
    if (c < 0x80) { o[0] = (char)c; o[1] = 0; }
    else if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); o[2] = 0; }
    else { o[0] = (char)(0xE0 | (c >> 12 & 15)); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); o[3] = 0; }
}
static void jchar(FILE* f, uint32_t c) {
    char u[4];
    utf8_of(c & 0xFFFF, u);
    jstr(f, u);
}

typedef struct { char* key; char* json; size_t order; } Ent;
typedef struct { Ent* v; size_t n, cap; int tex, font, snd, song, data; } Ents;
static int ent_add(Ents* e, const char* key, const char* json) {
    if (e->n == e->cap) {
        size_t c = e->cap ? e->cap * 2 : 64;
        Ent* v = (Ent*)realloc(e->v, c * sizeof *v);
        if (!v) return -1;
        e->v = v;
        e->cap = c;
    }
    e->v[e->n].key = strdup(key);
    e->v[e->n].json = strdup(json);
    e->v[e->n].order = e->n;
    if (!e->v[e->n].key || !e->v[e->n].json) return -1;
    e->n++;
    return 0;
}
static int ent_cmp(const void* a, const void* b) {
    const Ent *x = (const Ent*)a, *y = (const Ent*)b;
    int c = strcmp(x->key, y->key);
    return c ? c : (x->order < y->order ? -1 : x->order > y->order);
}

/* s escaped for the inside of a JSON string, into d (cap bytes) */
static void jesc(char* d, size_t cap, const char* s) {
    size_t n = 0;
    for (; *s && n + 8 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { d[n++] = '\\'; d[n++] = (char)c; }
        else if (c < 0x20) n += (size_t)snprintf(d + n, 8, "\\u%04x", c);
        else d[n++] = (char)c;
    }
    d[n] = 0;
}

static void lower_copy(char* d, const char* s) {
    for (; *s; s++) *d++ = (*s >= 'A' && *s <= 'Z') ? (char)(*s - 'A' + 'a') : *s;
    *d = 0;
}

/* r without a leading ...Content/ segment: the content path; *in_content says whether there was one */
static const char* content_rel(const char* r, int* in_content) {
    *in_content = 0;
    for (const char* p = r; *p;) {
        if (!strncasecmp(p, "content/", 8)) { *in_content = 1; return p + 8; }
        const char* s = strchr(p, '/');
        if (!s) break;
        p = s + 1;
    }
    return r;
}

static const char* fmt_name(int f) { return f == F_COLOR ? "Color" : f == F_DXT1 ? "Dxt1" : f == F_DXT3 ? "Dxt3" : "Dxt5"; }
/* a manifest entry as malloc'ed text; file/png are escaped here */
static char* entry_text(const char* kind, const char* file, const char* png, const char* tail_fmt, ...) {
    char ef[2600], ep[2600], tail[400];
    va_list ap;
    jesc(ef, sizeof ef, file);
    jesc(ep, sizeof ep, png ? png : "");
    va_start(ap, tail_fmt);
    vsnprintf(tail, sizeof tail, tail_fmt, ap);
    va_end(ap);
    size_t cap = strlen(ef) + strlen(ep) + strlen(tail) + 64;
    char* o = (char*)malloc(cap);
    if (o) snprintf(o, cap, "{\"kind\":\"%s\",\"file\":\"%s\"%s%s%s%s}", kind, ef, png ? ",\"png\":\"" : "", png ? ep : "", png ? "\"" : "", tail);
    return o;
}

/* RIFF/WAVE: channels, rate, duration; 0 = not readable */
static int wav_info(const char* path, uint32_t* ch, uint32_t* rate, uint32_t* ms) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[12], c[8], fmt[16];
    int have = 0, ok = 0;
    *ch = *rate = *ms = 0;
    uint32_t bps = 0;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
        while (fread(c, 1, 8, f) == 8) {
            uint32_t sz = rd32(c + 4);
            if (!memcmp(c, "fmt ", 4) && sz >= 16) {
                if (fread(fmt, 1, 16, f) != 16) break;
                *ch = (uint32_t)(fmt[2] | fmt[3] << 8);
                *rate = rd32(fmt + 4);
                bps = rd32(fmt + 8);
                have = 1;
                if (fseek(f, (long)(sz - 16 + (sz & 1)), SEEK_CUR)) break;
            } else if (!memcmp(c, "data", 4)) {
                if (have && bps) { *ms = (uint32_t)((uint64_t)sz * 1000 / bps); ok = 1; }
                break;
            } else if (fseek(f, (long)(sz + (sz & 1)), SEEK_CUR)) break;
        }
    }
    fclose(f);
    return ok;
}

/* font.json text from an .xfnt (layout: tools/xna_convert/sfont.h); *tex_off = offset of its texture payload */
static int xfnt_json(const uint8_t* b, size_t n, const char* path, uint32_t* glyphs, uint32_t* tex_off) {
    if (n < 32 || memcmp(b, "XFN1", 4)) return -1;
    uint32_t count = rd32(b + 4), def = rd32(b + 16);
    *tex_off = rd32(b + 20);
    if ((uint64_t)count * 48 + 32 > n || *tex_off > n) return -1;
    float spacing;
    int32_t ls = (int32_t)rd32(b + 8);
    uint32_t sb = rd32(b + 12);
    memcpy(&spacing, &sb, 4);
    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "{\"line_spacing\":%d,\"spacing\":", (int)ls);
    jnum(f, spacing);
    fprintf(f, ",\"default_char\":");
    if (def == 0xFFFFFFFFu) fputs("null", f); else jchar(f, def);
    fputs(",\"glyphs\":[", f);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* g = b + 32 + (size_t)i * 48;
        int32_t v[8];
        float k[3];
        for (int j = 0; j < 8; j++) v[j] = (int32_t)rd32(g + 4 + 4 * j);
        for (int j = 0; j < 3; j++) { uint32_t t = rd32(g + 36 + 4 * j); memcpy(&k[j], &t, 4); }
        fprintf(f, "%s{\"char\":", i ? "," : "");
        jchar(f, rd32(g));
        fprintf(f, ",\"rect\":[%d,%d,%d,%d],\"crop\":[%d,%d,%d,%d],\"kern\":[", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        jnum(f, k[0]); fputc(',', f); jnum(f, k[1]); fputc(',', f); jnum(f, k[2]);
        fputs("]}", f);
    }
    fputs("]}", f);
    *glyphs = count;
    return fclose(f) ? -1 : 0;
}

/* FW-PRELOAD-CAP: is there a .wma beside this .ogg */
static int wma_twin(const char* ogg) {
    char p[1310];
    struct stat st;
    size_t n = strlen(ogg);
    if (n < 4 || n >= sizeof p) return 0;
    memcpy(p, ogg, n - 4);
    strcpy(p + n - 4, ".wma");
    return stat(p, &st) == 0;
}

#define FAIL(...) do { snprintf(err, errn, __VA_ARGS__); goto done; } while (0)

int xvc_pack360_run(const char* out_dir, FILE* report, char* err, size_t errn) {
    PList files = { 0, 0, 0 };
    Ents ents = { 0, 0, 0, 0, 0, 0, 0, 0 };
    PList skipped = { 0, 0, 0 };
    PList names = { 0, 0, 0 };
    int rc = -1;
    if (pwalk(out_dir, "", &files)) { snprintf(err, errn, "pack360: cannot list %s", out_dir); goto done; }
    qsort(files.v, files.n, sizeof *files.v, pcmp);
    for (size_t i = 0; i < files.n; i++) {
        const char* r = files.v[i];
        int in_content;
        const char* cr = content_rel(r, &in_content);
        char key[1100], from[1300], to[1400], rel[1200];
        char* json = NULL;
        lower_copy(key, cr);
        char* dot = strrchr(key, '.');
        char* sl = strrchr(key, '/');
        snprintf(from, sizeof from, "%s/%s", out_dir, r);
        if (ext_is(r, ".xtex")) {
            if (dot && (!sl || dot > sl)) *dot = 0;
            size_t n;
            uint8_t *b = read_all(from, &n), *own;
            const uint8_t* px;
            uint32_t w, h;
            int fmt;
            if (!b || xtex_rgba(b, n, &w, &h, &fmt, &own, &px)) {
                free(b);
                if (report) fprintf(report, "pack360: texture not readable, left out: %s\n", r);
                padd(&skipped, r);
                continue;
            }
            snprintf(rel, sizeof rel, "textures/%s.png", key);
            snprintf(to, sizeof to, "%s/%s", out_dir, rel);
            int bad = write_png(to, w, h, px);
#ifdef XVC_ZRGBA
            if (!bad) write_zrgba(to, w, h, px);   // FW: first_boot_zrgba (failure leaves only the PNG)
#endif
            free(own);
            free(b);
            if (bad) FAIL("pack360: cannot write %s", to);
            json = entry_text("texture", rel, NULL, ",\"w\":%u,\"h\":%u,\"src_format\":\"%s\"", w, h, fmt_name(fmt));
            if (!json || ent_add(&ents, key, json)) { free(json); FAIL("pack360: out of memory"); }
            ents.tex++;
        } else if (ext_is(r, ".xfnt")) {
            if (dot && (!sl || dot > sl)) *dot = 0;
            sl = strrchr(key, '/');
            const char* base = sl ? sl + 1 : key;
            size_t n;
            uint8_t *b = read_all(from, &n), *own = NULL;
            const uint8_t* px;
            uint32_t w = 0, h = 0, glyphs = 0, toff = 0;
            int fmt;
            snprintf(rel, sizeof rel, "fonts/%s.json", base);
            if (pseen(&names, rel) && report) fprintf(report, "pack360: font output name used twice, the later file replaces the earlier: %s\n", r);
            snprintf(to, sizeof to, "%s/%s", out_dir, rel);
            int ok = b && mkdirs_for(to) == 0 && xfnt_json(b, n, to, &glyphs, &toff) == 0 &&
                     xtex_rgba(b + toff, n - toff, &w, &h, &fmt, &own, &px) == 0;
            char png[1200], pto[2400];
            snprintf(png, sizeof png, "fonts/%s.png", base);
            snprintf(pto, sizeof pto, "%s/%s", out_dir, png);
            if (ok && write_png(pto, w, h, px)) ok = 0;
            free(own);
            free(b);
            if (!ok) {
                remove(to);
                if (report) fprintf(report, "pack360: font not readable, left out: %s\n", r);
                padd(&skipped, r);
                continue;
            }
            json = entry_text("font", rel, png, ",\"w\":%u,\"h\":%u,\"glyphs\":%u", w, h, glyphs);
            if (!json || ent_add(&ents, key, json)) { free(json); FAIL("pack360: out of memory"); }
            ents.font++;
        } else if (ext_is(r, ".wav") || (g_snd_loop && ext_is(r, ".xma"))) {
            int is_xma = ext_is(r, ".xma");
            if (dot && (!sl || dot > sl)) *dot = 0;
            /* FW: FW-XVC-MDD-ADOPT: the key already starts with "sound/" for Content/sound/x: no second folder (opt-in) */
            snprintf(rel, sizeof rel, "sound/%s.%s", g_snd_nodup && !strncmp(key, "sound/", 6) ? key + 6 : key, is_xma ? "xma" : "wav");
            snprintf(to, sizeof to, "%s/%s", out_dir, rel);
            if (copy_to(from, to)) FAIL("pack360: cannot write %s", to);
            uint32_t ch, rate, ms, ls = 0, ll = 0, dur = 0;
            int have_loop = g_snd_loop && read_loop(from, &ls, &ll, &dur);
            if (is_xma) { /* RIFF/XMA2: fmt chunk at 20 (channels at 22, rate at 24), as xvc_kind_sound writes it */
                uint8_t hx[28];
                FILE* xf = fopen(from, "rb");
                ch = rate = 0;
                if (xf && fread(hx, 1, sizeof hx, xf) == sizeof hx && !memcmp(hx, "RIFF", 4)) { ch = (uint32_t)(hx[22] | hx[23] << 8); rate = rd32(hx + 24); }
                if (xf) fclose(xf);
                ms = dur;
            } else {
                wav_info(from, &ch, &rate, &ms);
                if (have_loop && dur) ms = dur; /* the XNB's own length, as the game's old converter wrote it */
            }
            if (g_snd_loop)
                json = entry_text("sound", rel, NULL,
                                  ",\"channels\":%u,\"rate\":%u,\"src_rate\":%u,\"duration_ms\":%u,\"loop_start\":%u,\"loop_length\":%u",
                                  ch, rate, rate, ms, ls, ll);
            else
                json = entry_text("sound", rel, NULL,
                                  ",\"channels\":%u,\"rate\":%u,\"src_rate\":%u,\"duration_ms\":%u,\"loop_start\":0,\"loop_length\":0,\"loop_raw\":[0,0]",
                                  ch, rate, rate, ms);
            if (!json || ent_add(&ents, key, json)) { free(json); FAIL("pack360: out of memory"); }
            ents.snd++;
        } else if (ext_is(r, ".ogg") && (strstr(r, ".waves/") || wma_twin(from))) {
            continue; /* a wave bank's stream, or the .wma it was made from is packed */
        } else if (ext_is(r, ".wma") || ext_is(r, ".ogg")) { /* .ogg: songs converted at first boot (xvc_kind_song_ogg) or supplied so */
            const char* se = ext_is(r, ".ogg") ? "ogg" : "wma";
            if (dot && (!sl || dot > sl)) *dot = 0;
            snprintf(rel, sizeof rel, "sound/%s.%s", key, se);
            snprintf(to, sizeof to, "%s/%s", out_dir, rel);
            if (copy_to(from, to)) FAIL("pack360: cannot write %s", to);
            json = entry_text("sound", rel, NULL, ",\"rate\":44100,\"streaming\":true");
            if (!json || ent_add(&ents, key, json)) { free(json); FAIL("pack360: out of memory"); }
            ents.song++;
        } else if (!in_content && (ext_is(r, ".txt") || ext_is(r, ".xml") || ext_is(r, ".mod"))) {
            if (!strchr(r, '/') && (!strcasecmp(r, "convert.txt") || !strcasecmp(r, "songs.txt") || !strcasecmp(r, "CONVERT_REPORT.txt")))
                continue; /* xvc's own reports */
            const char* base = strrchr(r, '/');
            base = base ? base + 1 : r;
            snprintf(rel, sizeof rel, "data/%s", base);
            if (pseen(&names, rel) && report) fprintf(report, "pack360: data output name used twice, the later file replaces the earlier: %s\n", r);
            snprintf(to, sizeof to, "%s/%s", out_dir, rel);
            if (copy_to(from, to)) FAIL("pack360: cannot write %s", to);
            struct stat st;
            unsigned long long nbytes = stat(to, &st) ? 0 : (unsigned long long)st.st_size;
            char dk[1200];
            snprintf(dk, sizeof dk, "data/%s", base);
            lower_copy(dk, dk);
            json = entry_text("data", rel, NULL, ",\"bytes\":%llu", nbytes);
            if (!json || ent_add(&ents, dk, json)) { free(json); FAIL("pack360: out of memory"); }
            ents.data++;
        } else continue;
        free(json);
    }
    qsort(ents.v, ents.n, sizeof *ents.v, ent_cmp);
    {
        char tmp[1300], fin[1300];
        snprintf(tmp, sizeof tmp, "%s/manifest.json.tmp", out_dir);
        FILE* f = fopen(tmp, "wb");
        if (!f) FAIL("pack360: cannot write %s", tmp);
        fputs("{\"format\":\"pack360-native-1\",\"importer\":1,\"entries\":{", f);
        int first = 1;
        for (size_t i = 0; i < ents.n; i++) {
            if (i + 1 < ents.n && !strcmp(ents.v[i].key, ents.v[i + 1].key)) continue; /* a later duplicate wins */
            fputs(first ? "\n" : ",\n", f);
            first = 0;
            jstr(f, ents.v[i].key);
            fputc(':', f);
            fputs(ents.v[i].json, f);
        }
        fprintf(f, "\n},\"counts\":{\"texture\":%d,\"font\":%d,\"sound\":%d,\"song\":%d,\"data\":%d},\"skipped\":[", ents.tex, ents.font, ents.snd,
                ents.song, ents.data);
        for (size_t i = 0; i < skipped.n; i++) {
            fputs(i ? "," : "", f);
            jstr(f, skipped.v[i]);
        }
        fputs("]}\n", f);
        int bad = ferror(f);
        if (fclose(f)) bad = 1;
        snprintf(fin, sizeof fin, "%s/manifest.json", out_dir);
        remove(fin);
        if (bad || rename(tmp, fin)) FAIL("pack360: cannot write manifest.json");
    }
    rc = 0;
done:
    for (size_t i = 0; i < ents.n; i++) { free(ents.v[i].key); free(ents.v[i].json); }
    free(ents.v);
    pfree(&skipped);
    pfree(&names);
    pfree(&files);
    return rc;
}
