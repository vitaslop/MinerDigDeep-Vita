// FW: replacement effects (origin: tools/xna_convert/fxlib.py + effect_dump.c + `fxlib.sh content`).
// A line-for-line port: a change to fxlib.py belongs here too; tests/run_fxlib.sh compares the bytes.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "xnb.h"
#include "xvc_fxlib.h"
#include "xvc_xenos2cg.h"

#define PATHN 1200

/* ---- memory: one arena per run, freed at the end; a failed allocation ends the run through g->oom ---- */
typedef struct Block { struct Block* next; size_t used, cap; } Block;
typedef struct { Block* head; int oom; } Arena;

static void* take(Arena* a, size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!a->head || a->head->cap - a->head->used < n) {
        size_t cap = n > 16384 ? n : 16384;
        Block* b = (Block*)malloc(sizeof *b + 16 + cap);
        if (!b) { a->oom = 1; return NULL; }
        b->next = a->head; b->used = 0; b->cap = cap; a->head = b;
    }
    char* base = (char*)(a->head + 1);
    base += (16 - ((uintptr_t)base & 15)) & 15;
    void* p = base + a->head->used;
    a->head->used += n;
    memset(p, 0, n);
    return p;
}
static void drop(Arena* a) {
    while (a->head) { Block* n = a->head->next; free(a->head); a->head = n; }
}

/* growing text / pointer list, both in the arena */
typedef struct { Arena* a; char* d; size_t n, cap; } Str;
static void add_mem(Str* s, const char* p, size_t n) {
    if (s->n + n + 1 > s->cap) {
        size_t cap = (s->n + n + 1) * 2 + 64;
        char* d = (char*)take(s->a, cap);
        if (!d) return;
        if (s->n) memcpy(d, s->d, s->n);
        s->d = d; s->cap = cap;
    }
    memcpy(s->d + s->n, p, n);
    s->n += n;
    s->d[s->n] = 0;
}
static void add(Str* s, const char* t) { add_mem(s, t, strlen(t)); }
__attribute__((format(printf, 2, 3))) static void addf(Str* s, const char* fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char* t = n >= 0 ? (char*)take(s->a, (size_t)n + 1) : NULL;
    if (t) { vsnprintf(t, (size_t)n + 1, fmt, ap2); add_mem(s, t, (size_t)n); }
    va_end(ap2);
}
static const char* str(const Str* s) { return s->d ? s->d : ""; }
static const char* dup_n(Arena* a, const void* p, size_t n) {
    char* d = (char*)take(a, n + 1);
    if (!d) return "";
    memcpy(d, p, n);
    return d;
}
typedef struct { void** v; size_t n, cap; } List;
static int push(Arena* a, List* l, void* p) {
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        void** v = (void**)take(a, cap * sizeof *v);
        if (!v) return -1;
        if (l->n) memcpy(v, l->v, l->n * sizeof *v);
        l->v = v; l->cap = cap;
    }
    l->v[l->n++] = p;
    return 0;
}

/* ---- the subset of Python re that fxlib.py uses: literals . \d \w \. ? * ^ $ ( | ) ---- */
typedef struct Cont { const char *p, *pe; const struct Cont* next; } Cont;
static int re_alt(const char* p, const char* pe, const char* s0, const char* s, const Cont* k);
static int re_one(const char* p, char c) {
    if (!c) return 0;
    if (*p == '\\') {
        if (p[1] == 'd') return c >= '0' && c <= '9';
        if (p[1] == 'w') return isalnum((unsigned char)c) || c == '_';
        return c == p[1];
    }
    return *p == '.' ? c != '\n' : c == *p;
}
static int re_seq(const char* p, const char* pe, const char* s0, const char* s, const Cont* k) {
    if (p == pe) return k ? re_seq(k->p, k->pe, s0, s, k->next) : 1;
    if (*p == '^') return s == s0 && re_seq(p + 1, pe, s0, s, k);
    if (*p == '$') return !*s && re_seq(p + 1, pe, s0, s, k);
    if (*p == '(') {
        const char* q = p + 1;
        for (int depth = 1; q < pe; q++) {
            if (*q == '(') depth++;
            else if (*q == ')' && !--depth) break;
        }
        const char* rest = q + 1;
        int opt = rest < pe && *rest == '?';
        if (opt) rest++;
        Cont next = { rest, pe, k };
        if (re_alt(p + 1, q, s0, s, &next)) return 1;
        return opt && re_seq(rest, pe, s0, s, k);
    }
    const char* after = p + (*p == '\\' ? 2 : 1);
    char quant = after < pe ? *after : 0;
    if (quant == '?') {
        if (re_one(p, *s) && re_seq(after + 1, pe, s0, s + 1, k)) return 1;
        return re_seq(after + 1, pe, s0, s, k);
    }
    if (quant == '*') {
        size_t n = 0;
        while (re_one(p, s[n])) n++;
        for (;; n--) {
            if (re_seq(after + 1, pe, s0, s + n, k)) return 1;
            if (!n) return 0;
        }
    }
    return re_one(p, *s) && re_seq(after, pe, s0, s + 1, k);
}
static int re_alt(const char* p, const char* pe, const char* s0, const char* s, const Cont* k) {
    const char* from = p;
    int depth = 0;
    for (const char* q = p;; q++) {
        if (q == pe || (!depth && *q == '|')) {
            if (re_seq(from, q, s0, s, k)) return 1;
            if (q == pe) return 0;
            from = q + 1;
        } else if (*q == '(') depth++;
        else if (*q == ')') depth--;
    }
}
static int search(const char* pat, const char* s) {
    const char* pe = pat + strlen(pat);
    for (const char* t = s;; t++) {
        if (re_alt(pat, pe, s, t, NULL)) return 1;
        if (!*t) return 0;
    }
}

static const char* lower(Arena* a, const char* s) {
    char* d = (char*)dup_n(a, s, strlen(s));
    for (char* p = d; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    return d;
}
static const char* low(Arena* a, const char* n) { /* _low: n.lower().lstrip('_x') */
    const char* s = lower(a, n);
    while (*s == '_' || *s == 'x') s++;
    return s;
}

/* ---------------------------------------------------------------- blob parsing */
typedef struct {
    const char* name;
    unsigned set, type, rows, cols, elems, regs;
    int stages; /* 1 = ps, 2 = vs */
} Param;
typedef struct { const char *name, *sem; } Tex;
typedef struct { const char *sampler, *tex; } Link;
typedef struct {
    Param** p; size_t np;
    int stages, vertex_color;
    List passes;   /* const char* */
    List textures; /* Tex* */
    List links;    /* Link* */
} Info;

typedef struct { const uint8_t* d; size_t n; int be, bad; } Blob;
static uint32_t rd32(Blob* b, uint64_t o) {
    if (o + 4 > b->n) { b->bad = 1; return 0; }
    const uint8_t* p = b->d + o;
    return b->be ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]
                 : (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}
static unsigned rd16(Blob* b, uint64_t o) {
    if (o + 2 > b->n) { b->bad = 1; return 0; }
    const uint8_t* p = b->d + o;
    return b->be ? (unsigned)p[0] << 8 | p[1] : (unsigned)p[1] << 8 | p[0];
}

static Param* find_param(Param* const* p, size_t n, const char* name) {
    for (size_t i = 0; i < n; i++)
        if (!strcmp(p[i]->name, name)) return p[i];
    return NULL;
}

static int identifier(const char* s) {
    if (!(isalpha((unsigned char)*s) || *s == '_' || *s == '$')) return 0;
    for (s++; *s; s++)
        if (!(isalnum((unsigned char)*s) || *s == '_' || *s == '$')) return 0;
    return 1;
}

/* one constant table at version token v; 0 = not a table / unreadable */
static int ctab(Arena* a, Blob* b, size_t v, List* out) {
    size_t base = v - 8;
    b->bad = 0;
    if (rd32(b, base) != 0x1c || b->bad) return 0;
    uint32_t n = rd32(b, v + 4), info = rd32(b, v + 8);
    if (b->bad || n > 512) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t o = (uint64_t)base + info + 20 * (uint64_t)i;
        if (o + 20 > b->n) return 0;
        uint32_t no = rd32(b, o), ti = rd32(b, o + 12);
        unsigned rset = rd16(b, o + 4), rcnt = rd16(b, o + 8);
        uint64_t at = (uint64_t)base + no;
        const uint8_t* end = at < b->n ? (const uint8_t*)memchr(b->d + at, 0, b->n - at) : NULL;
        if (!end) return 0;
        uint64_t t = (uint64_t)base + ti;
        if (t + 10 > b->n) return 0;
        const char* name = dup_n(a, b->d + at, (size_t)(end - (b->d + at)));
        if (!identifier(name)) continue;
        Param* p = NULL;
        for (size_t j = 0; j < out->n; j++)
            if (!strcmp(((Param*)out->v[j])->name, name)) p = (Param*)out->v[j];
        if (!p) {
            p = (Param*)take(a, sizeof *p);
            if (!p || push(a, out, p)) return 0;
        }
        p->name = name;
        p->set = rset;
        p->regs = rcnt;
        p->type = rd16(b, t + 2);
        p->rows = rd16(b, t + 4);
        p->cols = rd16(b, t + 6);
        p->elems = rd16(b, t + 8);
        if (!p->elems) p->elems = 1;
    }
    return 1;
}

static int ctab_token(const uint8_t* p) {
    if (p[0] == 0xff && (p[1] == 0xfe || p[1] == 0xff) && p[2] >= 1 && p[2] <= 3 && p[3] <= 0x0f) return 1;
    return p[0] <= 0x0f && p[1] >= 1 && p[1] <= 3 && (p[2] == 0xfe || p[2] == 0xff) && p[3] == 0xff;
}

static void ctabs(Arena* a, const uint8_t* d, size_t n, Info* info) {
    List params = { 0 };
    for (size_t v = 0; v + 4 <= n;) {
        if (!ctab_token(d + v)) { v++; continue; }
        size_t at = v;
        v += 4;
        if (at < 8) continue;
        Blob b = { d, n, d[at] == 0xff, 0 };
        List one = { 0 };
        if (!ctab(a, &b, at, &one)) continue;
        int stage = (b.be ? d[at + 1] : d[at + 2]) == 0xff ? 1 : 2;
        info->stages |= stage;
        for (size_t i = 0; i < one.n; i++) {
            Param* p = (Param*)one.v[i];
            Param* had = find_param((Param* const*)params.v, params.n, p->name);
            if (had) had->stages |= stage;
            else { p->stages = stage; if (push(a, &params, p)) return; }
        }
    }
    info->p = (Param**)params.v;
    info->np = params.n;
}

/* u32 length at base+o, then the string (cut at its first NUL; past the end = what is there) */
static const char* fx_text(Arena* a, Blob* b, uint64_t base, uint64_t o) {
    uint32_t len = rd32(b, base + o);
    uint64_t at = base + o + 4;
    if (b->bad || at >= b->n) return "";
    size_t have = b->n - (size_t)at;
    if (len < have) have = len;
    const uint8_t* end = (const uint8_t*)memchr(b->d + at, 0, have);
    return dup_n(a, b->d + at, end ? (size_t)(end - (b->d + at)) : have);
}

