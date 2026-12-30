/* FW: PC content converter (origin: xna-games-collection/convert/wma.c) */
/* ASF demuxer (minimal) + wmav2 decode to PCM16 WAV. See wma.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <pthread.h>
#include "xc_io.h"
#include "wma.h"
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
#include "xc_wav.h"

#define OUTBUF 65536
#define MAXOBJ 65536

static uint32_t le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t le64(const uint8_t *p) { return le32(p) | ((uint64_t)le32(p + 4) << 32); }
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }

const char *wma_strerror(int c) {
    switch (c) {
    case WMA_OK: return "ok"; case WMA_ERR_IO: return "io/truncated"; case WMA_ERR_FORMAT: return "bad format";
    case WMA_ERR_UNSUPPORTED: return "unsupported"; case WMA_ERR_NOMEM: return "out of memory"; case WMA_ERR_DECODE: return "decode error";
    }
    return "?";
}

static void wav_header(uint8_t *h, int rate, int ch, uint32_t bytes) {
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + bytes); memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    put16(h + 20, 1); put16(h + 22, ch); put32(h + 24, rate); put32(h + 28, rate * ch * 2);
    put16(h + 32, ch * 2); put16(h + 34, 16); memcpy(h + 36, "data", 4); put32(h + 40, bytes);
}

/* ---- decoder wrapper ---- */
typedef struct { AVCodecContext *c; AVFrame *fr; AVPacket *pkt; FILE *o; uint8_t *buf; size_t fill; uint64_t bytes; uint32_t samples, max, blocks, errs; int rate, ch; int mem; uint8_t *out; size_t olen, ocap;
    size_t whole; } Dec;   /* mem: samples go to out, not a file. FW: whole: bytes of the WAV built in out (header first), 0 = not */

