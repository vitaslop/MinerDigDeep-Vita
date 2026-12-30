// FW: xvc XACT runtime tuning: reader of the "tune" lines in <content>/xact.txt (origin: new, card FABLE-XACT)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xvc_xact_tune.h"

static int clampi(long v, long lo, long hi) { return (int)(v < lo ? lo : v > hi ? hi : v); }

int xvc_xact_tune_read(const char* content_dir, XvcXactTune* out) {
    char p[1300], line[1400];
    memset(out, 0, sizeof *out);
    snprintf(p, sizeof p, "%s/xact.txt", content_dir);
    FILE* f = fopen(p, "rb");
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "tune\t", 5)) continue;
        char* key = line + 5;
        char* tab = strchr(key, '\t');
        if (!tab) continue;
        *tab = 0;
        long v = strtol(tab + 1, NULL, 10);
        if (!strcmp(key, "version")) out->found = v >= 1;
        else if (!strcmp(key, "globals")) out->globals = v == 1;
        else if (!strcmp(key, "preload_mb")) out->preload_mb = clampi(v, 0, 256);
        else if (!strcmp(key, "preload_wait")) out->preload_wait = v == 1;
        else if (!strcmp(key, "cache_mb")) out->cache_mb = clampi(v, 0, 256);
    }
    fclose(f);
    if (!out->found) memset(out, 0, sizeof *out); /* tune lines without the version line: not ours */
    return 0;
}