static void fx_textures(Arena* a, const uint8_t* d, size_t n, Info* info) {
    static const uint8_t tags[2][4] = { { 0xfe, 0xff, 0x09, 0x01 }, { 0x01, 0x09, 0xff, 0xfe } };
    size_t i = 0;
    Blob b = { d, n, 0, 0 };
    int found = 0;
    for (int t = 0; t < 2 && !found; t++)
        for (i = 0; i + 4 <= n; i++)
            if (!memcmp(d + i, tags[t], 4)) { found = 1; b.be = t == 0; break; }
    if (!found) return;
    uint64_t base = i + 8;
    uint32_t first = rd32(&b, i + 4);
    if (b.bad) return;
    uint64_t o = base + first;
    uint32_t nparam = rd32(&b, o), ntech = rd32(&b, o + 4);
    if (b.bad) return;
    o += 16;
    List names = { 0 }; /* Param*: name + type */
    for (uint32_t k = 0; k < nparam && !a->oom; k++) {
        uint32_t off = rd32(&b, o), ann = rd32(&b, o + 12);
        if (b.bad) return;
        uint64_t td = base + off;
        o += 16 + 8 * (uint64_t)ann;
        uint32_t typ = rd32(&b, td), no = rd32(&b, td + 8);
        if (b.bad) return;
        const char* name = fx_text(a, &b, base, no);
        if (b.bad) return;
        Param* p = (Param*)take(a, sizeof *p);
        if (!p) return;
        p->name = name;
        p->type = typ;
        if (push(a, &names, p)) return;
        if (typ >= 5 && typ <= 9) {
            uint32_t so = rd32(&b, td + 12);
            if (b.bad) return;
            Tex* t = (Tex*)take(a, sizeof *t);
            if (!t) return;
            t->name = name;
            t->sem = fx_text(a, &b, base, so);
            if (b.bad || push(a, &info->textures, t)) return;
        }
    }
    for (uint32_t k = 0; k < ntech && !a->oom; k++) {
        uint32_t tname = rd32(&b, o), ann = rd32(&b, o + 4), npass = rd32(&b, o + 8);
        if (b.bad) return;
        o += 12 + 8 * (uint64_t)ann;
        for (uint32_t j = 0; j < npass && !a->oom; j++) {
            const char* tn = fx_text(a, &b, base, tname);
            if (b.bad) return;
            uint32_t pn = rd32(&b, o);
            if (b.bad) return;
            const char* pname = fx_text(a, &b, base, pn);
            if (b.bad) return;
            Str s = { a, NULL, 0, 0 };
            addf(&s, "%s/%s", tn, pname);
            if (push(a, &info->passes, (void*)str(&s))) return;
            uint32_t an = rd32(&b, o + 4), states = rd32(&b, o + 8);
            if (b.bad) return;
            o += 12 + 8 * (uint64_t)an + 16 * (uint64_t)states;
        }
    }
    uint32_t nsmall = rd32(&b, o), nlarge = rd32(&b, o + 4);
    if (b.bad) return;
    o += 8;
    for (uint32_t k = 0; k < nsmall; k++) {
        uint32_t len = rd32(&b, o + 4);
        if (b.bad) return;
        o += 8 + (((uint64_t)len + 3) & ~(uint64_t)3);
    }
    for (uint32_t k = 0; k < nlarge && !a->oom; k++) {
        uint32_t technique = rd32(&b, o), index = rd32(&b, o + 4), length = rd32(&b, o + 20);
        if (b.bad) return;
        const char* ref = "";
        if (o + 24 < n) {
            size_t have = n - (size_t)(o + 24);
            if (length < have) have = length;
            const uint8_t* end = (const uint8_t*)memchr(d + o + 24, 0, have);
            ref = dup_n(a, d + o + 24, end ? (size_t)(end - (d + o + 24)) : have);
        }
        if (technique == 0xffffffffu && index < names.n) {
            const Param* p = (const Param*)names.v[index];
            int known = 0;
            for (size_t j = 0; j < info->textures.n; j++) known |= !strcmp(((Tex*)info->textures.v[j])->name, ref);
            if (p->type >= 10 && p->type <= 14 && known) {
                Link* l = (Link*)take(a, sizeof *l);
                if (!l) return;
                l->sampler = p->name;
                l->tex = ref;
                if (push(a, &info->links, l)) return;
            }
        }
        o += 24 + (((uint64_t)length + 3) & ~(uint64_t)3);
    }
}

static int names_vertex_color(Arena* a, const char* s) {
    return search("vertexcolou?r|vertcolou?r|colou?red", lower(a, s));
}

static void parse_blob(Arena* a, const uint8_t* d, size_t n, Info* info) {
    ctabs(a, d, n, info);
    /* _wants_vertex_color's strings: [A-Za-z_][A-Za-z0-9_]{2,63} */
    for (size_t i = 0; i < n && !info->vertex_color;) {
        if (!(isalpha(d[i]) || d[i] == '_')) { i++; continue; }
        size_t len = 1;
        while (len < 64 && i + len < n && (isalnum(d[i + len]) || d[i + len] == '_')) len++;
        if (len < 3) { i++; continue; }
        char word[65];
        memcpy(word, d + i, len);
        word[len] = 0;
        for (char* p = word; *p; p++) *p = (char)tolower((unsigned char)*p);
        info->vertex_color = search("vertexcolou?r|vertcolou?r|colou?red", word);
        i += len;
    }
    fx_textures(a, d, n, info);
}

/* ---------------------------------------------------------------- roles */
enum { S_FULL, S_APPROX, S_STUB, S_NONE };
static const char* const STATUS[] = { "full", "approx", "stub", "none" };
static const char* const STATUS_UP[] = { "FULL", "APPROX", "STUB", "NONE" };
enum { F_UNKNOWN, F_NO_CTAB, F_VC_FLAT, F_TEX_UNLIT, F_TEX_LIT, F_POST_COPY, F_POST_EXTRACT, F_POST_BLUR, F_POST_COMBINE,
       F_PARTICLE3D, F_PARTICLE, F_SKINNED, F_SKY_ENV };
static const char* const FAMILY[] = { "unknown", "no_ctab", "vc_flat", "tex_unlit", "tex_lit", "post_copy", "post_extract",
                                      "post_blur", "post_combine", "particle3d", "particle", "skinned", "sky_env" };
#define COVERED(f) ((f) >= F_VC_FLAT && (f) <= F_PARTICLE3D)

typedef struct {
    int family, status, transparent, dof_sharp;
    const char* clip[3];
    int nclip;
    const char *world, *light_dir, *texture, *diffuse, *alpha_ref, *alpha, *uv_offset, *ambient, *light_color, *threshold;
    const char* bloom[4];
    const char *vfetch, *blur_off, *blur_wt, *fakedof_base, *fakedof_ap;
    unsigned blur_n;
    const char* mask;
    int p3d; /* P3D_POINT / P3D_QUAD */
    List ignored, notes; /* const char* */
} Cls;

static int is_mat(const Param* p) { return p->set == 2 && p->rows == 4 && p->cols == 4 && p->elems == 1 && p->type == 3; }
static int is_tex(const Param* p) { return p->set == 3 || (p->type >= 5 && p->type <= 14); }
static int is_cube(const Param* p) { return p->type == 9 || p->type == 14; }

enum { M_NONE = -1, M_WVP, M_VIEWPROJ, M_WORLDVIEW, M_WORLD, M_VIEW, M_PROJ, M_COUNT };
static int mat_role(Arena* a, const char* n) {
    const char* l = low(a, n);
    static const char* const no[] = { "inv", "transpose", "light", "shadow", "prev", "old", "reflect", "bone", "tex" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++)
        if (strstr(l, no[i])) return M_NONE;
    if (search("(worldviewproj|wvp|mvp|modelviewproj|worldviewprojection|matrixtransform|transform$|^matrix$|matrixparameter0$)", l)) return M_WVP;
    if (strstr(l, "viewproj") || !strcmp(l, "vp")) return M_VIEWPROJ;
    if (strstr(l, "worldview")) return M_WORLDVIEW;
    if (strstr(l, "world") || !strcmp(l, "model") || !strcmp(l, "object") || !strcmp(l, "matworld")) return M_WORLD;
    if (strstr(l, "view") || !strcmp(l, "camera") || !strcmp(l, "cam")) return M_VIEW;
    if (strstr(l, "proj")) return M_PROJ;
    return M_NONE;
}

/* re.sub('(sampler|texture|tex|samp[|clamp|linear])', '', s) */
static const char* stripped(Arena* a, const char* s, int dof) {
    static const char* const cut[] = { "sampler", "texture", "tex", "samp", "clamp", "linear" };
    char* d = (char*)take(a, strlen(s) + 1);
    if (!d) return "";
    size_t n = 0;
    while (*s) {
        size_t len = 0;
        for (int i = 0; i < (dof ? 6 : 4) && !len; i++)
            if (!strncmp(s, cut[i], strlen(cut[i]))) len = strlen(cut[i]);
        if (len) s += len;
        else d[n++] = *s++;
    }
    return d;
}
static int same_tex(Arena* a, const char* x, const char* y) {
    const char* s = stripped(a, low(a, x), 0);
    return *s && !strcmp(s, stripped(a, low(a, y), 0));
}

/* names[k]: the last parameter whose _low is k */
static const char* named(Arena* a, const Info* info, const char* key) {
    for (size_t i = info->np; i--;)
        if (!strcmp(low(a, info->p[i]->name), key)) return info->p[i]->name;
    return NULL;
}

static int in_list(const List* l, const char* s) {
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp((const char*)l->v[i], s)) return 1;
    return 0;
}
static void mark(Arena* a, List* l, const char* s) {
    if (s && !in_list(l, s)) push(a, l, (void*)s);
}
static int by_bytes(const void* x, const void* y) { return strcmp(*(const char* const*)x, *(const char* const*)y); }
static void note(Arena* a, Cls* r, const char* s) { push(a, &r->notes, (void*)s); }

static int has_mask(Arena* a, const char* n) { return strstr(low(a, n), "mask") != NULL; }

/* the mask sampler when the 2D textures are exactly one base binding and one "mask" binding, else NULL */
static const char* mask_of(Arena* a, const Info* info, const List* tex2d) {
    const char *first[2] = { 0 }, *best = NULL;
    int best_set = 0;
    for (size_t i = 0; i < tex2d->n; i++) {
        const char* k = (const char*)tex2d->v[i];
        int m = has_mask(a, k);
        if (!first[m]) first[m] = k;
        else if (strcmp(k, first[m]) && !same_tex(a, k, first[m])) return NULL;
        if (!m) continue;
        int other = find_param(info->p, info->np, k)->set != 3;
        if (!best || other < best_set || (other == best_set && strcmp(k, best) < 0)) { best = k; best_set = other; }
    }
    return first[0] ? best : NULL;
}