static int dec_open1(Dec *d, int tag, int ch, int rate, int block_align, int avg_bps, const uint8_t *extra, int extra_size) {
    const AVCodec *codec = avcodec_find_decoder(tag == 0x162 ? AV_CODEC_ID_WMAPRO : AV_CODEC_ID_WMAV2);
    if (!codec) return WMA_ERR_UNSUPPORTED;
    if (ch < 1 || ch > 2 || rate < 8000 || rate > 96000 || block_align < 1 || block_align > MAXOBJ) return WMA_ERR_FORMAT;
    d->c = avcodec_alloc_context3(codec); if (!d->c) return WMA_ERR_NOMEM;
    d->c->sample_rate = rate; d->c->bit_rate = (int64_t)avg_bps * 8; d->c->block_align = block_align;
    av_channel_layout_default(&d->c->ch_layout, ch);
    d->c->extradata = av_mallocz(extra_size + AV_INPUT_BUFFER_PADDING_SIZE); if (!d->c->extradata) return WMA_ERR_NOMEM;
    if (extra_size) memcpy(d->c->extradata, extra, extra_size);
    d->c->extradata_size = extra_size;
    if (avcodec_open2(d->c, codec, NULL) < 0) return WMA_ERR_DECODE;
    d->pkt = av_packet_alloc(); d->fr = av_frame_alloc(); d->buf = malloc(OUTBUF);
    if (!d->pkt || !d->fr || !d->buf) return WMA_ERR_NOMEM;
    d->rate = rate; d->ch = ch;
    return WMA_OK;
}
static int dec_open(Dec *d, int tag, int ch, int rate, int block_align, int avg_bps, const uint8_t *extra, int extra_size) {
    const uint32_t t0 = xc_us();
    const int rc = dec_open1(d, tag, ch, rate, block_align, avg_bps, extra, extra_size);
    xc_stat_add(XC_WS_OPEN, xc_us() - t0); xc_stat_add(XC_WS_OPENS, 1);   /* FW: summary line of the job */
    return rc;
}
static void dec_close(Dec *d) {
    if (d->c) avcodec_free_context(&d->c);
    if (d->pkt) av_packet_free(&d->pkt);
    if (d->fr) av_frame_free(&d->fr);
    free(d->buf); free(d->out);
}
static int flush_out(Dec *d) {
    if (d->mem && d->fill) {
        if (d->olen + d->fill > d->ocap) {
            size_t cap = (d->olen + d->fill) * 2; uint8_t *n = realloc(d->out, cap);
            if (!n) return -1;
            d->out = n; d->ocap = cap;
        }
        memcpy(d->out + d->olen, d->buf, d->fill); d->olen += d->fill;
    } else if (d->fill && fwrite(d->buf, 1, d->fill, d->o) != d->fill) return -1;
    d->bytes += d->fill; d->fill = 0; return 0;
}
static int drain(Dec *d) {
    while (avcodec_receive_frame(d->c, d->fr) >= 0) {
        AVFrame *fr = d->fr; int nch = fr->ch_layout.nb_channels, ns = fr->nb_samples;
        if (d->max && d->samples + (uint32_t)ns > d->max) ns = d->max > d->samples ? (int)(d->max - d->samples) : 0;
        if (d->whole && ns) {   /* FW: straight into the WAV image; no memory or an odd layout: this decode only counts */
            const size_t n = (size_t)ns * (size_t)nch * 2;
            if (!d->out && nch == d->ch && (d->out = malloc(d->whole))) { d->ocap = d->whole; d->olen = 44; }
            if (d->out && nch == d->ch && d->olen + n <= d->ocap) { xc_frame_s16(fr, ns, nch, d->out + d->olen); d->olen += n; }
            else { free(d->out); d->out = NULL; d->whole = 0; }
            d->samples += ns; continue;
        }
        if (!d->o && !d->mem) { d->samples += ns; continue; }       /* trial decode: count only */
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
/* feed one block; short blocks are zero padded to block_align (decoder needs full blocks) */
static int feed(Dec *d, const uint8_t *p, size_t n, int block_align) {
    size_t sz = n < (size_t)block_align ? (size_t)block_align : n; int r;
    if (av_new_packet(d->pkt, (int)sz) < 0) return WMA_ERR_NOMEM;
    memcpy(d->pkt->data, p, n); if (sz > n) memset(d->pkt->data + n, 0, sz - n);
    r = avcodec_send_packet(d->c, d->pkt); av_packet_unref(d->pkt);
    d->blocks++;
    if (r == AVERROR_INVALIDDATA) d->errs++;
    if (r == AVERROR_INVALIDDATA) return drain(d) ? WMA_ERR_IO : WMA_OK;   /* damaged block: skip it like the ffmpeg CLI does */
    if (r < 0) return WMA_ERR_DECODE;
    return drain(d) ? WMA_ERR_IO : WMA_OK;
}
static int dec_finish(Dec *d) {
    uint8_t wh[44];
    avcodec_send_packet(d->c, NULL);
    if (drain(d) || flush_out(d)) return WMA_ERR_IO;
    wav_header(wh, d->rate, d->ch, (uint32_t)d->bytes);
    if (fseek(d->o, 0, SEEK_SET) || fwrite(wh, 1, 44, d->o) != 44) return WMA_ERR_IO;
    return WMA_OK;
}
static int out_open(Dec *d, const char *wavPath) {
    uint8_t wh[44];
    d->o = xc_fopen_out(wavPath); if (!d->o) return WMA_ERR_IO;
    wav_header(wh, d->rate, d->ch, 0);
    return fwrite(wh, 1, 44, d->o) == 44 ? WMA_OK : WMA_ERR_IO;
}

/* ---- ASF ---- */
static const uint8_t G_HEADER[16] = {0x30,0x26,0xB2,0x75,0x8E,0x66,0xCF,0x11,0xA6,0xD9,0x00,0xAA,0x00,0x62,0xCE,0x6C};
static const uint8_t G_DATA[16]   = {0x36,0x26,0xB2,0x75,0x8E,0x66,0xCF,0x11,0xA6,0xD9,0x00,0xAA,0x00,0x62,0xCE,0x6C};
static const uint8_t G_FILEPROP[16] = {0xA1,0xDC,0xAB,0x8C,0x47,0xA9,0xCF,0x11,0x8E,0xE4,0x00,0xC0,0x0C,0x20,0x53,0x65};
static const uint8_t G_STREAMPROP[16] = {0x91,0x07,0xDC,0xB7,0xB7,0xA9,0xCF,0x11,0x8E,0xE6,0x00,0xC0,0x0C,0x20,0x53,0x65};
static const uint8_t G_AUDIO[16]  = {0x40,0x9E,0x69,0xF8,0x4D,0x5B,0xCF,0x11,0xA8,0xFD,0x00,0x80,0x5F,0x5C,0x44,0x2B};

typedef struct {
    FILE *f; uint32_t pktsize; uint64_t npackets, declared; int stream, tag, ch, rate, avg, align; uint8_t extra[64]; int extra_size;
    uint8_t *obj; uint32_t objnum, objsize, objgot; int objvalid; uint32_t dropped;
} Asf;

static uint32_t rdn(const uint8_t *p, int type) { return type == 1 ? p[0] : type == 2 ? le16(p) : type == 3 ? le32(p) : 0; }
static uint32_t szn(int type) { return type == 3 ? 4 : (uint32_t)type; }

static int asf_header(Asf *a) {
    uint8_t h[30], o[24], *b; uint32_t n; uint64_t hsz; int have_fp = 0, have_sp = 0;
    if (fread(h, 1, 30, a->f) != 30) return WMA_ERR_IO;
    if (memcmp(h, G_HEADER, 16)) return WMA_ERR_FORMAT;
    hsz = le64(h + 16); n = le32(h + 24);
    if (hsz < 30 || hsz > (1u << 24)) return WMA_ERR_FORMAT;
    hsz -= 30;
    for (uint32_t i = 0; i < n && hsz >= 24; i++) {
        uint64_t sz;
        if (fread(o, 1, 24, a->f) != 24) return WMA_ERR_IO;
        sz = le64(o + 16); if (sz < 24 || sz > hsz) return WMA_ERR_FORMAT;
        hsz -= sz; sz -= 24;
        if (!memcmp(o, G_FILEPROP, 16) || (!memcmp(o, G_STREAMPROP, 16) && !have_sp)) {
            b = malloc(sz ? sz : 1); if (!b) return WMA_ERR_NOMEM;
            if (fread(b, 1, sz, a->f) != sz) { free(b); return WMA_ERR_IO; }
            if (!memcmp(o, G_FILEPROP, 16)) {
                if (sz >= 80) { a->pktsize = le32(b + 68); a->npackets = le64(b + 24); a->declared = le64(b + 32); have_fp = 1; }
            } else if (sz >= 54 && !memcmp(b, G_AUDIO, 16)) {
                uint32_t tsl = le32(b + 40); const uint8_t *w = b + 54;
                if (tsl >= 18 && 54 + (uint64_t)tsl <= sz) {
                    a->stream = (int)(le16(b + 48) & 0x7F); a->tag = (int)le16(w); a->ch = (int)le16(w + 2); a->rate = (int)le32(w + 4);
                    a->avg = (int)le32(w + 8); a->align = (int)le16(w + 12);
                    a->extra_size = (int)le16(w + 16);
                    if (a->extra_size > (int)sizeof a->extra || 18 + a->extra_size > (int)tsl) { free(b); return WMA_ERR_FORMAT; }
                    memcpy(a->extra, w + 18, (size_t)a->extra_size); have_sp = 1;
                }
            }
            free(b);
        } else if (fseek(a->f, (long)sz, SEEK_CUR)) return WMA_ERR_IO;
    }
    if (hsz && fseek(a->f, (long)hsz, SEEK_CUR)) return WMA_ERR_IO;
    if (!have_fp || !have_sp) return WMA_ERR_FORMAT;
    if (a->pktsize < 16 || a->pktsize > (1u << 20)) return WMA_ERR_FORMAT;
    /* Data Object header: GUID 16, size u64, file id 16, packet count u64, reserved u16 */
    if (fread(h, 1, 24, a->f) != 24) return WMA_ERR_IO;
    if (memcmp(h, G_DATA, 16)) return WMA_ERR_FORMAT;
    if (fseek(a->f, 26, SEEK_CUR)) return WMA_ERR_IO;
    return WMA_OK;
}

static int obj_flush(Asf *a, Dec *d) {
    int rc = WMA_OK;
    if (a->objvalid && a->objgot >= a->objsize && a->objsize) rc = feed(d, a->obj, a->objsize, a->align);   /* incomplete objects are dropped */
    else if (a->objvalid) a->dropped++;
    a->objvalid = 0;
    return rc;
}

/* one payload of the audio stream: data for media object num at offset off, total object size osize */
static int payload(Asf *a, Dec *d, uint32_t num, uint32_t off, uint32_t osize, const uint8_t *p, uint32_t len) {
    int rc;
    if (osize == 0 || osize > MAXOBJ || off + (uint64_t)len > osize) return WMA_OK;   /* malformed payload: skip */
    if (!a->objvalid || num != a->objnum || osize != a->objsize) {
        if ((rc = obj_flush(a, d))) return rc;
        if (off != 0) return WMA_OK;                               /* start of the object lost: ignore its remaining fragments */
        a->objnum = num; a->objsize = osize; a->objgot = 0; a->objvalid = 1;
    }
    if (off != a->objgot) { a->objvalid = 0; a->dropped++; return WMA_OK; }   /* fragments are in order in CBR WMA files; a gap drops the object */
    memcpy(a->obj + off, p, len); a->objgot += len;
    if (a->objgot >= a->objsize) return obj_flush(a, d);
    return WMA_OK;
}

static int asf_packet(Asf *a, Dec *d, const uint8_t *pk, uint32_t n) {
    uint32_t pos = 0, padlen, cnt = 1; uint8_t flags, prop; int rc, multi, padtype, seqtype, lentype, pltype = 0;
    if (n < 2) return WMA_OK;
    if (pk[0] & 0x80) pos = 1 + (pk[0] & 0x0F);                      /* error correction data */
    if (pos + 2 > n) return WMA_OK;
    flags = pk[pos++]; prop = pk[pos++];
    multi = flags & 1; seqtype = (flags >> 1) & 3; padtype = (flags >> 3) & 3; lentype = (flags >> 5) & 3;
    if (pos + szn(lentype) + szn(seqtype) + szn(padtype) + 6 > n) return WMA_OK;
    pos += szn(lentype);                                              /* packet length: packets are fixed size here */
    pos += szn(seqtype);
    padlen = rdn(pk + pos, padtype); pos += szn(padtype);
    pos += 6;                                                         /* send time u32, duration u16 */
    if (padlen > n - pos) return WMA_OK;
    n -= padlen;                                                      /* payload area ends before the padding */
    if (multi) { if (pos >= n) return WMA_OK; cnt = pk[pos] & 0x3F; pltype = pk[pos] >> 6; pos++; }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t stream, num, off, rlen, dlen, osize = 0;
        uint32_t hdr = 1 + szn((prop >> 4) & 3) + szn((prop >> 2) & 3) + szn(prop & 3);
        if (pos + hdr > n) return WMA_OK;
        stream = pk[pos] & 0x7F; pos++;
        num = rdn(pk + pos, (prop >> 4) & 3); pos += szn((prop >> 4) & 3);
        off = rdn(pk + pos, (prop >> 2) & 3); pos += szn((prop >> 2) & 3);
        rlen = rdn(pk + pos, prop & 3); pos += szn(prop & 3);
        if (rlen == 1) return WMA_OK;                                 /* compressed payloads (not used by WMA audio) */
        if (rlen > n - pos) return WMA_OK;
        if (rlen >= 8) osize = le32(pk + pos);
        pos += rlen;
        if (multi) {
            if (pos + szn(pltype) > n) return WMA_OK;
            dlen = rdn(pk + pos, pltype); pos += szn(pltype);
        } else dlen = n - pos;
        if (dlen > n - pos) return WMA_OK;
        if ((int)stream == a->stream && (rc = payload(a, d, num, off, osize, pk + pos, dlen))) return rc;
        pos += dlen;
    }
    return WMA_OK;
}

int wma_asf_to_wav(const char *asfPath, const char *wavPath, WmaInfo *info) {
    WmaInfo local; Asf a; Dec d; int rc = WMA_OK; uint8_t *pk = NULL; struct timespec t0, t1;
    if (!info) info = &local;
    memset(info, 0, sizeof *info); memset(&a, 0, sizeof a); memset(&d, 0, sizeof d);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    a.f = xc_fopen_in(asfPath); if (!a.f) return WMA_ERR_IO;
    if ((rc = asf_header(&a))) goto done;
    info->sample_rate = a.rate; info->channels = a.ch; info->block_align = a.align; info->bit_rate = a.avg * 8; info->codec_tag = a.tag;
    if (a.tag != 0x161 && a.tag != 0x162) { rc = WMA_ERR_UNSUPPORTED; goto done; }
    if ((rc = dec_open(&d, a.tag, a.ch, a.rate, a.align, a.avg, a.extra, a.extra_size))) goto done;
    a.obj = malloc(MAXOBJ); pk = malloc(a.pktsize);
    if (!a.obj || !pk) { rc = WMA_ERR_NOMEM; goto done; }
    if ((rc = out_open(&d, wavPath))) goto done;
    for (uint64_t i = 0; !a.npackets || i < a.npackets; i++) {
        size_t g = fread(pk, 1, a.pktsize, a.f);
        if (g == 0) break;
        if (g < a.pktsize) memset(pk + g, 0, a.pktsize - g);
        info->packets++;
        if ((rc = asf_packet(&a, &d, pk, a.pktsize))) goto done;
        if (g < a.pktsize) break;
    }
    if ((rc = obj_flush(&a, &d))) goto done;
    rc = dec_finish(&d);
    info->samples = d.samples; info->blocks = d.blocks;
    info->bad = d.errs + a.dropped + (a.declared > info->packets ? (uint32_t)(a.declared - info->packets) : 0);   /* declared = the real packet count; npackets (loop bound) is the creation date field */
done:
    clock_gettime(CLOCK_MONOTONIC, &t1);
    info->decode_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    if (d.o && fclose(d.o) != 0 && rc == WMA_OK) rc = WMA_ERR_IO;
    if (rc != WMA_OK && d.o) remove(wavPath);
    dec_close(&d); free(a.obj); free(pk); fclose(a.f);
    return rc;
}

/* FW: audio. CONV-WMA-SONG: one ASF packet per step, decoded into memory. */
struct WmaStream { Asf a; Dec d; uint8_t *pk; long start; uint64_t i; int ended; size_t at; };

int wma_stream_rewind(WmaStream *s) {   /* a fresh decoder, so a repeat is sample for sample the first pass */
    int rc;
    dec_close(&s->d); memset(&s->d, 0, sizeof s->d); s->d.mem = 1;
    s->i = 0; s->ended = 1; s->at = 0; s->a.objvalid = 0; s->a.dropped = 0;
    if ((rc = dec_open(&s->d, s->a.tag, s->a.ch, s->a.rate, s->a.align, s->a.avg, s->a.extra, s->a.extra_size))) return rc;
    if (fseek(s->a.f, s->start, SEEK_SET)) return WMA_ERR_IO;
    s->ended = 0;
    return WMA_OK;
}

void wma_stream_close(WmaStream *s) {
    if (!s) return;
    dec_close(&s->d); free(s->a.obj); free(s->pk);
    if (s->a.f) fclose(s->a.f);
    free(s);
}

WmaStream *wma_stream_open(const char *asfPath, int *rate) { return wma_stream_open_ex(asfPath, rate, NULL, NULL); }

/* FW: XVC-BME1-LAYOUT: the same open, plus why it failed (WMA_ERR_*) and the ASF codec tag (0 = header not read) */
WmaStream *wma_stream_open_ex(const char *asfPath, int *rate, int *err, int *tag) {
    int rc = WMA_ERR_NOMEM;
    WmaStream *s = calloc(1, sizeof *s);
    if (err) *err = WMA_OK;
    if (tag) *tag = 0;
    if (!s) goto fail;
    s->a.f = xc_fopen_in(asfPath);   /* FW: XVC-WMA-PKG: through the hook, so a song inside a package (STFS source) opens */
    rc = s->a.f ? asf_header(&s->a) : WMA_ERR_IO;
    if (tag) *tag = s->a.tag;
    if (!rc && s->a.tag != 0x161 && s->a.tag != 0x162) rc = WMA_ERR_UNSUPPORTED;
    if (rc) goto fail;
    s->start = ftell(s->a.f);
    s->a.obj = malloc(MAXOBJ); s->pk = malloc(s->a.pktsize);
    if (s->start < 0) rc = WMA_ERR_IO;
    else if (!s->a.obj || !s->pk) rc = WMA_ERR_NOMEM;
    else rc = wma_stream_rewind(s);
    if (rc) goto fail;
    if (rate) *rate = s->a.rate;
    return s;
fail:
    if (err) *err = rc;
    wma_stream_close(s);
    return NULL;
}

static void stream_step(WmaStream *s) {
    size_t g = 0;
    if (!s->a.npackets || s->i < s->a.npackets) g = fread(s->pk, 1, s->a.pktsize, s->a.f);
    if (g) {
        if (g < s->a.pktsize) memset(s->pk + g, 0, s->a.pktsize - g);
        s->i++;
        if (asf_packet(&s->a, &s->d, s->pk, s->a.pktsize)) s->ended = 1;
    }
    if (!s->ended && g < s->a.pktsize) {   /* last packet: flush the decoder */
        if (!obj_flush(&s->a, &s->d)) { avcodec_send_packet(s->d.c, NULL); drain(&s->d); }
        s->ended = 1;
    }
    if (flush_out(&s->d)) s->ended = 1;
}

int wma_stream_read(WmaStream *s, int16_t *stereo, int frames) {
    int done = 0;
    while (done < frames) {
        const size_t step = (size_t)s->d.ch * 2;
        if (s->at + step <= s->d.olen) {
            const uint8_t *p = s->d.out + s->at;
            stereo[done * 2] = (int16_t)le16(p);
            stereo[done * 2 + 1] = (int16_t)le16(s->d.ch == 2 ? p + 2 : p);
            s->at += step; done++;
            continue;
        }
        s->at = 0; s->d.olen = 0;
        if (s->ended) break;
        stream_step(s);
    }
    return done;
}

static void mk_extra(uint8_t *ex, int flags2) { memset(ex, 0, 10); ex[4] = (uint8_t)flags2; ex[5] = (uint8_t)(flags2 >> 8); }

/* FW: FW-XVC-EZMUZE-5MIN: the decoder reads the avg bytes/s only through the derived settings below (ffmpeg wma.c ff_wma_init: block size count, offset field
 * width, high band / noise choice, coefficient table), so two candidates with the same key decode the same bytes identically and one trial answers for both.
 * On the console opening the decoder is nearly all of a trial (24 ms). The key may be finer than ffmpeg's split, never coarser. */
static uint32_t guess_key(int ch, int rate, int avg) {
    const int64_t br = (int64_t)avg * 8;
    const int flen = rate <= 16000 ? 512 : rate <= 22050 ? 1024 : 2048;
    const int r1 = rate >= 44100 ? 44100 : rate >= 22050 ? 22050 : rate >= 16000 ? 16000 : rate >= 11025 ? 11025 : 8000;
    const float bps = (float)br / (float)(ch * rate);
    float bps1 = bps; uint32_t obits = 0, band;
    if (ch == 2) bps1 = bps * 1.6;
    for (uint32_t v = (uint32_t)(int)(bps * flen / 8.0 + 0.5); v > 1; v >>= 1) obits++;
    if (r1 == 44100) band = bps1 >= 0.61;
    else if (r1 == 22050) band = bps1 >= 1.16 ? 2 : bps1 >= 0.72;
    else if (r1 == 16000) band = bps > 0.5;
    else if (r1 == 11025) band = 0;
    else band = bps <= 0.625 ? 0 : bps > 0.75 ? 2 : 1;
    return obits | band << 8 | (uint32_t)(bps1 < 0.72 ? 0 : bps1 < 1.16 ? 1 : 2) << 12 | (uint32_t)(br / ch >= 32000) << 16;
}
int wma_guess_every = 0;   /* 1 = try every candidate as before (host test reference) */
int wma_guess_probe = 4;   /* FW: blocks a used decoder looks at before a new one is opened; 0 = always open one */
unsigned long wma_guess_opens = 0, wma_guess_packets = 0;   /* decoders opened / blocks decoded by the last call on any thread (test and trace only) */

/* FW: FW-XVC-EZMUZE-5MIN: idle decoders by (channels, rate, guess_key), kept from wave to wave. They only ever reject a candidate; the winner and its
 * samples always come from a new decoder. Why a used, flushed decoder may reject (ffmpeg 8.0.1 wmadec.c): flush() empties the bit reservoir and the
 * first superframe with a frame resets the block lengths, so it reads the same bits as a new one. What stays from before is exponents_initialized
 * (can only hide an error, never cause one), sample values (no error depends on them) and old reservoir bytes, read only after a superframe that is
 * stored without giving a frame: probe() stops there and leaves the answer to a new decoder. */
#define POOL_MAX 24
typedef struct { Dec d; int ch, rate; uint32_t key; unsigned long used; } Idle;
static Idle pool[POOL_MAX]; static unsigned long pool_tick;
static pthread_mutex_t pool_m = PTHREAD_MUTEX_INITIALIZER;

static int pool_take(int ch, int rate, uint32_t key, Dec *d) {
    int hit = 0;
    pthread_mutex_lock(&pool_m);
    for (int i = 0; i < POOL_MAX && !hit; i++)
        if (pool[i].d.c && pool[i].ch == ch && pool[i].rate == rate && pool[i].key == key) { *d = pool[i].d; memset(&pool[i], 0, sizeof pool[i]); hit = 1; }
    pthread_mutex_unlock(&pool_m);
    return hit;
}
static void pool_put(int ch, int rate, uint32_t key, const Dec *d) {
    Dec old; int at = 0;
    pthread_mutex_lock(&pool_m);
    for (int i = 0; i < POOL_MAX; i++) {
        if (!pool[i].d.c) { at = i; break; }
        if (pool[i].used < pool[at].used) at = i;
    }
    old = pool[at].d;   /* empty, or the longest unused one */
    pool[at].d = *d; pool[at].ch = ch; pool[at].rate = rate; pool[at].key = key; pool[at].used = ++pool_tick;
    pthread_mutex_unlock(&pool_m);
    dec_close(&old);
}
int wma_guess_pool_free(void) {
    int n = 0;
    for (int i = 0; i < POOL_MAX; i++) {
        Dec d;
        pthread_mutex_lock(&pool_m);
        d = pool[i].d; memset(&pool[i], 0, sizeof pool[i]);
        pthread_mutex_unlock(&pool_m);
        n += d.c != NULL; dec_close(&d);
    }
    return n;
}
/* 1 = a new decoder with these settings meets an undecodable block within the first `use` blocks; 0 = not known (or no idle decoder) */
static int probe(int ch, int rate, int ba, uint32_t key, const uint8_t *data, size_t len, size_t use, unsigned long *blocks) {
    Dec d; int bad = 0; const uint32_t t0 = xc_us();
    if (!pool_take(ch, rate, key, &d)) return 0;
    avcodec_flush_buffers(d.c);
    d.c->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;   /* every frame comes out, also the first ones, so a block without one shows */
    d.c->block_align = ba;   /* the decoder reads it per block; its setup does not depend on it */
    free(d.buf); free(d.out); d.buf = d.out = NULL;   /* count only */
    d.whole = d.olen = d.ocap = 0; d.max = d.errs = d.samples = d.blocks = 0;
    for (size_t b = 0; b < use && b < (size_t)wma_guess_probe; b++) {
        const size_t off = b * (size_t)ba, n = len - off < (size_t)ba ? len - off : (size_t)ba; const uint32_t had = d.samples;
        ++*blocks;
        if (feed(&d, data + off, n, ba)) break;
        if (d.errs) { bad = 1; break; }
        if (d.samples == had) break;
    }
    pool_put(ch, rate, key, &d);
    xc_stat_add(XC_WS_PROBE, xc_us() - t0);
    return bad;
}

/* XACT xWMA: the avg bytes/s is not a fixed function of the entry's align field (the same align holds 6000..18000 B/s streams), so it is recovered from
 * the data: candidates are multiples of 500 B/s around the measured len*rate/duration, tried nearest first, with ffmpeg's xwma extradata (flags2 = 0x1F).
 * A candidate is rejected at its first undecodable block; the first one that decodes up to 400 blocks cleanly wins (avg_hint_idx is unused). */
// FW: win (may be NULL): takes over the winner's decoder with the finished samples when they are exactly the export's (win->out set)
static int guess(int channels, int rate, int block_align, int avg_hint_idx, const uint8_t *data, size_t len, uint32_t duration, int *avg_out, int *flags_out, Dec *win) {
    size_t nb = (len + (size_t)block_align - 1) / (size_t)block_align, use = nb < 400 ? nb : 400;
    int est = duration ? (int)((uint64_t)len * (uint64_t)rate / duration) : 8000, found = 0;
    uint32_t best = ~0u; uint64_t bestd = ~0ull;
    unsigned long tried = 0, blocks = 0, probed = 0; struct timespec t0, t1;
    (void)avg_hint_idx;
    if (!nb) return WMA_ERR_DECODE;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    /* FW: FW-XVC-EZMUZE-5MIN: pass 0 only looks for the first zero-error candidate and drops every candidate at its first bad block (best starts at 0, so the
     * loop below stops there). The original winner is that same first zero-error candidate whenever one exists, so the result is identical; with none
     * (pass 1) the original full search runs unchanged. */
    for (int pass = 0; pass < 2 && !found; pass++) {
    uint32_t seen[160]; int nseen = 0;
    best = pass == 0 ? 0 : ~0u; bestd = ~0ull;
    for (int k = 0; k < 160; k++) {
        int step = (k + 1) / 2, cand; Dec d; uint8_t ex[10]; uint64_t want, diff; uint32_t key = 0;
        cand = (est + 250) / 500 * 500 + ((k & 1) ? step : -step) * 500;
        if (cand < 2000 || cand > 40000) continue;
        if (!wma_guess_every) {   /* same key as an earlier candidate: same errors and samples, so it can neither win nor tie-break */
            int s = 0;
            key = guess_key(channels, rate, cand);
            while (s < nseen && seen[s] != key) s++;
            if (s < nseen) continue;
            seen[nseen++] = key;
            /* FW: pass 0 drops a candidate at its first bad block, so one proven bad block is the whole answer; pass 1 counts them and needs a new decoder */
            if (pass == 0 && wma_guess_probe > 0 && probe(channels, rate, block_align, key, data, len, use, &probed)) continue;
        }
        memset(&d, 0, sizeof d); mk_extra(ex, 0x1F);
        /* only a zero-error winner of pass 0 is kept: its sample count decides nothing there, so the export's trim (max) may apply at once */
        if (win && pass == 0 && use == nb && (d.whole = xc_whole_size(duration, channels)) != 0) d.max = duration;
        if (dec_open(&d, 0x161, channels, rate, block_align, cand, ex, 10)) {
            const size_t whole = d.whole; const uint32_t max = d.max;
            dec_close(&d);
            if (!wma_guess_pool_free()) continue;
            memset(&d, 0, sizeof d); d.whole = whole; d.max = max;   /* FW: the idle decoders must not cost a candidate its memory */
            if (dec_open(&d, 0x161, channels, rate, block_align, cand, ex, 10)) { dec_close(&d); continue; }
        }
        tried++;
        for (size_t b = 0; b < use && d.errs <= best; b++) {
            size_t off = b * (size_t)block_align, n = len - off < (size_t)block_align ? len - off : (size_t)block_align;
            blocks++;
            if (feed(&d, data + off, n, block_align)) { d.errs = ~0u - 1; break; }
        }
        if (d.errs <= best) { avcodec_send_packet(d.c, NULL); drain(&d); }
        want = duration ? (uint64_t)duration * use / nb : 0;
        diff = d.samples > want ? d.samples - want : want - d.samples;
        if (d.errs < best || (d.errs == best && diff < bestd)) { best = d.errs; bestd = diff; *avg_out = cand; *flags_out = 0x1F; found = 1; }
        if (win && pass == 0 && found && d.whole && d.out) { *win = d; break; }   /* the winner: its buffers go to the caller */
        /* FW: a rejected decoder stays open for the next wave with these settings */
        if (pass == 0 && d.errs && d.errs < ~0u - 1 && !wma_guess_every && wma_guess_probe > 0) { free(d.buf); free(d.out); d.buf = d.out = NULL; pool_put(channels, rate, key, &d); continue; }
        dec_close(&d);
        /* FW: before, pass 0 also stopped here after a first candidate that failed (best starts at 0), so every wave whose first guess was wrong took the full
         * search of pass 1 and its winner was decoded again for the export. The two test switches keep that. */
        if (best == 0 && (found || wma_guess_every || wma_guess_probe <= 0)) break;
    }
    }
    __atomic_store_n(&wma_guess_opens, tried, __ATOMIC_RELAXED);
    __atomic_store_n(&wma_guess_packets, blocks + probed, __ATOMIC_RELAXED);
    if (getenv("XVC_XACT_TRACE")) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        char gl[200];   // FW: also routed through xc_xact_trace: Vita drops stderr, so the line never reached the log
        snprintf(gl, sizeof gl, "[xact] guess avg=%d candidates=%lu blocks=%lu probe_blocks=%lu ms=%.1f", found ? *avg_out : 0, tried, blocks, probed,
                 (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
        if (xc_xact_trace) xc_xact_trace(gl); else fprintf(stderr, "%s\n", gl);
    }
    return found ? WMA_OK : WMA_ERR_DECODE;
}

int wma_guess_params(int channels, int rate, int block_align, int avg_hint_idx, const uint8_t *data, size_t len, uint32_t duration, int *avg_out, int *flags_out) {
    return guess(channels, rate, block_align, avg_hint_idx, data, len, duration, avg_out, flags_out, NULL);
}

// FW: xact parallel decode: ffmpeg's static init (VLC tables, sine windows per frame size) must not first run on two threads at once
void wma_warm(void) {
    static const int rates[] = {8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000};
    uint8_t ex[10]; mk_extra(ex, 0x1F);
    for (size_t k = 0; k < sizeof rates / sizeof rates[0]; k++)
        for (int ch = 1; ch <= 2; ch++) {
            Dec d; memset(&d, 0, sizeof d);
            dec_open(&d, 0x161, ch, rates[k], 929, 12000, ex, 10);
            dec_close(&d);
        }
}

// FW: the finished WAV image of a whole decode -> file
static int whole_write(Dec *d, const char *wavPath, WmaInfo *info) {
    wav_header(d->out, d->rate, d->ch, (uint32_t)(d->olen - 44));
    return xc_write_whole(wavPath, d->out, d->olen, &info->out) ? WMA_ERR_IO : WMA_OK;
}

int wma_guess_to_wav(int channels, int rate, int block_align, int fb_avg, const uint8_t *data, size_t len, uint32_t duration, const char *wavPath,
                     WmaInfo *info, int *avg_out, int *flags_out) {
    WmaInfo local; Dec w; int avg = 0, fl = 0; const uint32_t t0 = xc_us();
    if (!info) info = &local;
    memset(&w, 0, sizeof w);
    if (guess(channels, rate, block_align, 0, data, len, duration, &avg, &fl, &w)) { avg = fb_avg; fl = 0x1F; }
    xc_stat_add(XC_WS_TRIAL, xc_us() - t0);
    *avg_out = avg; *flags_out = fl;
    if (!w.out) return wma_blocks_to_wav(channels, rate, block_align, avg, fl, data, len, duration, wavPath, info);
    memset(info, 0, sizeof *info);
    info->sample_rate = rate; info->channels = channels; info->block_align = block_align; info->bit_rate = avg * 8; info->codec_tag = 0x161;
    info->samples = w.samples; info->blocks = info->packets = w.blocks;
    info->decode_ms = (xc_us() - t0) / 1000.0;
    const int rc = whole_write(&w, wavPath, info);
    dec_close(&w);
    return rc;
}

int wma_blocks_to_wav(int channels, int rate, int block_align, int avg_bytes_per_sec, int flags2, const uint8_t *data, size_t len,
                      uint32_t max_samples, const char *wavPath, WmaInfo *info) {
    WmaInfo local; Dec d; int rc; struct timespec t0, t1;
    uint8_t ex[10];
    mk_extra(ex, flags2);
    if (!info) info = &local;
    memset(info, 0, sizeof *info); memset(&d, 0, sizeof d); d.max = max_samples;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    info->sample_rate = rate; info->channels = channels; info->block_align = block_align; info->bit_rate = avg_bytes_per_sec * 8; info->codec_tag = 0x161;
    if ((rc = dec_open(&d, 0x161, channels, rate, block_align, avg_bytes_per_sec, ex, 10))) goto done;
    if ((d.whole = xc_whole_size(max_samples, channels)) != 0) {   // FW: no memory = the streaming writer
        if ((d.out = malloc(d.whole)) != NULL) { d.ocap = d.whole; d.olen = 44; } else d.whole = 0;
    }
    if (!d.whole && (rc = out_open(&d, wavPath))) goto done;
    for (size_t off = 0; off < len; off += (size_t)block_align) {
        size_t n = len - off < (size_t)block_align ? len - off : (size_t)block_align;
        if ((rc = feed(&d, data + off, n, block_align))) goto done;
        info->packets++;
    }
    if (d.out) { avcodec_send_packet(d.c, NULL); rc = drain(&d) || !d.out ? WMA_ERR_IO : WMA_OK; }
    else rc = d.o ? dec_finish(&d) : WMA_ERR_IO;
    info->samples = d.samples; info->blocks = d.blocks; info->bad = d.errs;
done:
    clock_gettime(CLOCK_MONOTONIC, &t1);
    xc_stat_add(XC_WS_DECODE, (uint32_t)((t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000));
    if (rc == WMA_OK && d.out) rc = whole_write(&d, wavPath, info);
    info->decode_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    if (d.o && fclose(d.o) != 0 && rc == WMA_OK) rc = WMA_ERR_IO;
    if (rc != WMA_OK && d.o) remove(wavPath);
    dec_close(&d);
    return rc;
}
