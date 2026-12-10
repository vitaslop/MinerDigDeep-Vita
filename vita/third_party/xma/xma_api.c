/* Replaces the parts of libavcodec/libavutil the xma2 decoder calls (decode framework, frames, fifo, memory, log) with
 * small equivalents, so only wmaprodec.c and its maths (tx, float_dsp, vlc, sinewin) are compiled from FFmpeg.
 * The decode loop mirrors FFmpeg 8.0.1 decode.c decode_simple_internal() + discard_samples() for audio.
 * This file: LGPL-2.1-or-later like the code it links (it is part of the same library). */
#include "xma_api.h"

#include <errno.h>
#ifdef __vita__
#include <malloc.h>
#endif
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavcodec/decode.h"
#include "libavcodec/internal.h"
#include "libavutil/audio_fifo.h"
#include "libavutil/bprint.h"
#include "libavutil/channel_layout.h"
#include "libavutil/cpu.h"
#include "libavutil/frame.h"
#include "libavutil/intmath.h"
#include "libavutil/mathematics.h"
#include "libavutil/mem.h"
#include "libavutil/tx_priv.h"

extern const FFCodec ff_xma2_decoder;

/* ---- memory (libavutil/mem.c semantics: aligned, av_freep nulls the pointer) ---- */
#define XMA_ALIGN 64
void* av_malloc(size_t size) {
    void* p = NULL;
    if (size > INT_MAX - 64) return NULL;
#ifdef __vita__
    p = memalign(XMA_ALIGN, size ? size : 1);  /* vitasdk newlib declares posix_memalign but does not ship it */
#else
    if (posix_memalign(&p, XMA_ALIGN, size ? size : 1)) return NULL;
#endif
    return p;
}
void* av_mallocz(size_t size) {
    void* p = av_malloc(size);
    if (p) memset(p, 0, size);
    return p;
}
void* av_calloc(size_t nmemb, size_t size) {
    if (size && nmemb > INT_MAX / size) return NULL;
    return av_mallocz(nmemb * size);
}
void* av_malloc_array(size_t nmemb, size_t size) {
    if (size && nmemb > INT_MAX / size) return NULL;
    return av_malloc(nmemb * size);
}
void* av_realloc(void* ptr, size_t size) { return realloc(ptr, size ? size : 1); }
void* av_realloc_f(void* ptr, size_t nelem, size_t elsize) {
    void* r;
    if (elsize && nelem > INT_MAX / elsize) { free(ptr); return NULL; }
    r = realloc(ptr, (nelem * elsize) ? nelem * elsize : 1);
    if (!r) free(ptr);
    return r;
}
int av_reallocp_array(void* ptr, size_t nmemb, size_t size) {
    void* val;
    memcpy(&val, ptr, sizeof(val));
    val = av_realloc_f(val, nmemb, size);
    memcpy(ptr, &val, sizeof(val));
    return (!val && nmemb && size) ? AVERROR(ENOMEM) : 0;
}
void av_free(void* ptr) { free(ptr); }
void* av_fast_realloc(void* ptr, unsigned int* size, size_t min_size) { /* mem.c, max_alloc_size = INT_MAX */
    size_t max_size = INT_MAX;
    if (min_size <= *size) return ptr;
    if (min_size > max_size) { *size = 0; return NULL; }
    min_size = FFMIN(max_size, FFMAX(min_size + min_size / 16 + 32, min_size));
    ptr = av_realloc(ptr, min_size);
    if (!ptr) min_size = 0;
    *size = (unsigned)min_size;
    return ptr;
}
int64_t av_gcd(int64_t a, int64_t b) { /* mathematics.c */
    int za, zb, k;
    int64_t u, v;
    if (a == 0) return b;
    if (b == 0) return a;
    za = ff_ctzll(a);
    zb = ff_ctzll(b);
    k = FFMIN(za, zb);
    u = llabs(a >> za);
    v = llabs(b >> zb);
    while (u != v) {
        if (u > v) FFSWAP(int64_t, v, u);
        v -= u;
        v >>= ff_ctzll(v);
    }
    return (uint64_t)u << k;
}
void av_freep(void* arg) {
    void* val;
    memcpy(&val, arg, sizeof(val));
    memcpy(arg, &(void*){NULL}, sizeof(val));
    free(val);
}