/* FW: FW-NP-FXLIB-PARTICLE3D (fxlib.py _particle3d): exactly the parameters of the XNA "Particles 3D" sample plus one 2D texture, else 0 */
enum { P3D_NO, P3D_POINT, P3D_QUAD };
static int particle3d(const Info* info) {
    static const struct { const char* name; unsigned rows, cols; } want[] = {
        { "ViewportHeight", 1, 1 }, { "ViewportScale", 1, 2 }, { "View", 4, 4 }, { "Projection", 4, 4 }, { "CurrentTime", 1, 1 },
        { "Duration", 1, 1 }, { "DurationRandomness", 1, 1 }, { "Gravity", 1, 3 }, { "EndVelocity", 1, 1 }, { "MinColor", 1, 4 },
        { "MaxColor", 1, 4 }, { "RotateSpeed", 1, 2 }, { "StartSize", 1, 2 }, { "EndSize", 1, 2 } };
    const size_t n = sizeof want / sizeof *want;
    int form = P3D_NO, tex = 0;
    if (info->np != n) return P3D_NO; /* one viewport parameter of the two, one texture; names are unique */
    for (size_t i = 0; i < info->np; i++) {
        const Param* p = info->p[i];
        size_t k = 0;
        while (k < n && strcmp(want[k].name, p->name)) k++;
        if (is_tex(p)) {
            if (k < n || tex++ || !(p->type == 5 || p->type == 7 || p->type == 10 || p->type == 12)) return P3D_NO;
            continue;
        }
        if (k == n || p->set != 2 || p->type != 3 || p->elems != 1 || p->rows != want[k].rows || p->cols != want[k].cols) return P3D_NO;
        if (k < 2) {
            if (form) return P3D_NO;
            form = k ? P3D_QUAD : P3D_POINT;
        }
    }
    for (size_t i = 0; i < info->textures.n; i++)
        if (strcmp(((const Tex*)info->textures.v[i])->name, "Texture")) return P3D_NO;
    return tex ? form : P3D_NO;
}

static void classify(Arena* a, const Info* info, const char* name, int mask, Cls* r) {
    Param** P = info->p;
    size_t np = info->np;
    memset(r, 0, sizeof *r);
    r->family = F_UNKNOWN;
    r->status = S_STUB;
    if (!np && !info->stages) {
        r->family = F_NO_CTAB;
        r->status = S_NONE;
        note(a, r, "no constant table found (format not parsed)");
        return;
    }
    const char* lname = lower(a, name);
    List tex = { 0 }, used = { 0 }; /* Param*, const char* */
    int cube = 0, nmats = 0;
    const char *roles[M_COUNT] = { 0 }, *only_mat = NULL;
    for (size_t i = 0; i < np; i++) {
        if (is_tex(P[i])) { push(a, &tex, P[i]); cube |= is_cube(P[i]); }
        if (is_mat(P[i])) {
            int ro = mat_role(a, P[i]->name);
            nmats++;
            only_mat = P[i]->name;
            if (ro != M_NONE && !roles[ro]) roles[ro] = P[i]->name;
        }
    }
#define HAS(k) (named(a, info, k) != NULL)
    int fam = -1;
    if (HAS("sampleoffsets") && HAS("sampleweights")) fam = F_POST_BLUR;
    else if (HAS("bloomthreshold")) fam = F_POST_EXTRACT;
    else if (HAS("bloomintensity") && HAS("baseintensity")) fam = F_POST_COMBINE;
    else if ((r->p3d = particle3d(info)) != P3D_NO) {
        fam = F_PARTICLE3D;
        if (r->p3d == P3D_POINT) note(a, r, "XNA 3.1 point sprites: drawn only with the engine switch pointSprite31=1");
    }
    else if (HAS("currenttime") && (HAS("duration") || HAS("viewportscale"))) fam = F_PARTICLE;
    else {
        for (size_t i = 0; i < np; i++) {
            if (!(P[i]->set == 2 && (P[i]->elems > 8 || P[i]->regs > 16))) continue;
            const char* l = low(a, P[i]->name);
            if (strstr(l, "bone") || strstr(l, "matrixarray") || strstr(l, "palette")) fam = F_SKINNED;
        }
        if (fam < 0 && (cube || strstr(lname, "sky"))) fam = F_SKY_ENV;
    }
#define CLIP(m) (r->clip[r->nclip++] = roles[m])
    if (roles[M_WVP]) CLIP(M_WVP);
    else if (roles[M_WORLD] && roles[M_VIEWPROJ]) { CLIP(M_WORLD); CLIP(M_VIEWPROJ); }
    else if (roles[M_WORLD] && roles[M_VIEW] && roles[M_PROJ]) { CLIP(M_WORLD); CLIP(M_VIEW); CLIP(M_PROJ); }
    else if (roles[M_WORLDVIEW] && roles[M_PROJ]) { CLIP(M_WORLDVIEW); CLIP(M_PROJ); }
    else if (roles[M_VIEW] && roles[M_PROJ]) { CLIP(M_VIEW); CLIP(M_PROJ); }
    else if (roles[M_VIEWPROJ]) CLIP(M_VIEWPROJ);
    else if (nmats == 1 && fam < 0) {
        roles[M_WVP] = only_mat;
        CLIP(M_WVP);
        Str s = { a, NULL, 0, 0 };
        addf(&s, "single matrix %s taken as world-view-projection", only_mat);
        note(a, r, str(&s));
    }
#undef CLIP
    r->world = roles[M_WORLD];
    if (fam < 0) {
        if (!r->nclip) fam = tex.n && !(info->stages & 2) ? F_POST_COPY : F_UNKNOWN;
        else {
            for (size_t i = 0; i < np && !r->light_dir; i++)
                if (search("(light\\d*dir|lightdirection|dirlight\\d*direction|lightdir|sundir|lightvector)", low(a, P[i]->name)))
                    r->light_dir = P[i]->name;
            fam = r->light_dir ? F_TEX_LIT : tex.n ? F_TEX_UNLIT : F_VC_FLAT;
        }
    }
    r->family = fam;
    int overlay = search("vignette|fade|overlay|flash", lname);
    for (size_t i = 0; i < np; i++) overlay |= search("vignette|overlay", low(a, P[i]->name));
    for (int i = 0; i < r->nclip; i++) mark(a, &used, r->clip[i]);
    mark(a, &used, r->world);
    mark(a, &used, r->light_dir);
    /* shared bindings */
    List tex2d = { 0 }; /* const char* */
    for (size_t i = 0; i < tex.n; i++)
        if (!is_cube((Param*)tex.v[i])) push(a, &tex2d, (void*)((Param*)tex.v[i])->name);
    if (tex2d.n) {
        const char* main_tex = NULL;
        int best = 4;
        if (mask && fam == F_TEX_UNLIT) r->mask = mask_of(a, info, &tex2d);
        for (size_t i = 0; i < tex2d.n; i++) {
            const char* k = (const char*)tex2d.v[i];
            if (r->mask && has_mask(a, k)) continue;
            /* a shadow map is never the picture: it ranks after every other sampler */
            int pri = (search("shadow", low(a, k)) ? 2 : 0) + (search("(base|diffuse|^tex(ture)?0?$|^texture$|sampler0?$|color)", low(a, k)) ? 0 : 1);
            if (pri < best || (pri == best && strcmp(k, main_tex) < 0)) { best = pri; main_tex = k; }
        }
        r->texture = main_tex;
        mark(a, &used, main_tex);
        if (r->mask) {
            for (size_t i = 0; i < tex2d.n; i++)
                if (has_mask(a, (const char*)tex2d.v[i])) mark(a, &used, (const char*)tex2d.v[i]);
            Str s = { a, NULL, 0, 0 };
            addf(&s, "mask effect assumed: texture * %s * colour at the mesh uv; other uv maths or an inverted mask need a hand port", r->mask);
            note(a, r, str(&s));
        }
        Str others = { a, NULL, 0, 0 };
        for (size_t i = 0; i < tex2d.n; i++) {
            const char* k = (const char*)tex2d.v[i];
            if (strcmp(k, main_tex) && !same_tex(a, k, main_tex) && !(r->mask && has_mask(a, k))) {
                if (others.n) add(&others, ", ");
                add(&others, k);
                push(a, &r->ignored, (void*)k);
            }
        }
        if (others.n) {
            Str s = { a, NULL, 0, 0 };
            addf(&s, "extra textures %s ignored (engine binds one unit per effect without hook H2)", str(&others));
            note(a, r, str(&s));
        }
        for (size_t i = 0; i < tex2d.n; i++)
            if (same_tex(a, (const char*)tex2d.v[i], main_tex)) mark(a, &used, (const char*)tex2d.v[i]);
    }
    for (size_t i = 0; i < np; i++) {
        const Param* p = P[i];
        const char *k = p->name, *l = low(a, k), **role = NULL;
        if (!r->diffuse && search("^(diffuse|diffusecolor|materialdiffuse|materialcolor|color|tint|tintcolor|colour|modulate|hcolor)$", l)
            && p->set == 2 && p->type == 3 && p->elems == 1 && p->rows == 1) role = &r->diffuse;
        else if (!r->alpha_ref && search("^(alphatest|alpharef|alphatestthreshold|alphathreshold|alphacutoff|cutoff)$", l)
                 && p->cols == 1 && p->rows == 1) role = &r->alpha_ref;
        else if (!r->alpha && !strcmp(l, "alpha") && p->cols == 1 && p->rows == 1) role = &r->alpha;
        else if (!r->uv_offset && search("^(offsetuv|uvoffset|texoffset|textureoffset|offset|uvscroll|scroll)$", l)
                 && p->cols == 2 && p->rows == 1) role = &r->uv_offset;
        else if (fam == F_TEX_LIT && !r->ambient && search("(ambient)", l) && p->rows == 1 && p->cols >= 3) role = &r->ambient;
        else if (fam == F_TEX_LIT && !r->light_color
                 && search("^(light\\d*(diffuse)?colou?r|lightdiffuse\\d*|dirlight\\d*diffusecolor|light\\d*diffuse|suncolor)$", l)
                 && p->rows == 1 && p->cols >= 3) role = &r->light_color;
        if (role) { *role = k; mark(a, &used, k); }
    }
    if (fam == F_PARTICLE3D)
        for (size_t i = 0; i < np; i++) mark(a, &used, P[i]->name);
    if (fam == F_POST_BLUR) {
        const char *son = named(a, info, "sampleoffsets"), *swn = named(a, info, "sampleweights");
        mark(a, &used, son);
        mark(a, &used, swn);
        const Param *so = find_param(P, np, son), *sw = find_param(P, np, swn);
        if (so->set == 2 && so->rows == 1 && so->cols == 4 && so->elems > 1 && sw->set == 2 && sw->rows == 1 && sw->cols == 4
            && sw->elems > 1 && r->nclip) {
            r->blur_off = son;
            r->blur_wt = swn;
            r->blur_n = so->elems < sw->elems ? so->elems : sw->elems;
            for (int i = 0; i < r->nclip; i++) mark(a, &used, r->clip[i]);
            note(a, r, "float4 taps: sum of texture(uv + offset.xy) * weight (all four channels, order assumed)");
            const char *ap = named(a, info, "aperture"), *bd = named(a, info, "basedistance");
            if (ap && bd) {
                const char* first = NULL;
                int depth = 0;
                for (size_t i = 0; i < tex2d.n; i++) {
                    const char* s = stripped(a, low(a, (const char*)tex2d.v[i]), 1);
                    if (!first) first = s;
                    else if (strcmp(first, s)) depth = 1;
                }
                const Param *pb = find_param(P, np, bd), *pa = find_param(P, np, ap);
                if (depth) {
                    r->dof_sharp = 1;
                    note(a, r, "depth of field mixes by a depth texture that is not bound: drawn sharp");
                } else if (strstr(lname, "fakedof") && pb->set == 2 && pb->rows == 1 && pb->cols == 4 && pb->elems == 1
                           && pa->set == 2 && pa->rows == 1 && pa->cols == 4 && pa->elems == 1) {
                    r->fakedof_base = bd;
                    r->fakedof_ap = ap;
                    mark(a, &used, bd);
                    mark(a, &used, ap);
                    note(a, r, "screen-position depth of field, as the original shader: taps scaled by dot(max(|uv - 0.5| - BaseDistance, 0), Aperture)");
                }
            }
        } else if (so->cols != 2 || sw->cols != 1) {
            note(a, r, "WARNING: this post_blur program gets no weights/offsets (the engine repacks only float2/float arrays); hand-port it");
        }
    }
    if (fam == F_POST_EXTRACT) {
        r->threshold = named(a, info, "bloomthreshold");
        mark(a, &used, r->threshold);
    }
    if (fam == F_POST_COMBINE) {
        static const char* const keys[4] = { "bloomintensity", "baseintensity", "bloomsaturation", "basesaturation" };
        for (int i = 0; i < 4; i++) {
            r->bloom[i] = named(a, info, keys[i]);
            mark(a, &used, r->bloom[i]);
        }
        if (tex2d.n >= 2) {
            size_t n = 0;
            for (size_t i = 0; i < tex2d.n; i++) mark(a, &used, (const char*)tex2d.v[i]);
            for (size_t i = 0; i < r->ignored.n; i++)
                if (!in_list(&tex2d, (const char*)r->ignored.v[i])) r->ignored.v[n++] = r->ignored.v[i];
            r->ignored.n = n;
            n = 0;
            for (size_t i = 0; i < r->notes.n; i++)
                if (strncmp((const char*)r->notes.v[i], "extra textures", 14)) r->notes.v[n++] = r->notes.v[i];
            r->notes.n = n;
        }
    }
    if ((fam == F_VC_FLAT || fam == F_TEX_UNLIT || fam == F_TEX_LIT) && HAS("vertexcount")) {
        for (size_t i = 0; i < np && !r->vfetch; i++) {
            const Param* p = P[i];
            if ((!strcmp(p->name, "Matrices") || !strcmp(p->name, "InstanceTransforms")) && p->set == 2 && p->rows == 4
                && p->cols == 4 && p->elems > 1) r->vfetch = p->name;
        }
        if (r->vfetch) {
            mark(a, &used, r->vfetch);
            mark(a, &used, named(a, info, "vertexcount"));
            Str s = { a, NULL, 0, 0 };
            addf(&s, "vfetch instancing: position * %s[instance] * the clip matrices (order assumed)", r->vfetch);
            note(a, r, str(&s));
        }
    }
#undef HAS
    /* status */
    for (size_t i = 0; i < np; i++)
        if (!in_list(&used, P[i]->name) && P[i]->set != 0) push(a, &r->ignored, (void*)P[i]->name);
    if (r->ignored.n) {
        size_t n = 1;
        qsort(r->ignored.v, r->ignored.n, sizeof *r->ignored.v, by_bytes);
        for (size_t i = 1; i < r->ignored.n; i++)
            if (strcmp((const char*)r->ignored.v[i], (const char*)r->ignored.v[n - 1])) r->ignored.v[n++] = r->ignored.v[i];
        r->ignored.n = n;
    }
    if (!COVERED(fam)) r->status = r->nclip || r->texture ? S_STUB : S_NONE;
    else if (fam == F_POST_COPY) {
        r->status = S_FULL;
        for (size_t i = 0; i < np; i++)
            if (!in_list(&used, P[i]->name) && P[i]->set != 0) r->status = S_APPROX;
    } else if (fam == F_POST_COMBINE && tex2d.n < 2) {
        r->status = S_APPROX;
        note(a, r, "combine without a second texture parameter");
    } else {
        int serious = 0, specular = 0;
        for (size_t i = 0; i < r->ignored.n; i++)
            serious |= !search("^(time|totaltime|gametime|elapsedtime|eyeposition|camerapos(ition)?|viewinverse|worldinversetranspose|worldit|fog\\w*)$",
                               low(a, (const char*)r->ignored.v[i]));
        r->status = serious || r->mask ? S_APPROX : S_FULL;
        if (fam == F_TEX_LIT) {
            for (size_t i = 0; i < np; i++) specular |= strstr(low(a, P[i]->name), "specular") != NULL;
            if (serious || specular) r->status = S_APPROX;
            note(a, r, "one directional light per vertex; specular/point/extra lights not modelled");
        }
        if (overlay && serious && fam == F_VC_FLAT && !r->alpha) {
            r->transparent = 1;
            note(a, r, "unknown full-screen overlay: drawn fully transparent; hand-port its look");
        }
    }
}

