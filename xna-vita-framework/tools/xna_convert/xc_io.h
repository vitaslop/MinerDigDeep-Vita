// FW: converter input hooks, so the on-device job (modules/xvc) can feed the decoders from a package (origin: modules/xvc)
// Unset (the default, and the PC tool): files are plain fopen and nothing is ever cancelled. Weak definitions, so any
// subset of the converter files links. One conversion at a time.
#ifndef XNA_XC_IO_H
#define XNA_XC_IO_H
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((weak)) FILE *(*xc_open_hook)(const char *path);   /* a seekable read-only stream, or NULL */
__attribute__((weak)) int (*xc_cancel_hook)(void);               /* non-zero = stop between outputs */
/* FW: AUDIO-KEEP. XACT xWMA/XMA2 waves whose PCM would exceed this stay compressed (NNN.xwav2); 0 = always PCM */
__attribute__((weak)) uint64_t xc_audio_keep_bytes;
/* FW: FW-XACT-BANK-OGG: largest XACT wave written, bytes; 0 = XC_XACT_MAX_PCM. Weak: a port without the xact kind still links. */
__attribute__((weak)) uint64_t xc_xact_max_pcm;
/* FW: FW-XACT-BANK-OGG: a mono/stereo wave whose WAV would be larger than this many bytes is written as NNN.ogg when that is smaller;
 * 0 = never (default). The encoder (WAV path, Ogg path, loop start and length in samples; 0 = written) is set only by a build with
 * libvorbisenc; it may be called from the decode threads. */
__attribute__((weak)) uint64_t xc_xact_ogg_min;
__attribute__((weak)) int (*xc_xact_ogg_enc)(const char *wav, const char *ogg, uint32_t loop_start, uint32_t loop_length);
/* FW: xact parallel decode: threads per bank (0/1 = serial), per-thread init hook (idx 0..n-1), trace line sink */
__attribute__((weak)) int xc_xact_par;
__attribute__((weak)) void (*xc_xact_thread_init)(int idx);
__attribute__((weak)) void (*xc_xact_trace)(const char *line);
/* FW: xvc FW-XVC-EZMUZE-5MIN: a wave whose WAV is at most this many KB is decoded into memory and written with one call (xc_wav.h);
 * 0 = XC_WAV_WHOLE_KB, -1 = never (the old 64 KB pieces). Same bytes. Costs one WAV of memory per decode thread. */
#define XC_WAV_WHOLE_KB 2048
__attribute__((weak)) int xc_wav_whole_kb;
/* FW: FW-XVC-TMF-SPEED: N > 0: a wave kept compressed (.xwav2) with a payload up to N MB is read from the bank once and tried, hashed and written by a
 * decode thread (xc_xact_par >= 2), N MB in flight; other kept waves are copied in 256 KB pieces. 0 = the caller copies 4 KB at a time. Same bytes. */
__attribute__((weak)) int xc_xact_raw_mb;
/* FW: 1 = the decode threads (xc_xact_par >= 2) write waves under their final names, without a rename per wave; direct.tmp in the bank's folder
 * marks it as unfinished meanwhile, and a run that finds it exports the bank again. 0 = NNN.tmp, then rename. Same files. */
__attribute__((weak)) int xc_xact_direct;
typedef struct { uint64_t hash; uint32_t bytes; int have, hashed; } XcOut;   /* what was written, when it was written whole */
__attribute__((weak)) uint64_t (*xc_hash)(uint64_t h, const void *data, size_t n);   /* unset = files are not hashed */
__attribute__((weak)) void (*xc_out_hashed)(const char *path, uint64_t size, uint64_t hash);   /* a finished output under its final name; any thread */
__attribute__((weak)) void (*xc_xact_progress)(int waves_done, int waves);   /* on the thread that walks the bank */
enum { XC_WS_TRIAL, XC_WS_DECODE, XC_WS_WRITE, XC_WS_HASH, XC_WS_FILES,   /* us summed over the decode threads; files written whole */
    XC_WS_OPEN, XC_WS_OPENS, XC_WS_PROBE,   /* FW: parts of the trial: us opening decoders, decoders opened, us in used decoders */
    XC_WS_READ, XC_WS_COPY, XC_WS_N };      /* FW: us of the thread that walks the bank: reading payloads, copying kept waves out */
__attribute__((weak)) uint32_t xc_wav_stat[XC_WS_N];
static inline FILE *xc_fopen_in(const char *path) { return xc_open_hook ? xc_open_hook(path) : fopen(path, "rb"); }
static inline int xc_cancelled(void) { return xc_cancel_hook && xc_cancel_hook(); }
__attribute__((weak)) void (*xc_openfail_hook)(const char *path, int err); /* an output could not be opened */
static inline FILE *xc_fopen_out(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f && xc_openfail_hook) { int e = errno; xc_openfail_hook(path, e); errno = e; }
    return f;
}
#ifdef __cplusplus
}
#endif
#endif
