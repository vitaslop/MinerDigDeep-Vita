/* FW: PC content converter (origin: xna-games-collection/convert/sfx.c) */
/* XNB SoundEffect -> WAV. See sfx.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "xc_io.h"
#include "xnb.h"
#include "sfx.h"
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
#include "xc_wav.h"

#define XMA_PACKET 2048
#define OUTBUF 65536

typedef struct { XnbReadFn rd; void *ud; LzxStream *z; int err; } Src;

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }
static size_t src_read(Src *s, void *dst, size_t n) {
    size_t g = s->z ? lzx_read(s->z, dst, n) : s->rd(s->ud, dst, n);
    if (g != n) s->err = 1;
    return g;
}
static uint32_t rd_u8(Src *s) { uint8_t b = 0; src_read(s, &b, 1); return b; }
static uint32_t rd_u32(Src *s) { uint8_t b[4] = {0}; src_read(s, b, 4); return b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24); }
static uint32_t rd_v7(Src *s) {
    uint32_t v = 0; int sh = 0;
    for (;;) { uint32_t c = rd_u8(s); if (s->err) return 0; v |= (c & 0x7F) << sh; sh += 7; if (!(c & 0x80) || sh > 28) return v; }
}
static void skip(Src *s, uint32_t n) {
    uint8_t tmp[1024];
    while (n && !s->err) { uint32_t k = n < sizeof tmp ? n : (uint32_t)sizeof tmp; src_read(s, tmp, k); n -= k; }
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }

const char *sfx_strerror(int c) {
    switch (c) {
    case SFX_OK: return "ok"; case SFX_ERR_IO: return "io/truncated"; case SFX_ERR_FORMAT: return "bad format";
    case SFX_ERR_UNSUPPORTED: return "unsupported"; case SFX_ERR_NOMEM: return "out of memory";
    case SFX_ERR_NOT_SFX: return "primary asset is not a SoundEffect"; case SFX_ERR_LZX: return "lzx error";
    case SFX_ERR_DECODE: return "decode error";
    }
    return "?";
}

static void wav_header(uint8_t *h, int rate, int ch, uint32_t bytes) {
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + bytes); memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    put16(h + 20, 1); put16(h + 22, ch); put32(h + 24, rate); put32(h + 28, rate * ch * 2);
    put16(h + 32, ch * 2); put16(h + 34, 16); memcpy(h + 36, "data", 4); put32(h + 40, bytes);
}

typedef struct { AVCodecContext *c; AVFrame *fr; FILE *o; uint8_t *buf; size_t fill; uint64_t bytes; uint32_t samples; uint32_t max;
    uint8_t *out; size_t olen, ocap; int ch; } Dec;   /* FW: out: the WAV image of a whole decode (ocap bytes, header first), else NULL */

static int flush_out(Dec *d) {
    if (d->fill && fwrite(d->buf, 1, d->fill, d->o) != d->fill) return -1;
    d->bytes += d->fill; d->fill = 0; return 0;
}
static int drain(Dec *d) {
    while (avcodec_receive_frame(d->c, d->fr) >= 0) {
        AVFrame *fr = d->fr; int nch = fr->ch_layout.nb_channels; int ns = fr->nb_samples;
        if (d->max && d->samples + (uint32_t)ns > d->max) ns = d->max > d->samples ? (int)(d->max - d->samples) : 0;
        if (d->out) {
            const size_t n = (size_t)ns * (size_t)nch * 2;
            if (nch != d->ch || d->olen + n > d->ocap) return -1;
            xc_frame_s16(fr, ns, nch, d->out + d->olen); d->olen += n; d->samples += ns;
            continue;
        }
        for (int i = 0; i < ns; i++) for (int k = 0; k < nch; k++) {
            float v = fr->format == AV_SAMPLE_FMT_FLTP ? ((float *)fr->extended_data[k])[i]
                    : fr->format == AV_SAMPLE_FMT_FLT ? ((float *)fr->data[0])[i * nch + k]
                    : fr->format == AV_SAMPLE_FMT_S16P ? ((int16_t *)fr->extended_data[k])[i] / 32768.f
                    : fr->format == AV_SAMPLE_FMT_S16 ? ((int16_t *)fr->data[0])[i * nch + k] / 32768.f : 0;
            long s = lrintf(v * 32768.f); if (s > 32767) s = 32767; if (s < -32768) s = -32768;
            if (d->fill + 2 > OUTBUF && flush_out(d)) return -1;
            put16(d->buf + d->fill, (uint32_t)s & 0xFFFF); d->fill += 2;
        }
        d->samples += ns;
    }
    return 0;
}