/* ---------------------------------------------------------------- Cg generation */
enum { LIB_MESH_V, LIB_MESH_F, LIB_POST_F, LIB_BLUR_V, LIB_P3D_V, LIB_COUNT };
static const char* const LIB_NAME[] = { "mesh_v.cg", "mesh_f.cg", "post_f.cg", "post_blur_v.cg", "particle3d_v.cg" };
typedef struct {
    Arena a;
    const XvcFxlib* fx;
    const char* lib[LIB_COUNT];
    char* err;
    size_t errn;
} Gen;

static void fail(Gen* g, const char* what, const char* path) {
    if (g->errn && !*g->err) snprintf(g->err, g->errn, "fxlib: %s %s (errno %d)", what, path, errno);
}

/* text mode as Python reads it: CR LF and CR become LF */
static const char* library(Gen* g, int which) {
    if (g->lib[which]) return g->lib[which];
    char path[PATHN];
    snprintf(path, sizeof path, "%s/%s", g->fx->lib_dir ? g->fx->lib_dir : ".", LIB_NAME[which]);
    FILE* f = fopen(path, "rb");
    if (!f) { fail(g, "cannot read", path); return ""; }
    Str s = { &g->a, NULL, 0, 0 };
    int c, last = 0;
    while ((c = getc(f)) != EOF) {
        char ch = c == '\r' ? '\n' : (char)c;
        if (!(c == '\n' && last == '\r')) add_mem(&s, &ch, 1);
        last = c;
    }
    if (ferror(f)) fail(g, "cannot read", path);
    fclose(f);
    return g->lib[which] = str(&s);
}

/* " uniform floatC name[N]," with a leading space when the list is not empty; textures declare nothing here */
static void decl(Str* s, const Param* p) {
    if (!p || is_tex(p)) return;
    if (s->n) add(s, " ");
    add(s, "uniform float");
    if (p->cols != 1) addf(s, "%u", p->cols);
    addf(s, " %s", p->name);
    if (p->rows > 1) addf(s, "[%u]", p->rows * p->elems);
    else if (p->elems > 1) addf(s, "[%u]", p->elems);
    add(s, ",");
}
static void item(Str* s, const char* sep, const char* t) {
    if (s->n) add(s, sep);
    add(s, t);
}

static void as3(Str* s, const Param* p) {
    if (p->cols == 1) addf(s, "float3(%s, %s, %s)", p->name, p->name, p->name);
    else if (p->cols == 3) add(s, p->name);
    else addf(s, "(%s).xyz", p->name);
}

static int unit_one(const char* tex) { return tex && (!strcmp(tex, "BaseSampler") || !strcmp(tex, "BaseTexture")); }
static const char* sampler_name(const char* tex) { return unit_one(tex) ? "BaseSampler" : "TextureSampler"; }

/* world = a tex_lit world matrix outside the clip chain, declared on the clip line */
static void clip_macros(Str* d, const Cls* c, const char* world) {
    add(d, "#define FX_CLIP_DECL ");
    for (int i = 0; i < c->nclip; i++) addf(d, "%suniform float4 %s[4],", i ? " " : "", c->clip[i]);
    if (world) addf(d, " uniform float4 %s[4],", world);
    Str e = { d->a, NULL, 0, 0 };
    add(&e, "p");
    int fixed = 0;
    for (int i = 0; i < c->nclip; i++) {
        Str n = { d->a, NULL, 0, 0 };
        addf(&n, "fx_xf(%s, %s)", str(&e), c->clip[i]);
        e = n;
        fixed |= !strcmp(c->clip[i], "Projection") || !strcmp(c->clip[i], "MatrixTransform")
                 || !strcmp(c->clip[i], "MatrixTransformNoHalfPixel");
    }
    addf(d, "\n#define FX_CLIP_POS(p) %s\n", str(&e));
    if (!fixed) add(d, "#define FX_CLIPFIX\n");
}

static void common_notes(Str* d, const Cls* c) {
    if (c->ignored.n) {
        add(d, "// parameters with no replacement: ");
        for (size_t i = 0; i < c->ignored.n; i++) addf(d, "%s%s", i ? ", " : "", (const char*)c->ignored.v[i]);
        add(d, "\n");
    }
    for (size_t i = 0; i < c->notes.n; i++) addf(d, "// note: %s\n", (const char*)c->notes.v[i]);
}

typedef struct { const char *vs, *fs; } Shaders; /* vs NULL = the engine's sprite_v.cg */

static Shaders gen_mesh(Gen* g, const char* name, const Info* info, const Cls* c, int vertex_color) {
    Arena* a = &g->a;
    Str d = { a, NULL, 0, 0 }, vs = d, color = d, fs = d;
#define P_(n) find_param(info->p, info->np, n)
    addf(&d, "// FW: generated by tools/xna_convert/fxlib.py for effect \"%s\": family %s (%s). Macros below + fxlib/mesh_*.cg.\n",
         name, FAMILY[c->family], STATUS[c->status]);
    common_notes(&d, c);
    if (c->transparent) add(&d, "#define FX_TRANSPARENT   // FW: FW-AFO-VIGNETTE\n");
    if (c->vfetch) add(&d, "#define FX_VFETCH   // FW: FW-AFO-VFETCHINST\n");
    const char* world = c->family == F_TEX_LIT ? c->world : NULL;
    int outside = world != NULL;
    for (int i = 0; i < c->nclip && world; i++)
        if (!strcmp(world, c->clip[i])) outside = 0;
    clip_macros(&d, c, outside ? world : NULL);
    if (c->diffuse) {
        const Param* p = P_(c->diffuse);
        decl(&vs, p);
        Str e = { a, NULL, 0, 0 };
        if (p->cols == 1) addf(&e, "float4(%s, %s, %s, 1.0)", p->name, p->name, p->name);
        else if (p->cols == 2) addf(&e, "float4(%s, 0.0, 1.0)", p->name);
        else if (p->cols == 3) addf(&e, "float4(%s, 1.0)", p->name);
        else add(&e, p->name);
        item(&color, " * ", str(&e));
    }
    if (c->alpha) {
        decl(&vs, P_(c->alpha));
        Str e = { a, NULL, 0, 0 };
        addf(&e, "float4(1.0, 1.0, 1.0, %s)", c->alpha);
        item(&color, " * ", str(&e));
    }
    if (vertex_color) {
        add(&d, "#define FX_IN_COLOR\n");
        item(&color, " * ", "aColor");
    }
    if (color.n) addf(&d, "#define FX_VS_COLOR (%s)\n", str(&color));
    if (c->texture || c->uv_offset) add(&d, "#define FX_IN_TEX\n");
    if (c->uv_offset) {
        decl(&vs, P_(c->uv_offset));
        addf(&d, "#define FX_VS_UV(uv) ((uv) + %s)\n", c->uv_offset);
    }
    if (c->family == F_TEX_LIT) {
        const Param* ld = P_(c->light_dir);
        decl(&vs, ld);
        Str lc = { a, NULL, 0, 0 }, am = lc, nrm = lc, dir = lc;
        if (c->light_color) as3(&lc, P_(c->light_color));
        else add(&lc, "float3(1.0, 1.0, 1.0)");
        if (c->ambient) as3(&am, P_(c->ambient));
        else add(&am, "float3(0.0, 0.0, 0.0)");
        if (c->light_color) decl(&vs, P_(c->light_color));
        if (c->ambient) decl(&vs, P_(c->ambient));
        if (c->world) addf(&nrm, "normalize(fx_xf3(n, %s))", c->world);
        else add(&nrm, "normalize(n)");
        as3(&dir, ld);
        add(&d, "#define FX_IN_NORMAL\n");
        addf(&d, "#define FX_LIGHT(n) (%s + %s * max(dot(%s, -normalize(%s)), 0.0))\n", str(&am), str(&lc), str(&nrm), str(&dir));
    }
    if (vs.n) addf(&d, "#define FX_VS_DECL %s\n", str(&vs));
    if (c->texture) {
        const char* s = sampler_name(c->texture);
        addf(&fs, "uniform sampler2D %s,", s);
        if (c->mask) {
            addf(&fs, " uniform sampler2D %s,", c->mask);
            addf(&d, "#define FX_TEX(uv) (tex2D(%s, uv) * tex2D(%s, uv))\n", s, c->mask);
        } else addf(&d, "#define FX_TEX(uv) tex2D(%s, uv)\n", s);
    }
    if (c->alpha_ref) {
        decl(&fs, P_(c->alpha_ref));
        addf(&d, "#define FX_ALPHA_REF %s\n", c->alpha_ref);
    }
    if (fs.n) addf(&d, "#define FX_FS_DECL %s\n", str(&fs));
    Str v = { a, NULL, 0, 0 }, f = v;
    add(&v, str(&d));
    add(&v, library(g, LIB_MESH_V));
    add(&f, str(&d));
    add(&f, library(g, LIB_MESH_F));
    Shaders out = { str(&v), str(&f) };
    return out;
}

