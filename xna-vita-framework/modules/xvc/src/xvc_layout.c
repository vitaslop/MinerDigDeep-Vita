// FW: xvc BME2-layout post step: manifest.json (images/, sounds/) and a flat audio/ folder (origin: new)
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "xvc_layout.h"
#include "xvc_xact_tune.h"
#ifndef XVC_PORT_NO_AV
#include "xgs.h" /* FW: FABLE-XACT: not built into a no-libav port (no XACT kind there) */
#endif

typedef struct { char** v; size_t n, cap; } List;
static int add(List* l, const char* s) {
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
static void list_free(List* l) {
    for (size_t i = 0; i < l->n; i++) free(l->v[i]);
    free(l->v);
}
static int cmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

/* relative paths of every file below dir/rel (not the manifest itself or the audio folder at the top) */
static int walk(const char* root, const char* rel, List* out) {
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
        if (!rel[0] && (!strcmp(r, "audio") || !strcmp(r, "manifest.json") || !strcmp(r, "fxlib"))) continue;
        char f[1200];
        snprintf(f, sizeof f, "%s/%s", root, r);
        struct stat st;
        if (stat(f, &st)) continue;
        if (S_ISDIR(st.st_mode)) rc = walk(root, r, out);
        else rc = add(out, r);
    }
    closedir(d);
    return rc;
}

static int has_ext(const char* s, const char* ext) {
    size_t n = strlen(s), m = strlen(ext);
    return n > m && !strcmp(s + n - m, ext);
}
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* width/height: word 1 and 2 of every .xtex and .dxt/.dxl header */
static int tex_size(const char* path, uint32_t* w, uint32_t* h) {
    uint8_t b[12];
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n != sizeof b) return -1;
    *w = rd32(b + 4);
    *h = rd32(b + 8);
    return 0;
}

/* RIFF/WAVE: milliseconds of the data chunk, 0 when not readable */
static uint32_t wav_ms(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[12], c[8], fmt[16];
    uint32_t rate = 0, ms = 0;
    int have = 0;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
        while (fread(c, 1, 8, f) == 8) {
            uint32_t sz = rd32(c + 4);
            if (!memcmp(c, "fmt ", 4) && sz >= 16) {
                if (fread(fmt, 1, 16, f) != 16) break;
                rate = rd32(fmt + 8); /* bytes per second */
                have = 1;
                if (fseek(f, (long)(sz - 16 + (sz & 1)), SEEK_CUR)) break;
            } else if (!memcmp(c, "data", 4)) {
                if (have && rate) ms = (uint32_t)((uint64_t)sz * 1000 / rate);
                break;
            } else if (fseek(f, (long)(sz + (sz & 1)), SEEK_CUR)) break;
        }
    }
    fclose(f);
    return ms;
}

static void jstr(FILE* f, const char* s) {
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', f);
        fputc(*s, f);
    }
    fputc('"', f);
}

/* FW: FW-PASS-D9 equal size is not enough: 1 = same bytes (a rerun, nothing to copy), 0 = different or unreadable */
static int same_bytes(const char* from, const char* to) {
    FILE *x = fopen(from, "rb"), *y = fopen(to, "rb");
    int same = x && y;
    char bx[8192], by[8192];
    while (same) {
        size_t nx = fread(bx, 1, sizeof bx, x), ny = fread(by, 1, sizeof by, y);
        if (nx != ny || memcmp(bx, by, nx)) same = 0;
        else if (nx < sizeof bx) break;
    }
    if (x) fclose(x);
    if (y) fclose(y);
    return same;
}

static int copy_file(const char* from, const char* to) {
    struct stat a, b;
    if (!stat(from, &a) && !stat(to, &b) && a.st_size == b.st_size && same_bytes(from, to)) return 0; /* a rerun */
    /* written beside and renamed: a kill mid-copy leaves only a .xvctmp, never a short or torn file at the final name */
    char tmp[1500];
    if (snprintf(tmp, sizeof tmp, "%s.xvctmp", to) >= (int)sizeof tmp) return -1;
    FILE *i = fopen(from, "rb"), *o = i ? fopen(tmp, "wb") : NULL;
    int ok = o != NULL;
    char buf[8192];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, i)) > 0) ok = fwrite(buf, 1, n, o) == n;
    if (o && fclose(o)) ok = 0;
    if (i) fclose(i);
    if (ok && rename(tmp, to)) { remove(to); ok = !rename(tmp, to); }
    if (!ok) remove(tmp);
    return ok ? 0 : -1;
}

