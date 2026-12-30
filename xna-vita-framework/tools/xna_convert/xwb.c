/* FW: PC content converter (origin: xna-games-collection/convert/xwb.c) */
/* Xbox 360 XACT wave bank reader. Layout notes: AUDIO_FEASIBILITY.md section XWB. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "xwb.h"
#include "xc_wav.h"
#ifndef XWB_PCM_ONLY
#include "wma.h"
#endif

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
static void wput32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void wput16(uint8_t *p, uint32_t v) { p[0] = v >> 8; p[1] = v; }

const char *xwb_strerror(int c) {
    switch (c) {
    case XWB_OK: return "ok"; case XWB_ERR_IO: return "io/truncated"; case XWB_ERR_FORMAT: return "bad format";
    case XWB_ERR_UNSUPPORTED: return "unsupported codec"; case XWB_ERR_NOMEM: return "out of memory";
    case XWB_ERR_RANGE: return "index out of range"; case XWB_ERR_DECODE: return "decode error";
    }
    return "?";
}

static uint8_t *load(FILE *f, uint32_t off, uint32_t len) {
    uint8_t *b = malloc(len ? len : 1);
    if (!b) return NULL;
    if (fseek(f, (long)off, SEEK_SET) || (len && fread(b, 1, len, f) != len)) { free(b); return NULL; }
    return b;
}

int xwb_open(Xwb *x, const char *path) {
    uint8_t h[52], *bd = NULL; uint32_t seg[10], bdlen;
    memset(x, 0, sizeof *x);
    x->f = xc_fopen_in(path); if (!x->f) return XWB_ERR_IO;
    if (fread(h, 1, 52, x->f) != 52) { xwb_close(x); return XWB_ERR_IO; }
    if (memcmp(h, "DNBW", 4)) { xwb_close(x); return XWB_ERR_FORMAT; }   /* little-endian 'WBND' (PC) banks are not handled */
    x->version = (int)be32(h + 4); x->header_version = (int)be32(h + 8);
    if (x->version < 43 || x->version > 46) { xwb_close(x); return XWB_ERR_UNSUPPORTED; }
    for (int i = 0; i < 10; i++) seg[i] = be32(h + 12 + 4 * i);
    bdlen = seg[1];
    if (bdlen < 88 || bdlen > 4096) { xwb_close(x); return XWB_ERR_FORMAT; }
    bd = load(x->f, seg[0], bdlen); if (!bd) { xwb_close(x); return XWB_ERR_IO; }
    x->bank_flags = be32(bd); x->count = (int)be32(bd + 4);
    memcpy(x->name, bd + 8, 64); x->name[64] = 0;
    x->entry_size = be32(bd + 72); x->align = be32(bd + 80);
    free(bd);
    x->streaming = x->bank_flags & 1;
    if (x->bank_flags & 0x20000) { xwb_close(x); return XWB_ERR_UNSUPPORTED; }   /* compact entries: not present in the corpus */
    if (x->entry_size < 24 || x->count < 0 || (uint64_t)x->count * x->entry_size > seg[3]) { xwb_close(x); return XWB_ERR_FORMAT; }
    x->meta = load(x->f, seg[2], seg[3]); if (!x->meta) { xwb_close(x); return XWB_ERR_IO; }
    x->seek_len = seg[5];
    if (seg[5]) { x->seek = load(x->f, seg[4], seg[5]); if (!x->seek) { xwb_close(x); return XWB_ERR_IO; } }
    x->wave_off = seg[8]; x->wave_len = seg[9];
    return XWB_OK;
}

void xwb_close(Xwb *x) {
    if (x->f) fclose(x->f);
    free(x->meta); free(x->seek);
    memset(x, 0, sizeof *x);
}
int xwb_count(Xwb *x) { return x->count; }

