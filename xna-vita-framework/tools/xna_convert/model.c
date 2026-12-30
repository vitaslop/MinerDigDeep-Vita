/* FW: PC content converter (origin: xna-games-collection/convert/model.c) */
/* XNB Model reader + .xmdl writer. See model.h. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "model.h"
#include "model_elem.h"

static char g_why[200];
static int fail(int rc, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_why, sizeof g_why, fmt, ap); va_end(ap);
    return rc;
}
const char *model_why(void) { return g_why; }
const char *model_strerror(int c) { return c == MODEL_ERR_NOT_MODEL ? "primary asset is not a Model" : xnb_strerror(c); }

/* element formats / usages normalised to XNA 4.0 numbering */
enum { F_SINGLE, F_V2, F_V3, F_V4, F_COLOR, F_BYTE4, F_SHORT2, F_SHORT4, F_NSHORT2, F_NSHORT4, F_HALF2, F_HALF4, F_RG32, F_RGBA64, F_U101010 };
typedef char f_matches_xna_vf[((int)F_HALF4 == (int)XNA_VF_HALF4 && (int)F_COLOR == (int)XNA_VF_COLOR) ? 1 : -1];
enum { U_POS, U_COLOR, U_TEX, U_NORMAL, U_BINORMAL, U_TANGENT, U_BIDX, U_BWGT };
static const int FMT31[15] = { F_SINGLE, F_V2, F_V3, F_V4, F_COLOR, F_BYTE4, F_SHORT2, F_SHORT4, F_NSHORT2, F_NSHORT4, F_RG32, F_RGBA64, F_U101010, F_HALF2, F_HALF4 };
/* byte size per format, order: SINGLE V2 V3 V4 COLOR BYTE4 SHORT2 SHORT4 NSHORT2 NSHORT4 HALF2 HALF4 RG32 RGBA64 U101010 */
static const int FSIZE[15] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 8, 4, 8, 4, 8, 4 };
static int usg31(int u) {
    switch (u) { case 0: return U_POS; case 1: return U_BWGT; case 2: return U_BIDX; case 3: return U_NORMAL; case 4: return 20; case 5: return U_TEX;
                 case 6: return U_TANGENT; case 7: return U_BINORMAL; case 8: return 21; case 10: return U_COLOR; case 11: return 22; case 12: return 23; case 13: return 24; }
    return 31;
}

typedef struct { int32_t off, fmt, usg, idx; } Elem;
typedef struct { Elem *e; uint32_t n; uint32_t stride; } Decl;
typedef struct { int kind; float dif[3], emi[3], spec[3], power, alpha; int ntex, primary; char tex[16][128]; } Mat;
enum { SH_NONE = 0, SH_VB, SH_IB, SH_MAT };
typedef struct {
    int kind;
    Decl d; uint32_t vcount; uint8_t *vdata; size_t vbytes;     /* VB */
    int sixteen; uint8_t *idata; size_t ibytes;                  /* IB */
    Mat mat;                                                     /* MAT */
} Shared;
typedef struct { int32_t so, base, nv, start, prims, decl, vb, ib, ef, bone; float sphere[4]; char mname[128]; size_t t0, t1; } PartRef;
typedef struct { int32_t bone; float sphere[4]; char name[32]; uint32_t pr0, npr; size_t t0, t1; } MeshRef;   /* FW: t0..t1 = tag object in Ctx.rec */

typedef enum { V_NULL, V_STR, V_EXT, V_FLOAT, V_VEC, V_INT, V_BOOL, V_OTHER } VKind;
typedef struct { VKind k; int n; float f[4]; char s[128]; } Value;

typedef struct {
    XnbStream *s;
    char pname[100];                  /* reader name of the unreadable shared effect */
    int partial;                      /* parsing stopped at a shared effect we cannot read: later shared resources are unknown */
    int ver, be;
    Shared *sh; uint32_t nsh, capsh;
    Decl *decls; uint32_t ndecl;      /* 3.1 declaration table */
    PartRef *pr; uint32_t npr, cappr;
    int rc;
    const uint8_t *mem; size_t mpos, mlen; int merr;   /* memory mode (resync after an unknown tag object) */
    uint32_t lastt;                  /* type id of the last read_obj */
    uint32_t outert;                 /* the same, of the outer object when the reader nests others */
    MeshRef *mr; uint32_t nmr, capmr;
    uint8_t *rec; size_t nrec, caprec; int recon, recbad;   /* FW: raw bytes of the mesh and part tag objects (recon = copying) */
} Ctx;

/* FW: readers of a game whose bytes are exactly those of a built-in reader; see model.h */
static const char *const builtin_alias[] = {
    /* Kodu Game Lab: ModelMesh.Tag = TileProcessor.UIMeshData, ReadVector3 Min then Max: the bytes of a BoundingBox */
    "TileProcessor.UIMeshDataReader", "Microsoft.Xna.Framework.Content.BoundingBoxReader",
    NULL, NULL
};
const char *const *model_reader_alias = builtin_alias;
int model_keep_tangents;   /* FW: ZG-VB-GETDATA: see model.h */
int model_keep_tag;        /* FW: see model.h */
static const char *alias_of(const char *rn) {
    size_t l = strcspn(rn, ",");
    for (const char *const *a = model_reader_alias; a && a[0] && a[1]; a += 2)
        if (strlen(a[0]) == l && !memcmp(rn, a[0], l)) return a[1];
    return rn;
}

static void rec_add(Ctx *c, const void *p, size_t n) {
    if (!n || c->recbad) return;
    if (c->nrec + n > c->caprec) {
        size_t cap = c->caprec ? c->caprec : 256;
        while (cap < c->nrec + n) cap *= 2;
        uint8_t *d = (uint8_t *)realloc(c->rec, cap);
        if (!d) { c->recbad = 1; return; }
        c->rec = d; c->caprec = cap;
    }
    memcpy(c->rec + c->nrec, p, n); c->nrec += n;
}

static size_t cread(Ctx *c, void *dst, size_t n) {
    if (c->mem) {
        if (c->mlen - c->mpos < n) { c->merr = 1; c->mpos = c->mlen; memset(dst, 0, n); return 0; }
        memcpy(dst, c->mem + c->mpos, n); c->mpos += n; return n;
    }
    size_t k = xnb_stream_read(c->s, dst, n);
    if (c->recon) rec_add(c, dst, k);
    return k;
}
static void seterr(Ctx *c) { if (c->mem) c->merr = 1; else c->s->err = 1; }
static int bad(Ctx *c) { return c->mem ? c->merr : xnb_stream_status(c->s) != XNB_OK; }
static uint32_t u8(Ctx *c) { uint8_t b = 0; cread(c, &b, 1); return b; }
static int32_t i32(Ctx *c) { uint8_t b[4] = { 0 }; cread(c, b, 4); return (int32_t)(b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24)); }
static float f32(Ctx *c) { uint32_t u = (uint32_t)i32(c); float f; memcpy(&f, &u, 4); return f; }
static uint32_t v7(Ctx *c) {
    uint32_t v = 0; int sh = 0;
    for (;;) { uint32_t b = u8(c); if (bad(c)) return 0; v |= (b & 0x7F) << sh; sh += 7; if (!(b & 0x80) || sh > 28) return v; }
}

/* string: v7 length + UTF-8; copies up to cap-1 bytes, consumes everything */
static void rstring(Ctx *c, char *dst, size_t cap) {
    uint32_t len = v7(c), n = 0;
    if (len > (1u << 20)) { c->rc = fail(XNB_ERR_FORMAT, "string length %u", len); seterr(c); len = 0; }
    while (len && !bad(c)) {
        uint8_t tmp[256]; uint32_t k = len < sizeof tmp ? len : (uint32_t)sizeof tmp;
        cread(c, tmp, k);
        for (uint32_t i = 0; i < k; i++) if (n + 1 < cap) dst[n++] = (char)tmp[i];
        len -= k;
    }
    if (cap) dst[n < cap ? n : cap - 1] = 0;
}

