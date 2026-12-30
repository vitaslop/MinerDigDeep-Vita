// FW: xvc Xenos (Xbox 360) microcode decoder + pixel program -> Cg translator, C port of tools/xenos/xenos2cg.py (_Gen, translate_prog),
// xenos_tool.cf_words and the Miner Dig Deep xenos_dis.py Alu / Fetch decoders (origin: those files). Output equals the Python text byte
// for byte (golden test: modules/xvc/tests/test_xenos2cg.c). Stage 1: pixel programs only; vertex programs and the effect container
// walk are stage 2. No exceptions, no globals, no I/O.
// FW: FW-PASS-D12: as xvc_xenos_fx.c, every allocation here is checked; a failed one sets one sticky flag of the run (Gen.oom), the program
// is refused with *cg = NULL and *reasons = NULL (a real refusal always has a text). XVC_FX_ALLOC_HOOK (tests only): counting allocators.
#include "xvc_xenos2cg.h"

#include <ctype.h>
#include <math.h>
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

static const char* const VEC_N[30] = {"add", "mul", "max", "min", "seq", "sgt", "sge", "sne", "frc", "trunc", "floor", "mad", "cndeq", "cndge",
    "cndgt", "dp4", "dp3", "dp2add", "cube", "max4", "setp_eq_push", "setp_ne_push", "setp_gt_push", "setp_ge_push", "kill_eq", "kill_gt",
    "kill_ge", "kill_ne", "dst", "maxa"};
static const char* const SCA_N[51] = {"adds", "adds_prev", "muls", "muls_prev", "muls_prev2", "maxs", "mins", "seqs", "sgts", "sges", "snes",
    "frcs", "truncs", "floors", "exp", "logc", "log", "rcpc", "rcpf", "rcp", "rsqc", "rsqf", "rsq", "maxas", "maxasf", "subs", "subs_prev",
    "setp_eq", "setp_ne", "setp_gt", "setp_ge", "setp_inv", "setp_pop", "setp_clr", "setp_rstr", "kills_eq", "kills_gt", "kills_ge",
    "kills_ne", "kills_one", "sqrt", "op41", "mulsc0", "mulsc1", "addsc0", "addsc1", "subsc0", "subsc1", "sin", "cos", "retain_prev"};
static const char* const CF_N[16] = {"nop", "exec", "exec_end", "cexec", "cexec_end", "cpexec", "cpexec_end", "loop_start", "loop_end",
    "ccall", "ret", "cjmp", "alloc", "cexec_pc", "cexec_pc_end", "vs_fetch_done"};
static const char* const USAGE_N[14] = {"POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL",
    "TESSFACTOR", "POSITIONT", "COLOR", "FOG", "DEPTH", "SAMPLE"};
static const char XYZW[] = "xyzw";

/* ---- decoder */
void xvc_xenos_alu_decode(XvcXenosAlu* a, const XvcXenosIns* ins) {
    uint32_t d0 = ins->d[0], d1 = ins->d[1], d2 = ins->d[2];
    a->vdst = d0 & 0x3F; a->vrel = (d0 >> 6) & 1; a->absc = (d0 >> 7) & 1;
    a->sdst = (d0 >> 8) & 0x3F; a->exp = (d0 >> 15) & 1;
    a->vmask = (d0 >> 16) & 0xF; a->smask = (d0 >> 20) & 0xF;
    a->vclamp = (d0 >> 24) & 1; a->sclamp = (d0 >> 25) & 1; a->sop = (d0 >> 26) & 0x3F;
    a->swz[0] = a->neg[0] = a->reg[0] = a->sel[0] = 0;
    a->swz[1] = (d1 >> 16) & 0xFF; a->swz[2] = (d1 >> 8) & 0xFF; a->swz[3] = d1 & 0xFF;
    a->neg[1] = (d1 >> 26) & 1; a->neg[2] = (d1 >> 25) & 1; a->neg[3] = (d1 >> 24) & 1;
    a->pred = (d1 >> 27) & 1; a->ispred = (d1 >> 28) & 1;
    a->reg[1] = (d2 >> 16) & 0xFF; a->reg[2] = (d2 >> 8) & 0xFF; a->reg[3] = d2 & 0xFF;
    a->vop = (d2 >> 24) & 0x1F;
    a->sel[1] = (d2 >> 31) & 1; a->sel[2] = (d2 >> 30) & 1; a->sel[3] = (d2 >> 29) & 1;
}

void xvc_xenos_fetch_decode(XvcXenosFetch* f, const XvcXenosIns* ins) {
    uint32_t d0 = ins->d[0], d1 = ins->d[1];
    int ss = (d0 >> 26) & 0x3F, i;
    f->op = d0 & 0x1F; f->src = (d0 >> 5) & 0x3F; f->dst = (d0 >> 12) & 0x3F; f->cnst = (d0 >> 20) & 0x1F;
    for (i = 0; i < 3; i++) f->ssw[i] = (ss >> (2 * i)) & 3;
    for (i = 0; i < 4; i++) f->dsw[i] = (d1 >> (3 * i)) & 7;
}

int xvc_xenos_cf_words(const XvcXenosIns* u, int nu, uint64_t* out) {
    int n = 0, low = nu, i, h;
    for (i = 0; i < nu && i < low; i++) {
        uint64_t x[2];
        x[0] = (uint64_t)u[i].d[0] | (uint64_t)(u[i].d[1] & 0xFFFF) << 32;
        x[1] = (uint64_t)(u[i].d[1] >> 16) | (uint64_t)u[i].d[2] << 16;
        for (h = 0; h < 2; h++) {
            int opc = (int)((x[h] >> 44) & 0xF);
            out[n++] = x[h];
            if ((opc >= 1 && opc <= 6) || opc == 13 || opc == 14) {
                if (((x[h] >> 12) & 7) && (x[h] & 0xFFF) && (int)(x[h] & 0xFFF) < low) low = (int)(x[h] & 0xFFF);
            }
        }
    }
    return n;
}

/* ---- string helpers */
/* oom: the run's flag (Gen.oom). Once it is set every append is a no-op, so p may be NULL or short: check the flag before reading p */
typedef struct { char* p; size_t n, cap; int* oom; } Sb;
static void sb_add(Sb* s, const char* t) {
    size_t l;
    if (*s->oom) return;
    l = strlen(t);
    if (s->n + l + 1 > s->cap) {
        size_t c = s->cap ? s->cap * 2 : 1024;
        char* p;
        while (c < s->n + l + 1) c *= 2;
        p = (char*)FX_REALLOC(s->p, c);
        if (!p) { *s->oom = 1; return; }
        s->p = p;
        s->cap = c;
    }
    memcpy(s->p + s->n, t, l + 1);
    s->n += l;
}
static void sb_fmt(Sb* s, const char* f, ...) {
    char b[2048];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    sb_add(s, b);
}
static void fmtb(char* d, size_t cap, const char* f, ...) {
    va_list ap;
    va_start(ap, f);
    vsnprintf(d, cap, f, ap);
    va_end(ap);
}

typedef char S96[96];   /* one operand component (at most "(-abs(<63 characters>[xe_a0 + 255].x))") or temp name */
#define EXPR 1024

typedef struct { char type[16], name[64]; int count; } Uni;
/* cond: -1 none, else the predicate condition; kind: 0 exec, 1 loop of count turns, 2 its end (cond = break), 3 exec that never runs */
typedef struct { int kind, cond, addr, count, seq; } Blk;
enum { MAX_LOOP_NEST = 2, MAX_LOOP_TURNS = 1024 };   /* loops: nesting depth, and turns of the innermost body (product of the nested counts) */
/* FW: FW-XENOS2CG-FLAT, as xenos2cg.py: instructions of a program with its loops written out; ALU instructions and texture reads of a
   predicated block that becomes selects, and such reads in a program (times the turns of the loops around them); characters of the
   statements over which a program keeps its loops and ifs (console compile time, and one wrong picture: see xenos2cg.py) */
enum { MAX_UNROLL = 256, MAX_SEL_ALU = 12, MAX_SEL_TEX = 2, MAX_SEL_TEX_ALL = 4, MAX_FLAT_TEXT = 16384 };

typedef struct {
    const XvcXenosParam* ct; int nct;
    const XvcXenosMeta* meta;
    Sb lines; char ind[32]; int tmp;             /* ind: 4 per level, at most 1 + MAX_LOOP_NEST + 2 predicate levels */
    const XvcXenosParam* cq[256]; int ck[256];   /* register -> (param, element) */
    const XvcXenosParam* samp[32];
    int cx_set[256]; char cx[256][4][64];
    uint8_t written[64], inputs[64];
    Uni uni[40]; int nuni;
    char used_s[XVC_XENOS_UNITS][64]; int used_has[XVC_XENOS_UNITS];
    int cube, cube_op;                           /* bit n: unit n has a cube texture; xe_cube is used */
    int kill, setp, pred_used;
    int vs, wide;                                /* vertex program, XENOS2CG_WIDE_ATTR */
    int dropped;                                 /* bit n: oCn left out (xvc_xenos2cg_drop_oc) */
    char unfix[3][32]; int nunfix;               /* engine-fixed matrices used (vertex) */
    struct { char name[16], type[16]; int n; } attr[10]; int nattr;
    int a0set, a0used, a0m4, a0m3;               /* maxas seen; an array was indexed; a0 is proven a multiple of 4 / of 3 */
    int loops;                                   /* loops around the current instruction */
    int turns;                                   /* turns of those loops */
    int level;                                   /* loops, ifs and selects around the current instruction */
    const char* sel;                             /* condition of the select every write gets, "xe_p" or "!xe_p"; NULL = none */
    int inif;                                    /* predicate condition of the block around the current instruction (pixel programs), -1 none */
    S96 setp_t;                                  /* setp under a select: its result, from which the predicate is written last */
    int sel_tex;                                 /* texture reads made always instead of under the predicate */
    Sb kept;                                     /* loops that were not written out, with the reason */
    int plain;                                   /* pixel programs: keep every loop and if (MAX_FLAT_TEXT) */
    int unrolled, selects;                       /* a loop was written out; an if became selects */
    int unread;                                  /* second try after "read before it is written": leave out reads that cannot change a result */
    uint8_t wmask[64];                           /* FW: FW-XVC-RREG: components written so far (bit 0 = x); written[] is per register */
    uint8_t mult[64][4];                         /* register component proven an integer (bit 1), a multiple of 4 (2), of 3 (4) */
    char skin[64];                               /* the refusal text of the first skin input, used when nothing indexes with a0 */
    uint8_t exports[64];
    char why[64][200]; int nwhy;
    int oom;                                     /* an allocation failed: nothing of this run is returned */
} Gen;
int xvc_xenos2cg_drop_oc = 0;
int xvc_xenos2cg_units8 = 0;
int xvc_xenos2cg_skin43 = 0;   /* FW: FW-XVC-SKIN43 */
int xvc_xenos2cg_gradients = 0;   /* FW: FW-XVC-GRADIENTS */
int xvc_xenos2cg_matarray = 0;   /* FW: FW-XVC-MATARRAY */
int xvc_xenos2cg_predpush = 0;   /* FW: FW-XVC-PREDPUSH */
int xvc_xenos2cg_scaorder = 0;   /* FW: FW-XVC-SCAORDER */
int xvc_xenos2cg_rreg = 0;   /* FW: FW-XVC-RREG */
int xvc_xenos2cg_ops2 = 0;   /* FW: FW-XVC-OPS2 */
/* FW: FW-XVC-SCAORDER: the swizzle slot of src3 that holds a scalar op's first operand. Xenia: the .w slot (3), and ops with two operands
   take the second from the .x slot (0). Switch off: the older reading, 0 then 3. The second is always 3 - SCA_A. */
#define SCA_A (xvc_xenos2cg_scaorder ? 3 : 0)
int xvc_xenos2cg_lift = 0;

static void why(Gen* g, const char* f, ...) {
    va_list ap;
    if (g->nwhy >= 64) return;
    va_start(ap, f);
    vsnprintf(g->why[g->nwhy++], 200, f, ap);
    va_end(ap);
}
static void emit(Gen* g, const char* f, ...) {
    char b[EXPR + 64];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    sb_add(&g->lines, g->ind);
    sb_add(&g->lines, b);
    sb_add(&g->lines, "\n");
}
static void mk(Gen* g, S96 out, const char* expr) {   /* self.t */
    fmtb(out, sizeof(S96), "t%d", g->tmp++);
    emit(g, "float %s = %s;", out, expr);
}

static void uni_set(Gen* g, const char* type, const char* name, int count) {
    int i;
    for (i = 0; i < g->nuni; i++)
        if (!strcmp(g->uni[i].name, name)) break;
    if (i == g->nuni) {
        if (g->nuni >= 40) return;
        g->nuni++;
    }
    fmtb(g->uni[i].type, 16, "%s", type);
    fmtb(g->uni[i].name, 64, "%s", name);
    g->uni[i].count = count;
}

static int fmt_f(float x, char* out) {   /* xenos2cg._f: %.9g plus ".0" when it has neither '.' nor 'e'; 0 for inf / nan */
    if (!isfinite((double)x)) return 0;
    snprintf(out, 32, "%.9g", (double)x);
    if (!strpbrk(out, ".e")) strcat(out, ".0");
    return 1;
}

static int is_ident(const char* s) {
    if (!(isalpha((unsigned char)s[0]) || s[0] == '_')) return 0;
    for (; *s; s++)
        if (!(isalnum((unsigned char)*s) || *s == '_')) return 0;
    return 1;
}
static int all_digits(const char* s) {
    if (!*s) return 0;
    for (; *s; s++)
        if (*s < '0' || *s > '9') return 0;
    return 1;
}
static int reserved(const char* n) {   /* RESERVED regex of xenos2cg.py */
    static const char* const ex[] = {"ps_prev", "oPos", "vTex", "vColor", "main", "TextureSampler", "gl_Position", "VitaClipFix"};
    size_t i;
    if ((n[0] == 'r' || n[0] == 'c' || n[0] == 't' || n[0] == 'o' || n[0] == 'v') && all_digits(n + 1)) return 1;
    if (n[0] == 'o' && n[1] == 'C' && all_digits(n + 2)) return 1;
    for (i = 0; i < sizeof ex / sizeof ex[0]; i++)
        if (!strcmp(n, ex[i])) return 1;
    if (!strncmp(n, "xe_", 3)) return 1;
    return n[0] == 'a' && n[1] >= 'A' && n[1] <= 'Z';
}

