// FW: xvc Xenos effect-blob walk, C port of xenos_tool.programs, xenos2cg.ctabs / _ctab_for / prog_meta (origin: tools/xenos/). Stage 2:
// programs, constant tables and per-program meta tables of one effect blob; the technique table (fx_table) is the next step.
// Byte-exact against the Python walk (golden test modules/xvc/tests/test_xenos_blob.c). Not wired into xvc_fxlib.c.
#include "xvc_xenos2cg.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int be16(const uint8_t* p) { return p[0] << 8 | p[1]; }

int xvc_xenos_programs(const uint8_t* d, size_t n, XvcXenosProg** out) {
    XvcXenosProg* r = NULL;
    int cnt = 0, cap = 0;
    size_t pos = 0;
    *out = NULL;
    for (;;) {
        size_t size, end, ustart, usize, info, i;
        int vs;
        for (; pos + 4 <= n; pos++)
            if (d[pos] == 0x10 && d[pos + 1] == 0x2a && d[pos + 2] == 0x11) break;
        if (pos + 4 > n) break;
        if (pos < 4 || pos + 28 > n) goto bad;
        vs = d[pos + 3] == 1;
        size = be32(d + pos - 4);
        if ((uint64_t)pos + size > n) goto bad;   /* sums in 64 bits: size_t is 32 bits on the Vita and the fields come from the file */
        end = pos + size;
        info = be32(d + pos + 24);
        if ((uint64_t)pos + info + 8 > n) goto bad;
        usize = be32(d + pos + info + 4);
        if (usize > end || end - usize < pos + 32) goto bad;
        ustart = end - usize;
        if (cnt == cap) {
            XvcXenosProg* g = (XvcXenosProg*)realloc(r, sizeof *r * (size_t)(cap ? cap * 2 : 4));
            if (!g) goto bad;
            r = g; cap = cap ? cap * 2 : 4;
        }
        r[cnt].vs = vs; r[cnt].pos = pos; r[cnt].size = size; r[cnt].ustart = ustart; r[cnt].usize = usize;
        r[cnt].nu = (int)(usize / 12);
        r[cnt].u = (XvcXenosIns*)malloc(sizeof(XvcXenosIns) * (size_t)(r[cnt].nu + 1));
        if (!r[cnt].u) goto bad;
        for (i = 0; i < (size_t)r[cnt].nu; i++)
            for (int k = 0; k < 3; k++) r[cnt].u[i].d[k] = be32(d + ustart + 12 * i + 4 * (size_t)k);
        cnt++;
        pos = end;
    }
    *out = r;
    return cnt;
bad:
    xvc_xenos_free_programs(r, cnt);
    return -1;
}

void xvc_xenos_free_programs(XvcXenosProg* p, int n) {
    int i;
    for (i = 0; i < n; i++) free(p[i].u);
    free(p);
}