static const char *tname(Ctx *c, uint32_t t) { return t >= 1 && t <= c->s->nrn ? c->s->rn[t - 1] : NULL; }
static int is_reader(const char *n, const char *r) {   /* n = "Microsoft.Xna...Content.<r>[`2...], asm..." */
    size_t l = strlen(r); const char *p = n;
    while (*p && *p != ',' && *p != '[') p++;
    if ((size_t)(p - n) < l) return 0;
    if (memcmp(p - l, r, l)) return 0;
    return (p - l == n) || p[-(long)l - 1] == '.';
}
/* generic dictionary key/value type names */
static int dict_types(const char *n, char *kt, char *vt, size_t cap) {
    const char *a = strstr(n, "[[");
    const char *b = strstr(n, "],[");
    if (!a || !b) return 0;
    a += 2; b += 3;
    size_t i = 0; while (a[i] && a[i] != ',' && a[i] != ']' && i + 1 < cap) { kt[i] = a[i]; i++; } kt[i] = 0;
    i = 0; while (b[i] && b[i] != ',' && b[i] != ']' && i + 1 < cap) { vt[i] = b[i]; i++; } vt[i] = 0;
    return 1;
}

static int read_obj(Ctx *c, Value *v) {   /* ReadObject<object>: type id + content */
    memset(v, 0, sizeof *v);
    uint32_t t = v7(c);
    if (bad(c)) return c->rc = XNB_ERR_IO;
    c->lastt = c->outert = t;
    if (t == 0) { v->k = V_NULL; return XNB_OK; }
    const char *n = tname(c, t);
    if (!n) return c->rc = fail(XNB_ERR_UNSUPPORTED, "type id %u beyond reader list", t);
    n = alias_of(n);
    if (is_reader(n, "StringReader")) { v->k = V_STR; rstring(c, v->s, sizeof v->s); }
    else if (is_reader(n, "ExternalReferenceReader")) { v->k = V_EXT; rstring(c, v->s, sizeof v->s); }
    else if (is_reader(n, "Int32Reader")) { v->k = V_INT; v->f[0] = (float)i32(c); }
    else if (is_reader(n, "SingleReader")) { v->k = V_FLOAT; v->f[0] = f32(c); }
    else if (is_reader(n, "BooleanReader")) { v->k = V_BOOL; v->f[0] = (float)u8(c); }
    else if (is_reader(n, "Vector2Reader")) { v->k = V_VEC; v->n = 2; for (int i = 0; i < 2; i++) v->f[i] = f32(c); }
    else if (is_reader(n, "Vector3Reader")) { v->k = V_VEC; v->n = 3; for (int i = 0; i < 3; i++) v->f[i] = f32(c); }
    else if (is_reader(n, "Vector4Reader")) { v->k = V_VEC; v->n = 4; for (int i = 0; i < 4; i++) v->f[i] = f32(c); }
    else if (is_reader(n, "BoundingBoxReader")) { v->k = V_OTHER; for (int i = 0; i < 6; i++) f32(c); }
    else if (is_reader(n, "BoundingSphereReader")) { v->k = V_OTHER; for (int i = 0; i < 4; i++) f32(c); }
    else if (is_reader(n, "BoundingVolumeReader_Pro")) {   /* SunBurn: a BoundingBox object followed by a BoundingSphere object */
        Value a, b;
        if (read_obj(c, &a) || read_obj(c, &b)) return c->rc;
        v->k = V_OTHER;
        c->outert = t;               /* lastt stays the sphere's: what make_tag writes does not change */
    }
    else return c->rc = fail(XNB_ERR_UNSUPPORTED, "object reader %.100s", n);
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}

/* FW: a mesh or part tag: parsed as any object, its bytes (type id + content) kept in c->rec[t0..t1) */
static int read_tag(Ctx *c, size_t *t0, size_t *t1) {
    Value v;
    *t0 = c->nrec; c->recon = 1;
    int rc = read_obj(c, &v);
    c->recon = 0; *t1 = c->nrec;
    if (!rc && c->recbad) rc = c->rc = XNB_ERR_NOMEM;
    return rc;
}

/* ---- materials ---- */
static void mat_defaults(Mat *m) {
    memset(m, 0, sizeof *m);
    m->dif[0] = m->dif[1] = m->dif[2] = 1.0f; m->power = 16.0f; m->alpha = 1.0f; m->primary = -1;
}
static int mat_addtex(Ctx *c, Mat *m, const char *name) {
    if (m->ntex >= 16) return c->rc = fail(XNB_ERR_UNSUPPORTED, "more than 16 textures in a material");
    if (strlen(name) > 127) return c->rc = fail(XNB_ERR_FORMAT, "texture name too long");
    strcpy(m->tex[m->ntex++], name);
    return XNB_OK;
}
static void get3(Ctx *c, float *d) { for (int i = 0; i < 3; i++) d[i] = f32(c); }

static int read_basic(Ctx *c, Mat *m) {
    char t[128]; mat_defaults(m); m->kind = MDL_MAT_BASIC;
    rstring(c, t, sizeof t);
    if (t[0]) { if (mat_addtex(c, m, t)) return c->rc; m->primary = 0; }
    get3(c, m->dif); get3(c, m->emi); get3(c, m->spec); m->power = f32(c); m->alpha = f32(c); u8(c);
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}
static int read_skinned(Ctx *c, Mat *m) {   /* SkinnedEffectReader (XNA 4.0): texture, weightsPerVertex, diffuse, emissive, specular, power, alpha */
    char t[128]; mat_defaults(m); m->kind = MDL_MAT_SKINNED;
    rstring(c, t, sizeof t);
    if (t[0]) { if (mat_addtex(c, m, t)) return c->rc; m->primary = 0; }
    i32(c); get3(c, m->dif); get3(c, m->emi); get3(c, m->spec); m->power = f32(c); m->alpha = f32(c);
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}
static int read_dual(Ctx *c, Mat *m) {   /* DualTextureEffectReader: texture, texture2, diffuse, alpha, vertexColor */
    char t[128]; mat_defaults(m); m->kind = MDL_MAT_DUAL;
    for (int k = 0; k < 2; k++) { rstring(c, t, sizeof t); if (t[0]) { if (mat_addtex(c, m, t)) return c->rc; if (m->primary < 0) m->primary = m->ntex - 1; } }
    get3(c, m->dif); m->alpha = f32(c); u8(c);
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}
static int read_alphatest(Ctx *c, Mat *m) {   /* AlphaTestEffectReader: texture, function, refAlpha, diffuse, alpha, vertexColor */
    char t[128]; mat_defaults(m); m->kind = MDL_MAT_ALPHATEST;
    rstring(c, t, sizeof t);
    if (t[0]) { if (mat_addtex(c, m, t)) return c->rc; m->primary = 0; }
    i32(c); i32(c); get3(c, m->dif); m->alpha = f32(c); u8(c);
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}
static int ieq(const char *a, const char *b) {
    for (;; a++, b++) { int x = *a, y = *b; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return 0; if (!x) return 1; }
}
static int read_effmat(Ctx *c, Mat *m) {
    char eff[128];
    mat_defaults(m); m->kind = MDL_MAT_EFFECTMATERIAL;
    rstring(c, eff, sizeof eff);                               /* effect external reference */
    uint32_t t = v7(c);                                         /* Dictionary<string,object> object */
    if (t == 0 || bad(c)) return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
    const char *n = tname(c, t);
    char kt[64], vt[64];
    if (!n || !is_reader(n, "DictionaryReader`2") || !dict_types(n, kt, vt, sizeof kt)) return c->rc = fail(XNB_ERR_UNSUPPORTED, "effect material dictionary reader %.100s", n ? n : "?");
    int ks = !strcmp(kt, "System.String"), vo = !strcmp(vt, "System.Object");
    if (!ks || !vo) return c->rc = fail(XNB_ERR_UNSUPPORTED, "dictionary<%s,%s>", kt, vt);
    int32_t cnt = i32(c);
    if (cnt < 0 || cnt > 4096) return c->rc = fail(XNB_ERR_FORMAT, "dictionary count %d", cnt);
    int rank_best = 99;
    for (int32_t i = 0; i < cnt; i++) {
        Value k, v;
        if (read_obj(c, &k) || read_obj(c, &v)) return c->rc;
        if (k.k != V_STR) continue;
        if (v.k == V_VEC && v.n == 3) {
            if (ieq(k.s, "diffusecolor")) memcpy(m->dif, v.f, 12);
            else if (ieq(k.s, "emissivecolor")) memcpy(m->emi, v.f, 12);
            else if (ieq(k.s, "specularcolor")) memcpy(m->spec, v.f, 12);
        } else if (v.k == V_FLOAT) {
            if (ieq(k.s, "specularpower")) m->power = v.f[0];
            else if (ieq(k.s, "alpha")) m->alpha = v.f[0];
        } else if (v.k == V_EXT && v.s[0]) {
            if (mat_addtex(c, m, v.s)) return c->rc;
            int rank = ieq(k.s, "texture") ? 0 : ieq(k.s, "diffusetexture") ? 1 : 2;
            if (rank < rank_best) { rank_best = rank; m->primary = m->ntex - 1; }
        }
    }
    return XNB_OK;
}