int xwb_entry(Xwb *x, int idx, XwbEntry *e) {
    const uint8_t *m; uint32_t fd, fmt;
    if (idx < 0 || idx >= x->count) return XWB_ERR_RANGE;
    memset(e, 0, sizeof *e);
    m = x->meta + (size_t)idx * x->entry_size;
    fd = be32(m); fmt = be32(m + 4);
    e->duration = fd >> 4;                       /* low 4 bits = entry flags */
    e->tag = fmt & 3; e->channels = (fmt >> 2) & 7; e->rate = (int)((fmt >> 5) & 0x3FFFF);
    e->align = (fmt >> 23) & 0xFF; e->bits = (fmt >> 31) ? 16 : 8;
    e->offset = be32(m + 8); e->length = be32(m + 12);
    e->loop_start = be32(m + 16); e->loop_length = be32(m + 20);
    if (e->tag == XWB_XMA && x->seek && (uint32_t)(idx + 1) * 4 <= x->seek_len) {
        /* SEEKTABLES: u32 offset[count] (relative to the end of this array), then per entry: u32 blocks, u32 cumulative samples[blocks] */
        uint64_t o = (uint64_t)be32(x->seek + 4 * idx) + 4u * (uint64_t)x->count;   /* 64-bit: a damaged bank must not wrap */
        if (o + 4 <= x->seek_len) {
            uint32_t n = be32(x->seek + o);
            if (n && o + 4 + 4 * (uint64_t)n <= x->seek_len) { e->seek_blocks = n; e->seek_samples = be32(x->seek + o + 4 * (uint64_t)n); }
        }
    }
    return XWB_OK;
}

static int pcm_export(XwbResult *x, const XwbEntry *e, const uint8_t *src, const char *wavPath) {
    uint32_t ch = e->channels, bps = e->bits / 8, frames, bytes;
    uint8_t *wh, *out;
    if (!ch || e->length >= 1u << 30) return XWB_ERR_FORMAT;   /* the 16-bit output size must fit 32 bits */
    frames = e->length / (ch * bps); bytes = frames * ch * 2;
    wh = malloc((size_t)bytes + 44); if (!wh) return XWB_ERR_NOMEM;   // FW: header and samples in one write
    out = wh + 44;
    for (uint32_t i = 0; i < frames * ch; i++) {
        if (bps == 2) { out[2 * i] = src[2 * i + 1]; out[2 * i + 1] = src[2 * i]; }      /* BE -> LE */
        else put16(out + 2 * i, (uint32_t)((int)src[i] - 128) << 8);                    /* u8 -> s16 */
    }
    memcpy(wh, "RIFF", 4); put32(wh + 4, 36 + bytes); memcpy(wh + 8, "WAVEfmt ", 8); put32(wh + 16, 16);
    put16(wh + 20, 1); put16(wh + 22, ch); put32(wh + 24, e->rate); put32(wh + 28, e->rate * ch * 2);
    put16(wh + 32, ch * 2); put16(wh + 34, 16); memcpy(wh + 36, "data", 4); put32(wh + 40, bytes);
    const int bad = xc_write_whole(wavPath, wh, (size_t)bytes + 44, &x->out);
    free(wh);
    if (bad) return XWB_ERR_IO;
    x->samples = frames;
    memset(&x->info, 0, sizeof x->info);
    x->info.sample_rate = e->rate; x->info.channels = (int)ch; x->info.samples = frames;
    return XWB_OK;
}

/* 52-byte big-endian XMA2WAVEFORMATEX synthesized from the entry's MiniWaveFormat + seek table (see AUDIO_FEASIBILITY.md XWB) */
static void make_fmt(uint8_t *f, const XwbEntry *e) {
    int ch = e->channels, ns = (ch + 1) / 2;
    uint32_t total = e->seek_samples ? e->seek_samples : e->duration;
    memset(f, 0, 52);
    wput16(f, 0x166); wput16(f + 2, ch); wput32(f + 4, e->rate); wput32(f + 8, e->rate * ch * 2 / 8);
    wput16(f + 12, ch * 2); wput16(f + 14, 16); wput16(f + 16, 34); wput16(f + 18, ns);
    wput32(f + 20, ch == 1 ? 1 : ch == 2 ? 3 : (1u << ch) - 1);          /* ChannelMask */
    wput32(f + 24, total);                                               /* SamplesEncoded */
    wput32(f + 28, 0x10000);                                             /* BytesPerBlock (XWB XMA blocks are 64 KB) */
    wput32(f + 36, total);                                               /* PlayLength */
    f[49] = 4;                                                           /* EncoderVersion */
    wput16(f + 50, e->seek_blocks ? e->seek_blocks : (e->length + 0xFFFF) / 0x10000);
}

