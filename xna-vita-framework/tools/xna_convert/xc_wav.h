// FW: xvc FW-XVC-EZMUZE-5MIN: a wave's WAV file built in memory and written with one call (origin: modules/xvc)
// The streaming writers put a 44-byte header, 64 KB pieces (split again by the C library's 1 KB file buffer) and then the header
// a second time; the job also read every file back to hash it. Same bytes here; hashed from memory.
#ifndef XNA_XC_WAV_H
#define XNA_XC_WAV_H
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "xc_io.h"

static inline uint32_t xc_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)((uint64_t)t.tv_sec * 1000000u + (uint32_t)t.tv_nsec / 1000u); }
static inline void xc_stat_add(int slot, uint32_t v) { __atomic_fetch_add(&xc_wav_stat[slot], v, __ATOMIC_RELAXED); }

/* bytes of the WAV when it may be built in memory, else 0 */
static inline size_t xc_whole_size(uint32_t frames, int ch) {
    const int kb = xc_wav_whole_kb ? xc_wav_whole_kb : XC_WAV_WHOLE_KB;
    const uint64_t n = 44 + (uint64_t)frames * (uint32_t)ch * 2u;
    return frames && kb > 0 && n <= (uint64_t)kb << 10 ? (size_t)n : 0;
}

/* 0 = written and closed; -1 = failed, no file left. out (may be NULL) gets the size and, with xc_hash set, the hash. */
static inline int xc_write_whole(const char *path, const uint8_t *b, size_t n, XcOut *out) {
    const uint32_t t0 = xc_us();
    size_t at = 0;
    FILE *f = xc_fopen_out(path);
    if (!f) return -1;
    while (at < n) {   /* past the FILE buffer: one system call for the whole file */
        const ssize_t w = write(fileno(f), b + at, n - at);
        if (w > 0) at += (size_t)w;
        else if (w == 0 || errno != EINTR) break;
    }
    int bad = at != n;
    if (fclose(f)) bad = 1;
    const uint32_t t1 = xc_us();
    xc_stat_add(XC_WS_WRITE, t1 - t0);
    if (bad) { remove(path); return -1; }
    xc_stat_add(XC_WS_FILES, 1);
    if (out) {
        out->bytes = (uint32_t)n; out->have = 1; out->hashed = xc_hash != 0;
        if (xc_hash) { out->hash = xc_hash(0, b, n); xc_stat_add(XC_WS_HASH, xc_us() - t1); }
    }
    return 0;
}

/* lrintf(v * 32768) clamped to 16 bits. ARM: the FPU's own conversion in the current rounding mode, the same value without the call */
static inline int xc_f2s16(float v) {
    v *= 32768.f;
#if defined(__arm__) && defined(__ARM_FP) && !defined(__SOFTFP__)
    int s; float t;
    __asm__("vcvtr.s32.f32 %1, %2\n\tvmov %0, %1" : "=r"(s), "=t"(t) : "t"(v));
#else
    long s = lrintf(v);
#endif
    return s > 32767 ? 32767 : s < -32768 ? -32768 : (int)s;
}

#ifdef AVCODEC_AVCODEC_H
/* the first ns samples of a decoded frame as interleaved little-endian PCM16 */
static inline void xc_frame_s16(const AVFrame *fr, int ns, int nch, uint8_t *out) {
    const int planar = fr->format == AV_SAMPLE_FMT_FLTP || fr->format == AV_SAMPLE_FMT_S16P;
    for (int k = 0; k < nch; k++) {
        const void *src = planar ? (const void *)fr->extended_data[k] : (const void *)fr->data[0];
        const int step = planar ? 1 : nch, at = planar ? 0 : k;
        uint8_t *o = out + 2 * k;
        if (fr->format == AV_SAMPLE_FMT_FLTP || fr->format == AV_SAMPLE_FMT_FLT) {
            const float *p = (const float *)src + at;
            for (int i = 0; i < ns; i++, p += step, o += 2 * nch) { const int s = xc_f2s16(*p); o[0] = (uint8_t)s; o[1] = (uint8_t)(s >> 8); }
        } else if (fr->format == AV_SAMPLE_FMT_S16P || fr->format == AV_SAMPLE_FMT_S16) {
            const int16_t *p = (const int16_t *)src + at;
            for (int i = 0; i < ns; i++, p += step, o += 2 * nch) { o[0] = (uint8_t)*p; o[1] = (uint8_t)(*p >> 8); }
        } else for (int i = 0; i < ns; i++, o += 2 * nch) o[0] = o[1] = 0;
    }
}
#endif
#endif
