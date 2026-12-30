// FW: conversion kind: SoundEffect XNB -> .wav (needs libavcodec); FW: with XvcJob.xma_passthrough -> RIFF/XMA2 .xma (no decode)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfx.h"
#include "xc_io.h"
#include "xvc_kind.h"

static int match(const char* reader, const char* path) { (void)path; return xvc_reader_has(reader, "SoundEffectReader"); }

/* ---- FW: xvc xma_passthrough (layout as Miner Dig Deep's xma.cpp Xma2Riff) ---- */
typedef struct { void* f; LzxStream* z; int err; } XSrc;
static size_t x_read(XSrc* s, void* dst, size_t n) {
    size_t g = s->z ? lzx_read(s->z, dst, n) : fread(dst, 1, n, (FILE*)s->f);
    if (g != n) s->err = 1;
    return g;
}
static size_t x_file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }
static uint32_t x_u8(XSrc* s) { uint8_t b = 0; x_read(s, &b, 1); return b; }
static uint32_t x_u32(XSrc* s) { uint8_t b[4] = { 0 }; x_read(s, b, 4); return b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24); }
static uint32_t x_v7(XSrc* s) {
    uint32_t v = 0;
    int sh = 0;
    for (;;) { uint32_t c = x_u8(s); if (s->err) return 0; v |= (c & 0x7F) << sh; sh += 7; if (!(c & 0x80) || sh > 28) return v; }
}
static void x_skip(XSrc* s, uint32_t n) {
    uint8_t t[512];
    while (n && !s->err) { uint32_t k = n < sizeof t ? n : (uint32_t)sizeof t; x_read(s, t, k); n -= k; }
}
static uint32_t rb32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t rb16(const uint8_t* p) { return p[0] << 8 | p[1]; }
static void w32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void w16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* the XNB's XMA2 payload copied into out as RIFF/XMA2. SFX_OK or SFX_ERR_*; info as sfx_xnb_to_wav (samples = fmt play_length). */
static int xnb_to_xma(const char* in, const char* out, SfxInfo* info) {
    memset(info, 0, sizeof *info);
    FILE* f = xc_fopen_in(in);
    if (!f) return SFX_ERR_IO;
    XSrc s = { f, NULL, 0 };
    int rc = SFX_OK, is_sfx = 0;
    FILE* o = NULL;
    uint8_t fmt[128], h[10], hd[80], *pk = NULL;
    uint32_t nreaders, id, fl, dlen, ch, rate, ns;
    enum { CH = 32768 };
    if (fread(h, 1, 10, f) != 10) { rc = SFX_ERR_IO; goto done; }
    if (h[0] != 'X' || h[1] != 'N' || h[2] != 'B') { rc = SFX_ERR_FORMAT; goto done; }
    if (h[3] != 'x' || h[4] < 3 || h[4] > 5 || (h[5] & 0x40)) { rc = SFX_ERR_UNSUPPORTED; goto done; }
    if (h[5] & 0x80) {
        uint8_t b[4];
        if (fread(b, 1, 4, f) != 4) { rc = SFX_ERR_IO; goto done; }
        s.z = lzx_open(x_file_rd, f, b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24));
        if (!s.z) { rc = SFX_ERR_NOMEM; goto done; }
    }
    nreaders = x_v7(&s);
    for (uint32_t i = 0; i < nreaders && !s.err; i++) {
        uint32_t len = x_v7(&s), take = len < 79 ? len : 79;
        char name[80];
        if (len > 4096) { rc = SFX_ERR_FORMAT; goto done; }
        x_read(&s, name, take);
        name[take] = 0;
        x_skip(&s, len - take);
        x_u32(&s);
        if (i == 0) is_sfx = strstr(name, "SoundEffectReader") != NULL;
    }
    x_v7(&s);
    id = x_v7(&s);
    if (s.err) goto ioerr;
    if (id != 1 || !is_sfx) { rc = SFX_ERR_NOT_SFX; goto done; }
    fl = x_u32(&s);
    if (s.err) goto ioerr;
    if (fl < 52 || fl > sizeof fmt) { rc = SFX_ERR_FORMAT; goto done; }
    x_read(&s, fmt, fl);
    dlen = x_u32(&s);
    if (s.err) goto ioerr;
    ch = rb16(fmt + 2); rate = rb32(fmt + 4); ns = rb16(fmt + 18);
    if (rb16(fmt) != 0x166 || rb16(fmt + 16) != 34) { rc = SFX_ERR_UNSUPPORTED; goto done; }
    if (!ch || ch > 8 || !ns || ns > 8 || !rate) { rc = SFX_ERR_FORMAT; goto done; }
    info->sample_rate = (int)rate; info->channels = (int)ch; info->streams = (int)ns;
    info->samples = rb32(fmt + 36) ? rb32(fmt + 36) : rb32(fmt + 24);
    /* "RIFF" size "WAVE" "fmt " 52 | tag ch rate avg align bits cb | tail 34 (u16 streams, u32 x7, u8 loops, u8 version, u16 blocks) | "data" n */
    memcpy(hd, "RIFF", 4); w32(hd + 4, 4 + 8 + 52 + 8 + dlen); memcpy(hd + 8, "WAVEfmt ", 8); w32(hd + 16, 52);
    w16(hd + 20, rb16(fmt)); w16(hd + 22, ch); w32(hd + 24, rate); w32(hd + 28, rb32(fmt + 8));
    w16(hd + 32, rb16(fmt + 12)); w16(hd + 34, rb16(fmt + 14)); w16(hd + 36, rb16(fmt + 16));
    w16(hd + 38, ns);
    for (int i = 0; i < 7; i++) w32(hd + 40 + 4 * i, rb32(fmt + 20 + 4 * i));
    hd[68] = fmt[48]; hd[69] = fmt[49]; w16(hd + 70, rb16(fmt + 50));
    memcpy(hd + 72, "data", 4); w32(hd + 76, dlen);
    o = xc_fopen_out(out);
    if (!o) { rc = SFX_ERR_IO; goto done; }
    if (fwrite(hd, 1, sizeof hd, o) != sizeof hd) { rc = SFX_ERR_IO; goto done; }
    pk = (uint8_t*)malloc(CH);
    if (!pk) { rc = SFX_ERR_NOMEM; goto done; }
    for (uint32_t off = 0; off < dlen; off += CH) {
        size_t len = dlen - off < CH ? dlen - off : CH;
        if (x_read(&s, pk, len) != len) goto ioerr;
        if (fwrite(pk, 1, len, o) != len) { rc = SFX_ERR_IO; goto done; }
    }
    info->loop_start = x_u32(&s); info->loop_length = x_u32(&s); info->duration_ms = x_u32(&s);
    if (s.err) info->loop_start = info->loop_length = info->duration_ms = 0; /* the trailer is optional */
    goto done;