/* ---- log / misc libavutil ---- */
static int g_xma_log = 0; /* set XMA_LOG=1 in the environment to see decoder messages on stderr */
void av_log(void* avcl, int level, const char* fmt, ...) {
    (void)avcl;
    if (g_xma_log && level <= AV_LOG_WARNING) {
        va_list ap;
        va_start(ap, fmt);
        vfprintf(stderr, fmt, ap);
        va_end(ap);
    }
}
void avpriv_request_sample(void* avc, const char* msg, ...) { (void)avc; (void)msg; }
void avpriv_report_missing_feature(void* avc, const char* msg, ...) { (void)avc; (void)msg; }
int av_get_cpu_flags(void) { return 0; }
void av_bprintf(AVBPrint* buf, const char* fmt, ...) { (void)buf; (void)fmt; } /* tx.c debug printing only */
void av_bprint_init(AVBPrint* buf, unsigned size_init, unsigned size_max) { (void)size_init; (void)size_max; memset(buf, 0, sizeof(*buf)); }
void av_bprint_chars(AVBPrint* buf, char c, unsigned n) { (void)buf; (void)c; (void)n; }
int av_bprint_finalize(AVBPrint* buf, char** ret_str) { (void)buf; if (ret_str) *ret_str = NULL; return 0; }

/* tx.c lists codelets for every type; only float is used by wmapro (MDCT): the others stay empty. */
const FFTXCodelet* const ff_tx_codelet_list_double_c[] = { NULL };
const FFTXCodelet* const ff_tx_codelet_list_int32_c[] = { NULL };

/* ---- channel layout ---- */
void av_channel_layout_uninit(AVChannelLayout* ch) { memset(ch, 0, sizeof(*ch)); }
int av_channel_layout_from_mask(AVChannelLayout* ch, uint64_t mask) {
    if (!mask) return AVERROR(EINVAL);
    ch->order = AV_CHANNEL_ORDER_NATIVE;
    ch->nb_channels = av_popcount64(mask);
    ch->u.mask = mask;
    return 0;
}

/* ---- frames: planar float buffers owned through buf[0] ---- */
static void frame_defaults(AVFrame* f) {
    memset(f, 0, sizeof(*f));
    f->pts = f->pkt_dts = AV_NOPTS_VALUE;
    f->format = -1;
}
AVFrame* av_frame_alloc(void) {
    AVFrame* f = malloc(sizeof(AVFrame));
    if (f) frame_defaults(f);
    return f;
}
void av_frame_unref(AVFrame* f) {
    if (!f) return;
    if (f->buf[0]) { free(f->buf[0]->data); free(f->buf[0]); }
    frame_defaults(f);
}
void av_frame_free(AVFrame** f) {
    if (!f || !*f) return;
    av_frame_unref(*f);
    free(*f);
    *f = NULL;
}
int ff_get_buffer(AVCodecContext* avctx, AVFrame* frame, int flags) {
    const int ch = avctx->ch_layout.nb_channels;
    size_t plane;
    uint8_t* mem;
    (void)flags;
    if (frame->nb_samples <= 0 || ch <= 0 || ch > AV_NUM_DATA_POINTERS) return AVERROR(EINVAL); /* = av_samples_get_buffer_size */
    plane = ((size_t)frame->nb_samples * sizeof(float) + XMA_ALIGN - 1) & ~(size_t)(XMA_ALIGN - 1);
    mem = av_mallocz(plane * ch);
    frame->buf[0] = calloc(1, sizeof(AVBufferRef));
    if (!mem || !frame->buf[0]) { free(mem); free(frame->buf[0]); frame->buf[0] = NULL; return AVERROR(ENOMEM); }
    frame->buf[0]->data = mem;
    frame->buf[0]->size = plane * ch;
    for (int c = 0; c < ch; c++) frame->data[c] = mem + plane * c;
    frame->extended_data = frame->data;
    frame->linesize[0] = (int)plane;
    frame->format = avctx->sample_fmt;
    frame->sample_rate = avctx->sample_rate;
    frame->ch_layout = avctx->ch_layout;
    return 0;
}

