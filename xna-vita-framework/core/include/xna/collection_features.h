/* FW: achievements, guide (COLLECTION-FEATURE-GATE). One answer to: may the achievement pop-up, its sound, the list and the Guide show?
 * They belong to the XNA Games Collection: on when the game was started from it, else only when it is installed and its setting for
 * standalone games is on. Off: nothing is read, decoded, uploaded or drawn for them; unlocks are still saved. Plain C or C++, no source
 * file to add to a build (weak functions, one shared answer per program). Doc: docs/ACHIEVEMENTS.md "Only with the collection". Not XNA. */
#ifndef XNA_COLLECTION_FEATURES_H
#define XNA_COLLECTION_FEATURES_H
#include <stdio.h>
#include <string.h>
#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define XNA_CF_WEAK __attribute__((weak))
#define XNA_COLLECTION_TITLE_ID "XGCL00001"
#define XNA_COLLECTION_EBOOT "ux0:app/" XNA_COLLECTION_TITLE_ID "/eboot.bin"
#define XNA_COLLECTION_SETTING "ux0:data/xcc/standalone_features.txt"

/* How the question is answered; host tests replace it. */
typedef struct xna_cf_probe {
    int (*title_id)(char* out, int size);                   /* running title ID; 1 = known */
    int (*exists)(const char* path);                        /* 1 = there; 0 = not there, or not allowed to look */
    int (*read)(const char* path, char* out, int size);     /* bytes read, < 0 = no file */
} xna_cf_probe;

typedef struct xna_cf_state {
    int mode;       /* 0 = not asked yet, 1 = on, -1 = off */
    int said;
    const char* why;
    const xna_cf_probe* probe;
} xna_cf_state;

XNA_CF_WEAK xna_cf_state* xna_cf_get(void) {
    static xna_cf_state s;
    return &s;
}

XNA_CF_WEAK int xna_cf_title_id(char* out, int size) {
#ifdef __vita__
    return sceAppMgrAppParamGetString(0, 12, out, (SceSize)size) >= 0;
#else
    (void)out; (void)size;
    return 0;
#endif
}

XNA_CF_WEAK int xna_cf_exists(const char* path) {
#ifdef __vita__
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
#else
    (void)path;
    return 0;
#endif
}

XNA_CF_WEAK int xna_cf_read(const char* path, char* out, int size) {
    FILE* f = fopen(path, "rb");
    int n;
    if (!f) return -1;
    n = (int)fread(out, 1, (size_t)size, f);
    fclose(f);
    return n;
}

/* "1" with spaces or line ends around it (and an editor's UTF-8 mark in front); anything else is off */
XNA_CF_WEAK int xna_cf_is_one(const char* s, int n) {
    int i = n >= 3 && memcmp(s, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    if (i >= n || s[i++] != '1') return 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    return i == n;
}

/* 1 = show them. Looks once per program start (at most one title ID, one stat, one small file), then only returns the answer. */
XNA_CF_WEAK int xna_collection_features(void) {
    xna_cf_state* s = xna_cf_get();
    if (!s->mode) {
        const xna_cf_probe* p = s->probe;
        char b[64];
        int n;
        memset(b, 0, sizeof b);
        if ((p ? p->title_id : xna_cf_title_id)(b, (int)sizeof b - 1) && strcmp(b, XNA_COLLECTION_TITLE_ID) == 0) {
            s->why = "on, started from the collection";
            s->mode = 1;
        } else if (!(p ? p->exists : xna_cf_exists)(XNA_COLLECTION_EBOOT)) {
            s->why = "off, the collection is not installed (or this app may not look)";
            s->mode = -1;
        } else if ((n = (p ? p->read : xna_cf_read)(XNA_COLLECTION_SETTING, b, (int)sizeof b)) > 0 && n < (int)sizeof b && xna_cf_is_one(b, n)) {
            s->why = "on, the collection is installed and allows them in standalone games";
            s->mode = 1;
        } else {
            s->why = "off, the collection's setting for standalone games is off";
            s->mode = -1;
        }
    }
    return s->mode > 0;
}

/* The reason, e.g. "off, the collection is not installed (or this app may not look)". */
XNA_CF_WEAK const char* xna_collection_features_why(void) {
    xna_collection_features();
    return xna_cf_get()->why;
}

/* 1 the first time only: whoever gets it writes the one log line "collection features: <why>". */
XNA_CF_WEAK int xna_collection_features_say(void) {
    const int first = !xna_cf_get()->said;
    xna_cf_get()->said = 1;
    return first;
}

/* 1 / 0 = on / off without looking, -1 = look (again) at the next question. For tests and the framework's own samples (config key
 * collectionFeatures); a game never sets it. Call before achievements and Guide are set up. */
XNA_CF_WEAK void xna_collection_features_set(int on) {
    xna_cf_state* s = xna_cf_get();
    s->said = 0;
    s->mode = on < 0 ? 0 : on ? 1 : -1;
    s->why = on < 0 ? "" : on ? "on, set by the program" : "off, set by the program";
}

/* Host tests: another way to look (kept, not copied; NULL = the real one), and look again. */
XNA_CF_WEAK void xna_collection_features_probe(const xna_cf_probe* p) {
    xna_cf_get()->probe = p;
    xna_collection_features_set(-1);
}

#ifdef __cplusplus
}
#endif
#endif
