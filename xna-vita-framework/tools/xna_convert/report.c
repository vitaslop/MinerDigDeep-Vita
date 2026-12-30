// FW: PC content converter report (origin: tools/xna_convert/report.c)
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "report.h"

typedef struct { RepCat cat; int wave; char *reason, *path; } Item;
static Item *items;
static size_t nitems, cap;
static int counts[REP_CATS], lost;   /* lost = entries dropped for lack of memory */
static const char *root_dir = "";

static const char *const titles[REP_CATS] = {
    "FAILED to convert",
    "NO USABLE OUTPUT, not counted as a failure without --strict",
    "DAMAGED AUDIO (output written, bad input data dropped), not counted as a failure without --strict",
    "XNB COPIED AS IS (no converter for the type; usable only if the runtime or the port reads it)",
    "OTHER FILES COPIED AS IS (not converted)",
    "LEFT OUT on purpose",
    "CONVERTED WITH LOSSES",
};

void rep_root(const char *root) { root_dir = root; }

/* names come from the game's files: control characters must not forge report lines */
static char *clean_dup(const char *s) {
    size_t n = strlen(s);
    char *d = malloc(n + 1);
    if (!d) return NULL;
    for (size_t i = 0; i <= n; i++) d[i] = (s[i] && ((unsigned char)s[i] < 32 || s[i] == 127)) ? '?' : s[i];
    return d;
}

static const char *relative(const char *path) {
    size_t n = strlen(root_dir);
    if (n && !strncmp(path, root_dir, n)) {
        const char *p = path + n;
        while (*p == '/') p++;
        if (*p) return p;
    }
    return path;
}

void rep_add(RepCat cat, const char *path, int wave, const char *reason, ...) {
    char b[512];
    va_list ap;
    va_start(ap, reason);
    vsnprintf(b, sizeof b, reason, ap);
    va_end(ap);
    counts[cat]++;
    if (nitems == cap) {
        size_t nc = cap ? cap * 2 : 256;
        Item *n = realloc(items, nc * sizeof *items);
        if (!n) { lost++; return; }
        items = n; cap = nc;
    }
    Item it = { cat, wave, clean_dup(b), clean_dup(relative(path)) };
    if (!it.reason || !it.path) { free(it.reason); free(it.path); lost++; return; }
    items[nitems++] = it;
}

int rep_has(const char *path) {
    const char *r = relative(path);
    for (size_t i = 0; i < nitems; i++)
        if (!strcmp(items[i].path, r)) return 1;
    return 0;
}

int rep_count(RepCat cat) { return counts[cat]; }

size_t rep_size(void) { return nitems; }   /* FW: FW-VCONV-RESUME */
void rep_get(size_t i, RepCat *cat, int *wave, const char **path, const char **reason) {
    *cat = items[i].cat; *wave = items[i].wave; *path = items[i].path; *reason = items[i].reason;
}

void rep_reset(void) {   /* FW: FW-CONVERT-LIB */
    for (size_t i = 0; i < nitems; i++) { free(items[i].reason); free(items[i].path); }
    free(items);
    items = NULL; nitems = cap = 0; lost = 0; root_dir = "";
    for (int i = 0; i < REP_CATS; i++) counts[i] = 0;
}

static int order(const void *a, const void *b) {
    const Item *x = a, *y = b;
    if (x->cat != y->cat) return (int)x->cat - (int)y->cat;
    int c = strcmp(x->reason, y->reason);
    if (!c) c = strcmp(x->path, y->path);
    return c ? c : x->wave - y->wave;
}

void rep_write(FILE *f, int per_group) {
    if (nitems) qsort(items, nitems, sizeof *items, order);
    fputs("\nCounts:\n", f);
    for (int c = 0; c < REP_CATS; c++) fprintf(f, "  %6d  %s\n", counts[c], titles[c]);
    if (lost) fprintf(f, "  %6d  entries not listed (out of memory)\n", lost);
    size_t i = 0;
    int cat = -1;
    while (i < nitems) {
        size_t e = i + 1;
        while (e < nitems && items[e].cat == items[i].cat && !strcmp(items[e].reason, items[i].reason)) e++;
        if ((int)items[i].cat != cat) { cat = items[i].cat; fprintf(f, "\n== %s [%d] ==\n", titles[cat], counts[cat]); }
        fprintf(f, "- %s [%u]\n", items[i].reason, (unsigned)(e - i));
        for (size_t k = i; k < e; k++) {
            if (per_group && k - i >= (size_t)per_group) { fprintf(f, "    ... %u more (see CONVERT_REPORT.txt)\n", (unsigned)(e - k)); break; }
            if (items[k].wave >= 0) fprintf(f, "    %s wave %03d\n", items[k].path, items[k].wave);
            else fprintf(f, "    %s\n", items[k].path);
        }
        i = e;
    }
}