/* ---- vertex declaration / buffers ---- */
static int read_decl(Ctx *c, Decl *d) {
    memset(d, 0, sizeof *d);
    if (c->ver >= 5) {
        d->stride = (uint32_t)i32(c);
        int32_t n = i32(c);
        if (n < 0 || n > 64 || bad(c)) return c->rc = fail(XNB_ERR_FORMAT, "decl element count %d", n);
        d->e = (Elem *)calloc(n ? (size_t)n : 1, sizeof(Elem)); if (!d->e) return c->rc = XNB_ERR_NOMEM;
        d->n = (uint32_t)n;
        for (int32_t i = 0; i < n; i++) { d->e[i].off = i32(c); d->e[i].fmt = i32(c); d->e[i].usg = i32(c); d->e[i].idx = i32(c); }
    } else {
        int32_t n = i32(c);
        if (n < 0 || n > 64 || bad(c)) return c->rc = fail(XNB_ERR_FORMAT, "decl element count %d", n);
        d->e = (Elem *)calloc(n ? (size_t)n : 1, sizeof(Elem)); if (!d->e) return c->rc = XNB_ERR_NOMEM;
        d->n = (uint32_t)n;
        for (int32_t i = 0; i < n; i++) {
            /* bytes: stream u16, offset u16, format, method, usage, usage index */
            u8(c); u8(c);
            uint32_t off = u8(c); off |= u8(c) << 8;
            uint32_t fmt = u8(c); u8(c); uint32_t usg = u8(c); uint32_t idx = u8(c);
            d->e[i].off = (int32_t)off;
            d->e[i].fmt = fmt < 15 ? FMT31[fmt] : 99; d->e[i].usg = usg31((int)usg); d->e[i].idx = (int32_t)idx;
        }
        uint32_t mx = 0;
        for (uint32_t i = 0; i < d->n; i++) { if (d->e[i].fmt > 14) return c->rc = fail(XNB_ERR_UNSUPPORTED, "vertex format"); uint32_t e = (uint32_t)d->e[i].off + (uint32_t)FSIZE[d->e[i].fmt]; if (e > mx) mx = e; }
        d->stride = mx;
    }
    return bad(c) ? (c->rc = XNB_ERR_IO) : XNB_OK;
}

static Shared *sh_new(Ctx *c) {
    if (c->nsh == c->capsh) {
        uint32_t nc = c->capsh ? c->capsh * 2 : 16;
        Shared *p = (Shared *)realloc(c->sh, nc * sizeof(Shared));
        if (!p) { c->rc = XNB_ERR_NOMEM; return NULL; }
        c->sh = p; c->capsh = nc;
    }
    Shared *s = &c->sh[c->nsh++]; memset(s, 0, sizeof *s);
    return s;
}

static uint8_t *read_bytes(Ctx *c, size_t n) {
    if (n > (1u << 28)) { c->rc = fail(XNB_ERR_FORMAT, "buffer size %u", (unsigned)n); return NULL; }
    /* FW: size check first: the tag search tries every byte offset, and a wrong one asked for up to 256 MB here */
    if (c->mem && n > c->mlen - c->mpos) { c->merr = 1; c->rc = fail(XNB_ERR_FORMAT, "buffer beyond end"); return NULL; }
    uint8_t *p = (uint8_t *)malloc(n ? n : 1);
    if (!p) { c->rc = XNB_ERR_NOMEM; return NULL; }
    if (cread(c, p, n) != n) { free(p); c->rc = c->mem ? XNB_ERR_FORMAT : xnb_stream_status(c->s) ? xnb_stream_status(c->s) : XNB_ERR_IO; return NULL; }
    return p;
}

static int read_vb(Ctx *c, Shared *s) {
    s->kind = SH_VB;
    if (c->ver >= 5) {
        if (read_decl(c, &s->d)) return c->rc;
        int32_t n = i32(c);
        if (n < 0 || !s->d.stride) return c->rc = fail(XNB_ERR_FORMAT, "vertex count %d stride %u", n, s->d.stride);
        s->vcount = (uint32_t)n; s->vbytes = (size_t)n * s->d.stride;
    } else {
        int32_t sz = i32(c);
        if (sz < 0) return c->rc = fail(XNB_ERR_FORMAT, "vb size");
        s->vbytes = (size_t)sz;   /* decl comes with the part (index into the declaration table) */
    }
    s->vdata = read_bytes(c, s->vbytes);
    return s->vdata ? XNB_OK : c->rc;
}
static int read_ib(Ctx *c, Shared *s) {
    s->kind = SH_IB;
    s->sixteen = (int)u8(c);
    int32_t sz = i32(c);
    if (sz < 0 || bad(c)) return c->rc = fail(XNB_ERR_FORMAT, "ib size");
    s->ibytes = (size_t)sz;
    s->idata = read_bytes(c, s->ibytes);
    return s->idata ? XNB_OK : c->rc;
}

static int has_effect(const char *n) {   /* "Effect" or "Material" inside the type name (before the assembly / generic arguments) */
    size_t l = 0; while (n[l] && n[l] != ',' && n[l] != '[') l++;
    for (size_t i = 0; i + 6 <= l; i++) if (!memcmp(n + i, "Effect", 6) || !memcmp(n + i, "Materi", 6)) return 1;
    return 0;
}

/* read one object whose content is a vertex buffer / index buffer / effect; fills sh slot */
static int read_shared_obj(Ctx *c, Shared *s) {
    uint32_t t = v7(c);
    if (bad(c)) return c->rc = XNB_ERR_IO;
    if (t == 0) { s->kind = SH_NONE; return XNB_OK; }
    const char *n = tname(c, t);
    if (!n) return c->rc = fail(XNB_ERR_UNSUPPORTED, "type id %u beyond reader list", t);
    if (is_reader(n, "VertexBufferReader")) return read_vb(c, s);
    if (is_reader(n, "IndexBufferReader")) return read_ib(c, s);
    if (is_reader(n, "BasicEffectReader")) { s->kind = SH_MAT; return read_basic(c, &s->mat); }
    if (is_reader(n, "DualTextureEffectReader")) { s->kind = SH_MAT; return read_dual(c, &s->mat); }
    if (is_reader(n, "AlphaTestEffectReader")) { s->kind = SH_MAT; return read_alphatest(c, &s->mat); }
    if (is_reader(n, "SkinnedEffectReader")) { s->kind = SH_MAT; return read_skinned(c, &s->mat); }
    if (is_reader(n, "EffectMaterialReader")) { s->kind = SH_MAT; return read_effmat(c, &s->mat); }
    if (is_reader(n, "EffectReader")) {
        int32_t sz = i32(c);
        if (sz < 0 || sz > (1 << 24)) return c->rc = fail(XNB_ERR_FORMAT, "effect size");
        uint8_t *p = read_bytes(c, (size_t)sz); if (!p) return c->rc;
        free(p);
        s->kind = SH_MAT; mat_defaults(&s->mat); s->mat.kind = MDL_MAT_EFFECT;
        return XNB_OK;
    }
    if (has_effect(n)) { c->partial = 1; snprintf(c->pname, sizeof c->pname, "%.99s", n); return c->rc = fail(XNB_ERR_UNSUPPORTED, "shared effect reader %.100s", n); }
    return c->rc = fail(XNB_ERR_UNSUPPORTED, "shared resource reader %.100s", n);
}