static const char* base_of(const char* s) {
    const char* b = strrchr(s, '/');
    return b ? b + 1 : s;
}

/* FW: xvc XACT auto-wire (card FW-XVC-XACT-AUTOWIRE): finds the banks the XACT kind wrote and lists them in out_dir/xact.txt, one
 * line per file: "wavebank\t<dir/name>.xwb", "soundbank\t<dir/name>.xsb", "settings\t<dir/name>.xgs" (the names a game passes to
 * AudioEngine/WaveBank/SoundBank; the runtime reads <name>.xwb.waves/bank.txt). Banks and sound banks that cannot work together
 * (a sound bank with no wave bank or no settings file beside it) are named in the report. Same tree = same file. */
#ifndef XVC_PORT_NO_AV
/* FW: FABLE-XACT: 1 = the settings file changes what is heard, so the runtime has to apply it (rule: xvc_xact_tune.h) */
static int xgs_needed(const char* path, int* ncat, int* nvar, int* nrpc) {
    FILE* f = fopen(path, "rb"); /* plain fopen: the file is in the output folder, never in the source package */
    uint8_t* b = NULL;
    long n = 0;
    int need = 0;
    Xgs x;
    *ncat = *nvar = *nrpc = 0;
    if (!f) return 0;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n <= (8L << 20) && !fseek(f, 0, SEEK_SET)) b = (uint8_t*)malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) == (size_t)n && xgs_open_mem(&x, b, (size_t)n) == XGS_OK) {
        *ncat = x.ncategories; *nvar = x.nvariables; *nrpc = x.nrpcs;
        need = x.nrpcs > 0;
        for (int i = 0; i < x.ncategories && !need; i++) {
            const XgsCategory* c = &x.categories[i];
            int stock = !strcasecmp(c->name, "Global") || !strcasecmp(c->name, "Default") || !strcasecmp(c->name, "Music");
            need = !stock || c->max_instances != 255 || c->fade_in_ms || c->fade_out_ms || c->volume_cdb < -5 || c->volume_cdb > 5;
        }
        xgs_close(&x);
    }
    free(b);
    fclose(f);
    return need;
}
#endif

/* FW: FABLE-XACT (XvcLayout.xact_wire = 2): measures the converted banks and appends the "waves", "globals" and "tune" lines
 * (format and rules: xvc_xact_tune.h). files is sorted. Same tree = same lines. */