/* ---- operands */
static int param(Gen* g, const XvcXenosParam* p, int k, char out[4][64]) {   /* _param, pixel programs */
    const char* n = p->name;
    int j, fixed;
    /* FW: FW-XVC-OPS2: an int constant sits in a float register and the engine uploads SetValue(int) as a float */
    if (p->type != 3 && !(xvc_xenos2cg_ops2 && p->type == 2)) { why(g, "constant %s is not float", n); return 0; }
    if (reserved(n) || !is_ident(n)) { why(g, "parameter name %s cannot be used in the generated Cg", n); return 0; }
    fixed = !strcmp(n, "Projection") || !strcmp(n, "MatrixTransform") || !strcmp(n, "MatrixTransformNoHalfPixel");
    if (fixed && !(g->vs && !strcmp(n, "Projection") && (p->cls == 2 || p->cls == 3) && p->rows == 4 && p->cols == 4 && p->elems == 1)) {
        why(g, "parameter %s is rewritten by the engine before upload (clip fix)", n); return 0;
    }
    if ((p->cls == 0 || p->cls == 1) && p->rows == 1 && k < p->elems && p->cols >= 1 && p->cols <= 4) {
        char ref[96];
        if (!strcmp(n, "SampleOffsets") && p->cols == 2 && p->elems <= 16) {
            uni_set(g, "float4", "SampleOffsets2", 8);
            fmtb(out[0], 64, "SampleOffsets2[%d].%c", k / 2, "xz"[k % 2]);
            fmtb(out[1], 64, "SampleOffsets2[%d].%c", k / 2, "yw"[k % 2]);
            strcpy(out[2], "0.0"); strcpy(out[3], "0.0");
            return 1;
        }
        if (!strcmp(n, "SampleWeights") && p->cols == 1 && p->elems <= 16) {
            uni_set(g, "float4", "SampleWeights4", 4);
            fmtb(out[0], 64, "SampleWeights4[%d].%c", k / 4, XYZW[k % 4]);
            strcpy(out[1], "0.0"); strcpy(out[2], "0.0"); strcpy(out[3], "0.0");
            return 1;
        }
        if ((!strcmp(n, "SampleOffsets") || !strcmp(n, "SampleWeights")) && p->cols <= 2) {
            why(g, "parameter %s has over 16 elements (engine repack limit)", n); return 0;
        }
        {
            char ty[16];
            if (p->cols == 1) strcpy(ty, "float"); else fmtb(ty, 16, "float%d", p->cols);
            uni_set(g, ty, n, p->elems > 1 ? p->elems : 0);
        }
        if (p->elems > 1) fmtb(ref, sizeof ref, "%s[%d]", n, k); else fmtb(ref, sizeof ref, "%s", n);
        for (j = 0; j < 4; j++) {
            if (j >= p->cols) strcpy(out[j], "0.0");
            else if (p->cols == 1) fmtb(out[j], 64, "%s", ref);
            else fmtb(out[j], 64, "%s.%c", ref, XYZW[j]);
        }
        return 1;
    }
    if ((p->cls == 2 || p->cls == 3) && p->rows == 4 && p->cols == 4 && p->elems == 1 && k < 4) {
        int rows = p->cls == 2;   /* class 2 (rows): register k = row k; class 3 (columns): register k = column k */
        char row[64];
        uni_set(g, "float4", n, 4);
        if (fixed) {   /* vertex program: the engine uploads Projection clip-fixed; the translation rebuilds the rows */
            int u;
            for (u = 0; u < g->nunfix; u++)
                if (!strcmp(g->unfix[u], n)) break;
            if (u == g->nunfix) fmtb(g->unfix[g->nunfix++], 32, "%s", n);
        }
        for (j = 0; j < 4; j++) {
            if (fixed) fmtb(row, sizeof row, "xe_%s_%d", n, rows ? k : j);
            else fmtb(row, sizeof row, "%s[%d]", n, rows ? k : j);
            fmtb(out[j], 64, "%s.%c", row, XYZW[rows ? j : k]);
        }
        return 1;
    }
    /* FW: FW-XVC-MATARRAY: static register of a float4x4 array (the engine-rewritten names were refused above). Layout as rel():
     * float4 Name[4 * elements]; class 2 has row n in register n, class 3 has column n % 4 of matrix n / 4. */
    if (xvc_xenos2cg_matarray && (p->cls == 2 || p->cls == 3) && p->rows == 4 && p->cols == 4 && p->elems > 1 && k < 4 * p->elems) {
        uni_set(g, "float4", n, 4 * p->elems);
        for (j = 0; j < 4; j++) {
            if (p->cls == 2) fmtb(out[j], 64, "%s[%d].%c", n, k, XYZW[j]);
            else fmtb(out[j], 64, "%s[%d].%c", n, k - k % 4 + j, XYZW[k % 4]);
        }
        return 1;
    }
    why(g, "constant %s shape not supported (class %d, %dx%d, %d elements)", n, p->cls, p->rows, p->cols, p->elems);
    return 0;
}

static void creg(Gen* g, int i, char* name) {
    fmtb(name, 16, "c%d", i);
    if (g->cx_set[i]) return;
    g->cx_set[i] = 1;
    if (g->meta->has_lit[i]) {
        int j;
        for (j = 0; j < 4; j++)
            if (!fmt_f(g->meta->lit[i][j], g->cx[i][j])) { why(g, "literal constant c%d is not finite", i); strcpy(g->cx[i][j], "0.0"); }
    } else if (!g->cq[i]) {
        why(g, "constant c%d is in neither the constant table nor the literal table", i);
    } else {
        param(g, g->cq[i], g->ck[i], g->cx[i]);
    }
}

/* comps: the components of r<i> this read uses (bit 0 = x). FW: FW-XVC-RREG: an interpolant of which only some components were
   written so far still supplies the others (in_mask: the components it has). */
static void rreg(Gen* g, int i, int comps, char* name) {
    if (!g->written[i] && !g->inputs[i]) g->inputs[i] = 1;
    if (xvc_xenos2cg_rreg && !g->vs && i < 16 && g->meta->has_in[i] && (comps & ~g->wmask[i] & g->meta->in_mask[i])) g->inputs[i] = 1;
    fmtb(name, 16, "r%d", i);
}

/* c[a0 + r] -> 4 component expressions, 0 = refused. Exact while the index stays inside the array r lies in (outside it the source shader
   is undefined too). A 4x4 array is uploaded as float4 Name[4 * elements], the XNA rows: class 2 has row n in register n; class 3 has
   column n % 4 of matrix n / 4, so a0 must be a multiple of 4 for the column to be known here.
   FW: FW-XVC-SKIN43: a float4x3 array, columns (skinning bones), has column n % 3 of matrix n / 3 in register n. The engine uploads it as
   the same float4 Name[4 * elements], so a0 must be a multiple of 3: matrix a0 / 3 starts at Name[a0 / 3 * 4]. */
static int rel(Gen* g, int r, S96 out[4]) {
    const XvcXenosParam* p = g->cq[r];
    const char* n;
    int k = g->ck[r], j;
    if (!g->a0set || g->meta->has_lit[r] || !p) return 0;
    n = p->name;
    if (p->type != 3 || p->elems < 2 || reserved(n) || !is_ident(n) || !strcmp(n, "Projection") || !strcmp(n, "MatrixTransform")
        || !strcmp(n, "MatrixTransformNoHalfPixel") || !strcmp(n, "SampleOffsets") || !strcmp(n, "SampleWeights")) return 0;
    if ((p->cls == 0 || p->cls == 1) && p->rows == 1 && p->cols >= 1 && p->cols <= 4 && k < p->elems) {
        char ty[16];
        if (p->cols == 1) strcpy(ty, "float"); else fmtb(ty, 16, "float%d", p->cols);
        uni_set(g, ty, n, p->elems);
        for (j = 0; j < 4; j++) {
            if (j >= p->cols) strcpy(out[j], "0.0");
            else if (p->cols == 1) fmtb(out[j], sizeof(S96), "%s[xe_a0 + %d]", n, k);
            else fmtb(out[j], sizeof(S96), "%s[xe_a0 + %d].%c", n, k, XYZW[j]);
        }
    } else if ((p->cls == 2 || p->cls == 3) && p->rows == 4 && p->cols == 4 && k < 4 * p->elems && (p->cls == 2 || g->a0m4)) {
        uni_set(g, "float4", n, 4 * p->elems);
        for (j = 0; j < 4; j++) {
            if (p->cls == 2) fmtb(out[j], sizeof(S96), "%s[xe_a0 + %d].%c", n, k, XYZW[j]);
            else fmtb(out[j], sizeof(S96), "%s[xe_a0 + %d].%c", n, k - k % 4 + j, XYZW[k % 4]);
        }
    } else if (xvc_xenos2cg_skin43 && p->cls == 3 && p->rows == 4 && p->cols == 3 && k < 3 * p->elems && g->a0m3) {
        uni_set(g, "float4", n, 4 * p->elems);
        for (j = 0; j < 4; j++) fmtb(out[j], sizeof(S96), "%s[xe_a0 / 3 * 4 + %d].%c", n, k / 3 * 4 + j, XYZW[k % 3]);
    } else return 0;
    g->a0used = 1;
    return 1;
}

/* ---- which register components are proven integers (bit 1), multiples of 4 (bit 2) or of 3 (bit 4) */
static int m_lit(const Gen* g, int c, int k) {
    float v;
    if (!g->meta->has_lit[c]) return 0;
    v = g->meta->lit[c][k];
    if (!isfinite((double)v) || (double)v != floor((double)v)) return 0;
    return 1 | (fmod((double)v, 4.0) == 0.0 ? 2 : 0) | (fmod((double)v, 3.0) == 0.0 ? 4 : 0);
}
static int m_src(const Gen* g, const XvcXenosAlu* a, const XvcXenosIns* ins, int i, int k) {
    int r = a->reg[i], c = ((a->swz[i] >> (2 * k)) + k) & 3, nconst = 0, j;
    if (a->sel[i]) return g->mult[r & 0x3F][c];
    for (j = 1; j < i; j++)
        if (!a->sel[j]) nconst++;
    return ((ins->d[1] >> (31 - nconst)) & 1) ? 0 : m_lit(g, r, c);
}
static int m_op(int kind, int x, int y) {   /* kind: 'r' round, 'm' multiply, 's' select one of the two */
    if (kind == 'r') return x ? x : 1;
    if (kind == 'm') return x && y ? x | y : 0;   /* integers: a factor's multiple carries over */
    return x & y;
}
static int m_vec(const Gen* g, const XvcXenosAlu* a, const XvcXenosIns* ins, int k) {
    int op = a->vop, kind = op == 1 ? 'm' : (op == 2 || op == 3) ? 's' : (op == 9 || op == 10) ? 'r' : 0;
    if (!kind) return 0;
    return m_op(kind, m_src(g, a, ins, 1, k), kind == 'r' ? 0 : m_src(g, a, ins, 2, k));
}
static int m_sca(const Gen* g, const XvcXenosAlu* a, const XvcXenosIns* ins) {
    int op = a->sop, kind = op == 2 ? 'm' : (op == 5 || op == 6 || op == 23) ? 's' : (op == 12 || op == 13) ? 'r' : 0;
    if (op == 42 || op == 43) {
        int s3 = a->swz[3];
        return m_op('m', m_lit(g, a->reg[3], ((s3 >> 6) - 1) & 3), g->mult[(s3 & 0x3C) | (a->sel[3] << 1) | (op & 1)][s3 & 3]);
    }
    if (!kind) return 0;
    return m_op(kind, m_src(g, a, ins, 3, SCA_A), kind == 'r' ? 0 : m_src(g, a, ins, 3, 3 - SCA_A));
}

/* lanes: which of the four swizzled results the caller puts into the program (bit 0 = first) */
static void src(Gen* g, const XvcXenosAlu* a, int i, const XvcXenosIns* ins, int lanes, S96 out[4]) {
    int r = a->reg[i], ab, k, isrel = 0;
    char base[16];
    S96 rv[4];
    if (a->sel[i]) {
        int comps = 0;
        for (k = 0; k < 4; k++)
            if (lanes >> k & 1) comps |= 1 << (((a->swz[i] >> (2 * k)) + k) & 3);
        rreg(g, r & 0x3F, comps, base);
        ab = (r & 0x80) != 0;
    } else {
        int nconst = 0, j;
        for (j = 1; j < i; j++)
            if (!a->sel[j]) nconst++;
        if ((ins->d[1] >> (31 - nconst)) & 1) {
            /* an instruction has two relative bits; word 1 bit 29: relative to a0, else to the loop counter (pixel programs have loops) */
            isrel = nconst < 2 && (g->vs || (ins->d[1] >> 29 & 1)) && rel(g, r, rv);
            if (!isrel) why(g, "relative constant addressing");
        }
        if (!isrel) creg(g, r, base);
        ab = a->absc;
    }
    for (k = 0; k < 4; k++) {
        char e[96], v[88];
        int c = (((a->swz[i] >> (2 * k)) + k) & 3);
        if (isrel) fmtb(v, sizeof v, "%s", rv[c]); else fmtb(v, sizeof v, "%s.%c", base, XYZW[c]);
        fmtb(e, sizeof e, ab ? "abs(%s)" : "%s", v);
        fmtb(out[k], sizeof(S96), a->neg[i] ? "(-%s)" : "%s", e);
    }
}

static int do_kill(Gen* g, const char* cond, S96 out) {
    char e[EXPR];
    if (g->vs) { why(g, "kill in a vertex program"); strcpy(out, "t0"); return 0; }
    g->kill = 1;
    fmtb(e, sizeof e, "(%s) ? 1.0 : 0.0", cond);
    mk(g, out, e);
    if (g->sel) emit(g, "xe_kill = xe_kill + (%s ? %s : 0.0);", g->sel, out); else emit(g, "xe_kill = xe_kill + %s;", out);
    return 1;
}

/* ---- ALU */
static int vec_nargs(int op) {
    return (op == 8 || op == 9 || op == 10 || op == 29) ? 1 : (op == 11 || op == 12 || op == 13 || op == 14 || op == 17) ? 3 : 2;
}
/* FW: FW-XENOS2CG-PREWORK (cube maps), as xenos2cg.py: the op cube = (t, s, 2 * major axis, face), and the direction of a cube fetch */
static const char CUBE_OP[] =
    "float4 xe_cube(float x, float y, float z) { float4 c = float4(-y, x < 0.0 ? z : -z, 2.0 * x, x < 0.0 ? 1.0 : 0.0); "
    "if (abs(z) >= abs(x) && abs(z) >= abs(y)) c = float4(-y, z < 0.0 ? -x : x, 2.0 * z, z < 0.0 ? 5.0 : 4.0); "
    "else if (abs(y) >= abs(x)) c = float4(y < 0.0 ? -z : z, x, 2.0 * y, y < 0.0 ? 3.0 : 2.0); return c; }\n";
