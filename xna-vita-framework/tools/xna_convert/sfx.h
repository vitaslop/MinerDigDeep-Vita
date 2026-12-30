/* FW: PC content converter (origin: xna-games-collection/convert/sfx.h) */
/* XNB SoundEffect (Xbox 360, big-endian XMA2 fmt chunk, optionally LZX-compressed) -> PCM16 WAV via libavcodec.
 * The data chunk is streamed packet by packet; PCM is written to the WAV as it is decoded (no full buffers). */
#ifndef SFX_H
#define SFX_H
#include <stdint.h>
#include <stddef.h>

#include "xc_io.h"
typedef struct {
    int sample_rate, channels;
    uint32_t samples;        /* decoded samples per channel written to the WAV */
    uint32_t loop_start, loop_length;   /* from the XNB trailer, in samples (0,0 = no loop info) */
    uint32_t duration_ms;    /* XNB trailer duration */
    int streams;             /* XMA2 stream count */
    double decode_ms;        /* wall time of the conversion (ms) */
    XcOut out;               /* FW: set when the file was written whole (sfx_xma2_to_wav) */
} SfxInfo;

enum { SFX_OK = 0, SFX_ERR_IO = -1, SFX_ERR_FORMAT = -2, SFX_ERR_UNSUPPORTED = -3, SFX_ERR_NOMEM = -4,
       SFX_ERR_NOT_SFX = -5, SFX_ERR_LZX = -6, SFX_ERR_DECODE = -7 };

/* Returns SFX_OK or a negative SFX_ERR_*; info may be NULL. On error the partial wav is removed. */
int sfx_xnb_to_wav(const char *xnbPath, const char *wavPath, SfxInfo *info);
/* XMA2 payload (2048-byte packets, ns*2048 per decoder packet) + 52-byte big-endian XMA2WAVEFORMATEX -> WAV. max_samples 0 = no trim. */
int sfx_xma2_to_wav(const uint8_t *fmt52, const uint8_t *data, size_t len, uint32_t max_samples, const char *wavPath, SfxInfo *info);
void sfx_warm(void);   /* FW: open and free an XMA2 decoder (mono, stereo) so its static tables exist before threads decode */
const char *sfx_strerror(int code);
#endif
