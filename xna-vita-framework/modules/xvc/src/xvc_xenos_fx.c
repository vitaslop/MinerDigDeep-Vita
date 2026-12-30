// FW: xvc Xenos effect-blob technique table + translate_effect, C port of tools/xenos/xenos2cg.py fx_table / _techniques / tex_units /
// translate_effect (origin: that file). Stage 3: byte-exact against the Python text (golden test modules/xvc/tests/test_xenos_fx.c).
// Wired into xvc_fxlib.c behind the xenos2cg switches; no globals, no I/O.
// FW: FW-PASS-D12: every allocation here is checked; a failed one sets one sticky flag (a local int*), the translation stops, the
// result says out->oom = 1 and returns 0, and the caller refuses the item. XVC_FX_ALLOC_HOOK (tests only) swaps in counting allocators.
#include "xvc_xenos2cg.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef XVC_FX_ALLOC_HOOK
void* xvc_fx_malloc(size_t n);
void* xvc_fx_calloc(size_t n, size_t s);
void* xvc_fx_realloc(void* p, size_t n);
#define FX_MALLOC xvc_fx_malloc
#define FX_CALLOC xvc_fx_calloc
#define FX_REALLOC xvc_fx_realloc
#else
#define FX_MALLOC malloc
#define FX_CALLOC calloc
#define FX_REALLOC realloc
#endif

/* ---- small string vector. Allocators return NULL after setting *oom; vec_push of NULL is a no-op (the flag is already set). */
typedef struct { char** p; int n, cap; } Vec;

static char* sdup(int* oom, const char* s) {
    size_t l = strlen(s);
    char* r = (char*)FX_MALLOC(l + 1);
    if (!r) { *oom = 1; return NULL; }
    memcpy(r, s, l + 1);
    return r;
}
static char* sndup(int* oom, const uint8_t* s, size_t l) {
    char* r = (char*)FX_MALLOC(l + 1);
    if (!r) { *oom = 1; return NULL; }
    memcpy(r, s, l);
    r[l] = 0;
    return r;
}
static void vec_push(int* oom, Vec* v, char* s) {
    if (!s) return;
    if (v->n == v->cap) {
        int nc = v->cap ? v->cap * 2 : 8;
        char** np = (char**)FX_REALLOC(v->p, sizeof(char*) * (size_t)nc);
        if (!np) { free(s); *oom = 1; return; }
        v->p = np; v->cap = nc;
    }
    v->p[v->n++] = s;
}
static void vec_free(Vec* v) {
    int i;
    for (i = 0; i < v->n; i++) free(v->p[i]);
    free(v->p);
    v->p = NULL; v->n = v->cap = 0;
}
static char* fmt_dup(int* oom, const char* f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return sdup(oom, buf);
}

/* FW: FW-XVC-VSARRAY: the vertex program under its note line (a whole program: longer than fmt_dup's buffer) */
static char* noted_vs(int* oom, const char* note, const char* cg) {
    static const char head[] = "// Vertex shader array: ";
    size_t h = sizeof head - 1, a = strlen(note), b = strlen(cg);
    char* s = (char*)FX_MALLOC(h + a + 1 + b + 1);
    if (!s) { *oom = 1; return NULL; }
    memcpy(s, head, h); memcpy(s + h, note, a); s[h + a] = '\n'; memcpy(s + h + a + 1, cg, b + 1);
    return s;
}

/* ---- fx_2_0 container */
typedef struct { char* name; Vec pass; } FxTech;
typedef struct { uint32_t tech, idx; uint64_t lo, hi; char* note; } FxObj;   /* note: set for a shader picked out of an array */
typedef struct { char *sampler, *tex; } FxLink;
typedef struct { FxTech* t; int nt; FxObj* o; int no, ocap; Vec tex; FxLink* lk; int nlk; } Fx;

typedef struct { const uint8_t* d; size_t n; int le, bad; } Rd;