static const char CUBE_DIR[] =
    "float3 xe_cube_dir(float x, float y, float f) { float s = 2.0 * x - 3.0; float t = 2.0 * y - 3.0; float3 d = float3(-s, -t, -1.0); "
    "if (f < 0.5) d = float3(1.0, -t, -s); else if (f < 1.5) d = float3(-1.0, -t, s); else if (f < 2.5) d = float3(s, 1.0, t); "
    "else if (f < 3.5) d = float3(s, -1.0, -t); else if (f < 4.5) d = float3(s, -t, 1.0); return d; }\n";

/* the operand pair every compiler gives the op: src1 = r.zzxy, src2 = r.yxzz (any names for x, y, z, one temporary, the same signs) */
static int is_cube(const Gen* g, const XvcXenosAlu* a) {
    int p[4], q[4], k;
    for (k = 0; k < 4; k++) { p[k] = ((a->swz[1] >> (2 * k)) + k) & 3; q[k] = ((a->swz[2] >> (2 * k)) + k) & 3; }
    return !g->vs && a->sel[1] && a->sel[2] && a->reg[1] == a->reg[2] && !a->neg[1] == !a->neg[2]
        && p[1] == p[0] && q[0] == p[3] && q[1] == p[2] && q[2] == p[0] && q[3] == p[0];
}
static int vec(Gen* g, const XvcXenosAlu* a, const XvcXenosIns* ins, S96 res[4]) {
    int op = a->vop, k, n = xvc_xenos2cg_ops2 && op == 19 ? 1 : vec_nargs(op);
    S96 A[4], B[4], C[4];
    char e[EXPR];
    int ok = (op <= 17) || (op >= 24 && op <= 27) || (xvc_xenos2cg_predpush && op >= 20 && op <= 23) || (xvc_xenos2cg_ops2 && op == 19);
    if (op == 18 && is_cube(g, a)) {
        int t;
        src(g, a, 1, ins, 0xD, A);
        g->cube_op = 1;
        t = g->tmp++;
        emit(g, "float4 t%d = xe_cube(%s, %s, %s);", t, A[2], A[3], A[0]);
        for (k = 0; k < 4; k++) fmtb(res[k], sizeof(S96), "t%d.%c", t, XYZW[k]);
        return 1;
    }
    if (!ok) { why(g, "vector op %s", op < 30 ? VEC_N[op] : "?"); return 0; }
    {   /* the lanes used: setp push .x and .w, dp4 and kill all, dp3 .xyz, dp2add .xy and C.x, the others those written */
        int lanes = op >= 20 && op <= 23 ? 0x9 : op == 15 || op == 19 || op >= 24 ? 0xF : op == 16 ? 0x7 : op == 17 ? 0x3 :
                    a->exp ? a->vmask & ~(a->vmask & a->smask) : a->vmask;
        src(g, a, 1, ins, lanes, A);
        if (n >= 2) src(g, a, 2, ins, lanes, B);
        if (n >= 3) src(g, a, 3, ins, op == 17 ? 0x1 : lanes, C);
    }
    for (k = 0; k < 4; k++) res[k][0] = 0;
    if (op >= 20 && op <= 23) {   /* FW: FW-XVC-PREDPUSH: setp_eq/ne/gt/ge_push, as Xenia: predicate = A.w == 0 && B.w <cmp> 0;
                                   * result (every component) = 0 when A.x == 0 && B.x <cmp> 0, else A.x + 1 */
        static const char* const cmp[4] = {"==", "!=", ">", ">="};
        const char* c = cmp[op - 20];
        g->setp = 1;
        if (g->sel) {   /* under a select: the predicate is written last, from a value that is 0 where it becomes set */
            S96 t;
            g->pred_used = 1;
            fmtb(e, sizeof e, "%s == 0.0 && %s %s 0.0 ? 0.0 : 1.0", A[3], B[3], c);
            mk(g, t, e);
            strcpy(g->setp_t, t);
        } else emit(g, "xe_p = %s == 0.0 && %s %s 0.0;", A[3], B[3], c);
        fmtb(e, sizeof e, "%s == 0.0 && %s %s 0.0 ? 0.0 : %s + 1.0", A[0], B[0], c, A[0]);
        {
            S96 t;
            mk(g, t, e);
            for (k = 0; k < 4; k++) strcpy(res[k], t);
        }
        return 1;
    }
    if (op == 15 || op == 16) {   /* dp4 / dp3 */
        S96 t;
        e[0] = 0;
        for (k = 0; k < (op == 15 ? 4 : 3); k++) {
            char b[224];
            fmtb(b, sizeof b, "%s%s * %s", k ? " + " : "", A[k], B[k]);
            strcat(e, b);
        }
        mk(g, t, e);
        for (k = 0; k < 4; k++) strcpy(res[k], t);
        return 1;
    }
    if (op == 19) {   /* FW: FW-XVC-OPS2: max4, the greatest of the four components in every result */
        S96 t;
        fmtb(e, sizeof e, "max(max(%s, %s), max(%s, %s))", A[0], A[1], A[2], A[3]);
        mk(g, t, e);
        for (k = 0; k < 4; k++) strcpy(res[k], t);
        return 1;
    }
    if (op == 17) {
        S96 t;
        fmtb(e, sizeof e, "%s * %s + %s * %s + %s", A[0], B[0], A[1], B[1], C[0]);
        mk(g, t, e);
        for (k = 0; k < 4; k++) strcpy(res[k], t);
        return 1;
    }
    if (op >= 24) {   /* kill_eq/gt/ge/ne: any component */
        static const char* const cmp[4] = {"==", ">", ">=", "!="};
        S96 t;
        e[0] = 0;
        for (k = 0; k < 4; k++) {
            char b[224];
            fmtb(b, sizeof b, "%s%s %s %s", k ? " || " : "", A[k], cmp[op - 24], B[k]);
            strcat(e, b);
        }
        do_kill(g, e, t);
        for (k = 0; k < 4; k++) strcpy(res[k], t);
        return 1;
    }
    for (k = 0; k < 4; k++) {
        if (!(a->vmask >> k & 1)) continue;
        switch (op) {
        case 0: fmtb(e, sizeof e, "%s + %s", A[k], B[k]); break;
        case 1: fmtb(e, sizeof e, "%s * %s", A[k], B[k]); break;
        case 2: fmtb(e, sizeof e, "(%s >= %s ? %s : %s)", A[k], B[k], A[k], B[k]); break;
        case 3: fmtb(e, sizeof e, "(%s < %s ? %s : %s)", A[k], B[k], A[k], B[k]); break;
        case 4: fmtb(e, sizeof e, "(%s == %s ? 1.0 : 0.0)", A[k], B[k]); break;
        case 5: fmtb(e, sizeof e, "(%s > %s ? 1.0 : 0.0)", A[k], B[k]); break;
        case 6: fmtb(e, sizeof e, "(%s >= %s ? 1.0 : 0.0)", A[k], B[k]); break;
        case 7: fmtb(e, sizeof e, "(%s != %s ? 1.0 : 0.0)", A[k], B[k]); break;
        case 8: fmtb(e, sizeof e, "frac(%s)", A[k]); break;
        case 9: fmtb(e, sizeof e, "xe_trunc(%s)", A[k]); break;
        case 10: fmtb(e, sizeof e, "floor(%s)", A[k]); break;
        case 11: fmtb(e, sizeof e, "%s * %s + %s", A[k], B[k], C[k]); break;
        default: fmtb(e, sizeof e, "(%s %s 0.0 ? %s : %s)", A[k], op == 12 ? "==" : op == 13 ? ">=" : ">", B[k], C[k]); break;
        }
        mk(g, res[k], e);
    }
    return 1;
}

static int sca(Gen* g, const XvcXenosAlu* a, const XvcXenosIns* ins, S96 out) {
    int op = a->sop;
    int ok = (op <= 3) || (op >= 5 && op <= 22) || op == 40 || op == 48 || op == 49 || (op >= 42 && op <= 47) || (op >= 27 && op <= 30) ||
             (op >= 35 && op <= 39) || op == 25 || op == 26 || (xvc_xenos2cg_predpush && op >= 31 && op <= 34);
    char e[EXPR];
    if (op == 23 && !g->loops) {   /* maxas: a0 = floor(x + 0.5) within -256..255; result max(x, y). In a loop: refused */
        S96 v[4];
        const char *x, *y;
        src(g, a, 3, ins, 1 << SCA_A | 1 << (3 - SCA_A), v);
        x = v[SCA_A]; y = v[3 - SCA_A];
        fmtb(e, sizeof e, "(%s >= %s ? %s : %s)", x, y, x, y);
        mk(g, out, e);
        emit(g, "xe_a0 = (int)clamp(floor(%s + 0.5), -256.0, 255.0);", x);
        g->a0set = 1;
        g->a0m4 = !g->level && (m_src(g, a, ins, 3, SCA_A) & 2);
        g->a0m3 = !g->level && (m_src(g, a, ins, 3, SCA_A) & 4);
        return 1;
    }
    if (!ok) { why(g, "scalar op %s", op < 51 ? SCA_N[op] : "?"); return 0; }
    if (op >= 42 && op <= 47) {
        int s3 = a->swz[3], c = a->reg[3], ca = ((s3 >> 6) - 1) & 3, tb = s3 & 3;
        int tr = (s3 & 0x3C) | (a->sel[3] << 1) | (op & 1);
        char cn[16], rn[16], x[48], y[48];
        if (g->a0set) {   /* a relative bit that no vector operand explains would belong to this constant */
            int nvec = (a->vmask || a->vop >= 20) ? vec_nargs(a->vop) : 0, nconst = 0, j;
            for (j = 1; j <= nvec && j <= 2; j++)
                if (!a->sel[j]) nconst++;
            for (j = nconst; j < 2; j++)
                if ((ins->d[1] >> (31 - j)) & 1) { why(g, "relative constant addressing"); break; }
        }
        creg(g, c, cn);
        rreg(g, tr, 1 << tb, rn);
        fmtb(x, sizeof x, "%s.%c", cn, XYZW[ca]);
        fmtb(y, sizeof y, "%s.%c", rn, XYZW[tb]);
        if (a->neg[3]) {
            char t1[48], t2[48];
            fmtb(t1, sizeof t1, "(-%s)", x); fmtb(t2, sizeof t2, "(-%s)", y);
            strcpy(x, t1); strcpy(y, t2);
        }
        fmtb(e, sizeof e, (op == 42 || op == 43) ? "%s * %s" : (op == 44 || op == 45) ? "%s + %s" : "%s - %s", x, y);
        mk(g, out, e);
        return 1;
    }
    if (op == 9 && g->unread && g->vs && !g->loops && a->sel[3] && (a->reg[3] & 0x80) && !a->neg[3] && !g->written[a->reg[3] & 0x3F]) {
        /* sges |rN| of a register nothing has written (at the start of a vertex program: 0 or the vertex number): the compiler's constant 1 */
        mk(g, out, "1.0");
        return 1;
    }
    {
        S96 v[4];
        const char *x, *y;
        /* add, mul, max, min, seq and sub take two operands, the others one */
        int two = op == 0 || op == 2 || (op >= 5 && op <= 7) || op == 25;
        src(g, a, 3, ins, 1 << SCA_A | (two ? 1 << (3 - SCA_A) : 0), v);
        x = v[SCA_A]; y = v[3 - SCA_A];
        if (op >= 27 && op <= 30) {   /* setp_eq/ne/gt/ge: predicate = x <cmp> 0; result 0 when set, else 1 */
            static const char* const cmp[4] = {"==", "!=", ">", ">="};
            g->setp = 1;
            if (g->sel) {
                g->pred_used = 1;
                fmtb(e, sizeof e, "%s %s 0.0 ? 0.0 : 1.0", x, cmp[op - 27]);
                mk(g, out, e);
                strcpy(g->setp_t, out);
                return 1;
            }
            emit(g, "xe_p = %s %s 0.0;", x, cmp[op - 27]);
            mk(g, out, "xe_p ? 0.0 : 1.0");
            return 1;
        }
        if (op >= 31 && op <= 34) {   /* FW: FW-XVC-PREDPUSH: setp_inv/pop/clr/rstr, as Xenia */
            const char* set;
            char c[160], r[256];
            if (op == 31) {          /* inv */
                fmtb(c, sizeof c, "%s == 1.0", x);
                fmtb(r, sizeof r, "%s == 1.0 ? 0.0 : (%s == 0.0 ? 1.0 : %s)", x, x, x);
                set = c;
            } else if (op == 32) {   /* pop */
                fmtb(c, sizeof c, "%s - 1.0 <= 0.0", x);
                fmtb(r, sizeof r, "%s - 1.0 <= 0.0 ? 0.0 : %s - 1.0", x, x);
                set = c;
            } else if (op == 33) {   /* clr: predicate off, result FLT_MAX */
                fmtb(r, sizeof r, "3.402823e+38");
                set = "false";
            } else {                 /* rstr */
                fmtb(c, sizeof c, "%s == 0.0", x);
                fmtb(r, sizeof r, "%s == 0.0 ? 0.0 : %s", x, x);
                set = c;
            }
            g->setp = 1;
            mk(g, out, r);
            if (g->sel) {
                S96 t;
                g->pred_used = 1;
                fmtb(e, sizeof e, "%s ? 0.0 : 1.0", set);
                mk(g, t, e);
                strcpy(g->setp_t, t);
            } else emit(g, "xe_p = %s;", set);
            return 1;
        }
        if (op >= 35 && op <= 39) {
            static const char* const cmp[5] = {"== 0.0", "> 0.0", ">= 0.0", "!= 0.0", "== 1.0"};
            char c[160];
            fmtb(c, sizeof c, "%s %s", x, cmp[op - 35]);
            return do_kill(g, c, out);
        }
        switch (op) {
        case 0: fmtb(e, sizeof e, "%s + %s", x, y); break;
        case 1: fmtb(e, sizeof e, "%s + ps_prev", x); break;
        case 2: fmtb(e, sizeof e, "%s * %s", x, y); break;
        case 3: fmtb(e, sizeof e, "%s * ps_prev", x); break;
        case 5: fmtb(e, sizeof e, "(%s >= %s ? %s : %s)", x, y, x, y); break;
        case 6: fmtb(e, sizeof e, "(%s < %s ? %s : %s)", x, y, x, y); break;
        case 7: fmtb(e, sizeof e, "(%s == %s ? 1.0 : 0.0)", x, y); break;
        case 8: fmtb(e, sizeof e, "(%s > 0.0 ? 1.0 : 0.0)", x); break;
        case 9: fmtb(e, sizeof e, "(%s >= 0.0 ? 1.0 : 0.0)", x); break;
        case 10: fmtb(e, sizeof e, "(%s != 0.0 ? 1.0 : 0.0)", x); break;
        case 11: fmtb(e, sizeof e, "frac(%s)", x); break;
        case 12: fmtb(e, sizeof e, "xe_trunc(%s)", x); break;
        case 13: fmtb(e, sizeof e, "floor(%s)", x); break;
        case 14: fmtb(e, sizeof e, "exp2(%s)", x); break;
        case 15: case 16: fmtb(e, sizeof e, "log2(%s)", x); break;
        case 17: case 18: case 19: fmtb(e, sizeof e, "1.0 / %s", x); break;
        case 20: case 21: case 22: fmtb(e, sizeof e, "rsqrt(%s)", x); break;
        case 40: fmtb(e, sizeof e, "xe_sqrt(%s)", x); break;
        case 48: fmtb(e, sizeof e, "sin(%s)", x); break;
        case 49: fmtb(e, sizeof e, "cos(%s)", x); break;
        case 25: fmtb(e, sizeof e, "%s - %s", x, y); break;
        default: fmtb(e, sizeof e, "%s - ps_prev", x); break;   /* 26 */
        }
        mk(g, out, e);
    }
    return 1;
}