// FW: xact parallel decode: the part of xwb_export that touches the Xwb stream (caller thread only)
int xwb_read_payload(Xwb *x, int idx, XwbEntry *e, uint8_t **buf) {
    int rc;
    *buf = NULL;
    if ((rc = xwb_entry(x, idx, e))) return rc;
    if ((uint64_t)e->offset + e->length > x->wave_len) return XWB_ERR_FORMAT;
    if (e->tag != XWB_PCM && e->tag != XWB_XMA && e->tag != XWB_WMA) return XWB_ERR_UNSUPPORTED;
#ifdef XWB_PCM_ONLY
    if (e->tag != XWB_PCM) return XWB_ERR_UNSUPPORTED;
#endif
    *buf = load(x->f, x->wave_off + e->offset, e->length);
    return *buf ? XWB_OK : XWB_ERR_IO;
}

void xwb_warm(void) {
#ifndef XWB_PCM_ONLY
    sfx_warm(); wma_warm();
#endif
}

void xwb_cool(void) {
#ifndef XWB_PCM_ONLY
    wma_guess_pool_free();
#endif
}

// FW: rate index 6 (2500 B/s, speech: Noyd, Rushing Punch) is read from the entry, not guessed: the trial only varies the average, and at 32 kHz these streams
// use 3 block sizes (flags2 0x17) instead of 4, so it settled on averages that decode without an error into wrong audio. Up to 22050 Hz both mean the same.
#ifndef XWB_PCM_ONLY
static int xwma_fixed(uint32_t si, int rate, int *avg, int *flags) {
    if (si != 6) return 0;
    *avg = 2500; *flags = rate == 32000 ? 0x17 : 0x1F;
    return 1;
}
#endif

// FW: xact parallel decode: pure decode of one loaded payload to a WAV file (no Xwb, no globals)
void xwb_decode_payload(const XwbEntry *ep, const uint8_t *buf, const char *wavPath, XwbResult *res) {
    const XwbEntry e = *ep; int rc = XWB_OK;
    memset(res, 0, sizeof *res);
    if (e.tag == XWB_PCM) rc = pcm_export(res, &e, buf, wavPath);
#ifndef XWB_PCM_ONLY
    else if (e.tag == XWB_WMA) {
        /* XACT xWMA: align field bits 0-4 = block align table index (verified: it divides every entry length); bits 5-7 are NOT an avg bytes/s index (one align value holds
         * 6000..18000 B/s streams), so the avg is recovered from the data (wma_guess_params) and the wmav2 extradata is the fixed flags2 = 0x1F of ffmpeg's xwma
         * demuxer (exp vlc, bit reservoir, variable block len, 4 block sizes); data = raw wmav2 blocks */
        static const int ba[16] = {929, 1487, 1280, 2230, 8917, 8192, 4459, 5945, 2304, 1536, 1485, 1008, 2731, 4096, 6827, 5462};
        static const int bps[7] = {12000, 24000, 4000, 6000, 8000, 20000, 2500};
        uint32_t bi = e.align & 0x1F, si = e.align >> 5; WmaInfo wi; int r;
        memset(&wi, 0, sizeof wi);
        if (bi >= 16 || si >= 7 || e.channels < 1 || e.channels > 2) rc = XWB_ERR_FORMAT;
        else {
            int avg = 0, fl = 0;
            if (xwma_fixed(si, e.rate, &avg, &fl)) r = wma_blocks_to_wav(e.channels, e.rate, ba[bi], avg, fl, buf, e.length, e.duration, wavPath, &wi);
            else r = wma_guess_to_wav(e.channels, e.rate, ba[bi], bps[si], buf, e.length, e.duration, wavPath, &wi, &avg, &fl);   // FW: trial and export in one decode where they agree
            res->wma_set = 1; res->wma_avg = avg; res->wma_flags = fl; res->out = wi.out;
            rc = r == WMA_OK ? XWB_OK : r == WMA_ERR_NOMEM ? XWB_ERR_NOMEM : r == WMA_ERR_IO ? XWB_ERR_IO : XWB_ERR_DECODE;
            res->decode_ms = wi.decode_ms;
            if (!rc) {
                res->samples = wi.samples; res->bad = wi.bad;
                res->info.sample_rate = e.rate; res->info.channels = e.channels; res->info.samples = wi.samples;
            }
        }
    } else {
        uint8_t fmt[52]; int r; make_fmt(fmt, &e);
        r = sfx_xma2_to_wav(fmt, buf, e.length, e.duration, wavPath, &res->info);
        rc = r == SFX_OK ? XWB_OK : r == SFX_ERR_NOMEM ? XWB_ERR_NOMEM : r == SFX_ERR_IO ? XWB_ERR_IO : XWB_ERR_DECODE;
        res->decode_ms = res->info.decode_ms; res->out = res->info.out;
        if (!rc) res->samples = res->info.samples;
    }
#endif
    res->rc = rc;
}