/* ---- single-plane float FIFO (the decoder uses one per channel and stream) ---- */
struct AVAudioFifo { float* buf; int size, cap; };
AVAudioFifo* av_audio_fifo_alloc(enum AVSampleFormat fmt, int channels, int nb_samples) {
    AVAudioFifo* f;
    if (fmt != AV_SAMPLE_FMT_FLTP || channels != 1 || nb_samples <= 0) return NULL;
    f = calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->buf = malloc(sizeof(float) * (size_t)nb_samples);
    if (!f->buf) { free(f); return NULL; }
    f->cap = nb_samples;
    return f;
}
void av_audio_fifo_free(AVAudioFifo* f) { if (f) { free(f->buf); free(f); } }
int av_audio_fifo_size(AVAudioFifo* f) { return f->size; }
void av_audio_fifo_reset(AVAudioFifo* f) { f->size = 0; }
int av_audio_fifo_write(AVAudioFifo* f, void* const* data, int nb_samples) {
    if (nb_samples < 0) return AVERROR(EINVAL);
    if (f->size + nb_samples > f->cap) { /* av_audio_fifo_write grows: same here */
        int cap = f->size + nb_samples;
        float* n = realloc(f->buf, sizeof(float) * (size_t)cap);
        if (!n) return AVERROR(ENOMEM);
        f->buf = n;
        f->cap = cap;
    }
    memcpy(f->buf + f->size, data[0], sizeof(float) * (size_t)nb_samples);
    f->size += nb_samples;
    return nb_samples;
}
int av_audio_fifo_read(AVAudioFifo* f, void* const* data, int nb_samples) {
    if (nb_samples < 0) return AVERROR(EINVAL);
    if (nb_samples > f->size) nb_samples = f->size;
    memcpy(data[0], f->buf, sizeof(float) * (size_t)nb_samples);
    memmove(f->buf, f->buf + nb_samples, sizeof(float) * (size_t)(f->size - nb_samples));
    f->size -= nb_samples;
    return nb_samples;
}

/* ---- decoder ---- */
struct XmaDecoder {
    AVCodecContext* ctx;
    AVCodecInternal* internal;
    AVFrame* frame;
    int draining_done;
};

XmaDecoder* xma_open(int channels, int sample_rate, const uint8_t extradata[34], char* err, int errlen) {
    const FFCodec* codec = &ff_xma2_decoder;
    XmaDecoder* d;
    int r;
    g_xma_log = getenv("XMA_LOG") != NULL;
    d = calloc(1, sizeof(*d));
    if (!d) { snprintf(err, (size_t)errlen, "out of memory"); return NULL; }
    d->ctx = calloc(1, sizeof(AVCodecContext));
    d->internal = calloc(1, sizeof(AVCodecInternal));
    d->frame = av_frame_alloc();
    if (!d->ctx || !d->internal || !d->frame) { snprintf(err, (size_t)errlen, "out of memory"); xma_close(d); return NULL; }
    d->ctx->codec = &codec->p;
    d->ctx->codec_type = AVMEDIA_TYPE_AUDIO;
    d->ctx->codec_id = AV_CODEC_ID_XMA2;
    d->ctx->internal = d->internal;
    d->ctx->sample_rate = sample_rate;
    d->ctx->block_align = 2048;
    d->ctx->max_samples = INT_MAX;
    d->ctx->ch_layout.order = AV_CHANNEL_ORDER_UNSPEC; /* as the wav demuxer sets it for a plain fmt chunk */
    d->ctx->ch_layout.nb_channels = channels;
    d->ctx->extradata = av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE);
    d->ctx->priv_data = av_mallocz((size_t)codec->priv_data_size);
    if (!d->ctx->extradata || !d->ctx->priv_data) { snprintf(err, (size_t)errlen, "out of memory"); xma_close(d); return NULL; }
    memcpy(d->ctx->extradata, extradata, 34);
    d->ctx->extradata_size = 34;
    r = codec->init(d->ctx);
    if (r < 0) {
        snprintf(err, (size_t)errlen, "xma2 decoder init failed (%d)", r);
        if (codec->caps_internal & FF_CODEC_CAP_INIT_CLEANUP) codec->close(d->ctx);
        av_freep(&d->ctx->priv_data);
        xma_close(d);
        return NULL;
    }
    return d;
}

