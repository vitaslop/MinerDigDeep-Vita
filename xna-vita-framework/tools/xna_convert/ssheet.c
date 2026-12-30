/* FW: PC content converter (origin: xna-games-collection/convert/ssheet.c) */
/* XNB sprite sheet reader + .xsht writer. See ssheet.h. */
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "ssheet.h"

#define MAX_ITEMS 65536u

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

static int32_t count_head(XnbStream *s) {   /* object type id + count; -1 on null/error */
    if (xnb_stream_v7(s) == 0) return -1;
    uint32_t n = xnb_stream_u32(s);
    return (xnb_stream_status(s) != XNB_OK || n > MAX_ITEMS) ? -1 : (int32_t)n;
}

static int load(XnbReadFn rd, void *ud, int flags, SpriteSheetXnb *o) {
    XnbStream s; int rc, sample = 0;
    rc = xnb_stream_open(&s, rd, ud);
    if (rc != XNB_OK) return rc;
    if (s.primary_id < 1 || s.primary_id > s.nrn || !strstr(s.rn[s.primary_id - 1], "SpriteSheet")) { rc = SSHEET_ERR_NOT_SHEET; goto done; }
    sample = strstr(s.rn[s.primary_id - 1], "SpriteSheetRuntime") != NULL;   /* the XNA sample's own namespace: errors are real errors */
    if (xnb_stream_v7(&s) == 0) { rc = XNB_ERR_FORMAT; goto done; }        /* texture object type id */
    s.skip_mips = 1;
    rc = xnb_read_texture_body(&s, flags, &o->tex);
    if (rc != XNB_OK) goto done;
    {
        int32_t n = count_head(&s);
        if (n < 0) { rc = XNB_ERR_FORMAT; goto done; }
        o->rects = (SsRect *)calloc(n ? (size_t)n : 1, sizeof(SsRect));
        if (!o->rects) { rc = XNB_ERR_NOMEM; goto done; }
        o->nrects = (uint32_t)n;
        for (int32_t i = 0; i < n; i++) {
            o->rects[i].x = (int32_t)xnb_stream_u32(&s); o->rects[i].y = (int32_t)xnb_stream_u32(&s);
            o->rects[i].w = (int32_t)xnb_stream_u32(&s); o->rects[i].h = (int32_t)xnb_stream_u32(&s);
        }
    }
    {
        int32_t n = count_head(&s);
        if (n < 0) { rc = XNB_ERR_FORMAT; goto done; }
        o->names = (SsName *)calloc(n ? (size_t)n : 1, sizeof(SsName));
        if (!o->names) { rc = XNB_ERR_NOMEM; goto done; }
        o->nnames = (uint32_t)n;
        for (int32_t i = 0; i < n; i++) {
            if (xnb_stream_v7(&s) == 0) { rc = XNB_ERR_FORMAT; goto done; }   /* string object type id */
            uint32_t len = xnb_stream_v7(&s);
            if (xnb_stream_status(&s) != XNB_OK || len > 1024) { rc = XNB_ERR_FORMAT; goto done; }
            o->names[i].name = (char *)calloc(len + 1, 1);
            if (!o->names[i].name) { rc = XNB_ERR_NOMEM; goto done; }
            if (xnb_stream_read(&s, o->names[i].name, len) != len) { rc = XNB_ERR_FORMAT; goto done; }
            o->names[i].index = (int32_t)xnb_stream_u32(&s);
            if (o->names[i].index < 0 || (uint32_t)o->names[i].index >= o->nrects) { rc = XNB_ERR_FORMAT; goto done; }
        }
    }
    rc = xnb_stream_status(&s);
done:
    xnb_stream_close(&s);
    /* a game's own SpriteSheet type with another layout: leave the file to the next kind */
    if (!sample && (rc == XNB_ERR_FORMAT || rc == XNB_ERR_UNSUPPORTED || rc == XNB_ERR_IO)) rc = SSHEET_ERR_NOT_SHEET;
    return rc;
}

int ssheet_load_file(const char *path, int flags, SpriteSheetXnb *out) {
    memset(out, 0, sizeof *out);
    FILE *f = xc_fopen_in(path);
    if (!f) return XNB_ERR_IO;
    int rc = load(file_rd, f, flags, out);
    fclose(f);
    if (rc != XNB_OK) ssheet_free(out);
    return rc;
}

static int put32(FILE *f, uint32_t v) { return fwrite(&v, 4, 1, f) == 1; }

int ssheet_write_xsht_file(const SpriteSheetXnb *s, const char *path) {
    FILE *f = xc_fopen_out(path);
    if (!f) return -1;
    int ok = fwrite("XSH1", 1, 4, f) == 4 && put32(f, s->nrects);
    ok = ok && fwrite(s->rects, sizeof(SsRect), s->nrects, f) == s->nrects && put32(f, s->nnames);
    for (uint32_t i = 0; ok && i < s->nnames; i++) {
        uint32_t len = (uint32_t)strlen(s->names[i].name);
        ok = put32(f, len) && fwrite(s->names[i].name, 1, len, f) == len && put32(f, (uint32_t)s->names[i].index);
    }
    if (fclose(f)) ok = 0;
    return ok ? 0 : -1;
}

void ssheet_free(SpriteSheetXnb *s) {
    if (s->tex.pixels) xnb_free_texture(&s->tex);
    if (s->names) for (uint32_t i = 0; i < s->nnames; i++) free(s->names[i].name);
    free(s->names); free(s->rects);
    memset(s, 0, sizeof *s);
}
