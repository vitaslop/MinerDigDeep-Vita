// FW: xvc (origin: Artoon tools/conv_model.py, tools/conv_imodel.py): conversion kinds Model / InstancedModel XNB -> .amesh
/* Opt-in (port.json "first_boot_amesh"): the Artoon mesh container, byte for byte what the two Python converters write.
 *   'AMSH', u32 parts; per part u32 vcount, icount, stride, ecount; ecount x u16 (offset, fmt, usage, usageIdx) with the
 *   XNA 3.1 D3DDECL numbers (fmt 0..3 = float1..4, 4 Color, 5 UByte4, 6 Short2, 7 Short4); vertex bytes (little endian per
 *   element); u16 indices. Model parts then add u8 length + texture basename of the part's BasicEffect.
 * A kind only takes a file it understands to the last byte (identity bones, 16-bit indices, formats 0..7, known object
 * types); anything else returns XVC_NOT_MINE, so a Model falls through to xvc_kind_model and nothing is half written.
 * Put both kinds BEFORE xvc_kind_model in the job's list. No static state. */
#include <stdlib.h>
#include "xvc_kind.h"

typedef struct { const uint8_t* b; size_t n, q; int bad; } Rd;
static const uint8_t* rd_take(Rd* r, size_t n) {
    if (r->bad || n > r->n - r->q) { r->bad = 1; return NULL; }
    const uint8_t* p = r->b + r->q;
    r->q += n;
    return p;
}
static uint32_t rd_u8(Rd* r) { const uint8_t* p = rd_take(r, 1); return p ? p[0] : 0; }
static uint32_t rd_u32(Rd* r) {
    const uint8_t* p = rd_take(r, 4);
    return p ? p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24) : 0;
}
static uint32_t rd_v7(Rd* r) {
    uint32_t v = 0;
    for (int sh = 0; sh < 35; sh += 7) {
        uint32_t b = rd_u8(r);
        if (r->bad) return 0;
        v |= (b & 0x7f) << sh;
        if (!(b & 0x80)) return v;
    }
    r->bad = 1;
    return 0;
}

/* the class name of a full type reader name ("A.B.NameReader, Asm, ...") equals want */
static int cls_is(const char* full, const char* want) {
    size_t n = strcspn(full, ","), a = n;
    while (a && full[a - 1] != '.') a--;
    return n - a == strlen(want) && !memcmp(full + a, want, n - a);
}
static int type_is(const XnbStream* s, uint32_t id, const char* want) {
    return id >= 1 && id <= s->nrn && cls_is(s->rn[id - 1], want);
}
/* an object read as a type id: 0 (null) or a StringReader string, nothing else */
static void skip_obj(Rd* r, const XnbStream* s) {
    uint32_t id = rd_v7(r);
    if (r->bad || !id) return;
    if (!type_is(s, id, "StringReader")) { r->bad = 1; return; }
    rd_take(r, rd_v7(r));
}

/* Python's SZ; 0 = not a format this kind writes */
static uint32_t esz(unsigned f) {
    static const uint8_t n[8] = { 4, 8, 12, 16, 4, 4, 4, 8 };
    return f < 8 ? n[f] : 0;
}

typedef struct { uint8_t* p; size_t n, cap; int bad; } Out;
static void out_put(Out* o, const void* d, size_t n) {
    if (o->bad) return;
    if (o->n + n > o->cap) {
        size_t c = o->cap ? o->cap * 2 : 4096;
        while (c < o->n + n) c *= 2;
        uint8_t* p = (uint8_t*)realloc(o->p, c);
        if (!p) { o->bad = 1; return; }
        o->p = p;
        o->cap = c;
    }
    if (n) memcpy(o->p + o->n, d, n);
    o->n += n;
}
static void out_u32(Out* o, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; out_put(o, b, 4); }
static void out_u16(Out* o, uint32_t v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; out_put(o, b, 2); }

typedef struct { uint16_t off, fmt, use, idx; } El;

/* one part: header, elements, vertices (swapped to little endian per element when be), indices (u16, swapped when be).
 * 0 = written, 1 = refused (an index outside the vertices when check_idx, or a format the kind does not write). */