static void dest(Gen* g, const XvcXenosAlu* a, int scalar, char* out) {
    if (a->exp && g->vs) {
        int n = a->vdst;
        if (n == 62) { strcpy(out, "oPos"); return; }
        if (n == 63) why(g, "export to oPts");
        else if (n >= 16) why(g, "export to o%d", n);
        g->exports[n & 63] = 1;
        fmtb(out, 16, "o%d", n);
        return;
    }
    if (a->exp) {
        int n = a->vdst;
        if (xvc_xenos2cg_drop_oc && n >= 1 && n <= 3) { g->dropped |= 1 << n; out[0] = 0; return; }   /* put() skips an empty name */
        if (n != 0) {
            char nm[16];
            if (n < 4) fmtb(nm, sizeof nm, "oC%d", n); else if (n == 61) strcpy(nm, "oDepth"); else fmtb(nm, sizeof nm, "o%d", n);
            why(g, "export to %s", nm);
        }
        strcpy(out, "oC0");
        return;
    }
    if (a->vrel) why(g, "relative destination");
    {
        int r = scalar ? a->sdst : a->vdst;
        g->written[r] = 1;
        fmtb(out, 16, "r%d", r);
    }
}

/* dst = v; under a select dst keeps its value where the predicate is off. Never a blend: v may be inf or nan there */
static void set(Gen* g, const char* dst, const char* v) {
    if (g->sel) emit(g, "%s = %s ? %s : %s;", dst, g->sel, v, dst); else emit(g, "%s = %s;", dst, v);
}

static void put(Gen* g, const char* dst, int mask, S96 const* vals, const char* one, int clamp) {
    int k;
    if (!dst[0]) return;
    for (k = 0; k < 4; k++) {
        const char* v;
        if (!(mask >> k & 1)) continue;
        v = vals ? vals[k] : one;
        {
            char d[24], e[128];
            fmtb(d, sizeof d, "%s.%c", dst, XYZW[k]);
            fmtb(e, sizeof e, clamp ? "saturate(%s)" : "%s", v);
            set(g, d, e);
        }
    }
}

/* what pred_close takes: 0 = nothing opened, 1 = an if, 2 = a select */
static int pred_open(Gen* g, int on, int cond, int sel) {
    const char* name = cond ? "xe_p" : "!xe_p";
    if (!on || cond == g->inif) return 0;   /* the block around it has the same condition */
    g->pred_used = 1;
    g->level++;
    if (sel && !g->vs && !g->sel) { g->sel = name; g->selects = 1; return 2; }
    emit(g, "if (%s) {", name);
    strcat(g->ind, "    ");
    return 1;
}
static void pred_close(Gen* g, int how) {
    if (how) g->level--;
    if (how == 1) {
        g->ind[strlen(g->ind) - 4] = 0;
        emit(g, "}");
    } else if (how) g->sel = NULL;
}

static int blk_fetch(const Blk* b, int j) { return b->seq >> (2 * j) & 1; }

/* the instructions of these blocks (one condition) may run always; counts their texture reads */
static int can_select(Gen* g, const XvcXenosIns* u, const Blk* b, int nb) {
    int i, j, nt = 0, na = 0;
    if (g->vs) return 0;
    for (i = 0; i < nb; i++)
        for (j = 0; j < b[i].count; j++) {
            const XvcXenosIns* p = &u[b[i].addr + j];
            if (blk_fetch(&b[i], j)) { nt++; continue; }
            na++;
            if ((p->d[0] >> 26 & 0x3F) == 23 || p->d[1] >> 30) return 0;   /* a0: the index may be out of range */
        }
    if (g->plain || na > MAX_SEL_ALU || nt > MAX_SEL_TEX || g->sel_tex + nt * g->turns > MAX_SEL_TEX_ALL) return 0;
    g->sel_tex += nt * g->turns;
    return 1;
}
static int can_select1(Gen* g, const XvcXenosIns* ins, int is_fetch) {
    Blk b = {0, 0, 0, 1, 0};
    b.seq = is_fetch;
    return g->inif < 0 && can_select(g, ins, &b, 1);
}

static void alu_ins(Gen* g, const XvcXenosIns* ins) {
    XvcXenosAlu a;
    int vm, sm, one = 0, zero = 0, has_v = 0, has_s = 0, how;
    S96 vr[4], sr;
    char dn[16];
    xvc_xenos_alu_decode(&a, ins);
    vm = a.vmask; sm = a.smask;
    if (a.exp) {
        one = vm & sm;
        zero = ((ins->d[0] >> 14) & 1) ? (15 & ~(vm | sm)) : 0;
        vm = vm & ~one;
        sm = sm & ~(a.vmask & a.smask);
    } else if ((ins->d[0] >> 14) & 1) {
        why(g, "relative destination");
    }
    if (a.sop == 50 && sm) why(g, "retain_prev with a write mask");
    how = pred_open(g, a.ispred, a.pred, a.ispred && can_select1(g, ins, 0));
    g->setp_t[0] = 0;
    /* unread: every component the vector half of this export would write is the constant 1, its operands are never used */
    if ((a.vmask || a.vop >= 20) && !(g->unread && a.exp && a.vop <= 17 && !vm)) has_v = vec(g, &a, ins, vr);
    if (a.sop != 50) has_s = sca(g, &a, ins, sr);
    if (g->nwhy) return;
    if (!a.exp) {   /* a predicated write proves nothing; both results were computed from the registers before the instruction */
        int plain = !g->level, mv[4], ms = plain && !a.sclamp ? m_sca(g, &a, ins) : 0, k;
        for (k = 0; k < 4; k++) mv[k] = plain && !a.vclamp ? m_vec(g, &a, ins, k) : 0;
        for (k = 0; k < 4; k++)
            if (vm >> k & 1) g->mult[a.vdst][k] = (uint8_t)mv[k];
        for (k = 0; k < 4; k++)
            if (sm >> k & 1) g->mult[a.sdst][k] = (uint8_t)ms;
        if (has_v && vm) g->wmask[a.vdst] |= (uint8_t)vm;   /* both halves have read their operands by now */
        if (has_s && sm) g->wmask[a.sdst] |= (uint8_t)sm;
    }
    if (one || zero) {
        dest(g, &a, 0, dn);
        put(g, dn, one, NULL, "1.0", 0);
        put(g, dn, zero, NULL, "0.0", 0);
    }
    if (has_v && vm) { dest(g, &a, 0, dn); put(g, dn, vm, vr, NULL, a.vclamp); }
    if (has_s && sm) {
        S96 sv[4];
        int k;
        for (k = 0; k < 4; k++) strcpy(sv[k], sr);
        dest(g, &a, 1, dn);
        put(g, dn, sm, sv, NULL, a.sclamp);
    }
    if (has_s) set(g, "ps_prev", sr);
    if (g->setp_t[0]) emit(g, "xe_p = xe_p %s %s == 0.0;", g->sel[0] == '!' ? "||" : "&&", g->setp_t);   /* last: the writes above are under the old predicate */
    pred_close(g, how);
}

static const char* usage_name(int u, char* buf);
/* the last two (skinning) are accepted only in a program that indexes a constant array with a0; each one shares its engine attribute
   slot with the attribute named in the last column, so the two cannot be used together */
enum { NATTR = 10, ATTR_SKIN = 8 };
static const struct { int usage, idx; const char *name, *type; int n; const char* clash; } ATTR[NATTR] = {
    {0, 0, "aPos", "float3", 3, 0}, {0, 1, "aPos1", "float3", 3, 0}, {3, 0, "aNormal", "float3", 3, 0}, {3, 1, "aNormal1", "float3", 3, 0},
    {5, 0, "aTex", "float2", 2, 0}, {5, 1, "aTex1", "float2", 2, 0}, {10, 0, "aColor", "float4", 4, 0}, {10, 1, "aColor1", "float4", 4, 0},
    {1, 0, "aBlendWeight", "float4", 4, "aNormal1"}, {2, 0, "aBlendIndices", "float4", 4, "aTex1"}};
static int has_attr(const Gen* g, const char* name) {
    int i;
    for (i = 0; i < g->nattr; i++)
        if (!strcmp(g->attr[i].name, name)) return 1;
    return 0;
}
/* the refusals of a0 programs that need the whole program (empty = none) */
static const char* skin_refused(const Gen* g) {
    int i, j, bad = !g->a0used;
    for (i = ATTR_SKIN; i < NATTR; i++) bad = bad || (has_attr(g, ATTR[i].name) && has_attr(g, ATTR[i].clash));
    if (g->skin[0] && bad) return g->skin;
    for (i = 0; g->a0used && i < g->nct; i++) {
        if (g->ct[i].set != 2 || g->ct[i].elems < 2) continue;
        for (j = 0; j < g->nuni; j++)
            if (!strcmp(g->uni[j].name, g->ct[i].name)) break;
        if (j == g->nuni) return "relative constant addressing";   /* an array nothing names: it may be read through an index into another one */
    }
    return "";
}

/* vertex fetch: the effect file names it by instruction address in the input table; only the destination swizzle has meaning */
static void vfetch(Gen* g, const XvcXenosIns* ins, int addr) {
    uint32_t d0 = ins->d[0], d1 = ins->d[1];
    int usage, idx, ai = -1, i, k, dst, dsw[4], need = 0, n;
    char usn[24], ty[16];
    if (addr < 0 || addr >= 256 || !g->meta->has_vin[addr]) { why(g, "vertex fetch that is not in the input table"); return; }
    usage = g->meta->vin_usage[addr]; idx = g->meta->vin_idx[addr];
    if (((d0 >> 5) & 0x3F) || (d1 >> 12)) { why(g, "vertex fetch options (index register, predicate or a bound stream)"); return; }
    for (i = 0; i < NATTR; i++)
        if (ATTR[i].usage == usage && ATTR[i].idx == idx) ai = i;
    if (ai >= ATTR_SKIN && !g->skin[0])
        fmtb(g->skin, sizeof g->skin, "vertex input %s%d (the engine has no attribute for it)", usage_name(usage, usn), idx);
    if (ai < 0) { why(g, "vertex input %s%d (the engine has no attribute for it)", usage_name(usage, usn), idx); return; }
    dst = (d0 >> 12) & 0x3F;
    for (k = 0; k < 4; k++) dsw[k] = (d1 >> (3 * k)) & 7;
    for (k = 0; k < 4; k++)
        if (dsw[k] == 6) { why(g, "vertex fetch swizzle"); return; }
    for (k = 0; k < 4; k++)
        if (dsw[k] < 4 && dsw[k] + 1 > need) need = dsw[k] + 1;
    n = ATTR[ai].n; strcpy(ty, ATTR[ai].type);
    if (usage == 5 && need > 2) {
        if (!g->wide) {
            why(g, "vertex input TEXCOORD%d read as %d components (wide attribute not verified on the Vita)", idx, need);
            return;
        }
        strcpy(ty, "float4"); n = 4;
    }
    for (i = 0; i < g->nattr; i++)
        if (!strcmp(g->attr[i].name, ATTR[ai].name)) break;
    if (i == g->nattr) {
        fmtb(g->attr[i].name, 16, "%s", ATTR[ai].name); fmtb(g->attr[i].type, 16, "%s", ty); g->attr[i].n = n; g->nattr++;
    } else if (n > g->attr[i].n) {
        fmtb(g->attr[i].type, 16, "%s", ty); g->attr[i].n = n;
    }
    g->written[dst] = 1;
    for (k = 0; k < 4; k++)
        if (dsw[k] != 7) g->mult[dst][k] = 0;
    for (k = 0; k < 4; k++) {
        int s = dsw[k];
        if (s < 4) {   /* D3D fill for components the vertex data does not have: (0, 0, 0, 1) */
            if (s < n || usage == 5) emit(g, "r%d.%c = %s.%c;", dst, XYZW[k], ATTR[ai].name, XYZW[s]);
            else emit(g, "r%d.%c = %s;", dst, XYZW[k], s == 3 ? "1.0" : "0.0");
        } else if (s == 4 || s == 5) {
            emit(g, "r%d.%c = %s;", dst, XYZW[k], s == 4 ? "0.0" : "1.0");
        }
    }
}

/* a fetch result t through the destination swizzle: 0-3 = component, 4 = 0, 5 = 1, else the register keeps its value */
static void fetch_out(Gen* g, const XvcXenosFetch* f, const char* t) {
    int k;
    g->written[f->dst] = 1;
    for (k = 0; k < 4; k++) {
        int sel = f->dsw[k];
        char d[16], v[24];
        if (sel > 5) continue;
        g->wmask[f->dst] |= (uint8_t)(1 << k);
        fmtb(d, sizeof d, "r%d.%c", f->dst, XYZW[k]);
        if (sel < 4) fmtb(v, sizeof v, "%s.%c", t, XYZW[sel]); else strcpy(v, sel == 4 ? "0.0" : "1.0");
        set(g, d, v);
    }
}