int xvc_xenos_ctabs(const uint8_t* d, size_t n, XvcXenosCtab** out) {
    XvcXenosCtab* r = NULL;
    int cnt = 0, cap = 0;
    size_t v;
    *out = NULL;
    for (v = 0; v + 4 <= n; v++) {
        size_t base, info;
        uint32_t np, i;
        XvcXenosParam* ps;
        if (!(d[v] == 0xff && (d[v + 1] == 0xfe || d[v + 1] == 0xff) && d[v + 2] == 3 && d[v + 3] == 0)) continue;
        if (v < 8) continue;
        base = v - 8;
        if (be32(d + base) != 0x1c || v + 12 > n) continue;
        np = be32(d + v + 4); info = be32(d + v + 8);
        if (np > 512 || (uint64_t)base + info + 20 * (uint64_t)np > n) continue;   /* 64-bit sums: size_t wraps on the Vita */
        ps = (XvcXenosParam*)calloc(np ? np : 1, sizeof *ps);
        if (!ps) break;   /* out of memory: keep the tables found so far */
        for (i = 0; i < np; i++) {
            const uint8_t* e = d + base + info + 20 * (size_t)i;
            size_t no = be32(e), ti = be32(e + 12), k;
            int el;
            if ((uint64_t)base + no >= n || (uint64_t)base + ti + 10 > n) goto skip;
            for (k = 0; base + no + k < n && d[base + no + k]; k++) {}
            if (base + no + k >= n) goto skip;   /* python: d.index(b'\0') raises */
            snprintf(ps[i].name, sizeof ps[i].name, "%.*s", (int)k, (const char*)d + base + no);
            ps[i].set = be16(e + 4); ps[i].ridx = be16(e + 6); ps[i].rcnt = be16(e + 8);
            ps[i].cls = be16(d + base + ti); ps[i].type = be16(d + base + ti + 2); ps[i].rows = be16(d + base + ti + 4);
            ps[i].cols = be16(d + base + ti + 6); el = be16(d + base + ti + 8); ps[i].elems = el > 1 ? el : 1;
        }
        if (cnt == cap) {
            XvcXenosCtab* g = (XvcXenosCtab*)realloc(r, sizeof *r * (size_t)(cap ? cap * 2 : 4));
            if (!g) { free(ps); break; }
            r = g; cap = cap ? cap * 2 : 4;
        }
        r[cnt].base = base; r[cnt].vs = d[v + 1] != 0xff; r[cnt].p = ps; r[cnt].np = (int)np;
        cnt++;
        continue;
    skip:
        free(ps);
    }
    *out = r;
    return cnt;
}

void xvc_xenos_free_ctabs(XvcXenosCtab* c, int n) {
    int i;
    for (i = 0; i < n; i++) free(c[i].p);
    free(c);
}

/* _ctab_for: the one table of the program's kind inside it; else, when the kinds' counts agree, the table of the same ordinal */
const XvcXenosCtab* xvc_xenos_ctab_for(const XvcXenosProg* progs, int nprog, int pi, const XvcXenosCtab* ct, int nct) {
    const XvcXenosProg* p = &progs[pi];
    int i, inside = 0, same = 0, mine = 0, ord = 0;
    const XvcXenosCtab* hit = NULL;
    for (i = 0; i < nct; i++) {
        if (ct[i].vs != p->vs) continue;
        same++;
        if (ct[i].base >= p->pos && ct[i].base < p->pos + p->size) { inside++; hit = &ct[i]; }
    }
    if (inside == 1) return hit;
    for (i = 0; i < nprog; i++) {
        if (progs[i].vs != p->vs) continue;
        if (i < pi) ord++;
        mine++;
    }
    if (same == mine) {
        for (i = 0; i < nct; i++)
            if (ct[i].vs == p->vs && ord-- == 0) return &ct[i];
    }
    return NULL;
}

/* xenos2cg._loop_counts: the integer literals after the float entry, only when the table is exactly the known layout; h = the program, its
 * header (uoff bytes) is inside the blob */
static void loop_counts(const uint8_t* h, size_t uoff, size_t litdef, uint8_t* loop) {
    uint32_t w[9], code, cnt, i, bad = 0;
    if (!litdef || litdef + 48 > uoff) return;
    for (i = 0; i < 9; i++) w[i] = be32(h + litdef + 4 * i);
    code = (w[8] >> 16) - 0x2320; cnt = w[8] & 0xFFFF;
    if (cnt < 1 || cnt > 16 || code % 4 || code / 4 < 16 || code / 4 > 32 - cnt || w[2] != (1u << cnt) - 1 || w[3] || w[6] || w[7]) return;
    if (w[4] != 4 * (6 + cnt) || litdef + 20 + w[4] > uoff) return;
    for (i = 0; i < cnt; i++) bad |= be32(h + litdef + 36 + 4 * i) >> 24;
    if (bad || be32(h + litdef + 36 + 4 * cnt) || be32(h + litdef + 40 + 4 * cnt)) return;
    for (i = 0; i < cnt; i++) loop[code / 4 + i] = (uint8_t)(be32(h + litdef + 36 + 4 * i) & 0xFF);
}

