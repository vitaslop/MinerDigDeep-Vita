// FW: audio (origin: modules/tmf-transpiler/engine/vita/xwav2/vita_xwav2_stream.cpp, mixer dependency removed)
/* Same decode and rounding as wma.c / sfx.c, so the samples equal the converter's PCM export. */
#include "xwv_dec.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>

struct XwvStream {
    FILE *f;
    /* header; xma: the 52-byte big-endian XMA2WAVEFORMATEX (tag 0x166); chunk: bytes per decoder packet */
    uint32_t tag, ch, rate, align, avg, samples, payload, flags, extra, chunk;
    uint8_t xma[52];
    AVCodecContext *c;
    AVPacket *pkt;
    AVFrame *fr;
    uint32_t fed, emitted;
    int flushed;
    int16_t *pend;              /* decoded stereo frames not yet returned: [at, len) */
    size_t at, len, cap;
};

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p) << 16 | be16(p + 2); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int read_head(XwvStream *s) {
    uint8_t b[40];
    if (fread(b, 1, 40, s->f) != 40 || memcmp(b, "XWV1", 4)) return 0;
    s->tag = le32(b + 4); s->ch = le32(b + 8); s->rate = le32(b + 12); s->align = le32(b + 16); s->avg = le32(b + 20);
    s->samples = le32(b + 24); s->payload = le32(b + 28); s->flags = le32(b + 32); s->extra = le32(b + 36); s->chunk = le32(b + 16);
    if (s->ch < 1 || s->ch > 2 || s->rate < 8000 || s->rate > 96000 || !s->samples) return 0;
    if (s->tag == 0x161) return s->align >= 1 && s->align <= 65536 && s->extra <= 64;
    if (s->tag != 0x166 || s->extra != 52 || fread(s->xma, 1, 52, s->f) != 52) return 0;
    const uint32_t streams = be16(s->xma + 18);
    s->chunk = 2048u * streams;   /* one 2048-byte XMA packet per stream */
    return be16(s->xma) == 0x166 && be16(s->xma + 16) == 34 && streams >= 1 && streams <= 2;
}

static int open_codec(XwvStream *s) {
    avcodec_free_context(&s->c);
    const int xma = s->tag == 0x166, size = xma ? 34 : 10;
    const AVCodec *codec = avcodec_find_decoder(xma ? AV_CODEC_ID_XMA2 : AV_CODEC_ID_WMAV2);
    if (!codec || !(s->c = avcodec_alloc_context3(codec))) return 0;
    AVCodecContext *c = s->c;
    c->sample_rate = (int)s->rate;
    c->bit_rate = (int64_t)(xma ? be32(s->xma + 8) : s->avg) * 8;
    c->block_align = xma ? 2048 : (int)s->align;
    av_channel_layout_default(&c->ch_layout, (int)s->ch);
    c->extradata = (uint8_t *)av_mallocz((size_t)size + AV_INPUT_BUFFER_PADDING_SIZE);
    if (!c->extradata) return 0;
    c->extradata_size = size;
    if (xma) {   /* as sfx.c: little-endian u16 streams, seven u32, u8 loops, u8 version, u16 blocks */
        uint8_t *x = c->extradata;
        x[0] = s->xma[19]; x[1] = s->xma[18];
        for (int i = 0; i < 7; i++) {
            const uint32_t v = be32(s->xma + 20 + 4 * i);
            for (int k = 0; k < 4; k++) x[2 + 4 * i + k] = (uint8_t)(v >> (8 * k));
        }
        x[30] = s->xma[48]; x[31] = s->xma[49]; x[32] = s->xma[51]; x[33] = s->xma[50];
    } else {
        c->extradata[4] = (uint8_t)s->flags; c->extradata[5] = (uint8_t)(s->flags >> 8);
    }
    return avcodec_open2(c, codec, NULL) >= 0;
}

int xwv_rewind(XwvStream *s) {
    s->fed = s->emitted = 0; s->flushed = 0; s->at = s->len = 0;
    return fseek(s->f, 40 + (long)s->extra, SEEK_SET) == 0 && open_codec(s);   /* a fresh decoder */
}