int xwb_export(Xwb *x, int idx, const char *wavPath) {
    XwbEntry e; int rc; uint8_t *buf; XwbResult r;
    x->last_bad_blocks = 0; memset(&x->last_out, 0, sizeof x->last_out);
    if ((rc = xwb_read_payload(x, idx, &e, &buf))) return rc;
    xwb_decode_payload(&e, buf, wavPath, &r);
    free(buf);
    x->last_decode_ms = r.decode_ms;
    if (r.wma_set) { x->last_wma_avg = r.wma_avg; x->last_wma_flags = r.wma_flags; }
    if (e.tag == XWB_XMA) x->last_info = r.info;   /* the decoder fills it even when it fails, as before */
    if (!r.rc) { x->last_out = r.out; x->last_samples = r.samples; x->last_bad_blocks = r.bad; x->last_info = r.info; }
    return r.rc;
}

/* Compact export of a compressed entry: 40-byte little-endian header + 52-byte XMA2WAVEFORMATEX (XMA only) + raw payload. No decoding except the WMA parameter trial.
 * Layout (documented in AUDIO_FEASIBILITY.md "XWV1"): magic "XWV1", tag (0x166 XMA2 / 0x161 WMA), channels, rate, block_align (WMA), avg bytes/s, total samples
 * per channel, payload size, flags2 (WMA wmav2 options), extra_len (52 for XMA, else 0). */