/* decode.c discard_samples(): drop internal->skip_samples from the start (no side data, no SKIP_MANUAL). */
static int discard(XmaDecoder* d, AVFrame* f) {
    AVCodecInternal* in = d->internal;
    if (in->skip_samples > 0) {
        if (f->nb_samples <= in->skip_samples) {
            in->skip_samples -= f->nb_samples;
            return AVERROR(EAGAIN);
        }
        for (int c = 0; c < d->ctx->ch_layout.nb_channels; c++) {
            float* p = (float*)f->extended_data[c];
            memmove(p, p + in->skip_samples, sizeof(float) * (size_t)(f->nb_samples - in->skip_samples));
        }
        f->nb_samples -= in->skip_samples;
        in->skip_samples = 0;
    }
    return 0;
}

int xma_send(XmaDecoder* d, const uint8_t* data, int size, XmaOutput out, void* user) {
    const FFCodec* codec = &ff_xma2_decoder;
    AVPacket pkt;
    uint8_t* buf = NULL;
    int result = 0;
    memset(&pkt, 0, sizeof(pkt));
    pkt.pts = pkt.dts = AV_NOPTS_VALUE;
    if (size > 0) {
        buf = av_mallocz((size_t)size + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!buf) return AVERROR(ENOMEM);
        memcpy(buf, data, (size_t)size);
        pkt.data = buf;
        pkt.size = size;
    }
    const int draining = size <= 0;
    for (;;) {
        int got = 0, consumed, ret;
        if (d->draining_done) break;
        consumed = codec->cb.decode(d->ctx, d->frame, &got, &pkt);
        ret = !got ? AVERROR(EAGAIN) : discard(d, d->frame);
        if (ret == 0 && out) {
            const float* planes[AV_NUM_DATA_POINTERS];
            const int ch = d->ctx->ch_layout.nb_channels;
            for (int c = 0; c < ch; c++) planes[c] = (const float*)d->frame->extended_data[c];
            out(user, planes, ch, d->frame->nb_samples);
        }
        av_frame_unref(d->frame);
        if (consumed < 0) ret = consumed;
        if (ret == AVERROR(EAGAIN)) ret = 0;
        if (draining && !got) { d->draining_done = 1; if (ret < 0) result = ret; break; }
        if (ret < 0) { result = ret; break; }          /* packet dropped, as decode.c does */
        if (draining) continue;
        if (consumed >= pkt.size) break;
        pkt.data += consumed;
        pkt.size -= consumed;
    }
    av_free(buf);
    return result;
}

void xma_close(XmaDecoder* d) {
    if (!d) return;
    if (d->ctx) {
        if (d->ctx->priv_data) { ff_xma2_decoder.close(d->ctx); av_freep(&d->ctx->priv_data); }
        av_freep(&d->ctx->extradata);
        free(d->ctx);
    }
    av_frame_free(&d->frame);
    free(d->internal);
    free(d);
}