static void fetch_ins(Gen* g, const XvcXenosIns* ins, int addr) {
    XvcXenosFetch f;
    uint32_t d0 = ins->d[0], d1 = ins->d[1], d2 = ins->d[2];
    const XvcXenosParam* s;
    int pred, how, dim, options, cube, top = xvc_xenos2cg_units8 ? XVC_XENOS_UNITS - 1 : 3;
    char sn[16], t[16], uname[16];
    if (g->vs && (d0 & 0x1F) == 0) { vfetch(g, ins, addr); return; }
    xvc_xenos_fetch_decode(&f, ins);
    if (f.op == 18 && xvc_xenos2cg_gradients) {   /* FW: FW-XVC-GRADIENTS: getGradients, XZ = ddx(source.xy), YW = ddy(source.xy) */
        if (g->vs) { why(g, "getGradients in a vertex program"); return; }
        if ((d1 >> 31) & 1) { why(g, "predicated getGradients"); return; }
        rreg(g, f.src, 1 << f.ssw[0] | 1 << f.ssw[1], sn);
        fmtb(t, sizeof t, "t%d", g->tmp++);
        emit(g, "float4 %s = float4(ddx(%s.%c), ddy(%s.%c), ddx(%s.%c), ddy(%s.%c));", t, sn, XYZW[f.ssw[0]], sn, XYZW[f.ssw[0]],
             sn, XYZW[f.ssw[1]], sn, XYZW[f.ssw[1]]);
        fetch_out(g, &f, t);
        return;
    }
    if (f.op != 1) { why(g, "fetch op %d", f.op); return; }
    if (g->vs) { why(g, "texture fetch in a vertex program"); return; }
    s = g->samp[f.cnst];
    dim = (int)((d2 >> 14) & 3);
    options = ((d0 >> 25) & 1) || (d2 & 1) || ((d2 >> 1) & 0x7F) || ((d2 >> 16) & 0x7FFF) || ((d1 >> 12) & 0x7FFFF) != 0x1F1FF;
    cube = dim == 3 && s && (s->type == 9 || s->type == 14) && f.cnst <= top && !options;
    if (dim != 1 && !cube) { why(g, "texture fetch is not 2D"); return; }
    if (options) { why(g, "texture fetch options (lod, offset, filter override or unnormalised)"); return; }
    if (!s) { why(g, "texture fetch from sampler register %d not in the constant table", f.cnst); return; }
    if (f.cnst > top) { why(g, "sampler register %d (the engine has texture units 0-%d)", f.cnst, top); return; }
    if (s->type != 7 && s->type != 12 && !cube) { why(g, "sampler %s is not 2D", s->name); return; }
    fmtb(g->used_s[f.cnst], 64, "%s", s->name);
    g->used_has[f.cnst] = 1;
    if (f.cnst == 0) strcpy(uname, "TextureSampler"); else fmtb(uname, sizeof uname, "xe_s%d", f.cnst);
    pred = (d1 >> 31) & 1;
    how = pred_open(g, pred, (d2 >> 31) & 1, pred && can_select1(g, ins, 1));
    rreg(g, f.src, 1 << f.ssw[0] | 1 << f.ssw[1] | (cube ? 1 << f.ssw[2] : 0), sn);
    fmtb(t, sizeof t, "t%d", g->tmp++);
    if (cube) {
        g->cube |= 1 << f.cnst;
        emit(g, "float4 %s = texCUBE(%s, xe_cube_dir(%s.%c, %s.%c, %s.%c));", t, uname, sn, XYZW[f.ssw[0]], sn, XYZW[f.ssw[1]], sn, XYZW[f.ssw[2]]);
    } else emit(g, "float4 %s = tex2D(%s, float2(%s.%c, %s.%c));", t, uname, sn, XYZW[f.ssw[0]], sn, XYZW[f.ssw[1]]);
    fetch_out(g, &f, t);
    pred_close(g, how);
}

/* ---- program */
/* an instruction that may index with the loop counter (aL): only the exec blocks outside loops ignore these bits */
static int loop_relative(int is_fetch, const XvcXenosIns* ins) {
    uint32_t d0 = ins->d[0], d1 = ins->d[1], d2 = ins->d[2];
    if (is_fetch) return (int)((d0 >> 11 | d0 >> 18) & 1);
    return (d1 >> 30) || (d0 >> 6 & 1) || (!(d0 >> 15 & 1) && (d0 >> 14 & 1)) || ((d2 >> 31 & 1) && (d2 >> 22 & 1))
        || ((d2 >> 30 & 1) && (d2 >> 14 & 1)) || ((d2 >> 29 & 1) && (d2 >> 6 & 1));
}

/* xenos2cg._loop_table: the program's own count of a loop constant, 0 when it has none or the game can set it (an int4 parameter covers it) */
static int loop_count(const Gen* g, int id) {
    int i;
    if (g->vs) return 0;
    for (i = 0; i < g->nct; i++) {
        const XvcXenosParam* q = &g->ct[i];
        if (q->set == 1 && ((id >= q->ridx && id - q->ridx < q->rcnt) || (id - 16 >= q->ridx && id - 16 - q->ridx < q->rcnt))) return 0;
    }
    return g->meta->loop[id];
}

static int exec_blocks(Gen* g, const XvcXenosIns* u, int nu, Blk* out, int* nout) {
    uint64_t* w = (uint64_t*)FX_MALLOC(sizeof(uint64_t) * (size_t)(2 * nu + 2));
    struct { int at, addr, id, count; } st[MAX_LOOP_NEST];   /* the open loops */
    int n, i, j, nb = 0, depth = 0, first = 0;
    if (!w) { g->oom = 1; return 0; }
    n = xvc_xenos_cf_words(u, nu, w);
    for (i = 0; i < n; i++) {
        int opc = (int)((w[i] >> 44) & 0xF), bad = opc == 3 || opc == 4 || (opc >= 9 && opc != 12);
        int addr = (int)(w[i] & 0x1FFF), id = (int)((w[i] >> 16) & 0x1F);
        if (opc == 7 || opc == 8) {
            uint64_t known = (uint64_t)0xF << 44 | 0x1F << 16 | 0x1FFF;
            if (opc == 8) known |= (uint64_t)1 << 42 | 1 << 21;
            if (!first) first = opc;   /* a loop form that is not handled is refused by the program's first loop word */
            bad = (w[i] & ~known) != 0;   /* is_repeat, address mode, unknown */
        }
        if (opc == 7 && !bad) {
            int cnt = loop_count(g, id), turns = cnt;
            for (j = 0; j < depth; j++) turns *= st[j].count;
            bad = cnt < 1 || depth >= MAX_LOOP_NEST || turns > MAX_LOOP_TURNS;
            if (!bad) {
                st[depth].at = i; st[depth].addr = addr; st[depth].id = id; st[depth].count = cnt; depth++;
                memset(&out[nb], 0, sizeof out[nb]);
                out[nb].kind = 1; out[nb].count = cnt; nb++;
            }
        } else if (opc == 8 && !bad) {
            bad = !depth || addr != st[depth - 1].at + 1 || i + 1 != st[depth - 1].addr || id != st[depth - 1].id;
            if (!bad) {
                depth--;
                memset(&out[nb], 0, sizeof out[nb]);
                out[nb].kind = 2; out[nb].cond = (w[i] >> 21 & 1) ? (int)(w[i] >> 42 & 1) : -1; nb++;
            }
        }
        if (depth && (opc == 2 || opc == 6)) bad = 1;
        if (depth && (opc == 1 || opc == 5))
            for (j = 0; j < (int)((w[i] >> 12) & 7); j++) {
                int a = (int)(w[i] & 0xFFF) + j;
                if (a < nu && loop_relative((int)(w[i] >> (16 + 2 * j) & 1), &u[a])) bad = 1;
            }
        if (bad) {
            why(g, "control flow %s", CF_N[first ? first : opc]);
            free(w);
            return 0;
        }
        if (opc >= 1 && opc <= 6) {
            Blk* b = &out[nb++];
            b->kind = 0;
            b->cond = (opc == 5 || opc == 6) ? (int)((w[i] >> 42) & 1) : -1;
            b->addr = (int)(w[i] & 0xFFF);
            b->count = (int)((w[i] >> 12) & 7);
            b->seq = (int)((w[i] >> 16) & 0xFFF);
            if (opc == 2 || opc == 6) { *nout = nb; free(w); return 1; }
        }
    }
    if (first) why(g, "control flow %s", CF_N[first]); else why(g, "no exec_end");
    free(w);
    return 0;
}

/* ---- loops written out (xenos2cg._Unroll): every loop whose exit the literal constants decide, by following the values that are known */
typedef struct { double r[64][4], ps; int p, n; } Known;   /* NAN and p -1 = unknown; n: instructions written so far */
typedef struct { const XvcXenosMeta* meta; const XvcXenosIns* u; Known k; Blk* out; int nout; Sb* notes; int done; } Unroll;   /* done: a loop was written out */

static double k_dom(double v) {   /* v when float and double arithmetic agree on it (a multiple of 1/256 up to 65536), else unknown */
    return fabs(v) <= 65536.0 && v * 256.0 == floor(v * 256.0) ? v : NAN;
}
static double k_lit(const Unroll* s, int r, int c, const XvcXenosIns* ins) {
    return s->meta->has_lit[r] && !(ins->d[1] >> 30) ? k_dom((double)s->meta->lit[r][c]) : NAN;
}
static double k_src(const Unroll* s, const XvcXenosAlu* a, const XvcXenosIns* ins, int i, int k) {
    int r = a->reg[i], c = ((a->swz[i] >> (2 * k)) + k) & 3;
    double v = a->sel[i] ? s->k.r[r & 0x3F][c] : k_lit(s, r, c, ins);
    if (a->sel[i] ? r & 0x80 : a->absc) v = fabs(v);
    return a->neg[i] ? -v : v;
}
static double k_op(char op, double x, double y) {
    if (isnan(x) || isnan(y)) return NAN;
    switch (op) {
    case '+': return k_dom(x + y);
    case '-': return k_dom(x - y);
    case '*': return k_dom(x * y);
    case 'M': return x >= y ? x : y;
    case 'm': return x < y ? x : y;
    case '=': return x == y;
    case '>': return x > y;
    case 'g': return x >= y;
    default: return x != y;   /* '!' */
    }
}
static double k_sat(double v, int on) { return !on || isnan(v) ? v : v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v; }

/* one instruction; not sure = it runs or not: what it writes becomes unknown */
static void k_step(Unroll* s, int is_fetch, const XvcXenosIns* ins, int sure) {
    static const char VOP[] = "+*Mm=>g!";
    static const char SOP[] = "++**\0Mm=>g!\0\0\0\0\0\0\0\0\0\0\0\0\0\0--=!>g";   /* by op; 0: the result is unknown */
    XvcXenosAlu a;
    double vr[4], sr = NAN;
    int k, op, p = s->k.p, pred, cond;
    xvc_xenos_alu_decode(&a, ins);
    pred = is_fetch ? (int)(ins->d[1] >> 31 & 1) : a.ispred;
    cond = is_fetch ? (int)(ins->d[2] >> 31 & 1) : a.pred;
    if (pred) {
        if (p < 0) sure = 0;
        else if (p != cond) return;
    }
    if (is_fetch) {
        XvcXenosFetch f;
        xvc_xenos_fetch_decode(&f, ins);
        for (k = 0; k < 4; k++)
            if (f.dsw[k] != 7) s->k.r[f.dst][k] = !sure ? NAN : f.dsw[k] == 4 ? 0.0 : f.dsw[k] == 5 ? 1.0 : NAN;
        return;
    }
    for (k = 0; k < 4; k++) {
        vr[k] = NAN;
        if (!(a.vmask >> k & 1) || (a.vop > 7 && a.vop != 11)) continue;
        vr[k] = k_op(a.vop == 11 ? '*' : VOP[a.vop], k_src(s, &a, ins, 1, k), k_src(s, &a, ins, 2, k));
        if (a.vop == 11) vr[k] = k_op('+', vr[k], k_src(s, &a, ins, 3, k));
    }
    op = a.sop;
    if (xvc_xenos2cg_predpush && ((a.vop >= 20 && a.vop <= 23) || (op >= 31 && op <= 34))) p = -1;   /* FW: FW-XVC-PREDPUSH: not tracked */
    if (op >= 42 && op <= 47) {
        int s3 = a.swz[3];
        double x = k_lit(s, a.reg[3], ((s3 >> 6) - 1) & 3, ins), y = s->k.r[(s3 & 0x3C) | (a.sel[3] << 1) | (op & 1)][s3 & 3];
        sr = k_op(op < 44 ? '*' : op < 46 ? '+' : '-', a.neg[3] ? -x : x, a.neg[3] ? -y : y);
    } else if (op <= 30 && SOP[op]) {
        double x = k_src(s, &a, ins, 3, SCA_A), y = k_src(s, &a, ins, 3, 3 - SCA_A);
        if (op == 1 || op == 3 || op == 26) y = s->k.ps;
        else if ((op >= 8 && op <= 10) || op >= 27) y = 0.0;
        sr = k_op(SOP[op], x, y);
        if (op >= 27) {
            p = isnan(sr) ? -1 : sr == 1.0;
            sr = 1.0 - sr;
        }
    }
    if (!a.exp) {
        for (k = 0; k < 4; k++)
            if (a.vmask >> k & 1) s->k.r[a.vdst][k] = sure ? k_sat(vr[k], a.vclamp) : NAN;
        for (k = 0; k < 4; k++)
            if (a.smask >> k & 1) s->k.r[a.sdst][k] = sure ? k_sat(sr, a.sclamp) : NAN;
    }
    if (op != 50) s->k.ps = sure ? sr : NAN;
    s->k.p = !sure && ((op >= 27 && op <= 30) || (xvc_xenos2cg_predpush && ((a.vop >= 20 && a.vop <= 23) || (op >= 31 && op <= 34)))) ? -1 : p;
}

static int writes(const Unroll* s, const Blk* b, int lo, int hi) {   /* a scalar op of lo..hi is in the block */
    int j;
    for (j = 0; j < b->count; j++) {
        int op = (int)(s->u[b->addr + j].d[0] >> 26 & 0x3F);
        if (!blk_fetch(b, j) && op >= lo && op <= hi) return 1;
        if (xvc_xenos2cg_predpush && lo == 27 && !blk_fetch(b, j)) {   /* FW: FW-XVC-PREDPUSH: the other predicate writers */
            XvcXenosAlu a;
            xvc_xenos_alu_decode(&a, &s->u[b->addr + j]);
            if ((a.vop >= 20 && a.vop <= 23) || (op >= 31 && op <= 34)) return 1;
        }
    }
    return 0;
}

static const char OVER[] = "over 256 instructions written out";   /* MAX_UNROLL */
static const char* k_turns(Unroll* s, int n, const Blk* body, int nb, int end);

