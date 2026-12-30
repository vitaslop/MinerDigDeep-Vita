// FW: xvc Xenos (Xbox 360) microcode decoder + pixel program -> Cg translator, C port (origin: tools/xenos/xenos2cg.py, xenos_tool.py,
// Miner Dig Deep xenos_dis.py). Stage 1: decoder + pixel translator on already-parsed programs; the effect-container walk and the
// vertex translator are stage 2. Not wired into xvc_fxlib.c, no runtime switch. Output must equal the Python text byte for byte.
#ifndef XVC_XENOS2CG_H
#define XVC_XENOS2CG_H
#include <stdint.h>

typedef struct { uint32_t d[3]; } XvcXenosIns;   /* one 96-bit microcode instruction (big-endian words already decoded) */

typedef struct {                                  /* xenos_dis.Alu */
    int vdst, vrel, absc, sdst, exp, vmask, smask, vclamp, sclamp, sop, vop, pred, ispred;
    int swz[4], neg[4], reg[4], sel[4];           /* index 1..3 = the three sources */
} XvcXenosAlu;

typedef struct { int op, src, dst, cnst, ssw[3], dsw[4]; } XvcXenosFetch;   /* xenos_dis.Fetch */

void xvc_xenos_alu_decode(XvcXenosAlu* a, const XvcXenosIns* d);
void xvc_xenos_fetch_decode(XvcXenosFetch* f, const XvcXenosIns* d);
/* xenos_tool.cf_words: the 48-bit control-flow words (they end where the first exec body starts); returns how many (cap >= 2 * nu) */
int xvc_xenos_cf_words(const XvcXenosIns* u, int nu, uint64_t* out);

typedef struct {                                  /* one D3D constant-table entry of the program (ctab.py / xenos2cg.ctabs) */
    char name[64];
    int set;                                      /* 0 bool, 1 int4, 2 float4, 3 sampler */
    int ridx, rcnt, cls, type, rows, cols, elems;
} XvcXenosParam;

typedef struct {                                  /* xenos2cg.prog_meta of a pixel program */
    uint8_t has_lit[256]; float lit[256][4];      /* literal constants by register */
    uint8_t has_in[16]; uint8_t in_usage[16], in_idx[16], in_mask[16];   /* pixel input table by register */
    uint8_t has_vin[256]; uint8_t vin_usage[256], vin_idx[256];          /* vertex input table by fetch instruction address */
    uint8_t has_out[64]; uint8_t out_usage[64], out_idx[64], out_mask[64];   /* vertex output table by export register */
    uint8_t loop[32];                             /* loop count by loop constant 16-31 of a pixel program; 0 = none, a loop that uses it is refused */
} XvcXenosMeta;

/* Pixel program (microcode u[nu]) + constant table + meta -> 1 and *cg (malloc'ed Cg text), or 0 and *reasons (malloc'ed, one
 * sorted unique reason per line). Either pointer may be NULL when not wanted. *alu / *fetch count the instructions (may be NULL).
 * Out of memory: 0 with *cg, *reasons and info->vs all NULL (all translators here). */
int xvc_xenos2cg_ps(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name,
                    char** cg, char** reasons, int* alu, int* fetch);
/* Stage 3: pixel program linked to a translated vertex program: link = the 256 ints of xvc_xenos2cg_vs (NULL = sprite_v.cg mode); info (may be
 * NULL) gets the sampler names by unit. FW: FW-XENOS2CG-LINEAR: set info->lift to have texture coordinates that are linear over the screen
 * computed in a vertex program of our own when link is NULL; info->vs is then its Cg text (malloc'ed; NULL = none, sprite_v.cg as it is). */
enum { XVC_XENOS_UNITS = 8 };   /* texture units a program may use with xvc_xenos2cg_units8; 4 without */
typedef struct { int used[XVC_XENOS_UNITS]; char samp[XVC_XENOS_UNITS][64]; int lift; char* vs; } XvcXenosPsInfo;
/* FW: FW-XENOS2CG-PREWORK: 1 = pixel writes to oC1-oC3 are left out and named in the text's "// Dropped colour outputs: oC1." line; 0 (default) =
 * such a program is refused. Set before translating (xvc_fxlib_run does), not while a translation runs. */
