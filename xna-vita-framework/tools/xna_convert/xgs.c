/* FW: PC content converter (origin: xna-vita-framework/tools/xna_convert/xgs.c, card XACT-GLOBALS) */
/* XACT global settings parser (also compiles as C++: the engine runtime includes a copy). Bounds-checked; a damaged file returns XGS_ERR_FORMAT, never reads past the buffer. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "xc_io.h"
#include "xgs.h"

typedef struct { const uint8_t *b, *p, *end; int be, bad; } Rd;
static void seek(Rd *r, uint32_t off) { if (off > (uint32_t)(r->end - r->b)) { r->bad = 1; r->p = r->end; } else r->p = r->b + off; }
static uint32_t rn(Rd *r, int n) {
    uint32_t v = 0;
    if (r->bad || r->end - r->p < n) { r->bad = 1; return 0; }
    if (r->be) for (int i = 0; i < n; i++) v = (v << 8) | r->p[i];
    else for (int i = n - 1; i >= 0; i--) v = (v << 8) | r->p[i];
    r->p += n;
    return v;
}
static uint32_t r8(Rd *r) { return rn(r, 1); }
static uint32_t r16(Rd *r) { return rn(r, 2); }
static uint32_t r32(Rd *r) { return rn(r, 4); }
static float rf(Rd *r) { uint32_t u = r32(r); float f; memcpy(&f, &u, 4); return isfinite(f) ? f : 0.0f; }
static void skip(Rd *r, int n) { if (r->bad || r->end - r->p < n) { r->bad = 1; return; } r->p += n; }
static int volbyte(Rd *r) {   /* same curve as xsb.c: 0xB4 = 0 dB, 0 = silent */
    uint32_t b = r8(r);
    if (!b) return -9600;
    int v = (int)lround(3969.0 * log10(b / 28240.0) + 8715.0);
    return v < -9600 ? -9600 : v;
}
/* NUL-terminated names stored one after another */
static void names(Rd *r, uint32_t off, int n, char *dst, size_t stride) {
    if (!off || off == 0xffffffffu) return;
    seek(r, off);
    for (int i = 0; i < n && !r->bad; i++) {
        char *d = dst + stride * (size_t)i; size_t k = 0;
        while (r->p < r->end && *r->p) { if (k < 63) d[k++] = (char)*r->p; r->p++; }
        d[k] = 0;
        if (r->p < r->end) r->p++; else r->bad = 1;
    }
}

static int parse(Xgs *x, const uint8_t *d, size_t len) {
    Rd r = { d, d, d + len, 1, 0 };
    if (len < 0x50) return XGS_ERR_FORMAT;
    if (!memcmp(d, "FSGX", 4)) r.be = 1; else if (!memcmp(d, "XGSF", 4)) r.be = 0; else return XGS_ERR_FORMAT;
    x->big_endian = r.be;
    skip(&r, 4);
    x->tool_version = (int)r16(&r); x->format_version = (int)r16(&r);
    skip(&r, 2 + 8 + 1);                               /* crc, last modified, platform */
    x->ncategories = (int)r16(&r); x->nvariables = (int)r16(&r);
    skip(&r, 4);                                       /* blob1/blob2 counts */
    x->nrpcs = (int)r16(&r);
    skip(&r, 4);                                       /* DSP preset / parameter counts */
    uint32_t o_cat = r32(&r), o_var = r32(&r); skip(&r, 4);
    uint32_t o_catidx = r32(&r); skip(&r, 4);
    uint32_t o_varidx = r32(&r), o_catname = r32(&r), o_varname = r32(&r), o_rpc = r32(&r);
    (void)o_catidx; (void)o_varidx;
    if (r.bad) return XGS_ERR_FORMAT;
    x->categories = (XgsCategory *)calloc(x->ncategories ? x->ncategories : 1, sizeof(XgsCategory));
    x->variables = (XgsVariable *)calloc(x->nvariables ? x->nvariables : 1, sizeof(XgsVariable));
    x->rpcs = (XgsRpc *)calloc(x->nrpcs ? x->nrpcs : 1, sizeof(XgsRpc));
    if (!x->categories || !x->variables || !x->rpcs) return XGS_ERR_NOMEM;
    seek(&r, o_cat);
    for (int i = 0; i < x->ncategories && !r.bad; i++) {
        XgsCategory *c = &x->categories[i];
        c->max_instances = (uint8_t)r8(&r);
        c->fade_in_ms = (uint16_t)r16(&r); c->fade_out_ms = (uint16_t)r16(&r);
        c->max_instance_behavior = (uint8_t)(r8(&r) >> 3);
        uint32_t p = r16(&r); c->parent = p == 0xffff ? -1 : (int)p;
        c->volume_cdb = volbyte(&r);
        c->visibility = (uint8_t)r8(&r);
    }
    seek(&r, o_var);
    for (int i = 0; i < x->nvariables && !r.bad; i++) {
        XgsVariable *v = &x->variables[i];
        v->access = (uint8_t)r8(&r); v->initial = rf(&r); v->min = rf(&r); v->max = rf(&r);
    }
    if (x->nrpcs) {
        seek(&r, o_rpc);
        for (int i = 0; i < x->nrpcs && !r.bad; i++) {
            XgsRpc *c = &x->rpcs[i];
            c->code = (uint32_t)(r.p - r.b);
            c->variable = (uint16_t)r16(&r);
            c->npoints = (int)r8(&r);
            c->parameter = (uint16_t)r16(&r);
            for (int j = 0; j < c->npoints && !r.bad; j++) { c->points[j].x = rf(&r); c->points[j].y = rf(&r); c->points[j].type = (uint8_t)r8(&r); }
        }
    }
    if (r.bad) return XGS_ERR_FORMAT;
    names(&r, o_catname, x->ncategories, x->categories[0].name, sizeof(XgsCategory));
    names(&r, o_varname, x->nvariables, x->variables[0].name, sizeof(XgsVariable));
    for (int i = 0; i < x->ncategories; i++) if (x->categories[i].parent >= x->ncategories) x->categories[i].parent = -1;
    return r.bad ? XGS_ERR_FORMAT : XGS_OK;
}