static Shaders gen_post(Gen* g, const char* name, const Info* info, const Cls* c) {
    Arena* a = &g->a;
    Str head = { a, NULL, 0, 0 }, d = head, fs = head;
    int blur_vs = 0;
    addf(&head, "// FW: generated by tools/xna_convert/fxlib.py for effect \"%s\": family %s (%s). Macros below + fxlib/post_f.cg; vertex = %s.\n",
         name, FAMILY[c->family], STATUS[c->status],
         c->family == F_POST_BLUR && c->blur_off ? "fxlib/mesh_v.cg (game matrix)" : "engine sprite_v.cg");
    common_notes(&d, c);
    add(&fs, "uniform sampler2D TextureSampler,");
    add(&d, "#define FX_SRC TextureSampler\n");
    if (c->family == F_POST_EXTRACT) {
        add(&d, "#define FX_POST_EXTRACT\n");
        decl(&fs, P_(c->threshold));
        addf(&d, "#define FX_THRESHOLD %s\n", c->threshold);
    } else if (c->family == F_POST_BLUR && c->blur_off) {
        addf(&d, "#define FX_POST_BLUR4 %u   // FW: FW-AFO-DOFBLUR\n", c->blur_n);
        addf(&d, "#define FX_OFFSETS %s\n", c->blur_off);
        addf(&d, "#define FX_WEIGHTS %s\n", c->blur_wt);
        decl(&fs, P_(c->blur_off));
        decl(&fs, P_(c->blur_wt));
        if (c->dof_sharp) add(&d, "#define FX_DOF_SHARP\n");
        else if (c->fakedof_base) {
            addf(&d, "#define FX_FAKEDOF_BASE %s\n", c->fakedof_base);
            addf(&d, "#define FX_FAKEDOF_APERTURE %s\n", c->fakedof_ap);
            decl(&fs, P_(c->fakedof_base));
            decl(&fs, P_(c->fakedof_ap));
        }
    } else if (c->family == F_POST_BLUR) {
        add(&d, "#define FX_POST_BLUR\n");
        if (g->fx->blur_vs) { add(&d, "#define FX_POST_BLUR_VS\n"); blur_vs = 1; }
        item(&fs, " ", "uniform float4 SampleOffsets2[8], uniform float4 SampleWeights4[4],");
    } else if (c->family == F_POST_COMBINE) {
        static const char* const mac[4] = { "FX_BLOOM_INTENSITY", "FX_BASE_INTENSITY", "FX_BLOOM_SATURATION", "FX_BASE_SATURATION" };
        static const char* const dflt[4] = { "1.25", "1.0", "1.0", "1.0" };
        add(&d, "#define FX_POST_COMBINE\n");
        item(&fs, " ", "uniform sampler2D BaseSampler,");
        add(&d, "#define FX_BASE BaseSampler\n");
        int base = 0;
        for (size_t i = 0; i < info->np; i++)
            if (is_tex(info->p[i]) && !is_cube(info->p[i]) && unit_one(info->p[i]->name)) base = 1;
        if (!base) add(&d, "// note: no BaseTexture/BaseSampler parameter: the engine will not bind unit 1 without hook H2\n");
        for (int i = 0; i < 4; i++) {
            if (c->bloom[i]) {
                decl(&fs, P_(c->bloom[i]));
                addf(&d, "#define %s %s\n", mac[i], c->bloom[i]);
            } else addf(&d, "#define %s %s\n", mac[i], dflt[i]);
        }
    } else add(&d, "#define FX_POST_COPY\n");
    addf(&d, "#define FX_FS_DECL %s\n", str(&fs));
    Shaders out = { NULL, NULL };
    if (blur_vs) out.vs = library(g, LIB_BLUR_V);
    if (c->blur_off) {
        Str v = { a, NULL, 0, 0 };
        add(&v, str(&head));
        add(&v, "#define FX_IN_TEX\n");
        clip_macros(&v, c, NULL);
        add(&v, library(g, LIB_MESH_V));
        out.vs = str(&v);
    }
    Str f = { a, NULL, 0, 0 };
    add(&f, str(&head));
    add(&f, str(&d));
    add(&f, library(g, LIB_POST_F));
    out.fs = str(&f);
    return out;
}
#undef P_

/* FW: FW-NP-FXLIB-PARTICLE3D (fxlib.py gen_particle): rotate 0 = the 3.1 technique NonRotatingParticles */
static Shaders gen_particle(Gen* g, const char* name, const Cls* c, int rotate) {
    Str v = { &g->a, NULL, 0, 0 }, f = v;
    int point = c->p3d == P3D_POINT;
    const char* s = sampler_name(c->texture);
    addf(&v, "// FW: generated by tools/xna_convert/fxlib.py for effect \"%s\": family particle3d (%s), %s. Macros below + fxlib/particle3d_v.cg or mesh_f.cg.\n",
         name, STATUS[c->status], point ? "XNA 3.1 point sprites" : "XNA 4.0 quads");
    for (size_t i = 0; i < c->notes.n; i++) addf(&v, "// note: %s\n", (const char*)c->notes.v[i]);
    add(&f, str(&v));
    if (point) add(&v, "#define FX_P3D_POINT\n");
    if (point && rotate) add(&v, "#define FX_P3D_ROTATE\n");
    add(&v, library(g, LIB_P3D_V));
    addf(&f, "#define FX_TEX(uv) tex2D(%s, uv)\n#define FX_FS_DECL uniform sampler2D %s,\n", s, s);
    add(&f, library(g, LIB_MESH_F));
    Shaders out = { str(&v), str(&f) };
    return out;
}

static Shaders gen_stub(Gen* g, const char* name, const Info* info, const Cls* c) {
    Arena* a = &g->a;
    Cls c2 = *c;
    Str h = { a, NULL, 0, 0 };
    addf(&h, "// STUB for effect \"%s\" (census family %s): no shared replacement. Draws %s so the scene shows; hand-port its look here.\n",
         name, FAMILY[c->family], c->texture ? "texture * colour" : "flat colour");
    add(&h, "// parameters (name: register set, rows x cols [elements], stages):\n");
    Param** sorted = (Param**)take(a, (info->np + 1) * sizeof *sorted);
    if (sorted) {
        for (size_t i = 0; i < info->np; i++) {
            size_t j = i;
            for (; j && strcmp(sorted[j - 1]->name, info->p[i]->name) > 0; j--) sorted[j] = sorted[j - 1];
            sorted[j] = info->p[i];
        }
        static const char* const sets[] = { "bool", "int4", "float4", "sampler" };
        static const char* const types[] = { "void", "bool", "int", "float", "string", "tex", "tex1d", "tex2d", "tex3d", "texcube",
                                             "sampler", "sampler1d", "sampler2d", "sampler3d", "samplercube" };
        for (size_t i = 0; i < info->np; i++) {
            const Param* p = sorted[i];
            addf(&h, "//   %s: ", p->name);
            if (p->set < 4) add(&h, sets[p->set]); else addf(&h, "%u", p->set);
            add(&h, " ");
            if (p->type < 15) add(&h, types[p->type]); else addf(&h, "%u", p->type);
            addf(&h, " %ux%u", p->rows, p->cols);
            if (p->elems > 1) addf(&h, "[%u]", p->elems);
            addf(&h, " %s\n", p->stages == 3 ? "ps/vs" : p->stages == 1 ? "ps" : "vs");
        }
    }
    Shaders s;
    if (c->nclip) {
        c2.family = c->texture ? F_TEX_UNLIT : F_VC_FLAT;
        c2.light_dir = NULL;
        s = gen_mesh(g, name, info, &c2, 0);
    } else {
        c2.family = F_POST_COPY;
        s = gen_post(g, name, info, &c2);
    }
    Str v = { a, NULL, 0, 0 }, f = v;
    if (s.vs) { add(&v, str(&h)); add(&v, s.vs); }
    add(&f, str(&h));
    add(&f, s.fs);
    Shaders out = { s.vs ? str(&v) : NULL, str(&f) };
    return out;
}

/* NULL, or the warning for a generic stand-in on a full-screen pass */
static const char* screen_warning(Arena* a, const char* rel, const char* name, const Info* info, const Cls* c) {
    int fam = c->family;
    int generic = fam == F_POST_COPY || fam == F_TEX_UNLIT || fam == F_VC_FLAT || c->status == S_STUB;
    int screen = fam == F_POST_COPY;
    for (int i = 0; i < c->nclip; i++) screen |= !strcmp(c->clip[i], "MatrixTransform");
    screen = screen || search("post|final|composite|screen|vignette|overlay|fade|flash|combine|bloom|blur|tone.?map|colou?r.?(correct|grad)|desat",
                              lower(a, name));
    if (!(generic && screen && (info->stages & 1))) return NULL;
    Str passes = { a, NULL, 0, 0 }, s = passes;
    for (size_t i = 0; i < info->passes.n; i++) {
        const char* p = (const char*)info->passes.v[i];
        if (p[strspn(p, "/")]) item(&passes, ", ", p);
    }
    addf(&s, "WARNING: %s (pass %s): full-screen/post effect drawn by a generic %s stand-in; its pixel shader maths is not reproduced "
             "(may tint or cover the whole screen). Disassemble it (tools/xenos) or add an fx_override.",
         rel, passes.n ? str(&passes) : "unnamed", FAMILY[fam]);
    return str(&s);
}