static int emit_part(Out* o, const El* els, uint32_t ne, uint32_t stride, const uint8_t* vd, uint32_t nv, const uint8_t* id,
                     uint32_t ic, int be, int check_idx) {
    out_u32(o, nv); out_u32(o, ic); out_u32(o, stride); out_u32(o, ne);
    for (uint32_t e = 0; e < ne; e++) { out_u16(o, els[e].off); out_u16(o, els[e].fmt); out_u16(o, els[e].use); out_u16(o, els[e].idx); }
    if (o->bad) return 1;
    size_t at = o->n;
    out_put(o, vd, (size_t)nv * stride);
    if (o->bad) return 1;
    if (be) {
        for (uint32_t i = 0; i < nv; i++)
            for (uint32_t e = 0; e < ne; e++) {
                uint8_t* p = o->p + at + (size_t)i * stride + els[e].off;
                uint32_t w = els[e].fmt < 4 ? 4 : els[e].fmt >= 6 ? 2 : 0;   /* 4 Color, 5 UByte4: bytes */
                for (uint32_t k = 0; w && k < esz(els[e].fmt) / w; k++) {
                    uint8_t* q = p + k * w, t = q[0];
                    if (w == 4) { q[0] = q[3]; q[3] = t; t = q[1]; q[1] = q[2]; q[2] = t; }
                    else { q[0] = q[1]; q[1] = t; }
                }
            }
    }
    at = o->n;
    out_put(o, id, (size_t)ic * 2);
    if (o->bad) return 1;
    uint32_t hi = 0;
    for (uint32_t k = 0; k < ic; k++) {
        uint8_t* q = o->p + at + 2 * (size_t)k;
        if (be) { uint8_t t = q[0]; q[0] = q[1]; q[1] = t; }
        uint32_t v = q[0] | (q[1] << 8);
        if (v > hi) hi = v;
    }
    return check_idx && ic && hi >= nv;
}

static size_t file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }

/* the whole object content after the primary type id, in memory; the files are small (a model is a few 100 KB) */
static uint8_t* slurp(XnbStream* s, size_t* n) {
    enum { CAP = 48u << 20 };
    size_t cap = 1u << 16, len = 0;
    uint8_t* p = (uint8_t*)malloc(cap);
    while (p) {
        size_t got = xnb_stream_read(s, p + len, cap - len);
        len += got;
        if (len < cap) break;
        if (cap >= CAP) { free(p); return NULL; }
        size_t ncap = cap * 2 > (size_t)CAP ? (size_t)CAP : cap * 2; /* never grow past the cap */
        uint8_t* q = (uint8_t*)realloc(p, ncap);
        if (!q) { free(p); return NULL; }
        p = q;
        cap = ncap;
    }
    /* the read that ends the stream is short by design (status IO); only a decoder failure rejects, a cut file fails the parse */
    if (p && xnb_stream_status(s) == XNB_ERR_LZX) { free(p); return NULL; }
    *n = len;
    return p;
}

static int write_out(XvcCtx* c, const Out* o) {
    const char* to = xvc_out(c, ".amesh");
    FILE* f = to ? xvc_fopen_out(to, "wb") : NULL;
    int bad = !f || fwrite(o->p, 1, o->n, f) != o->n;
    if (f && fclose(f)) bad = 1;
    if (bad) { xvc_fail_write(c, "amesh write"); return 1; }
    xvc_count(c, XVC_N_MODEL, 1);
    return 0;
}

enum { MAXN = 4096 };
typedef struct { const uint8_t *vd, *id; uint32_t vdn, idn, so, base, nv, start, prims, di, sr; } Part;
typedef struct { uint32_t n; const uint8_t* e; } Decl;

static int is_identity(const uint8_t* m) {
    for (int i = 0; i < 16; i++) {
        uint32_t w = m[4 * i] | (m[4 * i + 1] << 8) | (m[4 * i + 2] << 16) | ((uint32_t)m[4 * i + 3] << 24);
        float f;
        memcpy(&f, &w, 4);
        if (f != ((i % 5) ? 0.0f : 1.0f)) return 0;
    }
    return 1;
}

