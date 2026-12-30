/* FW: PC content converter (origin: xna-games-collection/convert/wma.h) */
/* ASF (.wma, wmav2, CBR single audio stream) -> PCM16 WAV via libavcodec, and raw wmav2 block payloads (XWB WMA entries) -> WAV.
 * Streams: only one block (<= 64 KB) plus a 64 KB output buffer are held in memory; the WAV header is patched at the end. */
#ifndef WMA_H
#define WMA_H
#include <stdint.h>
#include <stddef.h>
#include "xc_io.h"

typedef struct {
    int sample_rate, channels, block_align, bit_rate;   /* from WAVEFORMATEX (bit_rate = avg bytes/s * 8) */
    int codec_tag;                                      /* 0x161 = wmav2, 0x162 = wmapro (ASF only) */
    uint32_t samples;       /* decoded samples per channel written to the WAV */
    uint32_t blocks;        /* blocks fed to the decoder */
    uint32_t packets;       /* ASF data packets parsed */
    uint32_t bad;           /* damaged input dropped while still returning WMA_OK: undecodable blocks, incomplete objects, missing packets */
    double decode_ms;
    XcOut out;              /* FW: set when the file was written whole */
} WmaInfo;

enum { WMA_OK = 0, WMA_ERR_IO = -1, WMA_ERR_FORMAT = -2, WMA_ERR_UNSUPPORTED = -3, WMA_ERR_NOMEM = -4, WMA_ERR_DECODE = -7 };

/* Returns WMA_OK or a negative WMA_ERR_*; info may be NULL. On error the partial wav is removed. */
int wma_asf_to_wav(const char *asfPath, const char *wavPath, WmaInfo *info);
/* Raw wmav2 blocks (block_align bytes each, last one may be shorter) -> WAV. avg_bytes_per_sec sets the decoder bit rate, flags2 the wmav2 encoder
 * options (1 exp vlc, 2 bit reservoir, 4 variable block len). max_samples 0 = no trim. */
int wma_blocks_to_wav(int channels, int rate, int block_align, int avg_bytes_per_sec, int flags2, const uint8_t *data, size_t len,
                      uint32_t max_samples, const char *wavPath, WmaInfo *info);
/* XWB WMA entries carry no wmav2 options: tries flags2 {15,2,3} x avg bytes/s {12000,24000,4000,6000,8000,20000} (hint index tried first) on the first blocks
 * and keeps the combination whose decoded sample count is closest to the expected duration (samples per channel). Returns 0 on success. */
extern int wma_guess_every; extern unsigned long wma_guess_opens;   /* host test: 1 = no candidate skipping; decoders opened by the last call */
extern int wma_guess_probe; extern unsigned long wma_guess_packets;   /* FW: host test: 0 = no reuse of decoders between waves; blocks decoded by the last call */
int wma_guess_pool_free(void);   /* FW: closes the idle decoders the trial keeps for the next wave (at most 24); returns how many there were */
int wma_guess_params(int channels, int rate, int block_align, int avg_hint_idx, const uint8_t *data, size_t len, uint32_t duration, int *avg_out, int *flags_out);
/* FW: wma_guess_params (fallback parameters fb_avg / 0x1F when it finds none) and then wma_blocks_to_wav, but the winning trial's samples are kept
 * when it decoded the whole wave without an error, so such a wave is decoded once. Same file and results. */
int wma_guess_to_wav(int channels, int rate, int block_align, int fb_avg, const uint8_t *data, size_t len, uint32_t duration, const char *wavPath,
                     WmaInfo *info, int *avg_out, int *flags_out);
void wma_warm(void);   /* FW: open and free a wmav2 decoder for each common rate (mono, stereo) so its static tables exist before threads decode */
const char *wma_strerror(int code);

/* The same decode as wma_asf_to_wav, pulled while playing: interleaved stereo (mono duplicated) at the file's rate. */
typedef struct WmaStream WmaStream;
WmaStream *wma_stream_open(const char *asfPath, int *rate);          /* NULL: missing, damaged or unsupported */
/* FW: the same, and on NULL *err = WMA_ERR_* and *tag = the ASF codec tag (0 = not read); err and tag may be NULL */
WmaStream *wma_stream_open_ex(const char *asfPath, int *rate, int *err, int *tag);
int wma_stream_read(WmaStream *s, int16_t *stereo, int frames);     /* frames produced; 0 = end */
int wma_stream_rewind(WmaStream *s);                                /* WMA_OK, or a negative WMA_ERR_* */
void wma_stream_close(WmaStream *s);
#endif