static void raw_header(uint8_t *hdr, const XwbEntry *e, uint32_t tag, uint32_t ba, uint32_t avg, uint32_t flags, uint32_t elen) {
    memcpy(hdr, "XWV1", 4); put32(hdr + 4, tag); put32(hdr + 8, e->channels); put32(hdr + 12, e->rate); put32(hdr + 16, ba); put32(hdr + 20, avg);
    put32(hdr + 24, e->duration); put32(hdr + 28, e->length); put32(hdr + 32, flags); put32(hdr + 36, elen);
}
#define RAW_PIECE (256u << 10)
static int export_raw(Xwb *x, int idx, const char *path, int have, int ga, int gf) {
    XwbEntry e; int rc; uint8_t hdr[40], fmt[52], small[4096]; uint32_t tag, ba = 0, avg, flags = 0, elen = 0; FILE *o;
    if ((rc = xwb_entry(x, idx, &e))) return rc;
    if ((uint64_t)e.offset + e.length > x->wave_len) return XWB_ERR_FORMAT;
    if (e.tag != XWB_XMA && e.tag != XWB_WMA) return XWB_ERR_UNSUPPORTED;
    x->last_bad_blocks = 0; memset(&x->last_out, 0, sizeof x->last_out);
#ifdef XWB_PCM_ONLY
    if (e.tag == XWB_WMA) return XWB_ERR_UNSUPPORTED;   /* the WMA parameter trial decodes */
    (void)have; (void)ga; (void)gf;
    tag = 0;
#else
    if (e.tag == XWB_WMA) {
        static const int bat[16] = {929, 1487, 1280, 2230, 8917, 8192, 4459, 5945, 2304, 1536, 1485, 1008, 2731, 4096, 6827, 5462};
        static const int bps[7] = {12000, 24000, 4000, 6000, 8000, 20000, 2500};
        uint32_t bi = e.align & 0x1F, si = e.align >> 5; int a = 0, fl = 0;
        if (bi >= 16 || si >= 7 || e.channels < 1 || e.channels > 2) return XWB_ERR_FORMAT;
        if (have) { a = ga; fl = gf; }   // FW: FW-XVC-TMF-SPEED: the trial already ran on a worker thread (same result as below)
        else if (!xwma_fixed(si, e.rate, &a, &fl)) {
        /* the parameter trial reads the first 400 blocks only, so that is all that is held in memory */
        uint32_t head = e.length < 400u * (uint32_t)bat[bi] ? e.length : 400u * (uint32_t)bat[bi];
        uint8_t *buf = load(x->f, x->wave_off + e.offset, head);
        if (!buf) return XWB_ERR_IO;
        if (wma_guess_params(e.channels, e.rate, bat[bi], (int)si, buf, e.length, e.duration, &a, &fl)) { a = bps[si]; fl = 0x1F; }
        free(buf);
        }
        x->last_wma_avg = a; x->last_wma_flags = fl;
        tag = 0x161; ba = (uint32_t)bat[bi]; avg = (uint32_t)a; flags = (uint32_t)fl;
    } else
#endif
    {
        make_fmt(fmt, &e); tag = 0x166; avg = be32(fmt + 8); elen = 52;
    }
    raw_header(hdr, &e, tag, ba, avg, flags, elen);
    if (fseek(x->f, (long)(x->wave_off + e.offset), SEEK_SET)) return XWB_ERR_IO;
    o = xc_fopen_out(path);
    if (!o) return XWB_ERR_IO;
    int ok = fwrite(hdr, 1, 40, o) == 40 && (!elen || fwrite(fmt, 1, elen, o) == elen);
    uint8_t *big = xc_xact_raw_mb > 0 && e.length > sizeof small ? malloc(RAW_PIECE) : NULL, *cp = big ? big : small;   // FW: FW-XVC-TMF-SPEED
    const uint32_t piece = big ? RAW_PIECE : (uint32_t)sizeof small;
    for (uint32_t left = e.length, n; ok && left; left -= n) {
        n = left < piece ? left : piece;
        ok = fread(cp, 1, n, x->f) == n && fwrite(cp, 1, n, o) == n;
    }
    free(big);
    if (fclose(o)) ok = 0;
    if (!ok) { remove(path); return XWB_ERR_IO; }
    x->last_samples = e.duration;
    return XWB_OK;
}

int xwb_export_raw(Xwb *x, int idx, const char *path) { return export_raw(x, idx, path, 0, 0, 0); }