static int bref(Ctx *c, uint32_t nb) {   /* XNA: a byte only below 255 bones */
    uint32_t v = nb < 255 ? u8(c) : (uint32_t)i32(c);
    return v ? (int)v - 1 : -1;
}

static void cp32(char *dst, const char *src) { size_t l = strlen(src); if (l > 31) l = 31; memset(dst, 0, 32); memcpy(dst, src, l); }

static int pr_new(Ctx *c, PartRef **out) {
    if (c->npr == c->cappr) {
        uint32_t nc = c->cappr ? c->cappr * 2 : 16;
        PartRef *p = (PartRef *)realloc(c->pr, nc * sizeof(PartRef));
        if (!p) return c->rc = XNB_ERR_NOMEM;
        c->pr = p; c->cappr = nc;
    }
    *out = &c->pr[c->npr++]; memset(*out, 0, sizeof **out);
    return XNB_OK;
}

static int mr_new(Ctx *c, MeshRef **out) {
    if (c->nmr == c->capmr) {
        uint32_t nc = c->capmr ? c->capmr * 2 : 16;
        MeshRef *p = (MeshRef *)realloc(c->mr, nc * sizeof(MeshRef));
        if (!p) return c->rc = XNB_ERR_NOMEM;
        c->mr = p; c->capmr = nc;
    }
    *out = &c->mr[c->nmr++]; memset(*out, 0, sizeof **out);
    return XNB_OK;
}

static void free_ctx(Ctx *c) {
    free(c->mr); free(c->rec);
    for (uint32_t i = 0; i < c->nsh; i++) { free(c->sh[i].d.e); free(c->sh[i].vdata); free(c->sh[i].idata); }
    free(c->sh);
    for (uint32_t i = 0; i < c->ndecl; i++) free(c->decls[i].e);
    free(c->decls); free(c->pr);
}

/* ---- vertex conversion (must match model_ref.py) ---- */
static uint8_t u8c(double v) { double r = floor(v * 255.0 + 0.5); return (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r); }
static uint8_t clampi(double v) { double r = floor(v + 0.5); return (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r); }
static void put_f(uint8_t *d, float f) { uint32_t u; memcpy(&u, &f, 4); d[0] = (uint8_t)u; d[1] = (uint8_t)(u >> 8); d[2] = (uint8_t)(u >> 16); d[3] = (uint8_t)(u >> 24); }

static void getf(const Elem *e, const uint8_t *vb, int be, float *f) {   /* element -> 4 floats, missing components 0 */
    float tmp[4] = { 0, 0, 0, 0 };
    int cnt = model_decode_elem(e->fmt, vb + e->off, be, tmp);
    for (int q = 0; q < 4; q++) f[q] = q < cnt ? tmp[q] : 0.0f;
}

/* Color element -> R,G,B,A. XNA 3.1 stores D3DCOLOR (ARGB word); XNA 4 stores Color.PackedValue (ABGR word). */
static void color4(const Ctx *c, const uint8_t *src, uint8_t out[4]) {
    model_elem_bytes4(F_COLOR, src, c->be, out);
    if (c->ver >= 5) { uint8_t t = out[0]; out[0] = out[2]; out[2] = t; }
}

static int build_vertices(Ctx *c,const Decl *d, uint32_t stride, const uint8_t *data, uint32_t base, uint32_t nv, MdlPart *out, uint32_t *dropped) {
    const Elem *pk[8] = { 0 };   /* pos nrm uv col bi bw tan bin */
    const Elem *tan = 0, *bin = 0;   /* FW: ZG-VB-GETDATA: kept only as a pair, with model_keep_tangents */
    for (uint32_t i = 0; i < d->n; i++) {
        const Elem *e = &d->e[i];
        if (e->fmt > F_U101010 || e->fmt < 0) return c->rc = fail(XNB_ERR_UNSUPPORTED, "vertex element format %d", e->fmt);
        if (e->idx == 0 && e->usg == U_POS) pk[0] = e; else if (e->idx == 0 && e->usg == U_NORMAL) pk[1] = e; else if (e->idx == 0 && e->usg == U_TEX) pk[2] = e;
        else if (e->idx == 0 && e->usg == U_COLOR) pk[3] = e; else if (e->idx == 0 && e->usg == U_BIDX) pk[4] = e; else if (e->idx == 0 && e->usg == U_BWGT) pk[5] = e;
        else if (model_keep_tangents && e->idx == 0 && e->usg == U_TANGENT) tan = e; else if (model_keep_tangents && e->idx == 0 && e->usg == U_BINORMAL) bin = e;
        else if (e->usg >= 0 && e->usg < 32) *dropped |= 1u << e->usg;
    }
    /* a tangent frame in a format this writer does not read (packed colour, 32/64-bit integer) is dropped, not fatal */
#define TB_FMT_OK(e) ((e)->fmt <= F_V4 || ((e)->fmt >= F_SHORT2 && (e)->fmt <= F_HALF4))
    if (tan && bin && TB_FMT_OK(tan) && TB_FMT_OK(bin)) { pk[6] = tan; pk[7] = bin; }
    else { if (tan) *dropped |= 1u << U_TANGENT; if (bin) *dropped |= 1u << U_BINORMAL; }
    if (!pk[0]) return c->rc = fail(XNB_ERR_UNSUPPORTED, "no position element");
    /* only formats that model_decode_elem / the special cases know are allowed for used elements */
    for (int k = 0; k < 8; k++) if (pk[k]) {
        int f = pk[k]->fmt;
        int ok = (f <= F_V4) || (f >= F_SHORT2 && f <= F_HALF4) || (((k == 3 || k == 1) && f == F_COLOR) || ((k == 4 || k == 5) && (f == F_BYTE4 || (k == 5 && f == F_COLOR))));
        if (!ok) return c->rc = fail(XNB_ERR_UNSUPPORTED, "vertex element format %d for usage slot %d", f, k);
        if (pk[k]->off < 0 || (uint64_t)pk[k]->off + (uint32_t)FSIZE[f] > stride) return c->rc = fail(XNB_ERR_FORMAT, "vertex element outside the %u-byte vertex", stride);
    }
    uint32_t flags = (pk[1] ? 1u : 0) | (pk[2] ? 2u : 0) | (pk[3] ? 4u : 0) | ((pk[4] && pk[5]) ? 8u : 0) | (pk[6] ? (uint32_t)(MDL_TANGENT | MDL_BINORMAL) : 0);
    uint32_t os = 12 + ((flags & 1) ? 12 : 0) + ((flags & 2) ? 8 : 0) + ((flags & MDL_TANGENT) ? 12 : 0) + ((flags & MDL_BINORMAL) ? 12 : 0) + ((flags & 4) ? 4 : 0) + ((flags & 8) ? 20 : 0);
    uint8_t *o = (uint8_t *)malloc((size_t)nv * os + 1);
    if (!o) return c->rc = XNB_ERR_NOMEM;
    uint8_t *w = o;
    for (uint32_t v = 0; v < nv; v++) {
        const uint8_t *vb = data + (size_t)(base + v) * stride;
        float f[4];
        getf(pk[0], vb, c->be, f); for (int q = 0; q < 3; q++, w += 4) put_f(w, f[q]);
        if (flags & 1) {
            if (pk[1]->fmt == F_COLOR) {   /* FW: XNB5-COLOR-NORMAL: the 0..1 values the GPU gave the game's shader (it does the 2n - 1 itself) */
                uint8_t cn[4];
                color4(c, vb + pk[1]->off, cn);
                for (int q = 0; q < 3; q++) f[q] = (float)((double)cn[q] / 255.0);
            } else getf(pk[1], vb, c->be, f);
            for (int q = 0; q < 3; q++, w += 4) put_f(w, f[q]);
        }
        if (flags & 2) { getf(pk[2], vb, c->be, f); for (int q = 0; q < 2; q++, w += 4) put_f(w, f[q]); }
        if (flags & MDL_TANGENT) { getf(pk[6], vb, c->be, f); for (int q = 0; q < 3; q++, w += 4) put_f(w, f[q]); }
        if (flags & MDL_BINORMAL) { getf(pk[7], vb, c->be, f); for (int q = 0; q < 3; q++, w += 4) put_f(w, f[q]); }
        if (flags & 4) {
            if (pk[3]->fmt == F_COLOR) {
                color4(c, vb + pk[3]->off, w);
            } else { getf(pk[3], vb, c->be, f); for (int q = 0; q < 4; q++) w[q] = u8c((double)f[q]); }
            w += 4;
        }
        if (flags & 8) {
            if (pk[4]->fmt == F_BYTE4) {
                model_elem_bytes4(F_BYTE4, vb + pk[4]->off, c->be, w);
            } else if (pk[4]->fmt == F_COLOR) {
                return free(o), c->rc = fail(XNB_ERR_UNSUPPORTED, "blend indices as Color");
            } else { getf(pk[4], vb, c->be, f); for (int q = 0; q < 4; q++) w[q] = clampi((double)f[q]); }
            w += 4;
            if (pk[5]->fmt == F_COLOR || pk[5]->fmt == F_BYTE4) {
                uint8_t cc[4];
                if (pk[5]->fmt == F_COLOR) color4(c, vb + pk[5]->off, cc);
                else model_elem_bytes4(F_BYTE4, vb + pk[5]->off, c->be, cc);
                for (int q = 0; q < 4; q++, w += 4) put_f(w, (float)((double)cc[q] / 255.0));
            } else { getf(pk[5], vb, c->be, f); for (int q = 0; q < 4; q++, w += 4) put_f(w, f[q]); }
        }
    }
    if ((size_t)(w - o) != (size_t)nv * os) { free(o); return c->rc = fail(XNB_ERR_FORMAT, "internal vertex size"); }
    out->verts = o; out->stride = os; out->flags = flags; out->nverts = nv;
    return XNB_OK;
}