static void xact_tune(const char* out_dir, const List* files, FILE* f, FILE* report) {
    unsigned long long mem_all = 0;
    unsigned long banks = 0, mem_n_all = 0, str_n_all = 0;
    int mixed = 0, globals = 0;
    char p[2400];
    for (size_t i = 0; i < files->n; i++) {
        const char* r = files->v[i];
        size_t n = strlen(r);
        if (has_ext(r, ".xgs")) {
#ifndef XVC_PORT_NO_AV
            int nc, nv, nr;
            snprintf(p, sizeof p, "%s/%s", out_dir, r);
            int need = xgs_needed(p, &nc, &nv, &nr);
            fprintf(f, "globals\t%s\t%d\t%d\t%d\t%d\n", r, nc, nv, nr, need);
            globals |= need;
#endif
            continue;
        }
        if (!(has_ext(r, "/bank.txt") && n > 9 + 10 && !strncmp(r + n - 9 - 10, ".xwb.waves", 10))) continue;
        size_t pre = n - 8; /* "<dir>/<name>.xwb.waves/" */
        unsigned long long mem = 0;
        unsigned long mem_n = 0, str_n = 0;
        for (size_t k = 0; k < files->n; k++) {
            const char* w = files->v[k];
            if (strncmp(w, r, pre) || strchr(w + pre, '/')) continue;
            char sib[1200];
            const char* key = sib;
            size_t wn = strlen(w);
            if (wn >= sizeof sib - 8) continue;
            if (has_ext(w, ".wav")) {
                struct stat st;
                snprintf(p, sizeof p, "%s/%s", out_dir, w);
                if (stat(p, &st)) continue;
                if ((long long)st.st_size > (long long)XVC_XACT_STREAM_BYTES) str_n++;
                else { mem_n++; mem += (unsigned long long)st.st_size; }
            } else if (has_ext(w, ".xwav2")) { /* played from the file unless NNN.wav is there too */
                snprintf(sib, sizeof sib, "%.*s.wav", (int)(wn - 6), w);
                if (!bsearch(&key, files->v, files->n, sizeof *files->v, cmp)) str_n++;
            } else if (has_ext(w, ".ogg")) {
                snprintf(sib, sizeof sib, "%.*s.wav", (int)(wn - 4), w);
                int other = bsearch(&key, files->v, files->n, sizeof *files->v, cmp) != NULL;
                snprintf(sib, sizeof sib, "%.*s.xwav2", (int)(wn - 4), w);
                if (!other && !bsearch(&key, files->v, files->n, sizeof *files->v, cmp)) str_n++;
            }
        }
        fprintf(f, "waves\t%.*s\t%lu\t%llu\t%lu\n", (int)(n - 9 - 6), r, mem_n, mem, str_n);
        banks++; mem_all += mem; mem_n_all += mem_n; str_n_all += str_n;
        mixed |= mem_n && str_n;
    }
    const unsigned long long mib = 1024ull * 1024;
    int preload = mem_all && mem_all <= XVC_XACT_PRELOAD_MAX_MB * mib ? (int)((mem_all + mib - 1) / mib) : 0;
    int cache = mem_all > XVC_XACT_CACHE_OVER_MB * mib ? XVC_XACT_CACHE_MB : 0;
    fputs("tune\tversion\t1\n", f);
    if (globals) fputs("tune\tglobals\t1\n", f);
    if (preload) fprintf(f, "tune\tpreload_mb\t%d\n", preload);
    if (preload && mixed) fputs("tune\tpreload_wait\t1\n", f);
    if (cache) fprintf(f, "tune\tcache_mb\t%d\n", cache);
    if (report)
        fprintf(report, "xact tune: %lu wave banks, %lu waves in memory (%llu KiB), %lu streamed: globals %d, preload %d MiB%s, cache %d MiB\n",
                banks, mem_n_all, mem_all / 1024, str_n_all, globals, preload, preload && mixed ? " (at bank load)" : "", cache);
}

