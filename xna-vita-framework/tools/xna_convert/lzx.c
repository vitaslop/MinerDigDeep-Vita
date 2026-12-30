/* FW: PC content converter (origin: xna-games-collection/convert/lzx.c) */
/* LZX decoder for XNB payloads (window 64 KB, 32 KB frames), streaming.
 * C99 port of the semantics of castleminer-z-vita/tools/xnbpack/lzx.py (written from the LZX bitstream
 * description; no libmspack/MonoGame code copied).
 * Memory: ~64 KB window ring + ~64 KB chunk buffer + ~12 KB tables. The decoded stream is consumed
 * through lzx_read(), so the full decompressed body never has to exist in RAM. */
#include <stdlib.h>
#include <string.h>
#include "xnb.h"

#define TB 10
#define MAIN_EL (256 + 32 * 8)
#define WIN 65536u
#define WMASK (WIN - 1u)
#define CHUNK_MAX (65536u + 32u)

typedef struct {
    uint16_t tab[1 << TB];   /* (sym<<5)|len, 0xFFFF = long code */
    uint16_t first[18], cnt[18], off[18];
    uint16_t syms[MAIN_EL];
    int mx;
} Huff;

struct LzxStream {
    XnbReadFn rd; void *ud;
    uint32_t out_size, produced, consumed;
    int err;
    uint8_t *win;            /* ring */
    uint8_t *chunk;          /* compressed chunk + zero pad */
    uint32_t clen, p;        /* chunk length, byte position */
    uint64_t buf; int nb;    /* bit buffer: nb valid low bits */
    int header_read; uint32_t intel;
    uint32_t R[3];
    int btype; uint32_t remain, blen;
    int carry;               /* bytes of the next frame already produced by an overshooting match */
    uint8_t mlens[MAIN_EL], llens[249];
    Huff mt, lt, at;
};

static uint16_t EXTRA[52];
static uint32_t BASE[52];
static int tables_ready;
static void init_tables(void) {
    if (tables_ready) return;
    int j = 0;
    for (int i = 0; i < 51; i += 2) {
        EXTRA[i] = EXTRA[i + 1] = (uint16_t)j;
        if (i && j < 17) j++;
    }
    uint32_t b = 0;
    for (int i = 0; i < 51; i++) { BASE[i] = b; b += 1u << EXTRA[i]; }
    tables_ready = 1;
}

static void huff_build(Huff *h, const uint8_t *lens, int n) {
    int cnt[18] = {0}, first[18] = {0}, off[18] = {0};
    int mx = 0, code = 0, idx = 0;
    for (int i = 0; i < n; i++) if (lens[i]) { cnt[lens[i]]++; if (lens[i] > mx) mx = lens[i]; }
    for (int l = 1; l <= 16; l++) {
        first[l] = code; off[l] = idx;
        code = (code + cnt[l]) << 1; idx += cnt[l];
        h->first[l] = (uint16_t)first[l]; h->cnt[l] = (uint16_t)cnt[l]; h->off[l] = (uint16_t)off[l];
    }
    int pos[18]; memcpy(pos, off, sizeof pos);
    for (int s = 0; s < n; s++) if (lens[s]) h->syms[pos[lens[s]]++] = (uint16_t)s;
    memset(h->tab, 0xFF, sizeof h->tab);
    for (int l = 1; l <= (mx < TB ? mx : TB); l++) {
        int c = first[l];
        for (int k = 0; k < cnt[l]; k++, c++) {
            uint16_t s = h->syms[off[l] + k];
            int lo = c << (TB - l), num = 1 << (TB - l);
            if (lo + num > (1 << TB)) continue; /* malformed (oversubscribed) table */
            for (int q = 0; q < num; q++) h->tab[lo + q] = (uint16_t)((s << 5) | l);
        }
    }
    h->mx = mx;
}

/* ---- bit reader over the current chunk (16-bit little-endian words, MSB first) ---- */
static void ensure(LzxStream *z, int n) {
    while (z->nb < n) {
        uint32_t w = (uint32_t)z->chunk[z->p] | ((uint32_t)z->chunk[z->p + 1] << 8);
        z->p += 2;
        if (z->p > z->clen + 16) { z->err = 1; w = 0; z->p = z->clen + 16; }
        z->buf = ((z->buf & ((1ull << z->nb) - 1)) << 16) | w;
        z->nb += 16;
    }
}
static uint32_t rbits(LzxStream *z, int n) {
    if (n == 0) return 0;
    ensure(z, n);
    z->nb -= n;
    return (uint32_t)((z->buf >> z->nb) & ((1ull << n) - 1));
}
static int dsym(LzxStream *z, const Huff *h) {
    ensure(z, 16);
    uint32_t idx = (uint32_t)((z->buf >> (z->nb - TB)) & ((1u << TB) - 1));
    uint16_t e = h->tab[idx];
    if (e != 0xFFFF) { z->nb -= e & 31; return e >> 5; }
    uint32_t code = idx;
    for (int l = TB + 1; l <= 16; l++) {
        code = (code << 1) | (uint32_t)((z->buf >> (z->nb - l)) & 1);
        if (code >= h->first[l] && code - h->first[l] < h->cnt[l]) {
            z->nb -= l;
            return h->syms[h->off[l] + code - h->first[l]];
        }
    }
    z->err = 1;
    return 0;
}

