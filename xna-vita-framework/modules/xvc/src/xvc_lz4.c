// FW: xvc LZ4 block codec (origin: new, own code)
#include <stdlib.h>
#include <string.h>
#include "xvc_lz4.h"

#define HBITS 14

size_t xvc_lz4_bound(size_t n) { return n + n / 255 + 16; }

static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static size_t ext_len(size_t v) { return v / 255 + 1; }

/* writes one sequence; ml 0 = final literal-only sequence. 0 = does not fit */
static int emit(uint8_t** op, uint8_t* end, const uint8_t* lit, size_t ll, size_t off, size_t ml) {
    size_t need = 1 + ll + (ll >= 15 ? ext_len(ll - 15) : 0);
    if (ml) need += 2 + (ml - 4 >= 15 ? ext_len(ml - 4 - 15) : 0);
    if ((size_t)(end - *op) < need) return 0;
    uint8_t* o = *op;
    size_t m = ml ? ml - 4 : 0;
    *o++ = (uint8_t)((ll < 15 ? ll : 15) << 4 | (m < 15 ? m : 15));
    if (ll >= 15) { size_t v = ll - 15; for (; v >= 255; v -= 255) *o++ = 255; *o++ = (uint8_t)v; }
    memcpy(o, lit, ll);
    o += ll;
    if (ml) {
        *o++ = (uint8_t)off;
        *o++ = (uint8_t)(off >> 8);
        if (m >= 15) { size_t v = m - 15; for (; v >= 255; v -= 255) *o++ = 255; *o++ = (uint8_t)v; }
    }
    *op = o;
    return 1;
}

size_t xvc_lz4_compress(const uint8_t* src, size_t n, uint8_t* dst, size_t cap) {
    uint32_t* ht = (uint32_t*)calloc((size_t)1 << HBITS, sizeof *ht); /* position + 1 */
    if (!ht) return 0;
    uint8_t *op = dst, *end = dst + cap;
    size_t ip = 0, anchor = 0;
    /* block end rules: the last match starts >= 12 bytes before the end and the last 5 bytes are literals */
    while (n >= 13 && ip < n - 12) {
        uint32_t seq = rd32(src + ip), h = (seq * 2654435761u) >> (32 - HBITS), ref = ht[h];
        ht[h] = (uint32_t)(ip + 1);
        if (ref && ref - 1 < ip && ip - (ref - 1) <= 65535 && rd32(src + ref - 1) == seq) {
            size_t r = ref - 1, ml = 4;
            while (ip + ml < n - 5 && src[r + ml] == src[ip + ml]) ml++;
            if (!emit(&op, end, src + anchor, ip - anchor, ip - r, ml)) { free(ht); return 0; }
            ip += ml;
            anchor = ip;
        } else ip++;
    }
    free(ht);
    if (!emit(&op, end, src + anchor, n - anchor, 0, 0)) return 0;
    return (size_t)(op - dst);
}

size_t xvc_lz4_decompress(const uint8_t* src, size_t n, uint8_t* dst, size_t out_n) {
    const uint8_t *ip = src, *iend = src + n;
    uint8_t *op = dst, *oend = dst + out_n;
    while (ip < iend) {
        unsigned tok = *ip++;
        size_t ll = tok >> 4;
        if (ll == 15) {
            unsigned b;
            do { if (ip >= iend) return 0; b = *ip++; ll += b; } while (b == 255);
        }
        if ((size_t)(iend - ip) < ll || (size_t)(oend - op) < ll) return 0;
        memcpy(op, ip, ll);
        ip += ll;
        op += ll;
        if (ip == iend) break; /* the last sequence has no match */
        if (iend - ip < 2) return 0;
        size_t off = (size_t)ip[0] | (size_t)ip[1] << 8, ml = tok & 15;
        ip += 2;
        if (ml == 15) {
            unsigned b;
            do { if (ip >= iend) return 0; b = *ip++; ml += b; } while (b == 255);
        }
        ml += 4;
        if (!off || off > (size_t)(op - dst) || (size_t)(oend - op) < ml) return 0;
        for (size_t i = 0; i < ml; i++) op[i] = op[i - off]; /* overlapping copy */
        op += ml;
    }
    return op == oend ? out_n : 0;
}