static int keepable(const Ctx *c) {
    const uint32_t n = c->s->nshared;
    for (uint32_t i = 0; i < c->npr; i++) {
        const PartRef *p = &c->pr[i];
        if (p->nv == 0 || p->prims == 0) continue;
        if (p->vb < 1 || (uint32_t)p->vb > n || p->ib < 1 || (uint32_t)p->ib > n || p->ef < 0 || (uint32_t)p->ef > n) return 0;
    }
    return 1;
}

static int build_model(Ctx *c, const Mat *none, const Mat *unknown, Model *m) {
    uint32_t total_dropped = 0;
    m->parts = (MdlPart *)calloc(c->npr ? c->npr : 1, sizeof(MdlPart));
    if (!m->parts) return c->rc = XNB_ERR_NOMEM;
    for (uint32_t i = 0; i < c->npr; i++) {
        PartRef *p = &c->pr[i]; MdlPart *o = &m->parts[m->nparts];
        if (p->nv == 0 || p->prims == 0) { m->skipped++; continue; }
        m->nparts++;
        if (p->vb < 1 || (uint32_t)p->vb > c->nsh || p->ib < 1 || (uint32_t)p->ib > c->nsh) {
            /* FW: kept only if every part's references exist in the file's shared resources; anything else is damage */
            if (c->partial && keepable(c)) return c->rc = fail(MODEL_KEEP, "buffers lie behind a shared effect only the game can read (%.80s)", c->pname);
            return c->rc = fail(XNB_ERR_FORMAT, "part %u: buffer reference out of range", i);
        }
        Shared *vb = &c->sh[p->vb - 1], *ib = &c->sh[p->ib - 1];
        if (vb->kind != SH_VB || ib->kind != SH_IB) return c->rc = fail(XNB_ERR_UNSUPPORTED, "part %u: buffer references are not VertexBuffer/IndexBuffer", i);
        const Decl *d; uint32_t stride, vcount, base;
        if (c->ver >= 5) { d = &vb->d; stride = d->stride; vcount = vb->vcount; base = (uint32_t)p->base; }
        else {
            if (p->decl < 0 || (uint32_t)p->decl >= c->ndecl) return c->rc = fail(XNB_ERR_FORMAT, "part %u: declaration index %d", i, p->decl);
            d = &c->decls[p->decl]; stride = d->stride;
            if (!stride) return c->rc = fail(XNB_ERR_FORMAT, "empty declaration");
            vcount = (uint32_t)(vb->vbytes / stride); base = (uint32_t)p->base + (uint32_t)p->so / stride;
        }
        if (p->nv < 0 || p->prims < 0 || p->start < 0 || p->base < 0) return c->rc = fail(XNB_ERR_FORMAT, "part %u: negative range", i);
        if ((uint64_t)base + (uint32_t)p->nv > vcount) return c->rc = fail(XNB_ERR_FORMAT, "part %u: vertex range %u+%d outside buffer of %u", i, base, p->nv, vcount);
        if (build_vertices(c, d, stride, vb->vdata, base, (uint32_t)p->nv, o, &total_dropped)) return c->rc;
        uint32_t ni = (uint32_t)p->prims * 3, esz = ib->sixteen ? 2 : 4;
        if (((uint64_t)p->start + (uint64_t)p->prims * 3) * esz > ib->ibytes) return c->rc = fail(XNB_ERR_FORMAT, "part %u: index range outside buffer", i);
        int wide = o->nverts > 65535;
        o->idx = (uint8_t *)malloc((size_t)ni * (wide ? 4 : 2) + 1);
        if (!o->idx) return c->rc = XNB_ERR_NOMEM;
        for (uint32_t k = 0; k < ni; k++) {
            const uint8_t *src = ib->idata + ((size_t)p->start + k) * esz;
            uint32_t v = ib->sixteen ? model_rd16(src, c->be) : model_rd32(src, c->be);
            if (v >= o->nverts) return c->rc = fail(XNB_ERR_FORMAT, "part %u: index %u >= numVertices %u", i, v, o->nverts);
            if (wide) { o->idx[4 * k] = (uint8_t)v; o->idx[4 * k + 1] = (uint8_t)(v >> 8); o->idx[4 * k + 2] = (uint8_t)(v >> 16); o->idx[4 * k + 3] = (uint8_t)(v >> 24); }
            else { o->idx[2 * k] = (uint8_t)v; o->idx[2 * k + 1] = (uint8_t)(v >> 8); }
        }
        o->nidx = ni; if (wide) o->flags |= MDL_IDX32;
        o->bone = p->bone; memcpy(o->sphere, p->sphere, 16); cp32(o->name, p->mname);
        const Mat *mt = none;
        if (p->ef) {
            if (p->ef < 0) return c->rc = fail(XNB_ERR_FORMAT, "part %u: effect reference %d", i, p->ef);
            if ((uint32_t)p->ef > c->nsh) {
                if (!c->partial) return c->rc = fail(XNB_ERR_FORMAT, "part %u: effect reference %d out of range", i, p->ef);
                mt = unknown;
            } else {
                if (c->sh[p->ef - 1].kind != SH_MAT) return c->rc = fail(XNB_ERR_UNSUPPORTED, "part %u: effect reference %d is not a known effect", i, p->ef);
                mt = &c->sh[p->ef - 1].mat;
            }
        }
        o->kind = (uint32_t)mt->kind; memcpy(o->diffuse, mt->dif, 12); memcpy(o->emissive, mt->emi, 12); memcpy(o->specular, mt->spec, 12);
        o->power = mt->power; o->alpha = mt->alpha;
        o->tex = -1;
        for (int t = 0; t < mt->ntex; t++) {
            uint32_t j; for (j = 0; j < m->ntex; j++) if (!strcmp(m->tex[j], mt->tex[t])) break;
            if (j == m->ntex) {
                char (*nt)[128] = (char (*)[128])realloc(m->tex, (m->ntex + 1) * 128);
                if (!nt) return c->rc = XNB_ERR_NOMEM;
                m->tex = nt; memset(m->tex[m->ntex], 0, 128); strcpy(m->tex[m->ntex++], mt->tex[t]);
            }
            if (t == mt->primary) o->tex = (int32_t)j;
        }
    }
    m->dropped = total_dropped;
    return XNB_OK;
}