/* ---- texture units */
typedef struct { const char* name; int unit; } Unit;
static const char* sem_of(const Info* info, const char* name) {
    for (size_t i = info->textures.n; i--;) {
        const Tex* t = (const Tex*)info->textures.v[i];
        if (!strcmp(t->name, name)) return t->sem;
    }
    return "";
}
static const char* link_of(const Info* info, const char* sampler) {
    for (size_t i = info->links.n; i--;) {
        const Link* l = (const Link*)info->links.v[i];
        if (!strcmp(l->sampler, sampler)) return l->tex;
    }
    return NULL;
}
static int by_name(const void* x, const void* y) { return strcmp(((const Unit*)x)->name, ((const Unit*)y)->name); }

static const char* tex_units(Arena* a, const Info* info, const Cls* c) {
    /* sampler entries (hook H2): 'param=unit;...', -1 = not read; none = the engine's default binding */
    Unit* u = (Unit*)take(a, (info->np + 2) * sizeof *u);
    if (!u) return "";
    size_t nu = 0, ntex = 0, ntwo = 0, nbase = 0;
    int post = c->family == F_POST_COPY || c->family == F_POST_EXTRACT || c->family == F_POST_BLUR || c->family == F_POST_COMBINE;
    for (size_t i = 0; i < info->np; i++) {
        const Param* p = info->p[i];
        if (!is_tex(p)) continue;
        u[ntex++].name = p->name;
        if (!is_cube(p)) { ntwo++; nbase += unit_one(p->name); }
    }
    Str samplers = { a, NULL, 0, 0 };
    if (!(post && (c->family != F_POST_COMBINE || !nbase || ntwo < 2))) {
        qsort(u, ntex, sizeof *u, by_name);
        for (nu = 0; nu < ntex; nu++) {
            const char* k = u[nu].name;
            int unit = -1;
            if (c->family == F_POST_COMBINE) {
                if (!is_cube(find_param(info->p, info->np, k))) unit = unit_one(k) ? 1 : 0;
            } else if (c->texture && (!strcmp(k, c->texture) || same_tex(a, k, c->texture))) unit = unit_one(c->texture) ? 1 : 0;
            else if (c->mask && (!strcmp(k, c->mask) || same_tex(a, k, c->mask))) unit = 2;
            u[nu].unit = unit;
            Str e = { a, NULL, 0, 0 };
            addf(&e, "%s=%d", k, unit);
            item(&samplers, ";", str(&e));
        }
    }
    /* then the texture parameters that feed them */
    size_t nn = 0;
    Unit* out = (Unit*)take(a, (info->textures.n + 1) * sizeof *out);
    if (!out) return "";
    for (size_t i = 0; i < info->textures.n; i++) {
        const Tex* t = (const Tex*)info->textures.v[i];
        if (!find_param(info->p, info->np, t->name)) { out[nn].name = t->name; out[nn++].unit = -1; }
    }
    if (!nn) return str(&samplers);
    if (!samplers.n) {
        nu = 0;
        if (c->texture) {
            u[0].name = c->texture;
            u[0].unit = c->family == F_POST_COMBINE && unit_one(c->texture) ? 1 : 0;
            nu = 1;
        }
    }
    for (int want = 0; want <= 2; want++) { /* by unit, keeping order within one */
        for (size_t s = 0; s < nu; s++) {
            if (u[s].unit != want) continue;
            const char* t = link_of(info, u[s].name);
            size_t at = nn;
            for (size_t i = 0; t && i < nn; i++)
                if (!strcmp(out[i].name, t)) { at = i; break; }
            if (at == nn) {
                int best = 0;
                for (size_t i = 0; i < nn; i++) {
                    const char* n = out[i].name;
                    int linked = 0;
                    for (size_t j = 0; j < info->links.n; j++) linked |= !strcmp(((const Link*)info->links.v[j])->tex, n);
                    if (linked || out[i].unit >= 0) continue;
                    const char* sem = lower(a, sem_of(info, n));
                    int score = 8 + (same_tex(a, n, u[s].name) ? 0 : 4) + (!strcmp(sem, "texture") || !strcmp(sem, "texture0") ? 0 : 2)
                                + (search("base|diffuse", low(a, n)) ? 0 : 1);
                    if (!best || score < best || (score == best && strcmp(n, out[at].name) < 0)) { best = score; at = i; }
                }
                if (at == nn) continue;
            }
            const char* chosen = out[at].name;
            for (size_t i = 0; i < nn; i++)
                if (!strcmp(out[i].name, chosen) && out[i].unit < want) out[i].unit = want;
        }
    }
    Str s = { a, NULL, 0, 0 };
    add(&s, str(&samplers));
    for (size_t i = 0; i < nn; i++) addf(&s, "%s%s=%d", s.n ? ";" : "", out[i].name, out[i].unit);
    return str(&s);
}

/* ---------------------------------------------------------------- input: the source's Effect XNBs */
typedef struct {
    const char *rel, *name;
    const uint8_t* blob;
    uint32_t size;
} Effect;

static int xenv(const char* n);

static int reader_is(const char* r, const char* want) { /* effect_dump: the type part's last name */
    size_t n = strcspn(r, ",["), wl = strlen(want);
    const char* b = r;
    for (size_t i = 0; i < n; i++)
        if (r[i] == '.' || r[i] == '+') b = r + i + 1;
    size_t bl = (size_t)(r + n - b);
    while (bl && b[bl - 1] == ' ') bl--;
    return bl == wl && !strncmp(b, want, wl);
}

/* NTFS directory order: names compared upper-cased, a folder's files where the folder sorts */
static int by_path(const void* x, const void* y) {
    const unsigned char *a = (const unsigned char*)(*(const Effect* const*)x)->rel, *b = (const unsigned char*)(*(const Effect* const*)y)->rel;
    for (;; a++, b++) {
        int p = *a == '/' ? 1 : toupper(*a), q = *b == '/' ? 1 : toupper(*b);
        if (p != q || !p) return p - q;
    }
}

static void fnv(uint64_t* h, const void* p, size_t n) {
    const unsigned char* s = (const unsigned char*)p;
    while (n--) { *h ^= *s++; *h *= 1099511628211ull; }
}

/* FW: FW-XVC-FXLIB-BYTES (XvcFxlib.bytes_effects): effects a game makes itself with new Effect(device, byte[]). The bytes are read
 * by the game's own content reader: int32 length, then a container starting bc f0 0b cf. The name is the one the engine gives such
 * an effect with the switch fxBytesReflect=1: fx_<FNV-1a 64 of the bytes>. Only an object that STARTS with the array is found. */
static void bytes_effect(Gen* g, XnbStream* s, const char* rel, List* out) {
    Arena* a = &g->a;
    uint32_t n = xnb_stream_u32(s);
    uint8_t magic[4];
    if (n < 16 || n >= (64u << 20) || xnb_stream_read(s, magic, 4) != 4 || memcmp(magic, "\xbc\xf0\x0b\xcf", 4)) return;
    uint8_t* b = (uint8_t*)take(a, n);
    Effect* e = (Effect*)take(a, sizeof *e);
    if (!b || !e) return; /* a->oom ends the run */
    memcpy(b, magic, 4);
    if (xnb_stream_read(s, b + 4, n - 4) != n - 4) return;
    uint64_t h = 14695981039346656037ull;
    fnv(&h, b, n);
    char name[24];
    snprintf(name, sizeof name, "fx_%016llx", (unsigned long long)h);
    e->rel = dup_n(a, rel, strlen(rel));
    e->name = dup_n(a, name, strlen(name));
    e->blob = b;
    e->size = n;
    if (e->rel && e->name) push(a, out, e);
}

typedef struct { const uint8_t* p; size_t left; } MemXnb;
static size_t mem_read(void* ud, void* dst, size_t n) {
    MemXnb* m = (MemXnb*)ud;
    if (n > m->left) n = m->left;
    memcpy(dst, m->p, n);
    m->p += n;
    m->left -= n;
    return n;
}

/* XNB files stored whole inside an assembly (.resources entries). -1 = the file cannot be read. An assembly over 64 MB is left out. */
static int assembly_effects(Gen* g, XnbStream* s, const XvcSource* src, uint32_t i, const char* rel, List* out) {
    uint64_t size = xvc_source_entry(src, i)->size;
    if (size < 10 || size > (64u << 20)) return 0;
    char why[160] = "";
    XvcFile* f = xvc_file_open(src, i, why, sizeof why);
    if (!f) { fail(g, "cannot open", rel); return -1; }
    uint8_t* d = (uint8_t*)malloc((size_t)size);
    size_t got = 0;
    int ok = d && xvc_file_read_at(f, 0, d, (size_t)size, &got) == XVC_SRC_OK && got == (size_t)size;
    xvc_file_close(f);
    if (!d) { g->a.oom = 1; return -1; }
    if (!ok) { free(d); fail(g, "cannot read", rel); return -1; }
    for (size_t at = 0; at + 10 <= (size_t)size && !g->a.oom; at++) {
        const uint8_t* x = (const uint8_t*)memchr(d + at, 'X', (size_t)size - 9 - at);
        if (!x) break;
        at = (size_t)(x - d);
        if (x[1] != 'N' || x[2] != 'B' || (x[3] != 'w' && x[3] != 'x' && x[3] != 'm') || (x[4] != 4 && x[4] != 5)) continue;
        uint32_t len = (uint32_t)x[6] | (uint32_t)x[7] << 8 | (uint32_t)x[8] << 16 | (uint32_t)x[9] << 24;
        if (len < 10 || len > (size_t)size - at) continue;
        MemXnb m = { x, len };
        if (xnb_stream_open(s, mem_read, &m) != XNB_OK) continue;
        if (s->primary_id >= 1 && !reader_is(s->reader0, "EffectReader")) {
            char sub[PATHN];
            snprintf(sub, sizeof sub, "%.1100s#%lx", rel, (unsigned long)at);
            bytes_effect(g, s, sub, out);
        }
        xnb_stream_close(s);
    }
    free(d);
    return 0;
}

static int find_effects(Gen* g, const XvcSource* src, List* out) {
    Arena* a = &g->a;
    const int bytes = g->fx->bytes_effects || xenv("XNA_FXLIB_BYTES");
    XnbStream* s = (XnbStream*)malloc(sizeof *s);
    if (!s) return -1;
    int bad = 0;
    for (uint32_t i = 0; !bad && i < xvc_source_count(src); i++) {
        const char* rel = xvc_source_entry(src, i)->path;
        size_t len = strlen(rel);
        if (bytes && len > 4 && rel[len - 4] == '.') {
            char ext[4] = { (char)tolower((unsigned char)rel[len - 3]), (char)tolower((unsigned char)rel[len - 2]),
                            (char)tolower((unsigned char)rel[len - 1]), 0 };
            if (!strcmp(ext, "dll") || !strcmp(ext, "exe")) {
                if (assembly_effects(g, s, src, i, rel, out)) bad = 1;
                continue;
            }
        }
        if (len <= 4 || rel[len - 4] != '.' || tolower((unsigned char)rel[len - 3]) != 'x' || tolower((unsigned char)rel[len - 2]) != 'n'
            || tolower((unsigned char)rel[len - 1]) != 'b') continue;
        char why[160] = "";
        XvcFile* f = xvc_file_open(src, i, why, sizeof why);
        if (!f) { fail(g, "cannot open", rel); bad = 1; break; }
        if (xnb_stream_open(s, xvc_file_read, f) == XNB_OK) { /* an unreadable XNB is the job's to report */
            if (s->primary_id == 1 && reader_is(s->reader0, "EffectReader")) {
                uint32_t n = xnb_stream_u32(s);
                uint8_t* b = n > 0 && n < (64u << 20) ? (uint8_t*)take(a, n) : NULL;
                if (b && xnb_stream_read(s, b, n) == n) {
                    Effect* e = (Effect*)take(a, sizeof *e);
                    if (e) {
                        e->rel = dup_n(a, rel, len);
                        const char* base = strrchr(e->rel, '/');
                        base = base ? base + 1 : e->rel;
                        const char* dot = strrchr(base, '.');
                        e->name = dot && dot > base + strspn(base, ".") ? dup_n(a, base, (size_t)(dot - base)) : base;
                        e->blob = b;
                        e->size = n;
                        if (push(a, out, e)) bad = 1;
                    }
                }
            } else if (bytes && s->primary_id >= 1 && !reader_is(s->reader0, "EffectReader")) {
                bytes_effect(g, s, rel, out);
            }
            xnb_stream_close(s);
        }
        if (xvc_file_error(f)) { fail(g, "cannot read", rel); bad = 1; }
        xvc_file_close(f);
    }
    free(s);
    if (out->n) qsort(out->v, out->n, sizeof *out->v, by_path);
    return bad ? -1 : 0;
}