int sfx_xnb_to_wav(const char *xnbPath, const char *wavPath, SfxInfo *info) {
    SfxInfo local; if (!info) info = &local;
    memset(info, 0, sizeof *info);
    FILE *f = xc_fopen_in(xnbPath); if (!f) return SFX_ERR_IO;
    Src s = {file_rd, f, NULL, 0};
    int rc = SFX_OK; FILE *o = NULL; uint8_t fmt[128]; AVCodecContext *c = NULL; AVPacket *pkt = NULL; Dec d; uint8_t *pk = NULL;
    uint8_t h[10], wh[44], ex[34];
    uint32_t nreaders, id, fl, dlen, tag, ch, rate, cb, ns; int is_sfx = 0; size_t chunk;
    const AVCodec *codec;
    struct timespec t0, t1;
    memset(&d, 0, sizeof d);
    clock_gettime(CLOCK_MONOTONIC, &t0);

    if (fread(h, 1, 10, f) != 10) { rc = SFX_ERR_IO; goto done; }
    if (h[0] != 'X' || h[1] != 'N' || h[2] != 'B') { rc = SFX_ERR_FORMAT; goto done; }
    if (h[3] != 'x') { rc = SFX_ERR_UNSUPPORTED; goto done; }           /* big-endian XMA2 only */
    if (h[4] < 3 || h[4] > 5 || (h[5] & 0x40)) { rc = SFX_ERR_UNSUPPORTED; goto done; }
    if (h[5] & 0x80) {
        uint8_t b[4]; uint32_t dsz;
        if (fread(b, 1, 4, f) != 4) { rc = SFX_ERR_IO; goto done; }
        dsz = b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24);
        s.z = lzx_open(file_rd, f, dsz);
        if (!s.z) { rc = SFX_ERR_NOMEM; goto done; }
    }
    nreaders = rd_v7(&s);
    for (uint32_t i = 0; i < nreaders && !s.err; i++) {
        uint32_t len = rd_v7(&s); char name[80]; uint32_t take = len < 79 ? len : 79;
        if (len > 4096) { rc = SFX_ERR_FORMAT; goto done; }
        src_read(&s, name, take); name[take] = 0; skip(&s, len - take); rd_u32(&s);
        if (i == 0) is_sfx = strstr(name, "SoundEffectReader") != NULL;
    }
    rd_v7(&s); id = rd_v7(&s);
    if (s.err) goto ioerr;
    if (id != 1 || !is_sfx) { rc = SFX_ERR_NOT_SFX; goto done; }
    fl = rd_u32(&s);
    if (s.err) goto ioerr;
    if (fl < 52 || fl > sizeof fmt) { rc = SFX_ERR_FORMAT; goto done; }
    src_read(&s, fmt, fl);
    dlen = rd_u32(&s);
    if (s.err) goto ioerr;
    tag = be16(fmt); ch = be16(fmt + 2); rate = be32(fmt + 4); cb = be16(fmt + 16);
    if (tag != 0x166 || cb != 34) { rc = SFX_ERR_UNSUPPORTED; goto done; }
    ns = be16(fmt + 18);
    if (!ch || ch > 8 || !ns || ns > 8 || !rate) { rc = SFX_ERR_FORMAT; goto done; }
    info->sample_rate = (int)rate; info->channels = (int)ch; info->streams = (int)ns;

    /* ffmpeg extradata = little-endian XMA2WAVEFORMATEX tail: u16 streams, u32 x7, u8 loopcount, u8 version, u16 blocks */
    put16(ex, ns);
    for (int i = 0; i < 7; i++) put32(ex + 2 + 4 * i, be32(fmt + 20 + 4 * i));
    ex[30] = fmt[48]; ex[31] = fmt[49]; put16(ex + 32, be16(fmt + 50));

    codec = avcodec_find_decoder(AV_CODEC_ID_XMA2);
    if (!codec) { rc = SFX_ERR_UNSUPPORTED; goto done; }
    c = avcodec_alloc_context3(codec); if (!c) { rc = SFX_ERR_NOMEM; goto done; }
    c->sample_rate = (int)rate; c->bit_rate = (int64_t)be32(fmt + 8) * 8; c->block_align = XMA_PACKET;
    av_channel_layout_default(&c->ch_layout, (int)ch);
    c->extradata = av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE); if (!c->extradata) { rc = SFX_ERR_NOMEM; goto done; }
    memcpy(c->extradata, ex, 34); c->extradata_size = 34;
    if (avcodec_open2(c, codec, NULL) < 0) { rc = SFX_ERR_DECODE; goto done; }
    chunk = (size_t)XMA_PACKET * ns;
    pkt = av_packet_alloc(); d.fr = av_frame_alloc(); d.buf = malloc(OUTBUF); d.c = c; pk = malloc(chunk);
    if (!pkt || !d.fr || !d.buf || !pk) { rc = SFX_ERR_NOMEM; goto done; }
    o = xc_fopen_out(wavPath); if (!o) { rc = SFX_ERR_IO; goto done; }
    d.o = o;
    wav_header(wh, (int)rate, (int)ch, 0);
    if (fwrite(wh, 1, 44, o) != 44) { rc = SFX_ERR_IO; goto done; }

    /* one ffmpeg packet = one 2048-byte XMA packet from each stream (streams are interleaved packet by packet) */
    for (uint32_t off = 0; off < dlen; off += (uint32_t)chunk) {
        size_t len = dlen - off < chunk ? dlen - off : chunk; int r;
        if (src_read(&s, pk, len) != len) goto ioerr;
        if (len < chunk) memset(pk + len, 0, chunk - len);
        if (av_new_packet(pkt, (int)chunk) < 0) { rc = SFX_ERR_NOMEM; goto done; }
        memcpy(pkt->data, pk, chunk);
        r = avcodec_send_packet(c, pkt); av_packet_unref(pkt);
        if (r < 0) { rc = SFX_ERR_DECODE; goto done; }
        if (drain(&d)) { rc = SFX_ERR_IO; goto done; }
    }
    avcodec_send_packet(c, NULL);
    if (drain(&d) || flush_out(&d)) { rc = SFX_ERR_IO; goto done; }
    info->loop_start = rd_u32(&s); info->loop_length = rd_u32(&s); info->duration_ms = rd_u32(&s);
    if (s.err) info->loop_start = info->loop_length = info->duration_ms = 0;   /* trailer optional */
    info->samples = d.samples;
    wav_header(wh, (int)rate, (int)ch, (uint32_t)d.bytes);
    if (fseek(o, 0, SEEK_SET) || fwrite(wh, 1, 44, o) != 44) { rc = SFX_ERR_IO; goto done; }
    goto done;