static int xact_wire(const char* out_dir, int mode, FILE* report, char* err, size_t errn) {
    List files = { 0, 0, 0 }, dirs = { 0, 0, 0 };
    char p[1300], t[1310];
    int rc = -1;
    if (walk(out_dir, "", &files)) { snprintf(err, errn, "xact wire: cannot list %s", out_dir); goto done; }
    qsort(files.v, files.n, sizeof *files.v, cmp);
    snprintf(p, sizeof p, "%s/xact.txt", out_dir);
    snprintf(t, sizeof t, "%s.tmp", p);
    FILE* f = fopen(t, "wb");
    if (!f) { snprintf(err, errn, "xact wire: cannot write %s", t); goto done; }
    size_t found = 0;
    for (size_t i = 0; i < files.n; i++) {
        const char* r = files.v[i];
        char name[1100];
        const char* kind = NULL;
        size_t n = strlen(r);
        if (has_ext(r, "/bank.txt") && n > 9 + 10 && !strncmp(r + n - 9 - 10, ".xwb.waves", 10)) {
            kind = "wavebank";
            snprintf(name, sizeof name, "%.*s", (int)(n - 9 - 6), r); /* drop ".waves/bank.txt": the .xwb name the game loads */
        } else if (has_ext(r, ".xsb")) { kind = "soundbank"; snprintf(name, sizeof name, "%s", r); }
        else if (has_ext(r, ".xgs")) { kind = "settings"; snprintf(name, sizeof name, "%s", r); }
        if (!kind) continue;
        fprintf(f, "%s\t%s\n", kind, name);
        found++;
        char* sl = strrchr(name, '/');
        if (sl) *sl = 0; else name[0] = 0;
        char tag[1200];
        snprintf(tag, sizeof tag, "%c%s", kind[0], name); /* w, s(oundbank/ettings) split below */
        tag[0] = kind[0] == 's' ? (kind[1] == 'o' ? 'b' : 'g') : 'w';
        if (add(&dirs, tag)) { fclose(f); remove(t); snprintf(err, errn, "xact wire: out of memory"); goto done; }
    }
    if (mode >= 2) xact_tune(out_dir, &files, f, report); /* FW: FABLE-XACT */
    if (fclose(f) || rename(t, p)) { remove(t); snprintf(err, errn, "xact wire: cannot write %s", p); goto done; }
    for (size_t i = 0; i < dirs.n && report; i++) {
        const char* tg = dirs.v[i];
        if (tg[0] != 'b') continue;
        int w = 0, g = 0;
        for (size_t k = 0; k < dirs.n; k++)
            if (!strcmp(dirs.v[k] + 1, tg + 1)) { w |= dirs.v[k][0] == 'w'; g |= dirs.v[k][0] == 'g'; }
        if (!w) fprintf(report, "xact wire: sound bank in '%s' has no converted wave bank beside it\n", tg + 1);
        if (!g) fprintf(report, "xact wire: sound bank in '%s' has no .xgs settings file beside it\n", tg + 1);
    }
    if (report && !found) fprintf(report, "xact wire: no XACT banks found\n");
    rc = 0;
done:
    list_free(&files);
    list_free(&dirs);
    return rc;
}

/* FW: xvc font json (card XVC-FONTJSON, manifest layout): fonts/<name>.json from an .xfnt, byte for byte what BME2's
 * tools/fix_fonts.js wrote: JSON.stringify of {line_spacing, spacing, glyphs:[{char,rect,crop,kern}], default_char?}. */