/* ---------------------------------------------------------------- output */
static int xenv(const char* n) { const char* v = getenv(n); return v && !strcmp(v, "1"); }

static void add_safe(Str* s, const char* name) { /* fxlib.py safe(): one '_' per non-ASCII character */
    for (const unsigned char* p = (const unsigned char*)name; *p; p++) {
        if ((*p & 0xc0) == 0x80) continue;
        char ch = *p < 128 && (isalnum(*p) || *p == '_') ? (char)*p : '_';
        add_mem(s, &ch, 1);
    }
}

static void put_file(Gen* g, const char* dir, const char* name, const char* text) {
    char path[PATHN];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE* f = fopen(path, "wb");
    if (!f) { fail(g, "cannot write", path); return; }
    size_t n = strlen(text);
    int bad = fwrite(text, 1, n, f) != n;
    if (fclose(f) || bad) fail(g, "cannot write", path);
}

static void clear_dir(const char* dir) { /* flat: this module writes no subfolders */
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* e;
    char path[PATHN * 2];
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        remove(path);
    }
    closedir(d);
    remove(dir);
}

/* the files copy_override takes from the override folder */
static int override_name(const char* name) {
    size_t n = strlen(name);
    return !strcmp(name, "fxlib_map.txt") || (n > 3 && *name != '.' && !strcmp(name + n - 3, ".cg"));
}

/* hand-ported effects (*.cg, fxlib_map.txt) replace the generated files */
static void copy_override(Gen* g, const char* from, const char* to) {
    DIR* d = opendir(from);
    if (!d) { fail(g, "override folder missing", from); return; }
    struct dirent* e;
    char path[PATHN * 2], buf[4096];
    while ((e = readdir(d))) {
        if (!override_name(e->d_name)) continue;
        snprintf(path, sizeof path, "%s/%s", from, e->d_name);
        FILE* in = fopen(path, "rb");
        if (!in) { fail(g, "cannot read", path); continue; }
        snprintf(path, sizeof path, "%s/%s", to, e->d_name);
        FILE* out = fopen(path, "wb");
        int bad = !out;
        size_t got;
        while (!bad && (got = fread(buf, 1, sizeof buf, in))) bad = fwrite(buf, 1, got, out) != got;
        bad |= ferror(in);
        fclose(in);
        if (out && fclose(out)) bad = 1;
        if (bad) fail(g, "cannot write", path);
    }
    closedir(d);
}

/* FW: FW-XVC-FXOVER-KEY: the override files as the port's repaint key sees them (xvc_port.cpp PaintKey) */
static int cmp_names(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

static char** override_names(const char* dir, size_t* count) { /* sorted, malloc'd; NULL + *count 0 = none or unreadable */
    *count = 0;
    DIR* d = opendir(dir);
    if (!d) return NULL;
    char** v = NULL;
    size_t n = 0, cap = 0;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (!override_name(e->d_name)) continue;
        if (n == cap) {
            char** nv = (char**)realloc(v, (cap = cap ? cap * 2 : 16) * sizeof *v);
            if (!nv) break;
            v = nv;
        }
        size_t l = strlen(e->d_name) + 1;
        if (!(v[n] = (char*)malloc(l))) break;
        memcpy(v[n++], e->d_name, l);
    }
    closedir(d);
    if (n > 1) qsort(v, n, sizeof *v, cmp_names);
    *count = n;
    return v;
}

static void free_names(char** v, size_t n) {
    for (size_t i = 0; i < n; i++) free(v[i]);
    free(v);
}

int xvc_fxlib_override_hash(const char* dir, uint64_t* hash) {
    size_t n;
    char** v = override_names(dir, &n);
    if (!n) { free(v); return 0; }
    uint64_t h = 14695981039346656037ull;
    int rc = (int)n;
    char path[PATHN * 2], buf[4096];
    for (size_t i = 0; i < n && rc > 0; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, v[i]);
        FILE* f = fopen(path, "rb");
        if (!f) { rc = -1; break; }
        uint64_t len = 0;
        fnv(&h, v[i], strlen(v[i]) + 1);
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, f)) > 0) { fnv(&h, buf, got); len += got; }
        if (ferror(f)) rc = -1;
        fclose(f);
        fnv(&h, &len, sizeof len); /* the size after the bytes: names and contents cannot slide into each other */
    }
    free_names(v, n);
    if (rc > 0) *hash = h;
    return rc;
}

int xvc_fxlib_override_line(const char* dir, char* out, size_t outn) {
    uint64_t h = 0;
    int n = dir && *dir ? xvc_fxlib_override_hash(dir, &h) : 0;
    if (n <= 0) { if (outn) *out = 0; return n; }
    snprintf(out, outn, "option:fx_override:%016llx\n", (unsigned long long)h);
    return 1;
}

void xvc_fxlib_key_strip_override(char* key) {
    static const char tag[] = "option:fx_override:";
    char* at = strstr(key, tag);
    if (!at) return;
    char* end = strchr(at, '\n');
    memmove(at, end ? end + 1 : at + strlen(at), strlen(end ? end + 1 : at + strlen(at)) + 1);
}

int xvc_fxlib_override_apply(const char* from, const char* to, char* err, size_t errn) {
    size_t n;
    char** v = override_names(from, &n);
    int rc = (int)n;
    char src[PATHN * 2], dst[PATHN * 2], tmp[PATHN * 2 + 8], buf[4096];
    for (size_t i = 0; i < n && rc >= 0; i++) {
        snprintf(src, sizeof src, "%s/%s", from, v[i]);
        snprintf(dst, sizeof dst, "%s/%s", to, v[i]);
        snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        FILE* in = fopen(src, "rb");
        FILE* out = in ? fopen(tmp, "wb") : NULL;
        int bad = !in || !out;
        size_t got;
        while (!bad && (got = fread(buf, 1, sizeof buf, in)) > 0) bad = fwrite(buf, 1, got, out) != got;
        if (in) { bad |= ferror(in); fclose(in); }
        if (out && fclose(out)) bad = 1;
        if (!bad && rename(tmp, dst)) { remove(dst); bad = rename(tmp, dst) != 0; } /* a target that exists can refuse on some systems */
        if (bad) {
            remove(tmp);
            if (errn) snprintf(err, errn, "fx override: cannot write %s", dst);
            rc = -1;
        }
    }
    free_names(v, n);
    return rc;
}

static int map_entries(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    int n = 0, c, start = 1;
    while ((c = getc(f)) != EOF) {
        if (start && c != '#' && c != '\n') n++;
        start = c == '\n';
    }
    fclose(f);
    return n;
}

/* FX_REPORT's status lines, as `fxlib.sh content` puts them in the conversion report */
static void report_section(FILE* rep, const char* text, int n) {
    fprintf(rep, "\n== replacement effects in fxlib/ (used only with the engine switch fxLib=1; never tried on a Vita unless noted) [%d]\n", n);
    while (*text) {
        size_t len = strcspn(text, "\n");
        int pick = !strncmp(text, "FULL", 4) || !strncmp(text, "APPROX", 6) || !strncmp(text, "STUB", 4) || !strncmp(text, "NONE", 4)
                   || !strncmp(text, "CONFLICT", 8);
        for (const char* p = strstr(text, "full "); !pick && p && p < text + len; p = strstr(p + 1, "full ")) {
            const char* q = p + 5;
            while (isdigit((unsigned char)*q)) q++;
            pick = q > p + 5 && !strncmp(q, ", approx", 8);
        }
        if (pick) fprintf(rep, "  fx: %.*s\n", (int)(len > 200 ? 200 : len), text);
        text += len + (text[len] == '\n');
    }
}