static void sh_truncate(Ctx *c, uint32_t keep) {
    while (c->nsh > keep) { Shared *x = &c->sh[--c->nsh]; free(x->d.e); free(x->vdata); free(x->idata); memset(x, 0, sizeof *x); }
}
/* parts with geometry must reference VB/IB (v5) and a known effect (or none) */
static int refs_ok(Ctx *c, uint32_t inl) {
    for (uint32_t i = 0; i < c->npr; i++) {
        const PartRef *p = &c->pr[i];
        if (p->nv == 0 || p->prims == 0) continue;
        if (c->ver >= 5) {
            if (p->vb < 1 || (uint32_t)p->vb > c->nsh || c->sh[p->vb - 1].kind != SH_VB) return 0;
            if (p->ib < 1 || (uint32_t)p->ib > c->nsh || c->sh[p->ib - 1].kind != SH_IB) return 0;
        }
        if (p->ef < 0) return 0;
        if (p->ef > 0) {
            if ((uint32_t)p->ef + inl > c->nsh) { if (!c->partial) return 0; }
            else if (c->sh[p->ef + inl - 1].kind != SH_MAT) return 0;
        }
    }
    return 1;
}
/* The model tag was an object we cannot parse: read the rest of the stream into memory and take the first offset from which exactly
 * nshared shared resources parse, end exactly at the end of the data, and satisfy every part reference. */
/* FW: the model's custom tag object as a small uncompressed XNB (<asset>.xtag): reader table, no shared resources, type id,
 * object bytes. The runtime reads Model.Tag from it with the game's own ContentTypeReader. Built-in readers are skipped. */
static size_t put7(uint8_t *d, uint32_t v) { size_t n = 0; while (v >= 128) { d[n++] = (uint8_t)(v | 128); v >>= 7; } d[n++] = (uint8_t)v; return n; }
/* pre bytes left free, then header (size not filled in), reader table and a shared resource count of 0, with room for nobj bytes more */
static uint8_t *xnb_table(const XnbStream *s, size_t pre, size_t nobj, size_t *at) {
    size_t cap = pre + 10 + 16 + nobj;
    for (uint32_t i = 0; i < s->nrn; i++) cap += strlen(xnb_stream_name(s, i)) + 9;
    uint8_t *d = (uint8_t *)calloc(cap, 1);
    if (!d) return NULL;
    memcpy(d + pre, "XNBw\5\0", 6);
    size_t p = pre + 10;
    p += put7(d + p, s->nrn);
    for (uint32_t i = 0; i < s->nrn; i++) {
        const char *rn = xnb_stream_name(s, i);   /* uncut: the runtime matches a generic reader by its whole name */
        size_t l = strlen(rn);
        p += put7(d + p, (uint32_t)l); memcpy(d + p, rn, l); p += l;
        memset(d + p, 0, 4); p += 4;
    }
    d[p++] = 0;
    *at = p;
    return d;
}
static void le32(uint8_t *d, uint32_t v) { for (int i = 0; i < 4; i++) d[i] = (uint8_t)(v >> (8 * i)); }
/* FW: does a tag of this type id hold something of the game's own? A dictionary holds the game's own objects. A type behind the
 * held part of the reader table counts too. */
static int custom_tag(const XnbStream *s, uint32_t type) {
    if (type < 1 || type > s->nreaders) return 0;
    if (type > s->nrn) return 1;
    const char *tn = s->rn[type - 1];
    return strncmp(tn, "Microsoft.Xna.Framework.Content.", 32) || strstr(tn, "ReflectiveReader") || !strncmp(tn + 32, "DictionaryReader`2", 18);
}
static void make_tag(const XnbStream *s, uint32_t type, const uint8_t *obj, size_t nobj, Model *m) {
    if (!custom_tag(s, type) || type > s->nrn || s->nrn >= 32) return;
    size_t p;
    uint8_t *d = xnb_table(s, 0, nobj, &p);
    if (!d) return;
    p += put7(d + p, type);
    memcpy(d + p, obj, nobj); p += nobj;
    le32(d + 6, (uint32_t)p);
    m->tagxnb = d; m->ntagxnb = p;
}

/* FW: ModelMesh.Tag / ModelMeshPart.Tag: the "XMTG" section of the .xmdl (model.h). All tags null = no section. */
static int kept_part(const PartRef *p) { return p->nv != 0 && p->prims != 0; }   /* as build_model */
static int make_mesh_tags(Ctx *c, Model *m) {
    const XnbStream *s = c->s;
    int any = 0;
    for (uint32_t i = 0; i < c->nmr; i++) any |= c->mr[i].t1 - c->mr[i].t0 != 1;   /* a null object is its type id 0 alone */
    for (uint32_t i = 0; i < c->npr; i++) any |= kept_part(&c->pr[i]) && c->pr[i].t1 - c->pr[i].t0 != 1;
    if (!any) return XNB_OK;
    if (s->nreaders > s->nrn) { m->tagslost = 1; return XNB_OK; }   /* reader table not held whole */
    const size_t pre = 20 + (size_t)c->nmr * 64;
    size_t p;
    uint8_t *d = xnb_table(s, pre, c->nrec + 4, &p);
    if (!d) return c->rc = XNB_ERR_NOMEM;
    memcpy(d, "XMTG", 4); le32(d + 4, 1); le32(d + 8, c->nmr); le32(d + 12, m->nparts);
    uint32_t part = 0;
    for (uint32_t i = 0; i < c->nmr; i++) {
        const MeshRef *r = &c->mr[i];
        uint8_t *o = d + 20 + (size_t)i * 64;
        uint32_t n = 0;
        for (uint32_t k = 0; k < r->npr; k++) n += (uint32_t)kept_part(&c->pr[r->pr0 + k]);
        le32(o, (uint32_t)r->bone); le32(o + 4, part); le32(o + 8, n);
        for (int k = 0; k < 4; k++) put_f(o + 16 + 4 * k, r->sphere[k]);
        memcpy(o + 32, r->name, 32);
        part += n;
        memcpy(d + p, c->rec + r->t0, r->t1 - r->t0); p += r->t1 - r->t0;
    }
    for (uint32_t i = 0; i < c->npr; i++) {
        const PartRef *r = &c->pr[i];
        if (kept_part(r)) { memcpy(d + p, c->rec + r->t0, r->t1 - r->t0); p += r->t1 - r->t0; }
    }
    le32(d + 16, (uint32_t)(p - pre)); le32(d + pre + 6, (uint32_t)(p - pre));
    m->meshtags = d; m->nmeshtags = (p + 3) & ~(size_t)3;   /* calloc: the padding is 0 */
    return XNB_OK;
}