int xvc_xenos_prog_meta(const uint8_t* d, size_t n, const XvcXenosProg* pr, XvcXenosMeta* m, const char** err) {
    size_t pos = pr->pos;
    uint32_t uoff, litdef, info, iw[96], i, nw;
    *err = "program header not understood";
    memset(m, 0, sizeof *m);
    if (pos + 32 > n) return 0;
    uoff = be32(d + pos + 4); litdef = be32(d + pos + 20); info = be32(d + pos + 24);
    if (!(0 < info && info < uoff && uoff <= pr->size) || (uoff - info) % 4 || pos + uoff > n) return 0;
    nw = (uoff - info) / 4;
    if (nw > 96) return 0;
    for (i = 0; i < nw; i++) iw[i] = be32(d + pos + info + 4 * i);
    if (nw < 8 || pos + uoff + iw[0] != pr->ustart) return 0;
    if (litdef) {
        uint32_t l0, l1, l5, start, nf;
        if (pos + litdef + 24 > n) return 0;
        l0 = be32(d + pos + litdef); l1 = be32(d + pos + litdef + 4); l5 = be32(d + pos + litdef + 20);
        start = (l5 >> 16) & 0xFF; nf = l5 & 0xFFFF;
        if (l0 != 0 || !(l1 & 1) || nf % 4 || nf * 4 != iw[0] || start + nf / 4 != 256) { *err = "literal table not understood"; return 0; }
        if (pos + uoff + 4 * (size_t)nf > n) return 0;
        for (i = 0; i < nf / 4; i++)
            for (int k = 0; k < 4; k++) {
                uint32_t b = be32(d + pos + uoff + 16 * (size_t)i + 4 * (size_t)k);
                m->has_lit[start + i] = 1;
                memcpy(&m->lit[start + i][k], &b, 4);
            }
    } else if (iw[0]) {
        *err = "literal table not understood"; return 0;
    }
    if (!pr->vs) {
        uint32_t cnt = iw[5] & 31;
        loop_counts(d + pos, uoff, litdef, m->loop);
        if (nw != 8 + cnt) { *err = "input table not understood"; return 0; }
        for (i = 8; i < nw; i++) {
            uint32_t e = iw[i], reg = (e >> 8) & 15;
            if ((e >> 16) || m->has_in[reg]) { *err = "input table not understood"; return 0; }
            m->has_in[reg] = 1; m->in_usage[reg] = (uint8_t)((e >> 4) & 15); m->in_idx[reg] = (uint8_t)(e & 15); m->in_mask[reg] = (uint8_t)((e >> 12) & 15);
        }
    } else {
        uint32_t nout, nin, nfetch;
        if (nw < 10) { *err = "input table not understood"; return 0; }
        nout = iw[5] & 31; nin = iw[7]; nfetch = iw[8];
        if (nin > 96 || nfetch > 96 || nw != 10 + nin + nout + nfetch) { *err = "input table not understood"; return 0; }
        for (i = 10; i < 10 + nin; i++) {
            uint32_t a = iw[i] & 0xFF;
            if (m->has_vin[a]) { *err = "input table not understood"; return 0; }
            m->has_vin[a] = 1; m->vin_usage[a] = (uint8_t)((iw[i] >> 12) & 15); m->vin_idx[a] = (uint8_t)((iw[i] >> 16) & 15);
        }
        for (i = 10 + nin; i < 10 + nin + nout; i++) {
            uint32_t e = iw[i], reg = (e >> 8) & 15;
            if (m->has_out[reg]) { *err = "output table not understood"; return 0; }
            m->has_out[reg] = 1; m->out_usage[reg] = (uint8_t)((e >> 4) & 15); m->out_idx[reg] = (uint8_t)(e & 15); m->out_mask[reg] = (uint8_t)((e >> 12) & 15);
        }
    }
    *err = NULL;
    return 1;
}