ioerr:
    rc = s.z && lzx_failed(s.z) ? SFX_ERR_LZX : SFX_ERR_IO;
done:
    clock_gettime(CLOCK_MONOTONIC, &t1);
    info->decode_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    if (o && fclose(o) != 0 && rc == SFX_OK) rc = SFX_ERR_IO;
    if (rc != SFX_OK && o) remove(wavPath);
    if (c) avcodec_free_context(&c);
    if (pkt) av_packet_free(&pkt);
    if (d.fr) av_frame_free(&d.fr);
    free(d.buf); free(pk);
    if (s.z) lzx_close(s.z);
    fclose(f);
    return rc;
}

// FW: xact parallel decode: ffmpeg's static init must not first run on two threads at once (see wma_warm)
void sfx_warm(void) {
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_XMA2);
    if (!codec) return;
    for (int ch = 1; ch <= 2; ch++) {
        AVCodecContext *c = avcodec_alloc_context3(codec); uint8_t *ex;
        if (!c) return;
        c->sample_rate = 44100; c->bit_rate = 64000; c->block_align = XMA_PACKET;
        av_channel_layout_default(&c->ch_layout, ch);
        ex = av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE);
        if (ex) { put16(ex, 1); put32(ex + 2, ch == 1 ? 1 : 3); c->extradata = ex; c->extradata_size = 34; avcodec_open2(c, codec, NULL); }
        avcodec_free_context(&c);
    }
}

/* XMA2 payload in memory + big-endian 52-byte XMA2WAVEFORMATEX -> PCM16 WAV (used by xwb.c). max_samples 0 = all decoded samples,
 * otherwise the output is truncated to that many samples per channel. Same decode path as sfx_xnb_to_wav. */