ioerr:
    rc = s.z && lzx_failed(s.z) ? SFX_ERR_LZX : SFX_ERR_IO;
done:
    if (o && fclose(o) != 0 && rc == SFX_OK) rc = SFX_ERR_IO;
    if (rc != SFX_OK && o) remove(out);
    free(pk);
    if (s.z) lzx_close(s.z);
    fclose(f);
    return rc;
}

/* FW: xvc sound_loop: <name>.loop = "loop_start loop_length duration_ms\n" (samples, samples, ms) from the XNB trailer; read by pack360 */
static int write_loop(XvcCtx* c, const SfxInfo* si) {
    const char* lp = xvc_out(c, ".loop");
    FILE* f = lp ? xvc_fopen_out(lp, "wb") : NULL;
    if (!f) return -1;
    int bad = fprintf(f, "%u %u %u\n", (unsigned)si->loop_start, (unsigned)si->loop_length, (unsigned)si->duration_ms) < 0;
    return fclose(f) || bad ? -1 : 0;
}

static int convert(XvcCtx* c) {
    SfxInfo si;
    const XvcJob* job = xvc_job_of(c);
    int xma = job && job->xma_passthrough;
    const char* to = xvc_out(c, xma ? ".xma" : ".wav");
    int rc = !to ? SFX_ERR_IO : xma ? xnb_to_xma(xvc_in(c), to, &si) : sfx_xnb_to_wav(xvc_in(c), to, &si);
    if (rc == SFX_ERR_NOT_SFX) return XVC_NOT_MINE;
    if (rc != SFX_OK) { xvc_fail_xnb(c, "sound", rc, sfx_strerror(rc)); return XVC_DONE; }
    if (!si.samples && xvc_serial_only(c)) return XVC_DONE;
    if (job && job->sound_loop && write_loop(c, &si)) { xvc_fail_write(c, "sound loop info"); return XVC_DONE; }
    xvc_count(c, XVC_N_SOUND, 1);
    if (!si.samples) rep_add(REP_NOOUTPUT, xvc_in(c), -1, xma ? "SoundEffect: XMA2 with no samples" : "SoundEffect: WAV with no samples");
    return XVC_DONE;
}
const XvcKind xvc_kind_sound = { "sound", 1, match, convert, 1, -1 };
