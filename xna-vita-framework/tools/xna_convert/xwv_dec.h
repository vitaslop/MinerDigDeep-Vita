// FW: audio (origin: modules/tmf-transpiler/engine/vita/xwav2/vita_xwav2_stream.cpp, mixer dependency removed)
/* Pull decoder for .xwav2 (XWV1 header + a wave bank's own xWMA or XMA2 payload, written by xwb_export_raw). For ports that bring
   their own audio output. Link libavcodec/libavutil with the wmav2 (xWMA) and xma2 decoders (Vita: xna-games-collection/ffmpeg_vita).
   One thread per stream; decoding and file reads happen inside xwv_read, so call it off the game and audio callback threads. */
#ifndef XWV_DEC_H
#define XWV_DEC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct XwvStream XwvStream;

XwvStream *xwv_open(const char *path);      /* NULL: missing, damaged, no memory or no decoder linked */
void xwv_close(XwvStream *s);               /* NULL is fine */
int xwv_rate(const XwvStream *s);           /* Hz; output is not resampled */
uint32_t xwv_samples(const XwvStream *s);   /* frames in one pass, from the header */
int xwv_rewind(XwvStream *s);               /* 1 = ok; the next pass is sample for sample the first */
/* Writes up to `frames` interleaved stereo s16 frames (mono is doubled) and returns the number written. With loop the whole wave
   repeats (XWV1 has no loop region). Less than asked = end of the wave or an unreadable file. */
size_t xwv_read(XwvStream *s, int16_t *out, size_t frames, int loop);

#ifdef __cplusplus
}
#endif
#endif