// FW: FW-XVC-TMF-SPEED: on the console the 4 KB copy above cost 1.4 s per MB, on the one thread that walks the bank (TMF fw182: 90 s of Music.xwb's 123 s)
int xwb_raw_load(Xwb *x, int idx, XwbEntry *e, uint8_t **img) {
    int rc;
    *img = NULL;
    if ((rc = xwb_entry(x, idx, e))) return rc;
    if ((uint64_t)e->offset + e->length > x->wave_len) return XWB_ERR_FORMAT;
#ifdef XWB_PCM_ONLY
    if (e->tag != XWB_XMA) return XWB_ERR_UNSUPPORTED;
#else
    if (e->tag != XWB_XMA && e->tag != XWB_WMA) return XWB_ERR_UNSUPPORTED;
    if (e->tag == XWB_WMA && ((e->align & 0x1F) >= 16 || e->align >> 5 >= 7 || e->channels < 1 || e->channels > 2)) return XWB_ERR_FORMAT;
#endif
    const size_t head = e->tag == XWB_XMA ? 92 : 40;
    uint8_t *b = malloc(head + e->length);
    if (!b) return XWB_ERR_NOMEM;
    if (fseek(x->f, (long)(x->wave_off + e->offset), SEEK_SET) || (e->length && fread(b + head, 1, e->length, x->f) != e->length)) { free(b); return XWB_ERR_IO; }
    *img = b;
    return XWB_OK;
}
void xwb_raw_finish(const XwbEntry *e, uint8_t *img, const char *path, XwbResult *r) {
    size_t head = 40;
    memset(r, 0, sizeof *r);
    if (e->tag == XWB_XMA) {
        head = 92; make_fmt(img + 40, e);
        raw_header(img, e, 0x166, 0, be32(img + 48), 0, 52);
    }
#ifndef XWB_PCM_ONLY
    else {
        static const int bat[16] = {929, 1487, 1280, 2230, 8917, 8192, 4459, 5945, 2304, 1536, 1485, 1008, 2731, 4096, 6827, 5462};
        const int ba = bat[e->align & 0x1F]; const uint32_t t0 = xc_us();
        xwb_wma_trial(e, img + 40, ba, (int)(e->align >> 5), &r->wma_avg, &r->wma_flags);   /* looks at the first 400 blocks at most */
        xc_stat_add(XC_WS_TRIAL, xc_us() - t0);
        r->wma_set = 1;
        raw_header(img, e, 0x161, (uint32_t)ba, (uint32_t)r->wma_avg, (uint32_t)r->wma_flags, 0);
    }
#endif
    r->rc = xc_write_whole(path, img, head + e->length, &r->out) ? XWB_ERR_IO : XWB_OK;
    if (!r->rc) r->samples = e->duration;
}

#ifndef XWB_PCM_ONLY
// FW: FW-XVC-TMF-SPEED: the xWMA parameter trial of xwb_export_raw as its own steps, so it can run on a worker thread.
// load (caller thread only): the first 400 blocks of entry idx; *ba/*si are for xwb_wma_trial. 0 = ok, else the error xwb_export_raw would return.
int xwb_wma_trial_load(Xwb *x, int idx, XwbEntry *e, uint8_t **buf, uint32_t *head, int *ba, int *si) {
    static const int bat[16] = {929, 1487, 1280, 2230, 8917, 8192, 4459, 5945, 2304, 1536, 1485, 1008, 2731, 4096, 6827, 5462};
    int rc;
    if ((rc = xwb_entry(x, idx, e))) return rc;
    if ((uint64_t)e->offset + e->length > x->wave_len) return XWB_ERR_FORMAT;
    if (e->tag != XWB_WMA) return XWB_ERR_UNSUPPORTED;
    uint32_t bi = e->align & 0x1F, s = e->align >> 5;
    if (bi >= 16 || s >= 7 || e->channels < 1 || e->channels > 2) return XWB_ERR_FORMAT;
    *head = e->length < 400u * (uint32_t)bat[bi] ? e->length : 400u * (uint32_t)bat[bi];
    *buf = load(x->f, x->wave_off + e->offset, *head);
    if (!*buf) return XWB_ERR_IO;
    *ba = bat[bi]; *si = (int)s;
    return 0;
}
// the trial itself: pure (no Xwb), safe on a thread after xwb_warm()
void xwb_wma_trial(const XwbEntry *e, const uint8_t *buf, int ba, int si, int *avg, int *flags) {
    static const int bps[7] = {12000, 24000, 4000, 6000, 8000, 20000, 2500};
    int a = 0, fl = 0;
    if (!xwma_fixed((uint32_t)si, e->rate, &a, &fl) && wma_guess_params(e->channels, e->rate, ba, si, buf, e->length, e->duration, &a, &fl)) { a = bps[si]; fl = 0x1F; }
    *avg = a; *flags = fl;
}
// write the .xwav2 with the parameters from xwb_wma_trial: identical bytes to xwb_export_raw
int xwb_write_raw(Xwb *x, int idx, const char *path, int avg, int flags) { return export_raw(x, idx, path, 1, avg, flags); }
#endif