static void read_lens(LzxStream *z, uint8_t *lens, int first, int last) {
    uint8_t pl[20]; Huff pre;
    for (int i = 0; i < 20; i++) pl[i] = (uint8_t)rbits(z, 4);
    huff_build(&pre, pl, 20);
    int x = first;
    while (x < last && !z->err) {
        int s = dsym(z, &pre), y;
        if (s == 17) { y = (int)rbits(z, 4) + 4; if (x + y > last) { z->err = 1; return; } memset(lens + x, 0, (size_t)y); x += y; }
        else if (s == 18) { y = (int)rbits(z, 5) + 20; if (x + y > last) { z->err = 1; return; } memset(lens + x, 0, (size_t)y); x += y; }
        else if (s == 19) {
            y = (int)rbits(z, 1) + 4;
            int d = dsym(z, &pre);
            /* FW: damaged stream: a run code here would give a negative length and overrun huff_build's counters */
            if (d > 16) { z->err = 1; return; }
            int v = (lens[x] - d + 17) % 17;
            if (x + y > last) { z->err = 1; return; }
            memset(lens + x, v, (size_t)y); x += y;
        } else { lens[x] = (uint8_t)((lens[x] - s + 17) % 17); x++; }
    }
}

/* Decode `run` output bytes (a match may overshoot; returns the overshoot as a negative remainder). */
static int decode_run(LzxStream *z, int run) {
    int aligned = z->btype == 2;
    uint8_t *w = z->win;
    while (run > 0 && !z->err) {
        int s = dsym(z, &z->mt);
        if (s < 256) { w[z->produced++ & WMASK] = (uint8_t)s; run--; continue; }
        s -= 256;
        int ml = s & 7, slot = s >> 3;
        if (ml == 7) ml += dsym(z, &z->lt);
        ml += 2;
        uint32_t mp;
        if (slot == 0) mp = z->R[0];
        else if (slot == 1) { mp = z->R[1]; z->R[1] = z->R[0]; z->R[0] = mp; }
        else if (slot == 2) { mp = z->R[2]; z->R[2] = z->R[0]; z->R[0] = mp; }
        else {
            int ex = EXTRA[slot];
            if (aligned && ex >= 3) {
                uint32_t v = 0;
                if (ex > 3) v = rbits(z, ex - 3) << 3;
                v += (uint32_t)dsym(z, &z->at);
                mp = BASE[slot] - 2 + v;
            } else if (ex) mp = BASE[slot] - 2 + rbits(z, ex);
            else mp = 1;
            z->R[2] = z->R[1]; z->R[1] = z->R[0]; z->R[0] = mp;
        }
        if (mp == 0 || mp > z->produced || mp > WMASK) { z->err = 1; break; }
        { /* FW: whole-match copy when neither side wraps the window (same bytes as the byte loop: memset for distance 1,
           * memmove when the source is not inside the span being written, else the byte loop) */
            uint32_t d = z->produced & WMASK, sr = (z->produced - mp) & WMASK;
            if (d + (uint32_t)ml <= WIN && sr + (uint32_t)ml <= WIN && mp >= (uint32_t)ml) memmove(w + d, w + sr, (size_t)ml);
            else if (d + (uint32_t)ml <= WIN && mp == 1) memset(w + d, w[sr], (size_t)ml);
            else for (int i = 0; i < ml; i++) { w[(z->produced + (uint32_t)i) & WMASK] = w[(z->produced + (uint32_t)i - mp) & WMASK]; }
            z->produced += (uint32_t)ml;
        }
        run -= ml;
    }
    return run;
}