int sfx_xma2_to_wav(const uint8_t *fmt, const uint8_t *data, size_t dlen, uint32_t max_samples, const char *wavPath, SfxInfo *info) {
    SfxInfo local; if (!info) info = &local;
    memset(info, 0, sizeof *info);
    int rc = SFX_OK; FILE *o = NULL; AVCodecContext *c = NULL; AVPacket *pkt = NULL; Dec d; uint8_t wh[44], ex[34];
    uint32_t ch, rate, ns; size_t chunk; const AVCodec *codec; struct timespec t0, t1;
    memset(&d, 0, sizeof d); d.max = max_samples;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (be16(fmt) != 0x166 || be16(fmt + 16) != 34) return SFX_ERR_UNSUPPORTED;
    ch = be16(fmt + 2); rate = be32(fmt + 4); ns = be16(fmt + 18);
    if (!ch || ch > 8 || !ns || ns > 8 || !rate) return SFX_ERR_FORMAT;
    info->sample_rate = (int)rate; info->channels = (int)ch; info->streams = (int)ns;
    put16(ex, ns);
    for (int i = 0; i < 7; i++) put32(ex + 2 + 4 * i, be32(fmt + 20 + 4 * i));
    ex[30] = fmt[48]; ex[31] = fmt[49]; put16(ex + 32, be16(fmt + 50));
    codec = avcodec_find_decoder(AV_CODEC_ID_XMA2);
    if (!codec) return SFX_ERR_UNSUPPORTED;
    c = avcodec_alloc_context3(codec); if (!c) return SFX_ERR_NOMEM;
    c->sample_rate = (int)rate; c->bit_rate = (int64_t)be32(fmt + 8) * 8; c->block_align = XMA_PACKET;
    av_channel_layout_default(&c->ch_layout, (int)ch);
    c->extradata = av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE); if (!c->extradata) { rc = SFX_ERR_NOMEM; goto done; }
    memcpy(c->extradata, ex, 34); c->extradata_size = 34;
    if (avcodec_open2(c, codec, NULL) < 0) { rc = SFX_ERR_DECODE; goto done; }
    chunk = (size_t)XMA_PACKET * ns;
    pkt = av_packet_alloc(); d.fr = av_frame_alloc(); d.buf = malloc(OUTBUF); d.c = c;
    if (!pkt || !d.fr || !d.buf) { rc = SFX_ERR_NOMEM; goto done; }
    d.ch = (int)ch; d.ocap = xc_whole_size(max_samples, (int)ch); d.olen = 44;
    if (d.ocap) d.out = malloc(d.ocap);   // FW: no memory = the streaming writer
    if (!d.out) {
    o = xc_fopen_out(wavPath); if (!o) { rc = SFX_ERR_IO; goto done; }
    d.o = o;
    wav_header(wh, (int)rate, (int)ch, 0);
    if (fwrite(wh, 1, 44, o) != 44) { rc = SFX_ERR_IO; goto done; }
    }
    for (size_t off = 0; off < dlen; off += chunk) {
        size_t len = dlen - off < chunk ? dlen - off : chunk; int r;
        if (av_new_packet(pkt, (int)chunk) < 0) { rc = SFX_ERR_NOMEM; goto done; }
        memcpy(pkt->data, data + off, len);
        if (len < chunk) memset(pkt->data + len, 0, chunk - len);
        r = avcodec_send_packet(c, pkt); av_packet_unref(pkt);
        if (r < 0) { rc = SFX_ERR_DECODE; goto done; }
        if (drain(&d)) { rc = SFX_ERR_IO; goto done; }
    }
    avcodec_send_packet(c, NULL);
    if (drain(&d) || (!d.out && flush_out(&d))) { rc = SFX_ERR_IO; goto done; }
    info->samples = d.samples;
    if (!d.out) {
    wav_header(wh, (int)rate, (int)ch, (uint32_t)d.bytes);
    if (fseek(o, 0, SEEK_SET) || fwrite(wh, 1, 44, o) != 44) { rc = SFX_ERR_IO; goto done; }
    }
done:
    clock_gettime(CLOCK_MONOTONIC, &t1);
    info->decode_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    xc_stat_add(XC_WS_DECODE, (uint32_t)(info->decode_ms * 1000));
    if (rc == SFX_OK && d.out) {
        wav_header(d.out, (int)rate, (int)ch, (uint32_t)(d.olen - 44));
        if (xc_write_whole(wavPath, d.out, d.olen, &info->out)) rc = SFX_ERR_IO;
    }
    if (o && fclose(o) != 0 && rc == SFX_OK) rc = SFX_ERR_IO;
    if (rc != SFX_OK && o) remove(wavPath);
    if (c) avcodec_free_context(&c);
    if (pkt) av_packet_free(&pkt);
    if (d.fr) av_frame_free(&d.fr);
    free(d.buf); free(d.out);
    return rc;
}