XwvStream *xwv_open(const char *path) {
    XwvStream *s = (XwvStream *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->f = fopen(path, "rb");
    if (s->f) {
        setvbuf(s->f, NULL, _IOFBF, 32768);   /* before the first read */
        if (read_head(s) && (s->pkt = av_packet_alloc()) && (s->fr = av_frame_alloc()) && xwv_rewind(s)) return s;
    }
    xwv_close(s);
    return NULL;
}

void xwv_close(XwvStream *s) {
    if (!s) return;
    avcodec_free_context(&s->c);
    av_packet_free(&s->pkt);
    av_frame_free(&s->fr);
    if (s->f) fclose(s->f);
    free(s->pend);
    free(s);
}

int xwv_rate(const XwvStream *s) { return (int)s->rate; }
uint32_t xwv_samples(const XwvStream *s) { return s->samples; }

static float sample(const AVFrame *fr, int ch, int nch, int i) {
    switch (fr->format) {
    case AV_SAMPLE_FMT_FLTP: return ((const float *)fr->extended_data[ch])[i];
    case AV_SAMPLE_FMT_FLT:  return ((const float *)fr->data[0])[i * nch + ch];
    case AV_SAMPLE_FMT_S16P: return ((const int16_t *)fr->extended_data[ch])[i] / 32768.f;
    case AV_SAMPLE_FMT_S16:  return ((const int16_t *)fr->data[0])[i * nch + ch] / 32768.f;
    default: return 0.f;
    }
}

static void drain(XwvStream *s) {
    while (avcodec_receive_frame(s->c, s->fr) >= 0) {
        const int nch = s->fr->ch_layout.nb_channels;
        int n = s->fr->nb_samples;
        if (s->emitted + (uint32_t)n > s->samples) n = (int)(s->samples - s->emitted);
        if (n <= 0) continue;
        if (s->len + (size_t)n > s->cap) {
            const size_t cap = (s->len + (size_t)n) * 2;
            int16_t *p = (int16_t *)realloc(s->pend, cap * 2 * sizeof *p);
            if (!p) continue;   /* out of memory: these frames are lost */
            s->pend = p; s->cap = cap;
        }
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 2; k++) {
                long o = lrintf(sample(s->fr, k < nch ? k : 0, nch, i) * 32768.f);
                if (o > 32767) o = 32767;
                if (o < -32768) o = -32768;
                s->pend[(s->len + (size_t)i) * 2 + (size_t)k] = (int16_t)o;
            }
        s->len += (size_t)n;
        s->emitted += (uint32_t)n;
    }
}

static int decode_more(XwvStream *s) {   /* one block (or the final flush); 0 = nothing left */
    if (s->flushed || s->emitted >= s->samples) return 0;
    if (s->fed < s->payload) {
        const uint32_t n = s->payload - s->fed < s->chunk ? s->payload - s->fed : s->chunk;
        if (av_new_packet(s->pkt, (int)s->chunk) < 0) return 0;
        memset(s->pkt->data, 0, s->chunk);   /* a short last block is zero padded */
        if (fread(s->pkt->data, 1, n, s->f) == n) {
            s->fed += n;
            const int r = avcodec_send_packet(s->c, s->pkt);
            av_packet_unref(s->pkt);
            if (r < 0 && r != AVERROR_INVALIDDATA) return 0;   /* a damaged block is skipped */
            drain(s);
            return 1;
        }
        av_packet_unref(s->pkt);   /* truncated file: flush what there is */
    }
    s->flushed = 1;
    avcodec_send_packet(s->c, NULL);
    drain(s);
    return 1;
}

size_t xwv_read(XwvStream *s, int16_t *out, size_t frames, int loop) {
    size_t done = 0;
    int restarted = 0;
    while (done < frames) {
        if (s->at < s->len) {
            size_t k = s->len - s->at;
            if (k > frames - done) k = frames - done;
            memcpy(out + done * 2, s->pend + s->at * 2, k * 2 * sizeof *out);
            s->at += k; done += k; restarted = 0;
            continue;
        }
        s->at = s->len = 0;
        if (decode_more(s)) continue;
        if (!loop || restarted || !xwv_rewind(s)) break;   /* restarted: a wave that decodes to nothing must not spin */
        restarted = 1;
    }
    return done;
}