/* NULL, or (trial only) why the loop around these blocks cannot be written out */
static const char* k_walk(Unroll* s, const Blk* blk, int nblk, int trial) {
    int i = 0, j;
    while (i < nblk) {
        const Blk* b = &blk[i];
        int known;
        if (b->kind == 1) {
            int e = i + 1, deep = 0, q;
            const char* no;
            while (blk[e].kind != 2 || deep) { deep += blk[e].kind == 1 ? 1 : blk[e].kind == 2 ? -1 : 0; e++; }
            no = k_turns(s, b->count, b + 1, e - i - 1, blk[e].cond);
            if (no && trial) return no == OVER ? no : "a loop inside it is kept";
            if (no) {
                sb_fmt(s->notes, "%s%d turns (%s)", s->notes->n ? ", " : "", b->count, no);
                for (q = i + 1; q < e; q++)   /* from here on: true at the start of every turn */
                    for (j = 0; !blk[q].kind && j < blk[q].count; j++) { s->k.p = -1; k_step(s, blk_fetch(&blk[q], j), &s->u[blk[q].addr + j], 0); }
                s->k.p = -1; s->k.ps = NAN;
                s->out[s->nout++] = *b;
                k_walk(s, b + 1, e - i - 1, 0);
                s->out[s->nout++] = blk[e];
            } else if (!trial) s->done = 1;
            i = e + 1;
            continue;
        }
        i++;
        known = b->cond >= 0 && s->k.p >= 0;
        if (trial && !b->count) continue;
        s->out[s->nout] = *b;
        if (trial && known && !writes(s, b, 27, 30)) {   /* decided too: no test, or nothing but the names it writes */
            if (s->k.p == b->cond) s->out[s->nout].cond = -1; else s->out[s->nout].kind = 3;
        }
        s->nout++;
        s->k.n += b->count;
        if (trial && s->k.n > MAX_UNROLL) return OVER;
        if (!known || s->k.p == b->cond) {
            int sure = b->cond < 0 || known;
            for (j = 0; j < b->count; j++) k_step(s, blk_fetch(b, j), &s->u[b->addr + j], sure);
        }
    }
    return NULL;
}

static const char* k_turns(Unroll* s, int n, const Blk* body, int nb, int end) {
    Known save = s->k;
    int nout = s->nout, t;
    const char* no = NULL;
    for (t = 0; t < nb; t++)
        if (!body[t].kind && writes(s, &body[t], 23, 23)) return "it writes the address register";
    for (t = 0; t < n; t++) {
        no = k_walk(s, body, nb, 1);
        if (!no && end >= 0 && s->k.p < 0) no = "its exit is only known in the pixel";
        if (no || (end >= 0 && s->k.p == end)) break;
    }
    if (no) { s->k = save; s->nout = nout; }
    return no;
}

static void run_blocks(Gen* g, const XvcXenosIns* u, const Blk* blk, int nblk) {
    int b, j, depth = 0, how = 0, turns[MAX_LOOP_NEST + 1] = {1};
    for (b = 0; b < nblk; b++) {
        int cond = blk[b].cond;
        if (blk[b].kind == 3) {   /* never runs; its registers stay declared as they are when it is written */
            for (j = 0; j < blk[b].count; j++) {
                XvcXenosAlu a;
                if (blk_fetch(&blk[b], j)) { g->written[u[blk[b].addr + j].d[0] >> 12 & 0x3F] = 1; continue; }
                xvc_xenos_alu_decode(&a, &u[blk[b].addr + j]);
                if (!a.exp && a.vmask) g->written[a.vdst] = 1;
                if (!a.exp && a.smask) g->written[a.sdst] = 1;
            }
            continue;
        }
        if (blk[b].kind == 1) {
            turns[depth + 1] = turns[depth] * blk[b].count;
            g->turns = turns[depth + 1];
            g->level++;
            emit(g, "for (int xe_i%d = 0; xe_i%d < %d; xe_i%d++) {", depth, depth, blk[b].count, depth);
            strcat(g->ind, "    ");
            g->loops = ++depth;
            continue;
        }
        if (blk[b].kind == 2) {   /* the hardware leaves the loop when the predicate equals the word's condition */
            if (cond >= 0) { g->pred_used = 1; emit(g, "if (%sxe_p) break;", cond ? "" : "!"); }
            pred_close(g, 1);
            g->loops = --depth;
            g->turns = turns[depth];
            continue;
        }
        if (cond >= 0 && !(!g->vs && b && !blk[b - 1].kind && blk[b - 1].cond == cond)) {   /* blocks in a row with the same condition are one */
            int e = b + 1;
            while (!g->vs && e < nblk && !blk[e].kind && blk[e].cond == cond) e++;
            how = pred_open(g, 1, cond, can_select(g, u, &blk[b], e - b));
            if (!g->vs) g->inif = cond;
        }
        g->setp = 0;
        for (j = 0; j < blk[b].count; j++) {
            if (blk_fetch(&blk[b], j)) fetch_ins(g, &u[blk[b].addr + j], blk[b].addr + j);
            else alu_ins(g, &u[blk[b].addr + j]);
            if (g->nwhy) return;
        }
        if (cond >= 0 && g->setp) { why(g, "predicate written inside a predicated block"); return; }
        if (cond >= 0 && !(!g->vs && b + 1 < nblk && !blk[b + 1].kind && blk[b + 1].cond == cond)) {
            g->inif = -1;
            pred_close(g, how);
        }
    }
}

/* nalu, nfetch: of the microcode, before loops are written out */
static void run(Gen* g, const XvcXenosIns* u, int nu, const Blk* blk, int nblk, int* nalu, int* nfetch) {
    int b, j;
    *nalu = *nfetch = 0;
    g->setp = g->pred_used = 0;
    g->turns = 1;
    g->inif = -1;
    for (b = 0; b < nblk; b++)
        for (j = 0; !blk[b].kind && j < blk[b].count; j++) {
            if (blk[b].addr + j >= nu) { why(g, "ucode address out of range"); return; }
            if (blk_fetch(&blk[b], j)) (*nfetch)++; else (*nalu)++;
        }
    if (g->vs) run_blocks(g, u, blk, nblk);
    else if (g->plain) {
        for (b = 0; b < nblk; b++)
            if (blk[b].kind == 1) sb_fmt(&g->kept, "%s%d turns (over %d characters written out)", g->kept.n ? ", " : "", blk[b].count, (int)MAX_FLAT_TEXT);
        run_blocks(g, u, blk, nblk);
    } else {
        Unroll* s = (Unroll*)FX_CALLOC(1, sizeof(Unroll));
        if (!s) { g->oom = 1; return; }
        s->out = (Blk*)FX_MALLOC(sizeof(Blk) * (size_t)(nblk + MAX_UNROLL + 8));   /* a written-out block has an instruction at least */
        if (!s->out) { g->oom = 1; free(s); return; }
        s->meta = g->meta; s->u = u; s->notes = &g->kept;
        for (b = 0; b < 64; b++) for (j = 0; j < 4; j++) s->k.r[b][j] = NAN;
        s->k.ps = NAN; s->k.p = -1;
        k_walk(s, blk, nblk, 0);
        g->unrolled = s->done;
        run_blocks(g, u, s->out, s->nout);
        free(s->out);
        free(s);
    }
}

static int cmp_why(const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); }

static char* reasons_text(Gen* g) {   /* sorted unique reasons, one per line; NULL = out of memory (g->oom) */
    Sb s = {0, 0, 0, 0};
    int i;
    s.oom = &g->oom;
    qsort(g->why, (size_t)g->nwhy, sizeof g->why[0], cmp_why);
    for (i = 0; i < g->nwhy; i++)
        if (!i || strcmp(g->why[i], g->why[i - 1])) { sb_add(&s, g->why[i]); sb_add(&s, "\n"); }
    if (!s.p) sb_add(&s, "");
    if (g->oom) { free(s.p); return NULL; }
    return s.p;
}

static const char* usage_name(int u, char* buf) {
    if (u >= 0 && u < 14) return USAGE_N[u];
    fmtb(buf, 24, "usage%d", u);
    return buf;
}

static int cmp_uni(const void* a, const void* b) { return strcmp(((const Uni*)a)->name, ((const Uni*)b)->name); }

/* ---- FW: FW-XENOS2CG-LINEAR: texture coordinates that are linear over the screen (class _Linear of xenos2cg.py). Classes: 0 constant, 1 linear,
 * -1 not known. Text of a register component is one name or number under 32 characters; "" = not known. */
enum { MAX_LIFT = 9 };
typedef struct {
    const Gen* g;
    signed char* tc; char** tt; int nt;          /* class and vertex text of temporary tN */
    char reg[65][4][32];                         /* [64][0] = ps_prev */
    const char *s, *last; int bad;               /* the parser's place, the end of the last token taken */
    char slot[MAX_LIFT][2][32]; int nslot;
    int* oom;                                    /* &g->oom */
} Lin;