/* Decode one chunk (z->chunk[0..clen)) producing frame_size bytes (minus carry). */
static int decode_frame(LzxStream *z, uint32_t frame_size) {
    z->p = 0; z->buf = 0; z->nb = 0;
    if (!z->header_read) {
        if (rbits(z, 1)) { z->intel = (rbits(z, 16) << 16) | rbits(z, 16); if (z->intel) return -1; }
        z->header_read = 1;
    }
    int togo = (int)frame_size - z->carry;
    z->carry = 0;
    while (togo > 0 && !z->err) {
        if (z->remain == 0) {
            if (z->btype == 3) { if (z->blen & 1) z->p++; z->buf = 0; z->nb = 0; }
            z->btype = (int)rbits(z, 3);
            uint32_t hi = rbits(z, 16);
            z->remain = z->blen = (hi << 8) | rbits(z, 8);
            int bt = z->btype;
            if (bt == 2) { uint8_t al[8]; for (int i = 0; i < 8; i++) al[i] = (uint8_t)rbits(z, 3); huff_build(&z->at, al, 8); }
            if (bt == 1 || bt == 2) {
                read_lens(z, z->mlens, 0, 256);
                read_lens(z, z->mlens, 256, MAIN_EL);
                huff_build(&z->mt, z->mlens, MAIN_EL);
                read_lens(z, z->llens, 0, 249);
                huff_build(&z->lt, z->llens, 249);
            } else if (bt == 3) {
                uint32_t consumed = z->p * 8 - (uint32_t)z->nb;
                z->p = (consumed / 16 + 1) * 2; z->buf = 0; z->nb = 0;
                if (z->p + 12 > z->clen) return -1;
                for (int k = 0; k < 3; k++) {
                    const uint8_t *q = z->chunk + z->p + 4 * k;
                    z->R[k] = (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24);
                }
                z->p += 12;
            } else return -1;
        }
        uint32_t run = z->remain < (uint32_t)togo ? z->remain : (uint32_t)togo;
        togo -= (int)run; z->remain -= run;
        if (z->btype == 3) {
            if (z->p + run > z->clen) return -1;
            for (uint32_t i = 0; i < run; i++) z->win[z->produced++ & WMASK] = z->chunk[z->p++];
            continue;
        }
        int left = decode_run(z, (int)run);
        if (left < 0) {
            if ((uint32_t)(-left) > z->remain) return -1;
            z->remain -= (uint32_t)(-left); z->carry = -left;  /* produced bytes belong to the next frame */
            togo = 0;
        }
    }
    return z->err ? -1 : 0;
}

static int next_chunk(LzxStream *z) {
    uint8_t h[5]; uint32_t frame, blk;
    if (z->rd(z->ud, h, 1) != 1) return -1;
    if (h[0] == 0xFF) {
        if (z->rd(z->ud, h + 1, 4) != 4) return -1;
        frame = ((uint32_t)h[1] << 8) | h[2]; blk = ((uint32_t)h[3] << 8) | h[4];
    } else {
        if (z->rd(z->ud, h + 1, 1) != 1) return -1;
        frame = 0x8000; blk = ((uint32_t)h[0] << 8) | h[1];
    }
    if (blk == 0 || frame == 0 || blk > 65536u) return -1;
    if (z->rd(z->ud, z->chunk, blk) != blk) return -1;
    memset(z->chunk + blk, 0, 32);
    z->clen = blk;
    return decode_frame(z, frame);
}

LzxStream *lzx_open(XnbReadFn rd, void *ud, uint32_t out_size) {
    init_tables();
    LzxStream *z = (LzxStream *)calloc(1, sizeof *z);
    if (!z) return NULL;
    z->win = (uint8_t *)malloc(WIN);
    z->chunk = (uint8_t *)malloc(CHUNK_MAX);
    if (!z->win || !z->chunk) { lzx_close(z); return NULL; }
    z->rd = rd; z->ud = ud; z->out_size = out_size;
    z->R[0] = z->R[1] = z->R[2] = 1;
    return z;
}

size_t lzx_read(LzxStream *z, void *dst, size_t n) {
    uint8_t *o = (uint8_t *)dst; size_t got = 0;
    if (n > (size_t)(z->out_size - z->consumed)) n = z->out_size - z->consumed;
    while (got < n) {
        if (z->consumed == z->produced) {
            if (z->err || z->produced >= z->out_size) break;
            if (next_chunk(z) < 0) { z->err = 1; break; }
            if (z->consumed == z->produced) continue;
        }
        size_t avail = z->produced - z->consumed, take = n - got;
        if (take > avail) take = avail;
        { /* FW: at most two spans out of the ring window */
            size_t st = z->consumed & WMASK, first = WIN - st < take ? WIN - st : take;
            memcpy(o + got, z->win + st, first);
            if (first < take) memcpy(o + got + first, z->win, take - first);
        }
        z->consumed += (uint32_t)take; got += take;
    }
    return got;
}

int lzx_failed(const LzxStream *z) { return z->err; }

void lzx_close(LzxStream *z) {
    if (!z) return;
    free(z->win); free(z->chunk); free(z);
}