/* a double as JavaScript's Number toString prints it: shortest round-trip digits, plain form for 1e-7 <= |v| < 1e21 */
static void js_num(FILE* f, double v) {
    if (v != v || v - v != 0) { fputs("null", f); return; } /* NaN / Infinity */
    if (v == 0) { fputc('0', f); return; }                    /* -0 too */
    char e[40];
    int p = 1;
    for (; p < 17; p++) {
        snprintf(e, sizeof e, "%.*e", p - 1, v);
        if (strtod(e, NULL) == v) break;
    }
    snprintf(e, sizeof e, "%.*e", p - 1, v);
    char d[24];
    int k = 0;
    const char* s = e;
    if (*s == '-') { fputc('-', f); s++; }
    for (; *s && *s != 'e'; s++)
        if (*s >= '0' && *s <= '9') d[k++] = *s;
    while (k > 1 && d[k - 1] == '0') k--;
    d[k] = 0;
    int n = atoi(s + 1) + 1; /* v = 0.d * 10^n */
    if (k <= n && n <= 21) { fputs(d, f); for (int i = k; i < n; i++) fputc('0', f); }
    else if (0 < n && n <= 21) fprintf(f, "%.*s.%s", n, d, d + n);
    else if (-6 < n && n <= 0) { fputs("0.", f); for (int i = n; i < 0; i++) fputc('0', f); fputs(d, f); }
    else fprintf(f, "%c%s%se%c%d", d[0], k > 1 ? "." : "", d + 1, n - 1 < 0 ? '-' : '+', n - 1 < 0 ? 1 - n : n - 1);
}
static float f32_at(const uint8_t* p) { uint32_t u = rd32(p); float x; memcpy(&x, &u, 4); return x; }
/* one UTF-16 code unit as JSON.stringify writes it (raw UTF-8, short escapes, lone surrogates as \udxxx) */
static void js_char(FILE* f, uint32_t c) {
    c &= 0xFFFF;
    fputc('"', f);
    if (c == '"' || c == '\\') fprintf(f, "\\%c", (int)c);
    else if (c == '\b') fputs("\\b", f);
    else if (c == '\f') fputs("\\f", f);
    else if (c == '\n') fputs("\\n", f);
    else if (c == '\r') fputs("\\r", f);
    else if (c == '\t') fputs("\\t", f);
    else if (c < 0x20 || (c >= 0xD800 && c < 0xE000)) fprintf(f, "\\u%04x", (unsigned)c);
    else if (c < 0x80) fputc((int)c, f);
    else if (c < 0x800) { fputc(0xC0 | (int)(c >> 6), f); fputc(0x80 | (int)(c & 63), f); }
    else { fputc(0xE0 | (int)(c >> 12), f); fputc(0x80 | (int)(c >> 6 & 63), f); fputc(0x80 | (int)(c & 63), f); }
    fputc('"', f);
}
/* 0 = written, -1 = cannot write, 1 = not a readable .xfnt (layout: tools/xna_convert/sfont.h) */
static int font_json(const char* from, const char* to) {
    FILE* i = fopen(from, "rb");
    if (!i) return 1;
    uint8_t h[32];
    uint8_t* g = NULL;
    int rc = 1;
    uint32_t count = 0;
    if (fread(h, 1, 32, i) == 32 && !memcmp(h, "XFN1", 4) && (count = rd32(h + 4)) <= (1u << 20) &&
        (g = (uint8_t*)malloc((size_t)count * 48 + 1)) && fread(g, 1, (size_t)count * 48, i) == (size_t)count * 48) rc = 0;
    fclose(i);
    if (rc) { free(g); return rc; }
    char t[1400];
    snprintf(t, sizeof t, "%s.tmp", to);
    FILE* f = fopen(t, "wb");
    if (!f) { free(g); return -1; }
    fprintf(f, "{\"line_spacing\":%d,\"spacing\":", (int)(int32_t)rd32(h + 8));
    js_num(f, (double)f32_at(h + 12));
    fputs(",\"glyphs\":[", f);
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t* e = g + (size_t)k * 48;
        int32_t v[8];
        for (int j = 0; j < 8; j++) v[j] = (int32_t)rd32(e + 4 + 4 * j);
        fputs(k ? ",{\"char\":" : "{\"char\":", f);
        js_char(f, rd32(e));
        fprintf(f, ",\"rect\":[%d,%d,%d,%d],\"crop\":[%d,%d,%d,%d],\"kern\":[", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        for (int j = 0; j < 3; j++) { if (j) fputc(',', f); js_num(f, (double)f32_at(e + 36 + 4 * j)); }
        fputs("]}", f);
    }
    fputc(']', f);
    if (rd32(h + 16) != 0xFFFFFFFFu) { fputs(",\"default_char\":", f); js_char(f, rd32(h + 16)); }
    fputc('}', f);
    free(g);
    int bad = ferror(f);
    if (fclose(f)) bad = 1;
    remove(to);
    if (bad || rename(t, to)) { remove(t); return -1; }
    return 0;
}