extern int xvc_xenos2cg_drop_oc;
/* 1 = sampler registers 4-7 translate too (uniforms xe_s4-xe_s7); 0 (default) = refused. Only right in a game whose engine setting
 * samplerUnits8 is on: without it the engine does not bind units 4-7 and such a sampler reads unit 0. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_units8;
/* FW: FW-XVC-SKIN43: 1 = a vertex program may index a float4x3 array parameter with a0 (skinning bones). The generated Cg declares
 * float4 Name[4 * elements], which is what the engine uploads for SetValue(Matrix[]). Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_skin43;
/* FW: FW-XVC-GRADIENTS: 1 = a pixel program may use getGradients (fetch op 18), written as ddx/ddy. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_gradients;
/* FW: FW-XVC-MATARRAY: 1 = a program may read a float4x4 array parameter with a static register; the Cg declares
 * float4 Name[4 * elements]. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_matarray;
/* FW: FW-XVC-PREDPUSH: 1 = a program may use setp_*_push and setp_inv/pop/clr/rstr. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_predpush;
/* FW: FW-XVC-SCAORDER: 1 = a scalar op's first operand is the .w slot of src3, the second the .x slot, as Xenia. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_scaorder;
/* FW: FW-XVC-RREG: 1 = pixel programs: a register read takes the interpolant for the components not written yet (off: any write to the
   register hides all of it). Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_rreg;
/* FW: FW-XVC-OPS2: 1 = the vector op max4, and int constants read as the float register they sit in. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_ops2;
/* FW: FW-XENOS2CG-LINEAR: 1 = effect translation (xvc_xenos_fx.c) sets XvcXenosPsInfo.lift for pixel programs without a translated vertex
 * program; 0 (default) = their coordinates stay in the pixel program. Set as xvc_xenos2cg_drop_oc. */
extern int xvc_xenos2cg_lift;
/* XENOS2CG_VSARRAY: `VertexShader = (Array[flag])` takes the shader for the flag's default value (xvc_xenos_fx.c). */
extern int xvc_xenos_vs_array;
/* FW: FW-XVC-PASSROWS: 1 = a technique whose passes draw with different programs gives one entry per pass (XvcXenosTech.pass) instead of
 * being refused; 0 (default) = old output. */
extern int xvc_xenos_passrows;
int xvc_xenos2cg_ps_link(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name,
                         const int* link, char** cg, char** reasons, int* alu, int* fetch, XvcXenosPsInfo* info);
/* Vertex program (stage 2): as xenos2cg.translate_vs. wide_attr = the XENOS2CG_WIDE_ATTR switch (TEXCOORD read as 3-4 components).
 * link (may be NULL) gets 256 ints: link[usage * 16 + idx] = varying slot xe_v<slot> or -1. Text and reasons as for the pixel translator. */
int xvc_xenos2cg_vs(const XvcXenosIns* u, int nu, const XvcXenosParam* ct, int nct, const XvcXenosMeta* meta, const char* name, int wide_attr,
                    char** cg, char** reasons, int* alu, int* fetch, int* link);

/* ---- effect-blob walk (xvc_xenos_blob.c; ports of xenos_tool.programs, xenos2cg.ctabs / _ctab_for / prog_meta) */
#include <stddef.h>
typedef struct { int vs, nu; size_t pos, size, ustart, usize; XvcXenosIns* u; } XvcXenosProg;   /* one program container of the blob */
typedef struct { size_t base; int vs, np; XvcXenosParam* p; } XvcXenosCtab;                      /* one big-endian D3D constant table */
/* every program of the blob (-1 on a truncated container); free with xvc_xenos_free_programs */
int xvc_xenos_programs(const uint8_t* d, size_t n, XvcXenosProg** out);
void xvc_xenos_free_programs(XvcXenosProg* p, int n);
int xvc_xenos_ctabs(const uint8_t* d, size_t n, XvcXenosCtab** out);
void xvc_xenos_free_ctabs(XvcXenosCtab* c, int n);
const XvcXenosCtab* xvc_xenos_ctab_for(const XvcXenosProg* progs, int nprog, int pi, const XvcXenosCtab* ct, int nct);
/* the program's own tables (literals, input / output tables); 0 and *err = the Python reason text when not understood */
int xvc_xenos_prog_meta(const uint8_t* d, size_t n, const XvcXenosProg* pr, XvcXenosMeta* m, const char** err);

/* ---- stage 3: effect blob -> per-technique Cg (xvc_xenos_fx.c; port of xenos2cg.translate_effect incl. fx_table / _techniques / tex_units) */
typedef struct { char *technique, *vs, *fs, *units; int ps_prog, vs_prog; int pass, cont; } XvcXenosTech;   /* pass: pass index, -1 = no pass field; cont: same technique as the entry before */   /* vs NULL = engine sprite_v.cg; vs with vs_prog -1 = sprite_v.cg plus texture coordinates */
typedef struct { XvcXenosTech* t; int n; char** why; int nwhy; int oom; } XvcXenosEffect;   /* why: one reason per entry, in order; oom: a malloc failed, nothing translated (returns 0) */
/* 1 on success (also when nothing translated: see out->why); 0 when the program containers are truncated (why says so). Free with
 * xvc_xenos_effect_free. allow_vs / ignore_vs / wide_attr as the Python switches. */
int xvc_xenos_translate_effect(const uint8_t* d, size_t n, const char* name, int allow_vs, int ignore_vs, int wide_attr, XvcXenosEffect* out);
void xvc_xenos_effect_free(XvcXenosEffect* e);
#endif