static int resync(Ctx *c, XnbStream *s, uint32_t inl, Model *m) {
    const uint32_t tagtype = c->lastt, owntype = c->outert;
    size_t cap = 1 << 16, len = 0, got; uint8_t *buf = (uint8_t *)malloc(cap);
    if (!buf) return c->rc = XNB_ERR_NOMEM;
    for (;;) {
        if (cap - len < (1u << 15)) { cap *= 2; uint8_t *nb = (uint8_t *)realloc(buf, cap); if (!nb) { free(buf); return c->rc = XNB_ERR_NOMEM; } buf = nb; }
        size_t want = cap - len;
        got = xnb_stream_read(s, buf + len, want);
        len += got;
        if (got < want) break;   /* short read: end of data */
        if (len > (1u << 28)) break;
    }
    s->err = 0;
    c->mem = buf; c->mlen = len;
    int found = 0;
    for (size_t pos = 0; pos <= len && !found; pos++) {
        c->mpos = pos; c->merr = 0; c->rc = XNB_OK; c->partial = 0; sh_truncate(c, inl);
        int ok = 1;
        for (uint32_t i = 0; i < s->nshared && ok; i++) {
            Shared *a = sh_new(c); if (!a) { ok = 0; break; }
            if (read_shared_obj(c, a) || c->merr) {
                if (c->partial && !c->merr) { sh_truncate(c, c->nsh - 1); break; }
                ok = 0;
            }
        }
        if (ok && (c->partial || c->mpos == len) && refs_ok(c, inl)) {
            found = 1;
            if (!c->partial) make_tag(s, tagtype, buf, pos, m);
        }
        else sh_truncate(c, inl);
    }
    c->mem = NULL; free(buf);
    if (found && custom_tag(s, owntype) && !m->tagxnb) {
        /* FW: the tag needs shared resources that only the game can read: model_keep_tag keeps the XNB (XNA 4 only, as the runtime
         * reads no older model) */
        const int can = c->partial && c->ver >= 5 && keepable(c);
        if (can && model_keep_tag)
            return c->rc = fail(MODEL_KEEP, "the model tag lies behind a shared effect only the game can read (%.80s)", c->pname);
        m->tagdropped = can ? "it lies behind an unreadable shared effect; first_boot_model_keep_tag would keep the model as XNB"
                      : c->partial ? "it lies behind an unreadable shared effect"
                      : owntype != tagtype ? "the converter reads this type and writes no .xtag for it"
                      : s->nrn >= 32 ? "32 readers or more" : "out of memory";
    }
    if (!found) { char saved[160]; snprintf(saved, sizeof saved, "%.120s", g_why); return fail(XNB_ERR_UNSUPPORTED, "%.120s; no shared resource block found by trial", saved); }
    return XNB_OK;
}

int model_load(XnbReadFn rd, void *ud, Model *m) {
    XnbStream s; Ctx c; int rc;
    memset(m, 0, sizeof *m); memset(&c, 0, sizeof c); g_why[0] = 0;
    rc = xnb_stream_open_names(&s, rd, ud);
    if (rc != XNB_OK) return fail(rc, "xnb header");
    m->version = s.version; m->platform = s.platform;
    c.s = &s; c.ver = s.version >= 5 ? 5 : 4; c.be = s.platform == 'x';
    if (s.primary_id != 1 || !is_reader(s.reader0, "ModelReader")) { rc = fail(MODEL_ERR_NOT_MODEL, "reader %.80s", s.reader0); goto done; }
    c.rc = XNB_OK;
    uint32_t nb = (uint32_t)i32(&c);
    if (bad(&c) || nb > 4096) { rc = fail(XNB_ERR_FORMAT, "bone count %u", nb); goto done; }
    m->nbones = nb;
    m->bones = (MdlBone *)calloc(nb ? nb : 1, sizeof(MdlBone));
    if (!m->bones) { rc = XNB_ERR_NOMEM; goto done; }
    for (uint32_t i = 0; i < nb; i++) {
        Value v;
        if (read_obj(&c, &v)) { rc = c.rc; goto done; }
        if (v.k == V_STR) cp32(m->bones[i].name, v.s); else if (v.k != V_NULL) { rc = fail(XNB_ERR_FORMAT, "bone name is not a string"); goto done; }
        for (int k = 0; k < 16; k++) m->bones[i].m[k] = f32(&c);
    }
    for (uint32_t i = 0; i < nb && !bad(&c); i++) {
        m->bones[i].parent = bref(&c, nb);
        int32_t nc = i32(&c);
        if (nc < 0 || (uint32_t)nc > nb) { rc = fail(XNB_ERR_FORMAT, "child count %d", nc); goto done; }
        for (int32_t k = 0; k < nc; k++) bref(&c, nb);
    }
    if (c.ver < 5) {
        int32_t nd = i32(&c);
        if (nd < 0 || nd > 4096 || bad(&c)) { rc = fail(XNB_ERR_FORMAT, "declaration count %d", nd); goto done; }
        c.decls = (Decl *)calloc(nd ? (size_t)nd : 1, sizeof(Decl));
        if (!c.decls) { rc = XNB_ERR_NOMEM; goto done; }
        for (int32_t i = 0; i < nd; i++) {
            uint32_t t = v7(&c); const char *n = tname(&c, t);
            if (!n || !is_reader(n, "VertexDeclarationReader")) { rc = fail(XNB_ERR_UNSUPPORTED, "declaration table entry %.80s", n ? n : "null"); goto done; }
            c.ndecl = (uint32_t)i + 1;
            if (read_decl(&c, &c.decls[i])) { rc = c.rc; goto done; }
        }
    }
    int32_t nm = i32(&c);
    if (nm < 0 || nm > 100000 || bad(&c)) { rc = fail(XNB_ERR_FORMAT, "mesh count %d", nm); goto done; }
    for (int32_t mi = 0; mi < nm; mi++) {
        Value name; float sph[4]; int mbone;
        if (read_obj(&c, &name)) { rc = c.rc; goto done; }
        mbone = bref(&c, nb);
        for (int k = 0; k < 4; k++) sph[k] = f32(&c);
        int vbi = 0, ibi = 0;
        size_t t0, t1;
        if (c.ver >= 5) { if (read_tag(&c, &t0, &t1)) { rc = c.rc; goto done; } }
        else {
            Shared *a = sh_new(&c); if (!a) { rc = c.rc; goto done; }
            if (read_shared_obj(&c, a)) { rc = c.rc; goto done; }
            vbi = (int)c.nsh;
            Shared *b = sh_new(&c); if (!b) { rc = c.rc; goto done; }
            if (read_shared_obj(&c, b)) { rc = c.rc; goto done; }
            ibi = (int)c.nsh;
            if (read_tag(&c, &t0, &t1)) { rc = c.rc; goto done; }
        }
        int32_t np = i32(&c);
        if (np < 0 || np > 100000 || bad(&c)) { rc = fail(XNB_ERR_FORMAT, "part count %d", np); goto done; }
        MeshRef *mr; if (mr_new(&c, &mr)) { rc = c.rc; goto done; }
        mr->bone = mbone; memcpy(mr->sphere, sph, 16); mr->pr0 = c.npr; mr->npr = (uint32_t)np; mr->t0 = t0; mr->t1 = t1;
        if (name.k == V_STR) cp32(mr->name, name.s);
        for (int32_t k = 0; k < np; k++) {
            PartRef *p; if (pr_new(&c, &p)) { rc = c.rc; goto done; }
            p->bone = mbone; memcpy(p->sphere, sph, 16);
            if (name.k == V_STR) strcpy(p->mname, name.s);
            if (c.ver >= 5) {
                p->base = i32(&c); p->nv = i32(&c); p->start = i32(&c); p->prims = i32(&c);
                if (read_tag(&c, &p->t0, &p->t1)) { rc = c.rc; goto done; }
                p->vb = (int)v7(&c); p->ib = (int)v7(&c); p->ef = (int)v7(&c);
            } else {
                p->so = i32(&c); p->base = i32(&c); p->nv = i32(&c); p->start = i32(&c); p->prims = i32(&c); p->decl = i32(&c);
                if (read_tag(&c, &p->t0, &p->t1)) { rc = c.rc; goto done; }
                p->ef = (int)v7(&c); p->vb = vbi; p->ib = ibi;
            }
        }
        if (bad(&c)) { rc = xnb_stream_status(&s); goto done; }
    }
    {   /* 3.1 effect refs are 1-based into the file's shared resources, which come after the inline buffers in our array: shift them */
        uint32_t inl = c.nsh;   /* inline buffers (3.1) */
        bref(&c, nb);           /* root bone */
        Value tag; int trc = read_obj(&c, &tag);
        if (trc == XNB_ERR_UNSUPPORTED && !bad(&c)) {   /* unknown model tag (skinning data, scene data ...): find the shared resources by trial */
            rc = resync(&c, &s, inl, m);
            if (rc) goto done;
            m->resync = 1;
        } else if (trc) { rc = c.rc; goto done; }
        else {
            if (tag.k != V_NULL && custom_tag(&s, c.outert)) m->tagdropped = "the converter reads this type and writes no .xtag for it";
            for (uint32_t i = 0; i < s.nshared; i++) {
                Shared *a = sh_new(&c); if (!a) { rc = c.rc; goto done; }
                if (read_shared_obj(&c, a)) {
                    if (c.partial) { sh_truncate(&c, c.nsh - 1); break; }   /* unreadable shared effect: the rest is unknown */
                    rc = c.rc; goto done;
                }
            }
            if (!c.partial) {
                uint8_t extra;
                if (xnb_stream_read(&s, &extra, 1) != 0) { rc = fail(XNB_ERR_FORMAT, "data after the last shared resource"); goto done; }
                s.err = 0;
            } else m->partial = 1;
        }
        for (uint32_t i = 0; i < c.npr; i++) if (c.pr[i].ef > 0) c.pr[i].ef += (int)inl;
    }
    {
        Mat none, unknown; mat_defaults(&none); mat_defaults(&unknown); unknown.kind = MDL_MAT_UNKNOWN;
        rc = build_model(&c, &none, &unknown, m);
        if (!rc) rc = make_mesh_tags(&c, m);
        if (rc) rc = c.rc ? c.rc : rc;
    }
done:
    xnb_stream_close(&s);
    free_ctx(&c);
    if (rc != XNB_OK) { if (!g_why[0]) fail(rc, "%s", xnb_strerror(rc)); model_free(m); }
    return rc;
}

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

