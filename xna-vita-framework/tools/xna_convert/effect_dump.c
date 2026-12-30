/* FW: XBLIG-REPLACEMENT-EFFECTS. Finds Effect XNBs under game content folders and dumps each effect's FX blob (once per hash)
 * so tools/xna_convert/fxlib.py can classify it. Reads files only; blobs go to <out>/blobs (keep under work/, never commit).
 *   effect_dump <out dir> <root dir>...      writes <out>/index.tsv:
 *   kind \t root \t relpath \t xnb version \t blob bytes \t blob hash \t primary reader
 *   kind: effect (EffectReader primary object), embedded (another primary type whose reader list names an Effect/EffectMaterial
 *   reader, e.g. a Model with custom materials), error (unreadable XNB). Other XNBs only count in the "xnb" total line. */
#define _XOPEN_SOURCE 700
#include "xnb.h"
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const char *g_out, *g_root;
static FILE *g_idx;
static unsigned long g_xnb, g_fx, g_emb, g_err;

static size_t frd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

static unsigned long long fnv64(const unsigned char *p, size_t n) {
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

/* Reader names are assembly-qualified ("Ns.EffectReader, Assembly, Version=4.0.0.0, ..."): take the type part before ',' or '['
 * first, then the text after its last '.'; a plain strrchr over the whole string lands inside the version number. */
static int reader_is(const char *r, const char *want) {
    size_t n = strcspn(r, ",[");
    const char *b = r;
    for (size_t i = 0; i < n; i++) if (r[i] == '.' || r[i] == '+') b = r + i + 1;
    size_t bl = (size_t)(r + n - b), wl = strlen(want);
    while (bl && b[bl - 1] == ' ') bl--;
    return bl == wl && !strncmp(b, want, wl);
}
static int is_effect_reader(const char *r) {
    return reader_is(r, "EffectReader");   /* not BasicEffectReader / SkinnedEffectReader / ... (stock, handled by model.c) */
}

static void one(const char *path) {
    const char *rel = path + strlen(g_root); while (*rel == '/') rel++;
    FILE *f = fopen(path, "rb"); if (!f) return;
    g_xnb++;
    XnbStream s; int rc = xnb_stream_open(&s, frd, f);
    if (rc != XNB_OK) { fprintf(g_idx, "error\t%s\t%s\t0\t0\t-\t%s\n", g_root, rel, xnb_strerror(rc)); g_err++; fclose(f); return; }
    if (s.primary_id == 1 && is_effect_reader(s.reader0)) {
        uint32_t n = xnb_stream_u32(&s);
        unsigned char *b = n > 0 && n < (64u << 20) ? malloc(n) : NULL;
        if (!b || xnb_stream_read(&s, b, n) != n) {
            fprintf(g_idx, "error\t%s\t%s\t%d\t%u\t-\tshort effect blob\n", g_root, rel, s.version, n); g_err++;
        } else {
            char hs[17], bp[4096]; snprintf(hs, sizeof hs, "%016llx", fnv64(b, n));
            snprintf(bp, sizeof bp, "%s/blobs/%s.fxb", g_out, hs);
            struct stat st;
            if (stat(bp, &st) != 0) { FILE *o = fopen(bp, "wb"); if (o) { fwrite(b, 1, n, o); fclose(o); } }
            fprintf(g_idx, "effect\t%s\t%s\t%d\t%u\t%s\t%s\n", g_root, rel, s.version, n, hs, s.reader0); g_fx++;
        }
        free(b);
    } else {
        for (uint32_t i = 0; i < s.nrn; i++) {
            const char *r = s.rn[i];
            if (reader_is(r, "EffectReader") || reader_is(r, "EffectMaterialReader")) {
                fprintf(g_idx, "embedded\t%s\t%s\t%d\t0\t-\t%s\n", g_root, rel, s.version, s.reader0); g_emb++; break;
            }
        }
    }
    xnb_stream_close(&s); fclose(f);
}

static int walk(const char *p, const struct stat *st, int type, struct FTW *fw) {
    (void)st; (void)fw;
    size_t n = strlen(p);
    if (type == FTW_F && n > 4 && !strcasecmp(p + n - 4, ".xnb")) one(p);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: effect_dump <out dir> <root dir>...\n"); return 2; }
    g_out = argv[1];
    char d[4096]; mkdir(g_out, 0777); snprintf(d, sizeof d, "%s/blobs", g_out); mkdir(d, 0777);
    snprintf(d, sizeof d, "%s/index.tsv", g_out);
    g_idx = fopen(d, "w"); if (!g_idx) { perror(d); return 1; }
    for (int i = 2; i < argc; i++) {
        g_root = argv[i];
        unsigned long x0 = g_xnb;
        if (nftw(g_root, walk, 32, FTW_PHYS) != 0) fprintf(stderr, "cannot walk %s\n", g_root);
        fprintf(g_idx, "xnb\t%s\t-\t0\t%lu\t-\t-\n", g_root, g_xnb - x0);
    }
    fclose(g_idx);
    printf("effect_dump: %lu xnb, %lu effect, %lu embedded, %lu unreadable\n", g_xnb, g_fx, g_emb, g_err);
    return 0;
}