int xvc_layout_run(const XvcLayout* l, const char* out_dir, FILE* report, char* err, size_t errn) {
    List files = { 0, 0, 0 };
    List fpages = { 0, 0, 0 }; /* FW: FW-XVC-MANIFEST-FONTS: "W H name" per font page written */
    int rc = -1;
    if (l && l->xact_wire && xact_wire(out_dir, l->xact_wire, report, err, errn) < 0) return -1; /* FW: xvc xact auto-wire */
    if (!l || (!l->manifest && !l->flat_audio && !l->pack360)) return 0;
    if (l->pack360) return xvc_pack360_run(out_dir, report, err, errn); /* FW: pack360-native-1 replaces manifest/flat audio */
    if (walk(out_dir, "", &files)) { snprintf(err, errn, "layout: cannot list %s", out_dir); goto done; }
    qsort(files.v, files.n, sizeof *files.v, cmp);
    char p[1300];
    if (l->flat_audio) {
        snprintf(p, sizeof p, "%s/audio", out_dir);
        if (mkdir(p, 0777) && errno != EEXIST) { snprintf(err, errn, "layout: cannot make %s", p); goto done; }
        List seen = { 0, 0, 0 };
        for (size_t i = 0; i < files.n; i++) {
            const char* r = files.v[i];
            if (strncmp(r, "sounds/", 7) || !(has_ext(r, ".wav") || has_ext(r, ".ogg"))) continue;
            int dup = 0;
            for (size_t k = 0; k < seen.n && !dup; k++) dup = !strcmp(seen.v[k], base_of(r));
            if (dup) { if (report) fprintf(report, "layout: audio name repeated, kept the first: %s\n", r); continue; }
            if (add(&seen, base_of(r))) { list_free(&seen); snprintf(err, errn, "layout: out of memory"); goto done; }
            char from[1300];
            snprintf(from, sizeof from, "%s/%s", out_dir, r);
            snprintf(p, sizeof p, "%s/audio/%s", out_dir, base_of(r));
            if (copy_file(from, p)) { list_free(&seen); snprintf(err, errn, "layout: cannot write %s", p); goto done; }
        }
        list_free(&seen);
    }
    if (l->manifest) { /* FW: xvc font json: fonts/<basename>.json for every .xfnt (the first of a repeated name wins) */
        List seen = { 0, 0, 0 };
        for (size_t i = 0; i < files.n; i++) {
            const char* r = files.v[i];
            if (!has_ext(r, ".xfnt")) continue;
            const char* b = base_of(r);
            char name[1100];
            snprintf(name, sizeof name, "%.*s", (int)(strlen(b) - 5), b);
            int dup = 0;
            for (size_t k = 0; k < seen.n && !dup; k++) dup = !strcmp(seen.v[k], name);
            if (dup) { if (report) fprintf(report, "layout: font name repeated, kept the first: %s\n", r); continue; }
            if (add(&seen, name)) { list_free(&seen); snprintf(err, errn, "layout: out of memory"); goto done; }
            snprintf(p, sizeof p, "%s/fonts", out_dir);
            if (mkdir(p, 0777) && errno != EEXIST) { list_free(&seen); snprintf(err, errn, "layout: cannot make %s", p); goto done; }
            char from[1300], to[1300];
            snprintf(from, sizeof from, "%s/%s", out_dir, r);
            snprintf(to, sizeof to, "%s/fonts/%s.json", out_dir, name);
            int fr = font_json(from, to);
            if (fr < 0) { list_free(&seen); snprintf(err, errn, "layout: cannot write %s", to); goto done; }
            if (fr > 0 && report) fprintf(report, "layout: font not readable, no json: %s\n", r);
            if (fr == 0 && l->manifest_fonts) { /* FW: FW-XVC-MANIFEST-FONTS: glyph page PNG + a font entry */
                char png[1300], rec[1200];
                uint32_t pw = 0, ph = 0;
                snprintf(png, sizeof png, "%s/fonts/%s.png", out_dir, name);
                int pr = xvc_pack360_font_page(from, png, &pw, &ph);
                if (pr < 0) { list_free(&seen); snprintf(err, errn, "layout: cannot write %s", png); goto done; }
                if (pr > 0) { if (report) fprintf(report, "layout: font page not readable, no manifest entry: %s\n", r); }
                else {
                    snprintf(rec, sizeof rec, "%u %u %s", pw, ph, name);
                    if (add(&fpages, rec)) { list_free(&seen); snprintf(err, errn, "layout: out of memory"); goto done; }
                }
            }
        }
        list_free(&seen);
        snprintf(p, sizeof p, "%s/manifest.json.tmp", out_dir);
        FILE* f = fopen(p, "wb");
        if (!f) { snprintf(err, errn, "layout: cannot write %s", p); goto done; }
        fputs("{\"entries\":{", f);
        int first = 1;
        for (size_t i = 0; i < fpages.n; i++) { /* FW: FW-XVC-MANIFEST-FONTS: font entries first, key = bare font name */
            unsigned fw = 0, fh = 0;
            int at = 0;
            if (sscanf(fpages.v[i], "%u %u%n", &fw, &fh, &at) < 2) continue;
            const char* nm = fpages.v[i] + at + 1;
            char fj[1200], fp[1200];
            snprintf(fj, sizeof fj, "fonts/%s.json", nm);
            snprintf(fp, sizeof fp, "fonts/%s.png", nm);
            fprintf(f, "%s", first ? "\n" : ",\n");
            first = 0;
            jstr(f, nm);
            fputs(":{\"kind\":\"font\",\"file\":", f);
            jstr(f, fj);
            fputs(",\"png\":", f);
            jstr(f, fp);
            fprintf(f, ",\"w\":%u,\"h\":%u}", fw, fh);
        }
        for (size_t i = 0; i < files.n; i++) {
            const char* r = files.v[i];
            char key[1100], full[1300];
            snprintf(key, sizeof key, "%s", r);
            char* dot = strrchr(key, '.');
            if (!dot) continue;
            int tex = has_ext(r, ".xtex"), dxt = has_ext(r, ".dxt") || has_ext(r, ".dxl"), snd = has_ext(r, ".wav") || has_ext(r, ".ogg");
            if (!tex && !dxt && !snd) continue;
            *dot = 0;
            { /* FW: FW-XVC-MANIFEST-FONTS: the core lowercases keys, so a same-named texture/sound would replace the font */
                int clash = 0;
                for (size_t k = 0; k < fpages.n && !clash; k++) {
                    const char* sp = strchr(strchr(fpages.v[k], ' ') + 1, ' ');
                    clash = sp && !strcasecmp(sp + 1, key);
                }
                if (clash) {
                    if (report) fprintf(report, "layout: manifest key equals a font name, the font is kept: %s\n", r);
                    continue;
                }
            }
            snprintf(full, sizeof full, "%s/%s", out_dir, r);
            if (snd) {
                if (has_ext(r, ".ogg") && i + 1 < files.n) { /* "x.wav" sorts after "x.ogg": the .ogg entry carries its length */
                    char w[1110];
                    snprintf(w, sizeof w, "%s.wav", key);
                    if (!strcmp(files.v[i + 1], w)) {
                        snprintf(full, sizeof full, "%s/%s", out_dir, w);
                        uint32_t ms = wav_ms(full);
                        fprintf(f, "%s", first ? "\n" : ",\n");
                        first = 0;
                        jstr(f, key);
                        fprintf(f, ":{\"kind\":\"sound\",\"file\":");
                        jstr(f, r);
                        fprintf(f, ",\"duration_ms\":%u,\"loop_length\":0}", ms);
                        i++;
                        continue;
                    }
                }
                fprintf(f, "%s", first ? "\n" : ",\n");
                first = 0;
                jstr(f, key);
                fprintf(f, ":{\"kind\":\"sound\",\"file\":");
                jstr(f, r);
                fprintf(f, ",\"duration_ms\":%u,\"loop_length\":0}", has_ext(r, ".wav") ? wav_ms(full) : 0);
            } else {
                uint32_t w = 0, h = 0;
                if (tex_size(full, &w, &h)) continue;
                fprintf(f, "%s", first ? "\n" : ",\n");
                first = 0;
                jstr(f, key);
                fprintf(f, ":{\"kind\":\"texture\",\"%s\":", dxt ? "dxt" : "file");
                jstr(f, r);
                fprintf(f, ",\"w\":%u,\"h\":%u}", w, h);
            }
        }
        fputs("\n}}\n", f);
        int bad = ferror(f);
        if (fclose(f)) bad = 1;
        char fin[1300];
        snprintf(fin, sizeof fin, "%s/manifest.json", out_dir);
        remove(fin);
        if (bad || rename(p, fin)) { snprintf(err, errn, "layout: cannot write manifest.json"); goto done; }
        if (l->manifest_fonts) { /* FW: FW-XVC-MANIFEST-FONTS: the port reruns this step on a finished install until this exists */
            snprintf(p, sizeof p, "%s/manifest_fonts.ok", out_dir);
            FILE* mk = fopen(p, "wb");
            if (!mk || fclose(mk)) { snprintf(err, errn, "layout: cannot write %s", p); goto done; }
        }
    }
    rc = 0;
done:
    list_free(&fpages);
    list_free(&files);
    return rc;
}