static uint32_t rd32(Rd* r, uint64_t o) {
    const uint8_t* p;
    if (o + 4 > r->n) { r->bad = 1; return 0; }
    p = r->d + o;
    return r->le ? (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]
                 : (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* d[a:b] up to the first NUL (python slice semantics: clipped to the data); NULL only after an allocation failure */
static char* slice_text(int* oom, const Rd* r, uint64_t a, uint64_t b) {
    size_t l = 0;
    if (a >= r->n) return sdup(oom, "");
    if (b > r->n) b = r->n;
    while (a + l < b && r->d[a + l]) l++;
    return sndup(oom, r->d + a, l);
}

static char* fx_text(int* oom, Rd* r, uint64_t base, uint64_t o) {
    uint32_t len = rd32(r, base + o);
    if (r->bad) return sdup(oom, "");
    return slice_text(oom, r, base + o + 4, base + o + 4 + len);
}

static void fx_free(Fx* f) {
    int i;
    for (i = 0; i < f->nt; i++) { free(f->t[i].name); vec_free(&f->t[i].pass); }
    for (i = 0; i < f->no; i++) free(f->o[i].note);   /* FW: FW-XVC-VSARRAY */
    free(f->t); free(f->o);
    vec_free(&f->tex);
    for (i = 0; i < f->nlk; i++) { free(f->lk[i].sampler); free(f->lk[i].tex); }
    free(f->lk);
    memset(f, 0, sizeof *f);
}

static int vec_has(const Vec* v, const char* s) {
    int i;
    for (i = 0; i < v->n; i++) if (!strcmp(v->p[i], s)) return 1;
    return 0;
}

/* 1 = read, 0 = unreadable (python None) or out of memory (*oom set) */
int xvc_xenos_vs_array = 0;   /* FW: FW-XVC-VSARRAY */

/* FW: FW-XVC-VSARRAY: a pass may say `VertexShader = (Array[flag])` (SunBurn does this on a lightmap flag). Its record holds the
 * array's name and a small expression program, not a shader, so the pass looked as if it had no vertex program. Where the index is
 * one bool or int parameter, the shader for that parameter's default value is taken as the pass's vertex program. */
static const char* cstr_at(const uint8_t* d, size_t n, uint64_t o) {
    return o < n && memchr(d + o, 0, n - (size_t)o) ? (const char*)d + o : "";
}

/* 1 = the expression at [at, at+len) is `mov` of one constant: its array and input names are returned */
static int fx_index_expr(Rd q, uint64_t at, uint32_t len, const char** array, const char** input) {
    uint32_t nl = rd32(&q, at), nw, i;
    uint64_t t;
    int have_in = 0, have_mov = 0;
    if (q.bad || nl > 256 || 4 + (uint64_t)((nl + 3) & ~3u) > len) return 0;
    *array = cstr_at(q.d, q.n, at + 4);
    t = at + 4 + ((nl + 3) & ~3u);
    nw = (uint32_t)((at + len - t) / 4);
    for (i = 1; i + 1 < nw; ) {
        uint32_t tok = rd32(&q, t + 4 * (uint64_t)i), words = tok >> 16, tag;
        uint64_t body = t + 4 * (uint64_t)i + 8;
        if (q.bad || (tok & 0xffff) != 0xfffe) break;
        tag = rd32(&q, body - 4);
        if (tag == 0x42415443u && rd32(&q, body + 12) == 1) {   /* CTAB with one constant */
            *input = cstr_at(q.d, q.n, body + rd32(&q, body + rd32(&q, body + 16)));
            have_in = 1;
        }
        if (tag == 0x434c5846u)   /* FXLC: one instruction, mov */
            have_mov = rd32(&q, body) == 1 && ((rd32(&q, body + 4) >> 20) & 0x7ff) == 0x100;
        i += 1 + words;
    }
    return !q.bad && have_in && have_mov;
}

typedef struct { uint32_t type, cls, elements; uint64_t value; } FxParam;

static int fx_param(int* oom, Rd q, uint64_t base, uint64_t po, uint32_t nparam, const char* name, FxParam* out) {
    uint32_t j;
    for (j = 0; j < nparam; j++) {
        uint64_t td = base + rd32(&q, po), ann = rd32(&q, po + 12);
        char* nm = fx_text(oom, &q, base, rd32(&q, td + 8));
        int hit = nm && !strcmp(nm, name);
        free(nm);
        if (q.bad || *oom) return 0;
        if (hit) {
            out->type = rd32(&q, td); out->cls = rd32(&q, td + 4);
            out->elements = out->cls == 4 ? rd32(&q, td + 16) : 0;
            out->value = base + rd32(&q, po + 4);
            return !q.bad;
        }
        po += 16 + 8 * ann;
    }
    return 0;
}

/* po = parameter table, so = small objects, lo = large objects (all already walked once by fx_table) */
static void fx_vs_arrays(int* oom, Rd q, Fx* fx, uint64_t base, uint64_t po, uint32_t nparam,
                         uint64_t so, uint32_t nsmall, uint64_t lo, uint32_t nlarge) {
    uint32_t j, k;
    for (j = 0; j < nlarge; j++, lo += 24 + (((uint64_t)rd32(&q, lo + 20) + 3) & ~3ULL)) {
        uint32_t technique = rd32(&q, lo), index = rd32(&q, lo + 4), use = rd32(&q, lo + 16), length = rd32(&q, lo + 20), elem, id;
        const char *array = "", *input = "";
        FxParam a, v;
        uint64_t at = so;
        if (q.bad) return;
        if (technique == 0xffffffffu || use != 2 || !fx_index_expr(q, lo + 24, length, &array, &input)) continue;
        if (!fx_param(oom, q, base, po, nparam, array, &a) || a.type != 16 || a.elements > 256) continue;   /* vertex shaders only */
        if (!fx_param(oom, q, base, po, nparam, input, &v) || v.cls != 0 || (v.type != 1 && v.type != 2)) continue;
        elem = rd32(&q, v.value);
        if (q.bad || elem >= a.elements) continue;
        id = rd32(&q, a.value + 4 * (uint64_t)elem);
        for (k = 0; k < nsmall; k++) {
            uint32_t oid = rd32(&q, at), len = rd32(&q, at + 4);
            if (q.bad) return;
            if (oid == id) {
                char* note = fmt_dup(oom, "element %u of %s, the default of %s", elem, array, input);
                if (!note) return;
                if (fx->no == fx->ocap) {
                    int nc = fx->ocap ? fx->ocap * 2 : 8;
                    FxObj* no = (FxObj*)FX_REALLOC(fx->o, sizeof(FxObj) * (size_t)nc);
                    if (!no) { *oom = 1; free(note); return; }
                    fx->o = no; fx->ocap = nc;
                }
                fx->o[fx->no].tech = technique; fx->o[fx->no].idx = index; fx->o[fx->no].lo = at + 8; fx->o[fx->no].hi = at + 8 + len;
                fx->o[fx->no].note = note;
                fx->no++;
                break;
            }
            at += 8 + (((uint64_t)len + 3) & ~3ULL);
        }
    }
}

static int fx_table(int* oom, const uint8_t* d, size_t n, Fx* fx) {
    static const uint8_t be_tag[4] = {0xfe, 0xff, 0x09, 0x01}, le_tag[4] = {0x01, 0x09, 0xff, 0xfe};
    Rd r;
    Vec names = {0, 0, 0};
    int* ntype = NULL, ok = 0, k;
    size_t i = 0, pass;
    uint64_t base, o, params_at, small_at, large_at;
    uint32_t nparam, ntech, nsmall, nlarge, j;
    memset(fx, 0, sizeof *fx);
    r.d = d; r.n = n; r.bad = 0; r.le = 0;
    for (pass = 0; pass < 2; pass++) {
        const uint8_t* tag = pass ? le_tag : be_tag;
        for (i = 0; i + 4 <= n; i++) if (!memcmp(d + i, tag, 4)) break;
        if (i + 4 <= n) { r.le = (int)pass; break; }
    }
    if (pass == 2) return 0;
    base = i + 8;
    o = base + rd32(&r, i + 4);
    nparam = rd32(&r, o); ntech = rd32(&r, o + 4);
    if (r.bad || nparam > 4096 || ntech > 256) goto fail;
    o += 16;
    ntype = (int*)FX_CALLOC(nparam ? nparam : 1, sizeof(int));
    if (!ntype) { *oom = 1; goto fail; }
    params_at = o;
    for (j = 0; j < nparam; j++) {
        uint64_t td = base + rd32(&r, o), ann = rd32(&r, o + 12);
        uint32_t ty;
        char* nm;
        o += 16 + 8 * ann;
        nm = fx_text(oom, &r, base, rd32(&r, td + 8));
        ty = rd32(&r, td);
        if (r.bad || *oom) { free(nm); goto fail; }
        if (ty >= 5 && ty <= 9) vec_push(oom, &fx->tex, sdup(oom, nm));   /* before names takes nm (a failed push frees it) */
        vec_push(oom, &names, nm); ntype[j] = (int)ty;
        if (*oom) goto fail;
    }
    fx->t = (FxTech*)FX_CALLOC(ntech ? ntech : 1, sizeof(FxTech));
    if (!fx->t) { *oom = 1; goto fail; }
    for (j = 0; j < ntech; j++) {
        uint32_t tname = rd32(&r, o), np = rd32(&r, o + 8), q;
        uint64_t ann = rd32(&r, o + 4);
        if (r.bad || np > 64) goto fail;
        o += 12 + 8 * ann;
        fx->nt = (int)j + 1;
        for (q = 0; q < np; q++) {
            char* pn = fx_text(oom, &r, base, rd32(&r, o));
            o += 12 + 8 * (uint64_t)rd32(&r, o + 4) + 16 * (uint64_t)rd32(&r, o + 8);
            vec_push(oom, &fx->t[j].pass, pn);
            if (r.bad || *oom) goto fail;
        }
        fx->t[j].name = fx_text(oom, &r, base, tname);
        if (r.bad || *oom) goto fail;
    }
    nsmall = rd32(&r, o); nlarge = rd32(&r, o + 4);
    if (r.bad) goto fail;
    o += 8;
    small_at = o;
    for (j = 0; j < nsmall; j++) {
        o += 8 + (((uint64_t)rd32(&r, o + 4) + 3) & ~3ULL);
        if (r.bad) goto fail;
    }
    large_at = o;
    for (j = 0; j < nlarge; j++) {
        uint32_t technique = rd32(&r, o), index = rd32(&r, o + 4), length = rd32(&r, o + 20);
        if (r.bad) goto fail;
        if (technique == 0xffffffffu) {
            char* ref = slice_text(oom, &r, o + 24, o + 24 + length);
            if (!ref) goto fail;
            if (index < (uint32_t)names.n && ntype[index] >= 10 && ntype[index] <= 14 && vec_has(&fx->tex, ref)) {
                int found = -1;
                for (k = 0; k < fx->nlk; k++) if (!strcmp(fx->lk[k].sampler, names.p[index])) found = k;
                if (found >= 0) { free(fx->lk[found].tex); fx->lk[found].tex = ref; }
                else {
                    FxLink* nl = (FxLink*)FX_REALLOC(fx->lk, sizeof(FxLink) * (size_t)(fx->nlk + 1));
                    char* sm;
                    if (!nl) { *oom = 1; free(ref); goto fail; }
                    fx->lk = nl;
                    sm = sdup(oom, names.p[index]);
                    if (!sm) { free(ref); goto fail; }
                    fx->lk[fx->nlk].sampler = sm; fx->lk[fx->nlk].tex = ref; fx->nlk++;
                }
            } else free(ref);
        } else {
            if (fx->no == fx->ocap) {
                int nc = fx->ocap ? fx->ocap * 2 : 8;
                FxObj* no = (FxObj*)FX_REALLOC(fx->o, sizeof(FxObj) * (size_t)nc);
                if (!no) { *oom = 1; goto fail; }
                fx->o = no; fx->ocap = nc;
            }
            fx->o[fx->no].tech = technique; fx->o[fx->no].idx = index; fx->o[fx->no].lo = o + 24; fx->o[fx->no].hi = o + 24 + length;
            fx->o[fx->no].note = NULL;
            fx->no++;
        }
        o += 24 + (((uint64_t)length + 3) & ~3ULL);
    }
    if (o > (uint64_t)n + 3) goto fail;
    if (xvc_xenos_vs_array) fx_vs_arrays(oom, r, fx, base, params_at, nparam, small_at, nsmall, large_at, nlarge);
    ok = !*oom;
fail:
    vec_free(&names);
    free(ntype);
    if (!ok) fx_free(fx);
    return ok;
}

/* ---- translate_effect */
static int prog_key_eq(const uint8_t* d, const XvcXenosProg* a, const XvcXenosProg* b) {
    if (a->vs != b->vs || a->nu != b->nu) return 0;
    if (memcmp(a->u, b->u, sizeof(XvcXenosIns) * (size_t)a->nu)) return 0;
    if (a->ustart < 32 || b->ustart < 32) return a->ustart == b->ustart;
    return !memcmp(d + a->ustart - 32, d + b->ustart - 32, 32);
}

typedef struct { int ok; char* cg; Vec why; int link[256]; XvcXenosPsInfo info; int key_a, key_b; } Res;   /* cached translation */

static void split_lines(int* oom, const char* t, Vec* v, const char* pre) {
    while (t && *t && !*oom) {
        const char* e = strchr(t, '\n');
        size_t l = e ? (size_t)(e - t) : strlen(t);
        char* s = (char*)FX_MALLOC(strlen(pre) + l + 1);
        if (!s) { *oom = 1; return; }
        strcpy(s, pre); memcpy(s + strlen(pre), t, l); s[strlen(pre) + l] = 0;
        vec_push(oom, v, s);
        t = e ? e + 1 : t + l;
    }
}

static void res_free(Res* r) { free(r->cg); free(r->info.vs); vec_free(&r->why); }

static char* make_units(int* oom, const XvcXenosPsInfo* in, const Fx* fx) {
    char* out = (char*)FX_MALLOC(4096);
    size_t l = 0;
    int u, i;
    if (!out) { *oom = 1; return NULL; }
    out[0] = 0;
    for (u = 0; u < XVC_XENOS_UNITS; u++) {
        if (!in->used[u]) continue;
        if (u) l += (size_t)snprintf(out + l, 4096 - l, "%sxe_s%d=%d", l ? ";" : "", u, u);
        else l += (size_t)snprintf(out + l, 4096 - l, "TextureSampler=0");
    }
    if (fx) {   /* the first used unit whose sampler reads through sampler state to that texture; the others -1 */
        for (i = 0; i < fx->tex.n; i++) {
            int v = -1;
            for (u = 0; u < XVC_XENOS_UNITS && v < 0; u++) {
                int k;
                if (!in->used[u]) continue;
                for (k = 0; k < fx->nlk; k++)
                    if (!strcmp(fx->lk[k].sampler, in->samp[u]) && !strcmp(fx->lk[k].tex, fx->tex.p[i])) v = u;
            }
            if (l + strlen(fx->tex.p[i]) + 16 < 4096) l += (size_t)snprintf(out + l, 4096 - l, "%s%s=%d", l ? ";" : "", fx->tex.p[i], v);
        }
    }
    return out;
}

typedef struct { char* name; int vs, ps; char* bad; const char* note; int pass, cont; } Sel;   /* note: points into Fx; pass, cont: as XvcXenosTech */

int xvc_xenos_passrows = 0;   /* FW: FW-XVC-PASSROWS */

/* the programs of one pass of technique ti: returns how many; pv/pp = the last vertex/pixel one (-1 = none) */
static int pass_progs(const Fx* fx, const XvcXenosProg* progs, int np, int ti, int pi, int* nvs, int* nps, int* pv, int* pp, const char** note) {
    int k, j, mine = 0;
    *nvs = 0; *nps = 0; *pv = -1; *pp = -1; *note = NULL;
    for (k = 0; k < np; k++) {
        int in = 0;
        for (j = 0; j < fx->no; j++)
            if (fx->o[j].tech == (uint32_t)ti && fx->o[j].idx == (uint32_t)pi && fx->o[j].lo <= progs[k].pos && progs[k].pos < fx->o[j].hi) { in = 1; break; }
        if (!in) continue;
        mine++;
        if (progs[k].vs) { (*nvs)++; *pv = k; *note = fx->o[j].note; } else { (*nps)++; *pp = k; }
    }
    return mine;
}

static void sel_free(Sel* s, int n) {
    int i;
    for (i = 0; i < n; i++) { free(s[i].name); free(s[i].bad); }
    free(s);
}

static void tech_free(XvcXenosTech* t) { free(t->technique); free(t->vs); free(t->fs); free(t->units); }

void xvc_xenos_effect_free(XvcXenosEffect* e) {
    int i;
    for (i = 0; i < e->n; i++) tech_free(&e->t[i]);
    free(e->t);
    for (i = 0; i < e->nwhy; i++) free(e->why[i]);
    free(e->why);
    memset(e, 0, sizeof *e);
}

int xvc_xenos_translate_effect(const uint8_t* d, size_t n, const char* name, int allow_vs, int ignore_vs, int wide_attr, XvcXenosEffect* out) {
    XvcXenosProg* progs = NULL;
    XvcXenosCtab* cts = NULL;
    Vec why = {0, 0, 0};
    Fx fx;
    Sel* sel = NULL;
    int sel_cap = 0, tech_at = 0;
    int np, nc = 0, i, nsel = 0, have_fx = 0, rc = 1, any_ps = 0, oom = 0;
    Res *vc = NULL, *pc = NULL;
    int nvc = 0, npc = 0;
    XvcXenosTech* ot = NULL;
    int not_ = 0;
    memset(out, 0, sizeof *out);
    memset(&fx, 0, sizeof fx);
    np = xvc_xenos_programs(d, n, &progs);
    if (np < 0) { vec_push(&oom, &why, sdup(&oom, "program container truncated")); rc = 0; goto done; }
    for (i = 0; i < np; i++) if (!progs[i].vs) any_ps = 1;
    if (!any_ps) { vec_push(&oom, &why, sdup(&oom, "no pixel program")); goto done; }
    nc = xvc_xenos_ctabs(d, n, &cts);
    have_fx = fx_table(&oom, d, n, &fx);
    if (oom) goto oom_out;
    if (!have_fx || !fx.nt) {   /* _techniques: no technique table */
        int nps = 0, nvs = 0, p0 = -1, v0 = -1;
        if (have_fx) { fx_free(&fx); have_fx = 0; }
        for (i = 0; i < np; i++) { if (progs[i].vs) { nvs++; if (v0 < 0) v0 = i; } else { nps++; if (p0 < 0) p0 = i; } }
        sel = (Sel*)FX_CALLOC(1, sizeof(Sel));
        if (!sel) { oom = 1; goto oom_out; }
        nsel = sel_cap = 1;
        sel[0].name = sdup(&oom, "*"); sel[0].vs = -1; sel[0].ps = -1; sel[0].pass = -1;
        if (nps == 1 && nvs <= 1) { sel[0].vs = v0; sel[0].ps = p0; }
        else sel[0].bad = fmt_dup(&oom, "technique table unreadable and %d pixel / %d vertex programs", nps, nvs);
        if (oom) goto oom_out;
    } else {
        int ti;
        for (ti = 0; ti < fx.nt; ti++) sel_cap += fx.t[ti].pass.n > 1 ? fx.t[ti].pass.n : 1;
        sel = (Sel*)FX_CALLOC((size_t)sel_cap, sizeof(Sel));
        if (!sel) { oom = 1; goto oom_out; }
        for (ti = 0; ti < fx.nt; ti++) {
            int npairs = 0, differ = 0, pi, first_v = -1, first_p = -1;
            const char* first_note = NULL;
            Sel* s = &sel[nsel];
            s->name = sdup(&oom, fx.t[ti].name); s->vs = -1; s->ps = -1; s->pass = -1;
            if (oom) goto oom_out;
            for (pi = 0; pi < fx.t[ti].pass.n && !s->bad; pi++) {
                int mine, nps, nvs, pv, pp;
                const char* pnote;
                mine = pass_progs(&fx, progs, np, ti, pi, &nvs, &nps, &pv, &pp, &pnote);
                if (!mine && fx.t[ti].pass.n > 1) continue;   /* state-only pass */
                if (nps != 1 || nvs > 1) {
                    const char* pn = fx.t[ti].pass.p[pi];
                    if (*pn) s->bad = fmt_dup(&oom, "pass %s has %d pixel and %d vertex programs", pn, nps, nvs);
                    else s->bad = fmt_dup(&oom, "pass %d has %d pixel and %d vertex programs", pi, nps, nvs);
                    if (oom) goto oom_out;
                    break;
                }
                if (!npairs) { first_v = pv; first_p = pp; first_note = pnote; }
                else {
                    int same_v = (pv < 0) == (first_v < 0) && (pv < 0 || prog_key_eq(d, &progs[pv], &progs[first_v]));
                    if (!(same_v && prog_key_eq(d, &progs[pp], &progs[first_p]))) differ = 1;
                }
                npairs++;
            }
            if (!s->bad && !npairs) s->bad = sdup(&oom, "no pass with a program");
            if (!s->bad && differ && !xvc_xenos_passrows) s->bad = fmt_dup(&oom, "%d passes with different programs (the engine map has no pass column)", npairs);
            if (oom) goto oom_out;
            if (!s->bad) { s->vs = first_v; s->ps = first_p; s->note = first_note; }
            if (!s->bad && differ) {   /* FW: FW-XVC-PASSROWS: one row per pass; a state-only pass keeps the programs of the pass before it */
                int rows = 0, cv = -1, cp = -1;
                const char* cnote = NULL;
                for (pi = 0; pi < fx.t[ti].pass.n; pi++) {
                    int nps, nvs, pv, pp;
                    const char* pnote;
                    Sel* r;
                    if (pass_progs(&fx, progs, np, ti, pi, &nvs, &nps, &pv, &pp, &pnote)) { cv = pv; cp = pp; cnote = pnote; }
                    if (cp < 0) continue;
                    r = &sel[nsel++];
                    if (rows) r->name = sdup(&oom, fx.t[ti].name);
                    r->vs = cv; r->ps = cp; r->note = cnote; r->pass = pi; r->cont = rows > 0;
                    rows++;
                    if (oom) goto oom_out;
                }
            } else nsel++;
        }
    }
    {   /* translate_effect proper */
        int si;
        ot = (XvcXenosTech*)FX_CALLOC((size_t)(nsel > 0 ? nsel : 1), sizeof *ot);
        vc = (Res*)FX_CALLOC((size_t)np + 1, sizeof(Res));
        pc = (Res*)FX_CALLOC((size_t)(nsel > 0 ? nsel : 0) + 1, sizeof(Res));   /* one per entry at most */
        if (!ot || !vc || !pc) { oom = 1; goto oom_out; }
        for (si = 0; si < nsel; si++) {
            Sel* s = &sel[si];
            char pre[160];
            const Res *vres = NULL, *pres = NULL;
            char* bad = s->bad ? sdup(&oom, s->bad) : NULL;
            const XvcXenosCtab* c;
            XvcXenosMeta meta;
            const char* merr;
            int k, pj;
            if (oom) goto oom_out;
            if (!s->cont) tech_at = not_;
            if ((have_fx && fx.nt ? fx.nt : 1) == 1) pre[0] = 0;
            else snprintf(pre, sizeof pre, "technique %s: ", s->name[0] ? s->name : "?");
            if (s->pass >= 0) { size_t l = strlen(pre); snprintf(pre + l, sizeof pre - l, "pass %d: ", s->pass); }
            if (!bad && s->vs >= 0 && !(allow_vs || ignore_vs)) bad = sdup(&oom, "has a vertex program");
            if (bad) { char* t = fmt_dup(&oom, "%s%s", pre, bad); free(bad); vec_push(&oom, &why, t); if (oom) goto oom_out; goto refused; }
            if (oom) goto oom_out;
            if (s->vs >= 0 && !ignore_vs) {
                Res* r = NULL;
                for (k = 0; k < nvc; k++) if (vc[k].key_a == s->vs) r = &vc[k];
                if (!r) {
                    char *cg = NULL, *rs = NULL;
                    r = &vc[nvc++]; r->key_a = s->vs;
                    c = xvc_xenos_ctab_for(progs, np, s->vs, cts, nc);
                    if (!c) vec_push(&oom, &r->why, sdup(&oom, "vertex constant table not found"));
                    else if (!xvc_xenos_prog_meta(d, n, &progs[s->vs], &meta, &merr)) vec_push(&oom, &r->why, sdup(&oom, merr));
                    else if (xvc_xenos2cg_vs(progs[s->vs].u, progs[s->vs].nu, c->p, c->np, &meta, name, wide_attr, &cg, &rs, NULL, NULL, r->link)) { r->ok = 1; r->cg = cg; }
                    else if (!rs) oom = 1;   /* a refusal has a text: the translator ran out of memory */
                    else split_lines(&oom, rs, &r->why, "");
                    free(rs);
                    if (oom) goto oom_out;
                }
                if (!r->ok) {
                    for (k = 0; k < r->why.n; k++) { char* t = fmt_dup(&oom, "%svertex program: %s", pre, r->why.p[k]); vec_push(&oom, &why, t); }
                    if (oom) goto oom_out;
                    goto refused;
                }
                vres = r;
            }
            pj = -1;
            for (k = 0; k < npc; k++) if (pc[k].key_a == s->ps && pc[k].key_b == (vres ? s->vs : -1)) pj = k;
            if (pj < 0) {
                char *cg = NULL, *rs = NULL;
                Res* r = &pc[npc++];
                pj = npc - 1; r->key_a = s->ps; r->key_b = vres ? s->vs : -1;
                r->info.lift = xvc_xenos2cg_lift && !vres && !ignore_vs;
                c = xvc_xenos_ctab_for(progs, np, s->ps, cts, nc);
                if (!c) vec_push(&oom, &r->why, sdup(&oom, "pixel constant table not found"));
                else if (!xvc_xenos_prog_meta(d, n, &progs[s->ps], &meta, &merr)) vec_push(&oom, &r->why, sdup(&oom, merr));
                else if (xvc_xenos2cg_ps_link(progs[s->ps].u, progs[s->ps].nu, c->p, c->np, &meta, name, vres ? vres->link : NULL, &cg, &rs, NULL, NULL, &r->info)) { r->ok = 1; r->cg = cg; }
                else if (!rs) oom = 1;
                else split_lines(&oom, rs, &r->why, "");
                free(rs);
                if (oom) goto oom_out;
            }
            pres = &pc[pj];
            if (!pres->ok) {
                for (k = 0; k < pres->why.n; k++) { char* t = fmt_dup(&oom, "%s%s", pre, pres->why.p[k]); vec_push(&oom, &why, t); }
                if (oom) goto oom_out;
                goto refused;
            }
            ot[not_].technique = sdup(&oom, s->name);
            ot[not_].vs = vres ? (s->note ? noted_vs(&oom, s->note, vres->cg) : sdup(&oom, vres->cg)) : pres->info.vs ? sdup(&oom, pres->info.vs) : NULL;
            ot[not_].fs = sdup(&oom, pres->cg);
            ot[not_].units = make_units(&oom, &pres->info, have_fx ? &fx : NULL);
            ot[not_].ps_prog = s->ps; ot[not_].vs_prog = vres ? s->vs : -1;
            ot[not_].pass = s->pass; ot[not_].cont = s->cont;
            not_++;
            if (oom) goto oom_out;
            continue;
        refused:   /* FW: FW-XVC-PASSROWS: a technique gets every pass row or none */
            if (s->pass >= 0) {
                while (not_ > tech_at) { tech_free(&ot[--not_]); memset(&ot[not_], 0, sizeof ot[not_]); }
                while (si + 1 < nsel && sel[si + 1].cont) si++;
            }
        }
    }
    if (not_ && !why.n) {
        int same = 1;
        for (i = 1; i < not_; i++) {
            if (strcmp(ot[i].fs, ot[0].fs) || (!ot[i].vs) != (!ot[0].vs) || (ot[i].vs && strcmp(ot[i].vs, ot[0].vs))) same = 0;
        }
        for (i = 0; i < not_; i++) if (ot[i].pass >= 0) same = 0;   /* pass rows are never merged into '*' */
        if (same) {
            for (i = 1; i < not_; i++) tech_free(&ot[i]);
            free(ot[0].technique); ot[0].technique = sdup(&oom, "*");
            not_ = 1;
            if (oom) goto oom_out;
        }
    }
    {   /* names distinct, and all non-empty when more than one */
        int bad_names = 0, j, nt = 0;
        for (i = 0; i < not_; i++) for (j = 0; j < i; j++) if (!ot[i].cont && !ot[j].cont && !strcmp(ot[i].technique, ot[j].technique)) bad_names = 1;
        for (i = 0; i < not_; i++) nt += !ot[i].cont;
        if (nt > 1) for (i = 0; i < not_; i++) if (!ot[i].technique[0]) bad_names = 1;
        if (bad_names) {
            for (i = 0; i < not_; i++) tech_free(&ot[i]);
            not_ = 0;
            vec_push(&oom, &why, sdup(&oom, "techniques without distinct names"));
            if (oom) goto oom_out;
        }
    }
    out->t = ot; out->n = not_; ot = NULL;
    goto done;
oom_out:   /* refuse the whole effect: nothing half-translated is returned */
    for (i = 0; i < not_; i++) tech_free(&ot[i]);
    not_ = 0;
    rc = 0;
done:
    if (oom) rc = 0;   /* also the early exits (no pixel program / truncated): a failed reason allocation refuses too */
    out->oom = oom;
    out->why = why.p; out->nwhy = why.n;
    if (vc) { for (i = 0; i < nvc; i++) res_free(&vc[i]); free(vc); }
    if (pc) { for (i = 0; i < npc; i++) res_free(&pc[i]); free(pc); }
    free(ot);
    sel_free(sel, sel_cap);
    if (have_fx) fx_free(&fx);
    if (progs) xvc_xenos_free_programs(progs, np);
    if (cts) xvc_xenos_free_ctabs(cts, nc);
    return rc;
}