static int id_char(int c) { return isalnum((unsigned char)c) || c == '_'; }
static const char* tok_end(const char* s) {
    if (isdigit((unsigned char)*s)) {
        while (id_char(*s) || *s == '.') s++;
        if (s[-1] == 'e' && (*s == '+' || *s == '-') && isdigit((unsigned char)s[1])) for (s++; isdigit((unsigned char)*s); s++) {}
        return s;
    }
    if (id_char(*s)) {
        while (id_char(*s)) s++;
        if (*s == '.' && id_char(s[1])) for (s++; id_char(*s); s++) {}
        return s;
    }
    if ((*s == '<' || *s == '>') && s[1] == '=') return s + 2;
    return *s ? s + 1 : s;
}
/* "<letter><number>.<xyzw>" -> 1 */
static int reg_comp(const char* s, const char* e, char letter, int* r, int* k) {
    const char* p = s + 1;
    int n = 0;
    if (*s != letter || !isdigit((unsigned char)*p)) return 0;
    for (; isdigit((unsigned char)*p); p++) if (n < 1000) n = n * 10 + (*p - '0');
    if (e - p != 2 || *p != '.' || !strchr(XYZW, p[1])) return 0;
    *r = n; *k = (int)(strchr(XYZW, p[1]) - XYZW);
    return 1;
}
/* the text slot of a register component or ps_prev; NULL = not such a name */
static char* lin_reg(Lin* l, const char* s, const char* e) {
    int r, k;
    if (e - s == 7 && !strncmp(s, "ps_prev", 7)) return l->reg[64][0];
    return reg_comp(s, e, 'r', &r, &k) && r < 64 ? l->reg[r][k] : NULL;
}
static int temp_no(const char* s, const char* e) {
    int n = 0;
    const char* p = s + 1;
    if (*s != 't' || p == e) return -1;
    for (; p < e; p++) { if (!isdigit((unsigned char)*p) || n > 100000000) return -1; n = n * 10 + (*p - '0'); }
    return n;
}
static int lin_atom(const Lin* l, const char* s, const char* e) {
    int n, k;
    if (isdigit((unsigned char)*s)) return 0;
    n = temp_no(s, e);
    if (n >= 0) return n < l->nt ? l->tc[n] : -1;
    if (reg_comp(s, e, 'c', &n, &k)) return n < 256 && l->g->cx_set[n] ? 0 : -1;
    if (e - s == 6 && (!strncmp(s, "aTex.x", 6) || !strncmp(s, "aTex.y", 6))) return 1;
    if (e - s == 8 && !strncmp(s, "aColor.", 7) && strchr(XYZW, s[7])) return 1;
    return -1;
}
static void lin_ws(Lin* l) { while (*l->s == ' ') l->s++; }
static int lin_eat(Lin* l, const char* w) {
    const char* e;
    lin_ws(l);
    e = tok_end(l->s);
    if (l->bad || (size_t)(e - l->s) != strlen(w) || strncmp(l->s, w, strlen(w))) return 0;
    l->s = l->last = e;
    return 1;
}
static int lin_sum(Lin* l);
static int lin_part(Lin* l, const char** a, size_t* n) {
    int c;
    lin_ws(l);
    *a = l->s;
    c = lin_sum(l);
    *n = l->bad ? 0 : (size_t)(l->last - *a);
    return c;
}
static int lin_unary(Lin* l) {
    const char *a, *b, *x, *y;
    size_t na, nb, nx, ny;
    int c, d;
    while (lin_eat(l, "-")) {}
    if (lin_eat(l, "(")) {
        c = lin_part(l, &a, &na);
        if (lin_eat(l, ">=") || lin_eat(l, "<=") || lin_eat(l, ">") || lin_eat(l, "<")) {   /* max / min of constants, or of one value with itself */
            d = lin_part(l, &b, &nb);
            if (!lin_eat(l, "?")) l->bad = 1;
            lin_part(l, &x, &nx);
            if (!lin_eat(l, ":")) l->bad = 1;
            lin_part(l, &y, &ny);
            if (l->bad) return 0;
#define SAME(p, q) (n##p == n##q && !strncmp(p, q, n##p))
            if (!((SAME(x, a) && SAME(y, b)) || (SAME(x, b) && SAME(y, a))) || (!SAME(a, b) && (c || d))) l->bad = 1;
#undef SAME
        }
        if (!lin_eat(l, ")")) l->bad = 1;
        return c;
    }
    lin_ws(l);
    if (l->bad || !id_char(*l->s)) { l->bad = 1; return 0; }
    a = l->s;
    l->s = l->last = tok_end(a);
    c = lin_atom(l, a, l->s);
    if (c < 0) { l->bad = 1; return 0; }
    return c;
}
static int lin_sum(Lin* l) {
    int c = 0;
    do {
        int p = lin_unary(l);
        while (lin_eat(l, "*")) {
            int d = lin_unary(l);
            if (p && d) l->bad = 1;
            p |= d;
        }
        c |= p;
    } while (lin_eat(l, "+") || lin_eat(l, "-"));
    return c;
}
static void sb_addn(Sb* s, const char* t, size_t n) {
    char b[256];
    sb_add(s, "");
    while (n) {
        size_t k = n < sizeof b - 1 ? n : sizeof b - 1;
        memcpy(b, t, k); b[k] = 0;
        sb_add(s, b); t += k; n -= k;
    }
}
/* a statement's right side s..e -> class and *text (malloc'ed) with the registers replaced; -1 and NULL = not known to be linear */
static int lin_value(Lin* l, const char* s, const char* e, char** text) {
    Sb o = {0, 0, 0, 0};
    int c;
    o.oom = l->oom;
    *text = NULL;
    sb_add(&o, "");
    while (s < e) {
        const char* t = tok_end(s);
        const char* r = lin_reg(l, s, t);
        if (r && !*r) { free(o.p); return -1; }
        if (r) sb_add(&o, r); else sb_addn(&o, s, (size_t)(t - s));
        s = t;
    }
    if (*l->oom) { free(o.p); return -1; }
    l->s = l->last = o.p; l->bad = 0;
    c = lin_sum(l);
    lin_ws(l);
    if (l->bad || *l->s) { free(o.p); return -1; }
    *text = o.p;
    return c;
}
/* the read "    float4 tN = tex2D(S, float2(rA.c, rB.c));" s..e -> its register texts; *samp = the sampler's name */
static int lin_read(Lin* l, const char* s, const char* e, const char** samp, size_t* nsamp, const char* k[2]) {
    const char *p = s + 11, *q;
    if (strncmp(s, "    float4 t", 12)) return 0;
    q = tok_end(p);
    if (temp_no(p, q) < 0 || strncmp(q, " = tex2D(", 9)) return 0;
    *samp = q + 9; p = tok_end(*samp); *nsamp = (size_t)(p - *samp);
    if (strncmp(p, ", float2(", 9)) return 0;
    p += 9; q = tok_end(p);
    if (*p != 'r' || !(k[0] = lin_reg(l, p, q)) || strncmp(q, ", ", 2)) return 0;
    p = q + 2; q = tok_end(p);
    if (*p != 'r' || !(k[1] = lin_reg(l, p, q))) return 0;
    return e - q == 3 && !strncmp(q, "));", 3);
}
static void lin_walk(Lin* l, const char* s, Sb* out) {
    for (; *s; ) {
        const char *nl = strchr(s, '\n'), *e = nl ? nl : s + strlen(s), *p = s + 4, *q, *samp, *k[2];
        size_t nsamp;
        int t = -1, i, base = !strncmp(s, "    ", 4) && s[4] != ' ';
        char *dst = NULL, *text;
        if (base) {
            if (!strncmp(p, "float ", 6)) { p += 6; t = temp_no(p, tok_end(p)); }
            else dst = lin_reg(l, p, tok_end(p));
        }
        q = base ? tok_end(p) : p;
        if ((t >= 0 || dst) && !strncmp(q, " = ", 3) && e > q + 3 && e[-1] == ';') {
            int c = lin_value(l, q + 3, e - 1, &text);
            if (t >= 0) {
                if (c >= 0 && t < l->nt) { l->tc[t] = (signed char)c; l->tt[t] = text; } else free(text);
            } else {
                dst[0] = 0;
                if (c >= 0 && strlen(text) < 32 && !*tok_end(text)) strcpy(dst, text);
                free(text);
            }
        } else if (base && lin_read(l, s, e, &samp, &nsamp, k)) {
            if (*k[0] && *k[1] && (strcmp(k[0], "aTex.x") || strcmp(k[1], "aTex.y")) &&
                (lin_atom(l, k[0], k[0] + strlen(k[0])) | lin_atom(l, k[1], k[1] + strlen(k[1])))) {
                for (i = 0; i < l->nslot; i++) if (!strcmp(l->slot[i][0], k[0]) && !strcmp(l->slot[i][1], k[1])) break;
                if (i == l->nslot && i < MAX_LIFT) { strcpy(l->slot[i][0], k[0]); strcpy(l->slot[i][1], k[1]); l->nslot++; }
                if (i < l->nslot) {
                    sb_addn(out, s, (size_t)(samp - s) + nsamp);
                    sb_fmt(out, ", xe_l%d);\n", i + 1);
                    s = nl ? nl + 1 : e;
                    continue;
                }
            }
        } else {   /* a block, a loop or a line inside one: what it writes is not known afterwards */
            for (p = s; p < e; p = q) {
                q = tok_end(p);
                dst = lin_reg(l, p, q);
                if (dst && !strncmp(q, " = ", 3)) dst[0] = 0;
            }
        }
        sb_addn(out, s, (size_t)(e - s));
        sb_add(out, "\n");
        s = nl ? nl + 1 : e;
    }
}
/* the temporaries and constant registers a text names */
static void lin_need(const Lin* l, const char* s, char* t_used, char* c_used) {
    for (; *s; s = tok_end(s)) {
        int n = temp_no(s, tok_end(s)), k;
        if (n >= 0 && n < l->nt) t_used[n] = 1;
        else if (reg_comp(s, tok_end(s), 'c', &n, &k) && n < 256) c_used[n] = 1;
    }
}
static int names(const char* s, const char* name) {   /* name is one of the identifiers of s */
    size_t n = strlen(name);
    const char* p = s;
    for (; (p = strstr(p, name)); p++)
        if ((p == s || !id_char(p[-1])) && !id_char(p[n])) return 1;
    return 0;
}
/* Cg text of the vertex program: sprite_v.cg plus the coordinates */
static char* lin_vertex(const Lin* l, const char* name) {
    const Gen* g = l->g;
    Sb o = {0, 0, 0, 0};
    char *t_used = (char*)FX_CALLOC((size_t)l->nt + 1, 1), c_used[256];
    int i, j, k;
    o.oom = l->oom;
    if (!t_used) { *l->oom = 1; return NULL; }
    memset(c_used, 0, sizeof c_used);
    for (i = 0; i < l->nslot; i++) for (k = 0; k < 2; k++) lin_need(l, l->slot[i][k], t_used, c_used);
    for (i = l->nt - 1; i >= 0; i--) if (t_used[i] && l->tt[i]) lin_need(l, l->tt[i], t_used, c_used);
    sb_fmt(&o, "// FW: generated by tools/xenos/xenos2cg.py for effect \"%s\": the engine's sprite_v.cg plus the texture coordinates of the pixel program that are linear over the screen.\n", name);
    sb_add(&o, "void main(float3 aPos, float4 aColor, float2 aTex, uniform float4 MatrixTransform[4], ");
    for (i = 0; i < g->nuni; i++) {   /* sorted by the caller */
        for (j = 0; j < 256; j++) {
            for (k = 0; c_used[j] && k < 4; k++) if (names(g->cx[j][k], g->uni[i].name)) break;
            if (c_used[j] && k < 4) break;
        }
        if (j == 256) continue;
        if (g->uni[i].count) sb_fmt(&o, "uniform %s %s[%d], ", g->uni[i].type, g->uni[i].name, g->uni[i].count);
        else sb_fmt(&o, "uniform %s %s, ", g->uni[i].type, g->uni[i].name);
    }
    sb_add(&o, "float4 out gl_Position : POSITION, float4 out vColor : COLOR0, float2 out vTex : TEXCOORD0");
    for (i = 1; i <= l->nslot; i++) sb_fmt(&o, ", float2 out xe_l%d : TEXCOORD%d", i, i);
    sb_add(&o, ")\n{\n    gl_Position = aPos.x * MatrixTransform[0] + aPos.y * MatrixTransform[1] + aPos.z * MatrixTransform[2] + MatrixTransform[3];\n"
               "    vColor = aColor;\n    vTex = aTex;\n");
    for (i = 0; i < 256; i++)
        if (c_used[i]) sb_fmt(&o, "    float4 c%d = float4(%s, %s, %s, %s);\n", i, g->cx[i][0], g->cx[i][1], g->cx[i][2], g->cx[i][3]);
    for (i = 0; i < l->nt; i++)
        if (t_used[i] && l->tt[i]) { sb_fmt(&o, "    float t%d = ", i); sb_add(&o, l->tt[i]); sb_add(&o, ";\n"); }
    for (i = 0; i < l->nslot; i++) sb_fmt(&o, "    xe_l%d = float2(%s, %s);\n", i + 1, l->slot[i][0], l->slot[i][1]);
    sb_add(&o, "}\n");
    free(t_used);
    if (*l->oom) { free(o.p); return NULL; }
    return o.p;
}
/* changes g->lines; -> number of coordinates moved, *vs = the vertex program (malloc'ed) when there is one. in_txt: "vTex", "vColor" per input */
static int lin_lift(Gen* g, const int* has, char (*in_txt)[16], const char* name, char** vs) {
    Lin* l = (Lin*)FX_CALLOC(1, sizeof(Lin));
    Sb out = {0, 0, 0, 0};
    int r, k, n;
    out.oom = &g->oom;
    if (!l) { g->oom = 1; return 0; }
    l->g = g; l->nt = g->tmp; l->oom = &g->oom;
    l->tc = (signed char*)FX_MALLOC((size_t)l->nt + 1);
    l->tt = (char**)FX_CALLOC((size_t)l->nt + 1, sizeof(char*));
    if (!l->tc || !l->tt) { g->oom = 1; free(l->tt); free(l->tc); free(l); return 0; }
    memset(l->tc, -1, (size_t)l->nt + 1);
    strcpy(l->reg[64][0], "0.0");
    for (r = 0; r < 64; r++)
        for (k = 0; k < 4 && (has[r] || g->written[r]); k++) {
            if (has[r] && !strcmp(in_txt[r], "vColor")) fmtb(l->reg[r][k], 32, "aColor.%c", XYZW[k]);
            else if (has[r] && !strcmp(in_txt[r], "vTex") && k < 2) fmtb(l->reg[r][k], 32, "aTex.%c", XYZW[k]);
            else strcpy(l->reg[r][k], "0.0");
        }
    sb_add(&out, "");
    lin_walk(l, g->lines.p, &out);
    n = l->nslot;
    if (n && !g->oom) {   /* out of memory: out is short, g->lines stays */
        *vs = lin_vertex(l, name);
        free(g->lines.p); g->lines = out;
    } else free(out.p);
    for (k = 0; k < l->nt; k++) free(l->tt[k]);
    free(l->tt); free(l->tc); free(l);
    return n;
}

/* unread: in 1 = the second try; out 1 = refused because a register is read before it is written. -> 1, 0 = refused, -1 = out of memory */
static int ps_try(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name,
                  const int* link, char** cg, char** reasons, int* alu, int* fetch, XvcXenosPsInfo* info, int* unread) {
    Gen* g = (Gen*)FX_CALLOC(1, sizeof(Gen));
    Blk* blk = (Blk*)FX_MALLOC(sizeof(Blk) * (size_t)(2 * nu + 2));
    int nblk = 0, nalu = 0, nfetch = 0, i, r, ok = 0, ins_has[64];
    const int second = *unread;
    char ins_txt[64][16];
    char err[200], ub[32];
    Sb head = {0, 0, 0, 0}, out = {0, 0, 0, 0}, lifted = {0, 0, 0, 0}, kept = {0, 0, 0, 0};
    if (cg) *cg = NULL;
    if (reasons) *reasons = NULL;
    if (info) info->vs = NULL;
    *unread = 0;
    if (!g || !blk) { free(blk); free(g); return -1; }
    head.oom = out.oom = lifted.oom = &g->oom;
again:
    g->lines.oom = g->kept.oom = &g->oom;
    g->ct = ct; g->nct = nct; g->meta = meta; g->unread = second;
    strcpy(g->ind, "    ");
    memset(ins_has, 0, sizeof ins_has);
    for (i = 0; i < nct; i++) {
        int k;
        if (ct[i].set == 2)
            for (k = 0; k < ct[i].rcnt; k++)
                if (ct[i].ridx + k >= 0 && ct[i].ridx + k < 256) { g->cq[ct[i].ridx + k] = &ct[i]; g->ck[ct[i].ridx + k] = k; }
        if (ct[i].set == 3 && ct[i].ridx >= 0 && ct[i].ridx < 32) g->samp[ct[i].ridx] = &ct[i];
    }
    if (!exec_blocks(g, u, nu, blk, &nblk)) goto rejected;
    run(g, u, nu, blk, nblk, &nalu, &nfetch);
    if (g->oom || g->nwhy) goto rejected;
    if (!g->plain && (g->unrolled || g->selects) && g->lines.n > MAX_FLAT_TEXT) {   /* once more with its loops and ifs */
        if (!g->unrolled) { kept = g->kept; memset(&g->kept, 0, sizeof g->kept); }   /* every loop was kept for a reason of its own */
        free(g->lines.p); free(g->kept.p);
        memset(g, 0, sizeof *g);
        g->plain = 1; nblk = 0;
        goto again;
    }
    if (kept.p) { free(g->kept.p); g->kept = kept; memset(&kept, 0, sizeof kept); }
    if (skin_refused(g)[0]) { why(g, "%s", skin_refused(g)); goto rejected; }   /* here: an array nothing names */
    if (!g->lines.p || !strstr(g->lines.p, "oC0.")) { why(g, "writes no colour"); goto rejected; }
    for (r = 0; r < 64; r++) {   /* interpolants by the program's semantic table (no vertex program: sprite_v.cg) */
        int usage, idx, mask;
        if (!g->inputs[r]) continue;
        if (r >= 16 || !meta->has_in[r]) {
            fmtb(err, sizeof err, "register r%d is read before it is written and is not a declared input", r);
            why(g, "%s", err); *unread = 1; goto rejected;
        }
        usage = meta->in_usage[r]; idx = meta->in_idx[r]; mask = meta->in_mask[r];
        ins_has[r] = 1;
        if (link) {   /* the vertex program's varyings, matched by semantic */
            int slot = link[(usage & 15) * 16 + (idx & 15)];
            if (slot < 0) {
                why(g, "pixel input %s%d is not written by the vertex program", usage_name(usage, ub), idx);
                goto rejected;
            }
            fmtb(ins_txt[r], sizeof ins_txt[r], "xe_v%d", slot);
        } else if (usage == 5 && idx == 0 && !(mask & ~3)) strcpy(ins_txt[r], "vTex");
        else if (usage == 10 && idx == 0) strcpy(ins_txt[r], "vColor");
        else {
            why(g, "input r%d is %s%d mask %x (sprite_v.cg gives TEXCOORD0.xy and COLOR0 only)", r, usage_name(usage, ub), idx, mask);
            goto rejected;
        }
    }
    for (i = 0; i < 256; i++)
        if (g->cx_set[i]) sb_fmt(&head, "    float4 c%d = float4(%s, %s, %s, %s);\n", i, g->cx[i][0], g->cx[i][1], g->cx[i][2], g->cx[i][3]);
    for (r = 0; r < 64; r++) {
        if (!ins_has[r] && !g->written[r]) continue;
        if (ins_has[r] && !strcmp(ins_txt[r], "vTex")) sb_fmt(&head, "    float4 r%d = float4(vTex.x, vTex.y, 0.0, 0.0);\n", r);
        else if (ins_has[r]) sb_fmt(&head, "    float4 r%d = %s;\n", r, ins_txt[r]);
        else sb_fmt(&head, "    float4 r%d = float4(0.0, 0.0, 0.0, 0.0);\n", r);
    }
    sb_add(&head, "    float4 oC0 = float4(0.0, 0.0, 0.0, 0.0);\n    float ps_prev = 0.0;\n");
    if (g->a0set) sb_add(&head, "    int xe_a0 = 0;\n");
    if (g->pred_used || strstr(g->lines.p, "xe_p =")) sb_add(&head, "    bool xe_p = false;\n");
    if (g->kill) sb_add(&head, "    float xe_kill = 0.0;\n");
    {
        char samp_txt[1024] = "", in_txt[1024] = "", vary[512] = "";
        int slot_used[256], nlift = 0;
        char vname[64];
        Sb decl = {0, 0, 0, 0};
        decl.oom = &g->oom;
        memset(slot_used, 0, sizeof slot_used);
        int first = 1;
        qsort(g->uni, (size_t)g->nuni, sizeof g->uni[0], cmp_uni);
        for (i = 0; i < XVC_XENOS_UNITS; i++)
            if (g->used_has[i]) {
                char sb[160], un[16];
                if (i == 0) strcpy(un, "TextureSampler"); else fmtb(un, sizeof un, "xe_s%d", i);
                sb_fmt(&decl, "uniform %s %s, ", g->cube >> i & 1 ? "samplerCUBE" : "sampler2D", un);
                fmtb(sb, sizeof sb, "%s%s = %s (unit %d)", samp_txt[0] ? ", " : "", un, g->used_s[i], i);
                strncat(samp_txt, sb, sizeof samp_txt - strlen(samp_txt) - 1);
            }
        for (i = 0; i < g->nuni; i++) {
            if (g->uni[i].count) sb_fmt(&decl, "uniform %s %s[%d], ", g->uni[i].type, g->uni[i].name, g->uni[i].count);
            else sb_fmt(&decl, "uniform %s %s, ", g->uni[i].type, g->uni[i].name);
        }
        for (r = 0; r < 64; r++)
            if (ins_has[r]) {
                char t[64];
                fmtb(t, sizeof t, "%sr%d = %s", first ? "" : ", ", r, ins_txt[r]);
                first = 0;
                strncat(in_txt, t, sizeof in_txt - strlen(in_txt) - 1);
                if (link) slot_used[atoi(ins_txt[r] + 4) & 255] = 1;
            }
        if (link) {
            int sl, nf = 0;
            for (sl = 0; sl < 256; sl++)
                if (slot_used[sl]) {
                    char t[48];
                    fmtb(t, sizeof t, "%sfloat4 xe_v%d : TEXCOORD%d", nf++ ? ", " : "", sl, sl);
                    strncat(vary, t, sizeof vary - strlen(vary) - 1);
                }
        }
        if (!link && info && info->lift) nlift = lin_lift(g, ins_has, ins_txt, name, &info->vs);
        for (i = 1; i <= nlift; i++) sb_fmt(&lifted, ", float2 xe_l%d : TEXCOORD%d", i, i);
        fmtb(vname, sizeof vname, nlift ? "sprite_v.cg plus %d texture coordinates" : "engine sprite_v.cg", nlift);
        sb_fmt(&out, "// FW: generated by tools/xenos/xenos2cg.py from the Xbox 360 pixel program of effect \"%s\" (%d ALU, %d fetch).\n", name, nalu, nfetch);
        sb_fmt(&out, "// Per-component translation of the original microcode; vertex = %s. Inputs: %s. Samplers: %s.\n",
               link ? "the translated vertex program" : vname, in_txt[0] ? in_txt : "none", samp_txt[0] ? samp_txt : "none");
        if (g->dropped) {
            const char* sep = "// Dropped colour outputs: ";
            for (i = 1; i < 4; i++) if (g->dropped >> i & 1) { sb_fmt(&out, "%soC%d", sep, i); sep = ", "; }
            sb_add(&out, ".\n");
        }
        if (g->kept.n) { sb_add(&out, "// Loops kept: "); sb_add(&out, g->kept.p); sb_add(&out, ".\n"); }
        sb_add(&out, "float xe_trunc(float x) { return x < 0.0 ? ceil(x) : floor(x); }\n");
        sb_add(&out, "float xe_sqrt(float x) { return x > 0.0 ? sqrt(x) : 0.0; }\n");
        if (g->cube_op) sb_add(&out, CUBE_OP);
        if (g->cube) sb_add(&out, CUBE_DIR);
        if (!link) sb_fmt(&out, "float4 main(%sfloat4 vColor : COLOR0, float2 vTex : TEXCOORD0%s) : COLOR\n{\n", decl.p ? decl.p : "", lifted.p ? lifted.p : "");
        else {   /* python: decl + varyings, or decl.rstrip(', ') without varyings */
            size_t dl = decl.p ? strlen(decl.p) : 0;
            while (dl && (decl.p[dl - 1] == ',' || decl.p[dl - 1] == ' ')) dl--;
            if (vary[0]) sb_fmt(&out, "float4 main(%s%s) : COLOR\n{\n", decl.p ? decl.p : "", vary);
            else sb_fmt(&out, "float4 main(%.*s) : COLOR\n{\n", (int)dl, decl.p ? decl.p : "");
        }
        if (info) {
            for (i = 0; i < XVC_XENOS_UNITS; i++) { info->used[i] = g->used_has[i]; snprintf(info->samp[i], sizeof info->samp[i], "%s", g->used_has[i] ? g->used_s[i] : ""); }
        }
        free(decl.p);
    }
    sb_add(&out, head.p ? head.p : "");
    sb_add(&out, g->lines.p);
    if (g->kill) sb_add(&out, "    if (xe_kill > 0.0) discard;\n");
    sb_add(&out, "    return oC0;\n}\n");
    if (g->oom) goto rejected;
    if (cg) *cg = out.p; else free(out.p);
    if (alu) *alu = nalu;
    if (fetch) *fetch = nfetch;
    ok = 1;
    goto done;
rejected:
    if (reasons && !g->oom) *reasons = reasons_text(g);
    free(out.p);
done:
    if (g->oom) { ok = -1; *unread = 0; if (info) { free(info->vs); info->vs = NULL; } }
    free(head.p);
    free(lifted.p);
    free(kept.p);
    free(g->lines.p);
    free(g->kept.p);
    free(blk);
    free(g);
    return ok;
}