/* XNA 3.1 ModelReader, port of conv_model.py (the content after the primary type id). 0 = out filled, 1 = not mine. */
static int model_body(Rd* r, const XnbStream* s, int be, Out* o) {
    int rc = 1;
    Decl* decls = NULL;
    Part* parts = NULL;
    uint32_t nb = rd_u32(r), np = 0;
#define REF() (nb < 255 ? rd_u8(r) : rd_u32(r))
    if (r->bad || nb > MAXN) return 1;
    for (uint32_t i = 0; i < nb && !r->bad; i++) {
        skip_obj(r, s);
        const uint8_t* m = rd_take(r, 64);
        if (m && !is_identity(m)) return 1;   /* bone transforms are not stored */
    }
    for (uint32_t i = 0; i < nb && !r->bad; i++) {
        REF();
        uint32_t n = rd_u32(r);
        if (n > MAXN) return 1;
        for (uint32_t k = 0; k < n && !r->bad; k++) REF();
    }
    uint32_t nd = rd_u32(r);
    if (r->bad || !nd || nd > MAXN) return 1;
    decls = (Decl*)calloc(nd, sizeof *decls);
    parts = (Part*)calloc(MAXN, sizeof *parts);
    if (!decls || !parts) goto done;
    for (uint32_t d = 0; d < nd && !r->bad; d++) {
        if (!type_is(s, rd_v7(r), "VertexDeclarationReader")) goto done;
        decls[d].n = rd_u32(r);
        if (decls[d].n > 64) goto done;
        decls[d].e = rd_take(r, (size_t)decls[d].n * 8);
    }
    uint32_t nm = rd_u32(r);
    if (r->bad || nm > MAXN) goto done;
    for (uint32_t m = 0; m < nm && !r->bad; m++) {
        skip_obj(r, s);
        REF();
        rd_take(r, 16);
        Part P;
        memset(&P, 0, sizeof P);
        if (!type_is(s, rd_v7(r), "VertexBufferReader")) goto done;
        P.vdn = rd_u32(r);
        P.vd = rd_take(r, P.vdn);
        if (!type_is(s, rd_v7(r), "IndexBufferReader")) goto done;
        if (!rd_u8(r)) goto done;   /* 32-bit indices */
        P.idn = rd_u32(r);
        P.id = rd_take(r, P.idn);
        skip_obj(r, s);
        uint32_t k = rd_u32(r);
        if (r->bad || k > MAXN) goto done;
        for (; k && !r->bad; k--) {
            Part Q = P;
            Q.so = rd_u32(r); Q.base = rd_u32(r); Q.nv = rd_u32(r); Q.start = rd_u32(r); Q.prims = rd_u32(r); Q.di = rd_u32(r);
            skip_obj(r, s);
            Q.sr = rd_v7(r);
            if (r->bad || np >= MAXN || Q.di >= nd || Q.sr < 1) goto done;
            parts[np++] = Q;
        }
    }
    REF();
    skip_obj(r, s);
    if (r->bad || !np) goto done;
    uint32_t nsh = 0;
    for (uint32_t i = 0; i < np; i++) if (parts[i].sr > nsh) nsh = parts[i].sr;
    if (nsh > MAXN) goto done;
    const uint8_t** nm_p = (const uint8_t**)calloc(nsh, sizeof *nm_p);
    uint32_t* nm_n = (uint32_t*)calloc(nsh, sizeof *nm_n);
    if (!nm_p || !nm_n) { free(nm_p); free(nm_n); goto done; }
    uint32_t neff = 0;
    for (; neff < nsh && !r->bad; neff++) {
        if (!type_is(s, rd_v7(r), "BasicEffectReader")) break;
        nm_n[neff] = rd_v7(r);
        nm_p[neff] = rd_take(r, nm_n[neff]);
        rd_take(r, 12 * 3 + 4 + 4 + 1);
    }
    if (!r->bad && neff == nsh) {
        uint32_t done_parts = 0;
        out_put(o, "AMSH", 4);
        out_u32(o, np);
        for (uint32_t i = 0; i < np; i++) {
            const Part* P = &parts[i];
            El els[64];
            uint32_t ne = decls[P->di].n, stride = 0;
            if (!ne) break;
            for (uint32_t e = 0; e < ne; e++) {
                const uint8_t* q = decls[P->di].e + 8 * e;   /* stream, offset, format (u16), usage, usage index (u8) */
                els[e].off = (uint16_t)(q[2] | (q[3] << 8)); els[e].fmt = (uint16_t)(q[4] | (q[5] << 8));
                els[e].use = q[6]; els[e].idx = q[7];
                if (!esz(els[e].fmt)) { ne = 0; break; }
                if (els[e].off + esz(els[e].fmt) > stride) stride = els[e].off + esz(els[e].fmt);
            }
            uint64_t vb = P->so + (uint64_t)P->base * stride, ve = P->so + ((uint64_t)P->base + P->nv) * stride;
            uint64_t ic = (uint64_t)P->prims * 3, ib = 2ull * P->start, ie = 2ull * ((uint64_t)P->start + ic);
            if (!ne || ve > P->vdn || ie > P->idn || ic > 0xffffffffu) break;
            if (emit_part(o, els, ne, stride, P->vd + vb, P->nv, P->id + ib, (uint32_t)ic, be, 1)) break;
            done_parts++;
        }
        /* texture names: u8 length + basename, parts in order (a name over 255 bytes stops the kind) */
        int ok = !o->bad && done_parts == np;
        for (uint32_t i = 0; ok && i < np; i++) {
            const uint8_t* nmp = nm_p[parts[i].sr - 1];
            uint32_t len = nm_n[parts[i].sr - 1], from = 0;
            for (uint32_t k = 0; k < len; k++) if (nmp[k] == '\\' || nmp[k] == '/') from = k + 1;
            if (len - from > 255) ok = 0;
            else {
                uint8_t l = (uint8_t)(len - from);
                out_put(o, &l, 1);
                out_put(o, nmp + from, l);
            }
        }
        rc = !ok || o->bad || r->bad;
    }
    free(nm_p);
    free(nm_n);
done:
    free(decls);
    free(parts);
    return rc;
#undef REF
}