/* FW: the whole body is there: the stored size matches the file, and an LZX body decodes to its declared length */
static int xnb_complete(FILE *fp) {
    uint8_t h[14];
    if (fseek(fp, 0, SEEK_END)) return 0;
    long len = ftell(fp);
    rewind(fp);
    if (len < 10 || fread(h, 1, 10, fp) != 10) return 0;
    if ((h[6] | (h[7] << 8) | (h[8] << 16) | ((uint32_t)h[9] << 24)) != (uint32_t)len) return 0;
    if (!(h[5] & 0x80)) return 1;
    if (fread(h + 10, 1, 4, fp) != 4) return 0;
    uint32_t left = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24);
    LzxStream *z = lzx_open(file_rd, fp, left);
    if (!z) return 0;
    uint8_t buf[4096];
    while (left) {
        size_t n = left < sizeof buf ? left : sizeof buf;
        if (lzx_read(z, buf, n) != n) break;
        left -= (uint32_t)n;
    }
    lzx_close(z);
    return !left;
}

int model_load_file(const char *path, Model *out) {
    FILE *fp = xc_fopen_in(path);
    if (!fp) { memset(out, 0, sizeof *out); return XNB_ERR_IO; }
    int rc = model_load(file_rd, fp, out);
    if (rc == MODEL_KEEP && !xnb_complete(fp)) rc = fail(XNB_ERR_IO, "file is truncated or its compressed data is damaged");
    fclose(fp);
    return rc;
}

void model_free(Model *m) {
    for (uint32_t i = 0; i < m->nparts; i++) { free(m->parts[i].verts); free(m->parts[i].idx); }
    free(m->parts); free(m->bones); free(m->tex); free(m->tagxnb); free(m->meshtags);
    memset(m, 0, sizeof *m);
}

static void put32(FILE *fp, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; fwrite(b, 1, 4, fp); }
static void putf(FILE *fp, float f) { uint32_t u; memcpy(&u, &f, 4); put32(fp, u); }

int model_write_xmdl(const Model *m, FILE *fp) {
    uint32_t parts_off = 32 + m->nbones * 100, tex_off = parts_off + m->nparts * 128, data_off = tex_off + m->ntex * 128, cur = data_off;
    static const uint8_t zero[4] = { 0 };
    uint32_t *voff = (uint32_t *)malloc((m->nparts ? m->nparts : 1) * 2 * sizeof(uint32_t));
    if (!voff) return XNB_ERR_NOMEM;
    for (uint32_t i = 0; i < m->nparts; i++) {
        const MdlPart *p = &m->parts[i];
        voff[2 * i] = cur; cur += p->nverts * p->stride;
        voff[2 * i + 1] = cur; size_t isz = (size_t)p->nidx * ((p->flags & MDL_IDX32) ? 4 : 2); cur += (uint32_t)((isz + 3) & ~(size_t)3);
    }
    const uint32_t tags_off = cur;
    if (m->meshtags) cur += (uint32_t)m->nmeshtags + 8;
    fwrite("XMD1", 1, 4, fp);
    put32(fp, m->nbones); put32(fp, m->nparts); put32(fp, m->ntex); put32(fp, parts_off); put32(fp, tex_off); put32(fp, data_off); put32(fp, cur);
    for (uint32_t i = 0; i < m->nbones; i++) {
        put32(fp, (uint32_t)m->bones[i].parent);
        for (int k = 0; k < 16; k++) putf(fp, m->bones[i].m[k]);
        fwrite(m->bones[i].name, 1, 32, fp);
    }
    for (uint32_t i = 0; i < m->nparts; i++) {
        const MdlPart *p = &m->parts[i];
        put32(fp, (uint32_t)p->bone); put32(fp, p->nverts); put32(fp, p->nidx); put32(fp, p->stride); put32(fp, p->flags); put32(fp, (uint32_t)p->tex);
        put32(fp, voff[2 * i]); put32(fp, voff[2 * i + 1]);
        for (int k = 0; k < 3; k++) putf(fp, p->diffuse[k]);
        for (int k = 0; k < 3; k++) putf(fp, p->emissive[k]);
        for (int k = 0; k < 3; k++) putf(fp, p->specular[k]);
        putf(fp, p->power); putf(fp, p->alpha);
        for (int k = 0; k < 4; k++) putf(fp, p->sphere[k]);
        fwrite(p->name, 1, 32, fp); put32(fp, p->kind);
    }
    for (uint32_t i = 0; i < m->ntex; i++) fwrite(m->tex[i], 1, 128, fp);
    for (uint32_t i = 0; i < m->nparts; i++) {
        const MdlPart *p = &m->parts[i];
        fwrite(p->verts, 1, (size_t)p->nverts * p->stride, fp);
        size_t isz = (size_t)p->nidx * ((p->flags & MDL_IDX32) ? 4 : 2);
        fwrite(p->idx, 1, isz, fp);
        if (isz & 3) fwrite(zero, 1, 4 - (isz & 3), fp);
    }
    if (m->meshtags) { fwrite(m->meshtags, 1, m->nmeshtags, fp); put32(fp, tags_off); fwrite("XMTG", 1, 4, fp); }
    free(voff);
    return ferror(fp) ? XNB_ERR_IO : 0;
}

int model_write_xmdl_file(const Model *m, const char *path) {
    FILE *fp = xc_fopen_out(path);
    if (!fp) return XNB_ERR_IO;
    int rc = model_write_xmdl(m, fp);
    if (fclose(fp) && !rc) rc = XNB_ERR_IO;
    return rc;
}