int xvc_fxlib_run(const XvcFxlib* fx, const XvcSource* src, const char* out_dir, FILE* report, char* err, size_t errn) {
    Gen g;
    memset(&g, 0, sizeof g);
    g.fx = fx;
    g.err = err;
    g.errn = errn;
    if (errn) *err = 0;
    Arena* a = &g.a;
    char dir[PATHN], path[PATHN + 32];
    snprintf(dir, sizeof dir, "%s/fxlib", out_dir);
    List effects = { 0 };
    int n = -1;
    if (find_effects(&g, src, &effects)) goto done;
    clear_dir(dir);
    if (!effects.n) { n = 0; goto done; }
    mkdir(out_dir, 0777);
    if (mkdir(dir, 0777) && errno != EEXIST) { fail(&g, "cannot make", dir); goto done; }

    Str map = { a, NULL, 0, 0 }, rep = map;
    int counts[4] = { 0 };
    int x_vs = fx->xenos2cg_vs || xenv("XNA_FXLIB_XENOS2CG_VS");
    int x_on = fx->xenos2cg || xenv("XNA_FXLIB_XENOS2CG");
    int x_wide = fx->xenos2cg_wide || xenv("XENOS2CG_WIDE_ATTR");
    xvc_xenos2cg_drop_oc = fx->xenos2cg_drop_oc || xenv("XENOS2CG_DROP_OC");
    xvc_xenos2cg_units8 = fx->xenos2cg_units8 || xenv("XENOS2CG_UNITS8");
    xvc_xenos2cg_skin43 = fx->xenos2cg_skin43 || xenv("XENOS2CG_SKIN43");
    xvc_xenos2cg_gradients = fx->xenos2cg_gradients || xenv("XENOS2CG_GRADIENTS");
    xvc_xenos2cg_matarray = fx->xenos2cg_matarray || xenv("XENOS2CG_MATARRAY");
    xvc_xenos2cg_predpush = fx->xenos2cg_predpush || xenv("XENOS2CG_PREDPUSH");
    xvc_xenos2cg_scaorder = fx->xenos2cg_scaorder || xenv("XENOS2CG_SCAORDER");
    xvc_xenos2cg_rreg = fx->xenos2cg_rreg || xenv("XENOS2CG_RREG");
    xvc_xenos2cg_ops2 = fx->xenos2cg_ops2 || xenv("XENOS2CG_OPS2");
    xvc_xenos2cg_lift = fx->xenos2cg_lift || xenv("XENOS2CG_LIFT");
    xvc_xenos_vs_array = fx->xenos2cg_vsarray || xenv("XENOS2CG_VSARRAY");
    xvc_xenos_passrows = fx->xenos2cg_passrows || xenv("XENOS2CG_PASSROWS");
    int x_cnt[3] = { 0 }; /* FW: FW-XVC-FX-FALLBACK: effects tried: all own shaders / partly / fell back */
    add(&map,"# fxlib map v1 (generated by tools/xna_convert/fxlib.py): effect base name, technique (* = any), vertex Cg, pixel Cg, status, family, texture units\n");
    for (size_t i = 0; i < effects.n && !a->oom && !(errn && *err); i++) {
        const Effect* e = (const Effect*)effects.v[i];
        const Effect* seen = NULL;
        for (size_t j = 0; j < i && !seen; j++)
            if (!strcmp(((const Effect*)effects.v[j])->name, e->name)) seen = (const Effect*)effects.v[j];
        if (seen) {
            if (seen->size != e->size || memcmp(seen->blob, e->blob, e->size))
                addf(&rep, "CONFLICT %s: %s has another blob than the first file with this name; the engine keys effects by base name\n",
                     e->name, e->rel);
            continue;
        }
        Info info;
        memset(&info, 0, sizeof info);
        parse_blob(a, e->blob, e->size, &info);
        Cls c;
        classify(a, &info, e->name, g.fx->mask, &c);
        if (x_on && c.status != S_FULL) { /* FW: FW-XVC-HLSL2CG-SIMPLE (fxlib.py _xenos_ps / _xenos_write) */
            XvcXenosEffect x;
            memset(&x, 0, sizeof x);
            xvc_xenos_translate_effect(e->blob, e->size, e->name, x_vs, 0, x_wide, &x);
            if (x.oom) { a->oom = 1; xvc_xenos_effect_free(&x); break; } /* FW: FW-PASS-D12: out of memory refuses the item */
            for (int t = 0; t < x.n && !a->oom && !(errn && *err); t++) {
                const XvcXenosTech* xt = &x.t[t];
                Str xb = { a, NULL, 0, 0 };
                add(&xb, "fx_");
                add_safe(&xb, e->name);
                if (strcmp(xt->technique, "*")) { add(&xb, "_"); add_safe(&xb, xt->technique); }
                /* FW: FW-XVC-PASSROWS: a later pass has its own files (-p<N>; safe() never gives '-') unless an earlier one has the same text */
                int jv = t, jf = t;
                for (int j = t; j > 0 && x.t[j].cont; j--) {
                    if (xt->vs && x.t[j - 1].vs && !strcmp(x.t[j - 1].vs, xt->vs)) jv = j - 1;
                    if (!strcmp(x.t[j - 1].fs, xt->fs)) jf = j - 1;
                }
                Str xv = { a, NULL, 0, 0 }, xf = xv;
                if (xt->vs) {
                    add(&xv, str(&xb));
                    if (x.t[jv].cont) addf(&xv, "-p%d", x.t[jv].pass);
                    add(&xv, "_v.cg");
                } else add(&xv, "sprite_v.cg");
                add(&xf, str(&xb));
                if (x.t[jf].cont) addf(&xf, "-p%d", x.t[jf].pass);
                add(&xf, "_f.cg");
                Str xl = { a, NULL, 0, 0 };   /* the technique as the report names it */
                add(&xl, xt->technique);
                if (xt->pass >= 0) addf(&xl, " pass %d", xt->pass);
                if (a->oom) break;
                if (xt->vs && jv == t) put_file(&g, dir, str(&xv), xt->vs);
                if (jf == t) put_file(&g, dir, str(&xf), xt->fs);
                const char* xfam = xt->vs_prog >= 0 ? "xenos" : "xenos_ps";   /* FW: FW-XENOS2CG-LINEAR: xenos_ps may have a vertex file too */
                addf(&map, "%s\t%s\t%s\t%s\tfull\t%s\t%s", e->name, xt->technique, str(&xv), str(&xf), xfam, xt->units);
                if (xt->pass >= 0) addf(&map, "\t%d", xt->pass);
                add(&map, "\n");
                addf(&rep, "%-8s %-28s %-12s  technique %s (own %s translated by tools/xenos/xenos2cg.py; UNPROVEN on Vita)\n", "FULL",
                     e->name, xfam, str(&xl), xt->vs_prog >= 0 ? "vertex and pixel programs" : "pixel program");
                const char* xd = strstr(xt->fs, "// Dropped colour outputs: ");   /* FW: FW-XENOS2CG-PREWORK (fxlib.py mirrors this) */
                if (xd) {
                    xd += strlen("// Dropped colour outputs: ");
                    addf(&rep, "%-8s %-28s technique %s: second render target not drawn: %.*s\n", "DROPPED", e->name, str(&xl),
                         (int)strcspn(xd, ".\n"), xd);
                }
                const char* xa = xt->vs ? strstr(xt->vs, "// Vertex shader array: ") : NULL;   /* FW: FW-XVC-VSARRAY */
                if (xa) {
                    xa += strlen("// Vertex shader array: ");
                    addf(&rep, "%-8s %-28s technique %s: %.*s is drawn whatever the game sets\n", "VSARRAY", e->name, str(&xl),
                         (int)strcspn(xa, "\n"), xa);
                }
                const char* xk = strstr(xt->fs, "\n// Loops kept: ");   /* FW: FW-XENOS2CG-FLAT (fxlib.py mirrors this) */
                if (xk) {
                    xk += strlen("\n// Loops kept: ");
                    addf(&rep, "%-8s %-28s technique %s: slow on the Vita, loops not written out: %.*s\n", "LOOPS", e->name, str(&xl),
                         (int)strcspn(xk, ".\n"), xk);
                }
                int x_far = 0;   /* a sampler on units 4-7 (fxlib.py mirrors this) */
                for (char u[] = "xe_s4="; u[4] < '8'; u[4]++) x_far |= strstr(xt->units, u) != NULL;
                if (x_far)
                    addf(&rep, "%-8s %-28s technique %s: reads texture units 4-7: the game must set samplerUnits8=1\n", "UNITS8", e->name, str(&xl));
            }
            if (x.nwhy) { /* FW: FW-XVC-FX-FALLBACK: say what the untranslated techniques use instead (never a failed job) */
                Str w = { a, NULL, 0, 0 };
                for (int t = 0; t < x.nwhy; t++) item(&w, "; ", x.why[t]);
                if (c.status == S_NONE) addf(&rep, "XENOS2CG %-28s not translated: %s -> fallback: none (NONE, not drawable)\n", e->name, str(&w));
                else addf(&rep, "XENOS2CG %-28s not translated: %s -> fallback: %s %s\n", e->name, str(&w), STATUS_UP[c.status], FAMILY[c.family]);
            }
            int all = x.n && !x.nwhy;
            x_cnt[all ? 0 : x.n ? 1 : 2]++;
            xvc_xenos_effect_free(&x);
            if (all) { counts[S_FULL]++; continue; } /* every technique is the game's own shader: no shared replacement line */
        }
        counts[c.status]++;
        if (c.status == S_NONE) {
            Str notes = { a, NULL, 0, 0 };
            for (size_t j = 0; j < c.notes.n; j++) item(&notes, "; ", (const char*)c.notes.v[j]);
            addf(&rep, "NONE     %-28s %-12s %s\n", e->name, FAMILY[c.family], notes.n ? str(&notes) : "no transform matrix or texture recognised");
            continue;
        }
        Shaders s;
        if (!COVERED(c.family)) s = gen_stub(&g, e->name, &info, &c);
        else if (c.family == F_PARTICLE3D) s = gen_particle(&g, e->name, &c, 1);
        else if (c.family >= F_POST_COPY) s = gen_post(&g, e->name, &info, &c);
        else s = gen_mesh(&g, e->name, &info, &c, info.vertex_color || names_vertex_color(a, e->name));
        const char* warn = screen_warning(a, e->rel, e->name, &info, &c);
        if (warn) addf(&rep, "%s\n", warn);
        Str base = { a, NULL, 0, 0 };
        add(&base, "fx_");
        add_safe(&base, e->name);
        Str vfile = { a, NULL, 0, 0 }, ffile = vfile;
        if (s.vs) addf(&vfile, "%s_v.cg", str(&base));
        else add(&vfile, "sprite_v.cg");
        addf(&ffile, "%s_f.cg", str(&base));
        if (a->oom || (errn && *err)) break;
        if (s.vs) put_file(&g, dir, str(&vfile), s.vs);
        put_file(&g, dir, str(&ffile), s.fs);
        addf(&map, "%s\t*\t%s\t%s\t%s\t%s%s\t%s\n", e->name, str(&vfile), str(&ffile), STATUS[c.status], FAMILY[c.family],
             c.vfetch ? "+vfetch" : "", tex_units(a, &info, &c));
        if (c.p3d == P3D_POINT) { /* the sample's second technique */
            Str nfile = { a, NULL, 0, 0 };
            addf(&nfile, "%s_NonRotatingParticles_v.cg", str(&base));
            put_file(&g, dir, str(&nfile), gen_particle(&g, e->name, &c, 0).vs);
            addf(&map, "%s\tNonRotatingParticles\t%s\t%s\t%s\tparticle3d\t%s\n", e->name, str(&nfile), str(&ffile), STATUS[c.status],
                 tex_units(a, &info, &c));
        }
        addf(&rep, "%-8s %-28s %-12s", STATUS_UP[c.status], e->name, FAMILY[c.family]);
        if (c.ignored.n) {
            add(&rep, "  ignored: ");
            for (size_t j = 0; j < c.ignored.n; j++) addf(&rep, "%s%s", j ? ", " : "", (const char*)c.ignored.v[j]);
        }
        if (c.notes.n) {
            add(&rep, "  (");
            for (size_t j = 0; j < c.notes.n; j++) addf(&rep, "%s%s", j ? "; " : "", (const char*)c.notes.v[j]);
            add(&rep, ")");
        }
        add(&rep, "\n");
    }
    Str full = { a, NULL, 0, 0 };
    addf(&full, "FX_REPORT (tools/xna_convert/fxlib.py): %d effects: full %d, approx %d, stub %d, none %d\n",
         counts[0] + counts[1] + counts[2] + counts[3], counts[0], counts[1], counts[2], counts[3]);
    add(&full, "full/approx = shared replacement; STUB = drawable stand-in, hand-port fx_<name>_f.cg (and _v); NONE = not drawable, write by hand.\n");
    add(&full, "Engine: map is read only with the engine switch fxLib=1 (default off).\n");
    if (x_on)
        addf(&full, "xenos2cg: %d effects tried: own shaders %d, partly %d, fell back %d (XENOS2CG lines: why and what is used instead)\n",
             x_cnt[0] + x_cnt[1] + x_cnt[2], x_cnt[0], x_cnt[1], x_cnt[2]);
    add(&full, "\n");
    add(&full, str(&rep));
    if (a->oom || (errn && *err)) goto done;
    put_file(&g, dir, "fxlib_map.txt", str(&map));
    put_file(&g, dir, "FX_REPORT.txt", str(&full));
    if (fx->override_dir && *fx->override_dir) copy_override(&g, fx->override_dir, dir);
    if (errn && *err) goto done;
    snprintf(path, sizeof path, "%s/fxlib_map.txt", dir);
    n = map_entries(path);
    if (report) report_section(report, str(&full), n);

done:
    if (a->oom) { n = -1; if (errn) snprintf(err, errn, "fxlib: out of memory"); }
    else if (errn && *err) n = -1;
    drop(a);
    return n;
}