/* the game's InstancedModelReader (XNA instancing sample), port of conv_imodel.py. 0 = out filled, 1 = not mine. */
static int imodel_body(Rd* r, int be, Out* o) {
    uint32_t np = rd_u32(r);
    if (r->bad || !np || np > MAXN) return 1;
    out_put(o, "AMSH", 4);
    out_u32(o, np);
    for (uint32_t p = 0; p < np; p++) {
        uint32_t ic = rd_u32(r), vc = rd_u32(r), stride = rd_u32(r);
        if (rd_u8(r) != 2) return 1;
        uint32_t ne = rd_u32(r);
        El els[64];
        if (r->bad || !ne || ne > 64 || !stride) return 1;
        for (uint32_t e = 0; e < ne; e++) {   /* stream (u16), offset (u16), format (u16), usage, usage index (u8) */
            const uint8_t* q = rd_take(r, 8);
            if (!q) return 1;
            els[e].off = (uint16_t)(q[2] | (q[3] << 8)); els[e].fmt = (uint16_t)(q[4] | (q[5] << 8));
            els[e].use = q[6]; els[e].idx = q[7];
            if (!esz(els[e].fmt) || els[e].off + esz(els[e].fmt) > stride) return 1;
        }
        if (rd_u8(r) != 3) return 1;
        uint32_t vs = rd_u32(r);
        if (vs != (uint64_t)vc * stride) return 1;
        const uint8_t* vd = rd_take(r, vs);
        if (rd_u8(r) != 4) return 1;
        if (!rd_u8(r)) return 1;   /* 32-bit indices */
        uint32_t isz = rd_u32(r);
        if (isz != (uint64_t)ic * 2) return 1;
        const uint8_t* id = rd_take(r, isz);
        rd_v7(r);   /* shared effect reference */
        if (r->bad || emit_part(o, els, ne, stride, vd, vc, id, ic, be, 0)) return 1;
    }
    return o->bad;
}

static int convert_mesh(XvcCtx* c, int model) {
    FILE* f = xvc_open(c);
    if (!f) return XVC_NOT_MINE;
    XnbStream s;
    int mine = 0;
    if (xnb_stream_open(&s, file_rd, f) == XNB_OK) {
        if (type_is(&s, s.primary_id, model ? "ModelReader" : "InstancedModelReader")) {
            size_t n = 0;
            uint8_t* buf = slurp(&s, &n);
            if (buf) {
                Rd r = { buf, n, 0, 0 };
                Out o = { NULL, 0, 0, 0 };
                int be = s.platform == 'x';
                if (!(model ? model_body(&r, &s, be, &o) : imodel_body(&r, be, &o)) && !o.bad) mine = 1;
                xnb_stream_close(&s);
                fclose(f);
                free(buf);
                int rc = XVC_NOT_MINE;
                if (mine) {
                    write_out(c, &o);
                    rc = XVC_DONE;
                }
                free(o.p);
                return rc;
            }
        }
        xnb_stream_close(&s);
    }
    fclose(f);
    return XVC_NOT_MINE;
}

/* XvcRule glob semantics: '*' (also across '/') and '?', ASCII case ignored */
static int glob_ok(const char* g, const char* s) {
    while (*g) {
        if (*g == '*') {
            while (*g == '*') g++;
            if (!*g) return 1;
            for (; *s; s++) if (glob_ok(g, s)) return 1;
            return glob_ok(g, s);
        }
        if (!*s) return 0;
        char a = *g, b = *s;
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (*g != '?' && a != b) return 0;
        g++; s++;
    }
    return !*s;
}
const char* const* xvc_amesh_globs; /* set once by the port before xvc_convert; read only by the kinds */
int xvc_amesh_path_ok(const char* rel) {
    if (!xvc_amesh_globs) return 1;
    for (const char* const* g = xvc_amesh_globs; *g; g++) if (rel && glob_ok(*g, rel)) return 1;
    return 0;
}

static int match_model(const char* reader, const char* path) { return reader && *reader && cls_is(reader, "ModelReader") && xvc_amesh_path_ok(path); }
static int match_imodel(const char* reader, const char* path) { return reader && *reader && cls_is(reader, "InstancedModelReader") && xvc_amesh_path_ok(path); }
static int convert_model(XvcCtx* c) { return convert_mesh(c, 1); }
static int convert_imodel(XvcCtx* c) { return convert_mesh(c, 0); }
const XvcKind xvc_kind_amesh_model = { "amesh-model", 1, match_model, convert_model, 0, 0 };
const XvcKind xvc_kind_amesh_imodel = { "amesh-imodel", 1, match_imodel, convert_imodel, 0, 0 };