/* the first refusal stands unless the second try translated (ok 1) or ran out of memory (ok -1: no text) */
static int second_try(int ok, char** reasons) {
    if (ok && reasons) { free(*reasons); *reasons = NULL; }
    return ok > 0;
}

int xvc_xenos2cg_ps_link(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name,
                         const int* link, char** cg, char** reasons, int* alu, int* fetch, XvcXenosPsInfo* info) {
    int unread = 0;
    if (ps_try(u, nu, ct, nct, meta, name, link, cg, reasons, alu, fetch, info, &unread) > 0) return 1;
    return unread && second_try(ps_try(u, nu, ct, nct, meta, name, link, cg, NULL, alu, fetch, info, &unread), reasons);
}

static int cmp_attr(const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); }   /* name is the first member */

static int vs_try(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name, int wide_attr,
                  char** cg, char** reasons, int* alu, int* fetch, int* link, int* unread) {
    Gen* g = (Gen*)FX_CALLOC(1, sizeof(Gen));
    Blk* blk = (Blk*)FX_MALLOC(sizeof(Blk) * (size_t)(2 * nu + 2));
    int nblk = 0, nalu = 0, nfetch = 0, i, r, ok = 0, nreg = 0, regs[64], slot_of[64], lk[256], k;
    char ub[32];
    Sb head = {0, 0, 0, 0}, out = {0, 0, 0, 0}, decl = {0, 0, 0, 0}, outs_txt = {0, 0, 0, 0};
    if (cg) *cg = NULL;
    if (reasons) *reasons = NULL;
    if (!g || !blk) { free(blk); free(g); *unread = 0; return -1; }
    head.oom = out.oom = decl.oom = outs_txt.oom = g->lines.oom = g->kept.oom = &g->oom;
    g->ct = ct; g->nct = nct; g->meta = meta; g->vs = 1; g->wide = wide_attr; g->unread = *unread;
    *unread = 0;
    strcpy(g->ind, "    ");
    for (i = 0; i < 256; i++) lk[i] = -1;
    for (i = 0; i < nct; i++) {
        if (ct[i].set == 2)
            for (k = 0; k < ct[i].rcnt; k++)
                if (ct[i].ridx + k >= 0 && ct[i].ridx + k < 256) { g->cq[ct[i].ridx + k] = &ct[i]; g->ck[ct[i].ridx + k] = k; }
        if (ct[i].set == 3 && ct[i].ridx >= 0 && ct[i].ridx < 32) g->samp[ct[i].ridx] = &ct[i];
    }
    if (!exec_blocks(g, u, nu, blk, &nblk)) goto rejected;
    run(g, u, nu, blk, nblk, &nalu, &nfetch);
    if (g->oom || g->nwhy) goto rejected;
    if (skin_refused(g)[0]) { why(g, "%s", skin_refused(g)); goto rejected; }
    for (r = 0; r < 64; r++)
        if (g->inputs[r]) { why(g, "register r%d is read before it is written", r); *unread = 1; goto rejected; }
    if (!g->lines.p || !strstr(g->lines.p, "oPos.")) { why(g, "writes no position"); goto rejected; }
    for (r = 0; r < 64; r++)
        if (meta->has_out[r]) regs[nreg++] = r;
    for (r = 0; r < 64; r++)
        if (g->exports[r] && !meta->has_out[r]) { why(g, "export register o%d is not in the output table", r); goto rejected; }
    if (nreg > 10) { why(g, "%d vertex outputs (TEXCOORD0-9 available)", nreg); goto rejected; }
    for (i = 0; i < nreg; i++) {
        int key = meta->out_usage[regs[i]] * 16 + meta->out_idx[regs[i]];
        if (meta->out_usage[regs[i]] > 15 || meta->out_idx[regs[i]] > 15 || lk[key] >= 0) { why(g, "output table not understood"); goto rejected; }
        lk[key] = i; slot_of[i] = i;
    }
    for (i = 0; i < g->nunfix; i++) {
        const char* n = g->unfix[i];
        char a[512] = "", b[512] = "", t[128];
        for (k = 0; k < 4; k++) sb_fmt(&head, "    float4 xe_%s_%d = %s[%d];\n", n, k, n, k);
        for (k = 0; k < 4; k++) {
            fmtb(t, sizeof t, "%sxe_%s_%d.y = -xe_%s_%d.y;", k ? " " : "", n, k, n, k); strcat(a, t);
            fmtb(t, sizeof t, "%sxe_%s_%d.z = (xe_%s_%d.z + xe_%s_%d.w) * 0.5;", k ? " " : "", n, k, n, k, n, k); strcat(b, t);
        }
        sb_fmt(&head, "    if (VitaClipFix.x > 0.5) { %s }\n    if (VitaClipFix.y >= 0.0) { %s }\n", a, b);
    }
    for (i = 0; i < 256; i++)
        if (g->cx_set[i]) sb_fmt(&head, "    float4 c%d = float4(%s, %s, %s, %s);\n", i, g->cx[i][0], g->cx[i][1], g->cx[i][2], g->cx[i][3]);
    for (r = 0; r < 64; r++)
        if (g->written[r]) sb_fmt(&head, "    float4 r%d = float4(0.0, 0.0, 0.0, 0.0);\n", r);
    sb_add(&head, "    float4 oPos = float4(0.0, 0.0, 0.0, 0.0);\n");
    for (i = 0; i < nreg; i++) sb_fmt(&head, "    float4 o%d = float4(0.0, 0.0, 0.0, 0.0);\n", regs[i]);
    sb_add(&head, "    float ps_prev = 0.0;\n");
    if (g->a0set) sb_add(&head, "    int xe_a0 = 0;\n");
    if (g->pred_used || strstr(g->lines.p, "xe_p =")) sb_add(&head, "    bool xe_p = false;\n");
    qsort(g->uni, (size_t)g->nuni, sizeof g->uni[0], cmp_uni);
    qsort(g->attr, (size_t)g->nattr, sizeof g->attr[0], cmp_attr);
    for (i = 0; i < g->nattr; i++) sb_fmt(&decl, "%s %s, ", g->attr[i].type, g->attr[i].name);
    for (i = 0; i < g->nuni; i++) {
        if (g->uni[i].count) sb_fmt(&decl, "uniform %s %s[%d], ", g->uni[i].type, g->uni[i].name, g->uni[i].count);
        else sb_fmt(&decl, "uniform %s %s, ", g->uni[i].type, g->uni[i].name);
    }
    sb_add(&decl, "uniform float2 VitaClipFix, float4 out gl_Position : POSITION");
    for (i = 0; i < nreg; i++) sb_fmt(&decl, ", float4 out xe_v%d : TEXCOORD%d", slot_of[i], slot_of[i]);
    for (i = 0; i < nreg; i++) {
        int us = meta->out_usage[regs[i]];
        sb_fmt(&outs_txt, "%sxe_v%d = o%d %s%d", i ? ", " : "", slot_of[i], regs[i], us < 14 ? USAGE_N[us] : "usage", meta->out_idx[regs[i]]);
    }
    sb_fmt(&out, "// FW: generated by tools/xenos/xenos2cg.py from the Xbox 360 vertex program of effect \"%s\" (%d ALU, %d fetch).\n", name, nalu, nfetch);
    sb_fmt(&out, "// Per-component translation of the original microcode. Outputs: %s.\n", outs_txt.p ? outs_txt.p : "position only");
    sb_add(&out, "float xe_trunc(float x) { return x < 0.0 ? ceil(x) : floor(x); }\n");
    sb_add(&out, "float xe_sqrt(float x) { return x > 0.0 ? sqrt(x) : 0.0; }\n");
    sb_fmt(&out, "void main(%s)\n{\n", decl.p ? decl.p : "");
    sb_add(&out, head.p ? head.p : "");
    sb_add(&out, g->lines.p);
    sb_add(&out, "    if (VitaClipFix.y >= 0.0) oPos.z = 2.0 * oPos.z - oPos.w;\n    if (VitaClipFix.x > 0.5) oPos.y = -oPos.y;\n    gl_Position = oPos;\n");
    for (i = 0; i < nreg; i++) sb_fmt(&out, "    xe_v%d = o%d;\n", slot_of[i], regs[i]);
    sb_add(&out, "}\n");
    if (g->oom) goto rejected;
    if (cg) *cg = out.p; else free(out.p);
    if (alu) *alu = nalu;
    if (fetch) *fetch = nfetch;
    if (link) memcpy(link, lk, sizeof lk);
    ok = 1;
    goto done;
rejected:
    if (reasons && !g->oom) *reasons = reasons_text(g);
    free(out.p);
done:
    if (g->oom) { ok = -1; *unread = 0; }
    (void)ub;
    free(head.p); free(decl.p); free(outs_txt.p);
    free(g->lines.p);
    free(blk);
    free(g);
    return ok;
}

int xvc_xenos2cg_vs(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name, int wide_attr,
                    char** cg, char** reasons, int* alu, int* fetch, int* link) {
    int unread = 0;
    if (vs_try(u, nu, ct, nct, meta, name, wide_attr, cg, reasons, alu, fetch, link, &unread) > 0) return 1;
    if (!unread) return 0;
    unread = 1;
    return second_try(vs_try(u, nu, ct, nct, meta, name, wide_attr, cg, NULL, alu, fetch, link, &unread), reasons);
}

int xvc_xenos2cg_ps(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name,
                    char** cg, char** reasons, int* alu, int* fetch) {
    return xvc_xenos2cg_ps_link(u, nu, ct, nct, meta, name, NULL, cg, reasons, alu, fetch, NULL);
}