#ifdef XWB_PCM_ONLY
int xwb_xwav2_to_wav(const char *xwPath, const char *wavPath) { (void)xwPath; (void)wavPath; return XWB_ERR_UNSUPPORTED; }
#else
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* Reference/helper decoder for an .xwav2 file (the same path the game side must implement): -> PCM16 WAV via the existing decoders. */
int xwb_xwav2_to_wav(const char *xwPath, const char *wavPath) {
    FILE *f = fopen(xwPath, "rb"); uint8_t h[40], *b; uint32_t tag, ch, rate, ba, avg, samples, plen, flags, elen; int rc;
    if (!f) return XWB_ERR_IO;
    if (fread(h, 1, 40, f) != 40 || memcmp(h, "XWV1", 4)) { fclose(f); return XWB_ERR_FORMAT; }
    tag = le32(h + 4); ch = le32(h + 8); rate = le32(h + 12); ba = le32(h + 16); avg = le32(h + 20); samples = le32(h + 24);
    plen = le32(h + 28); flags = le32(h + 32); elen = le32(h + 36);
    if (elen > 64 || plen > (1u << 30)) { fclose(f); return XWB_ERR_FORMAT; }
    b = malloc(elen + plen + 1); if (!b) { fclose(f); return XWB_ERR_NOMEM; }
    if (fread(b, 1, elen + plen, f) != elen + plen) { fclose(f); free(b); return XWB_ERR_IO; }
    fclose(f);
    if (tag == 0x161) {
        WmaInfo wi; int r = wma_blocks_to_wav((int)ch, (int)rate, (int)ba, (int)avg, (int)flags, b + elen, plen, samples, wavPath, &wi);
        rc = r == WMA_OK ? XWB_OK : r == WMA_ERR_NOMEM ? XWB_ERR_NOMEM : r == WMA_ERR_IO ? XWB_ERR_IO : XWB_ERR_DECODE;
    } else if (tag == 0x166 && elen == 52) {
        int r = sfx_xma2_to_wav(b, b + elen, plen, samples, wavPath, NULL);
        rc = r == SFX_OK ? XWB_OK : r == SFX_ERR_NOMEM ? XWB_ERR_NOMEM : r == SFX_ERR_IO ? XWB_ERR_IO : XWB_ERR_DECODE;
    } else rc = XWB_ERR_FORMAT;
    free(b);
    return rc;
}
#endif

/* PCM -> <NNN>.wav, XMA2/WMA -> <NNN>.xwav2 (raw payload, not decoded); unsupported (ADPCM) skipped */
int xwb_export_all(Xwb *x, const char *dir) {
    int n = 0; char p[1024]; XwbEntry e;
    for (int i = 0; i < x->count; i++) {
        if (xwb_entry(x, i, &e)) continue;
        if (e.tag == XWB_XMA || e.tag == XWB_WMA) {
            snprintf(p, sizeof p, "%s/%03d.xwav2", dir, i);
            if (xwb_export_raw(x, i, p) == XWB_OK) n++;
        } else {
            snprintf(p, sizeof p, "%s/%03d.wav", dir, i);
            if (xwb_export(x, i, p) == XWB_OK) n++;
        }
    }
    return n;
}