int xgs_open_mem(Xgs *x, const uint8_t *data, size_t len) {
    memset(x, 0, sizeof *x);
    int rc = parse(x, data, len);
    if (rc != XGS_OK) xgs_close(x);
    return rc;
}
int xgs_open(Xgs *x, const char *path) {
    memset(x, 0, sizeof *x);
    FILE *f = xc_fopen_in(path); if (!f) return XGS_ERR_IO;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return XGS_ERR_IO; }
    long n = ftell(f); rewind(f);
    if (n <= 0 || n > (64L << 20)) { fclose(f); return XGS_ERR_FORMAT; }
    uint8_t *b = (uint8_t *)malloc((size_t)n); if (!b) { fclose(f); return XGS_ERR_NOMEM; }
    size_t got = fread(b, 1, (size_t)n, f); fclose(f);
    int rc = got == (size_t)n ? xgs_open_mem(x, b, (size_t)n) : XGS_ERR_IO;
    free(b);
    return rc;
}
void xgs_close(Xgs *x) { free(x->categories); free(x->variables); free(x->rpcs); memset(x, 0, sizeof *x); }
int xgs_find_category(const Xgs *x, const char *name) {
    for (int i = 0; i < x->ncategories; i++) if (!strcmp(x->categories[i].name, name)) return i;
    return -1;
}
const XgsRpc *xgs_find_rpc(const Xgs *x, uint32_t code) {
    for (int i = 0; i < x->nrpcs; i++) if (x->rpcs[i].code == code) return &x->rpcs[i];
    return NULL;
}
static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c == '"' || c == '\\') fprintf(f, "\\%c", c); else if (c < 32) fprintf(f, "\\u%04x", c); else fputc(c, f); }
    fputc('"', f);
}
/* {"cats":[{"name","limit","behavior","fadein","fadeout","parent","vol"}],"vars":[{"name","access","init","min","max"}],
    "rpcs":[{"code","var","param","pts":[[x,y,type],...]}]}  (vol in 1/100 dB, times in ms) */
int xgs_dump_json(const Xgs *x, FILE *f) {
    fputs("{\"cats\":[", f);
    for (int i = 0; i < x->ncategories; i++) {
        const XgsCategory *c = &x->categories[i];
        if (i) fputc(',', f);
        fputs("{\"name\":", f); jstr(f, c->name);
        fprintf(f, ",\"limit\":%d,\"behavior\":%d,\"fadein\":%d,\"fadeout\":%d,\"parent\":%d,\"vol\":%d}",
                c->max_instances, c->max_instance_behavior, c->fade_in_ms, c->fade_out_ms, c->parent, c->volume_cdb);
    }
    fputs("],\"vars\":[", f);
    for (int i = 0; i < x->nvariables; i++) {
        const XgsVariable *v = &x->variables[i];
        if (i) fputc(',', f);
        fputs("{\"name\":", f); jstr(f, v->name);
        fprintf(f, ",\"access\":%d,\"init\":%g,\"min\":%g,\"max\":%g}", v->access, (double)v->initial, (double)v->min, (double)v->max);
    }
    fputs("],\"rpcs\":[", f);
    for (int i = 0; i < x->nrpcs; i++) {
        const XgsRpc *c = &x->rpcs[i];
        if (i) fputc(',', f);
        fprintf(f, "{\"code\":%u,\"var\":%d,\"param\":%d,\"pts\":[", (unsigned)c->code, c->variable, c->parameter);
        for (int j = 0; j < c->npoints; j++) fprintf(f, "%s[%g,%g,%d]", j ? "," : "", (double)c->points[j].x, (double)c->points[j].y, c->points[j].type);
        fputs("]}", f);
    }
    fputs("]}\n", f);
    return ferror(f) ? -1 : 0;
}
