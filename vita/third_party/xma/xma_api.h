/* Minimal C API around FFmpeg's xma2 decoder (vendored subset of FFmpeg 8.0.1, LGPL-2.1-or-later, see README.md).
 * It reproduces what `ffmpeg -i file.xma` does: the same packets (4096 bytes, as the wav demuxer reads them), the same
 * decode loop (decode.c: remainder re-feed, skip_samples discard, draining). Output is float planar, per channel. */
#ifndef XMA_API_H
#define XMA_API_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XmaDecoder XmaDecoder;
/* Called for every decoded frame: planes[c][i], c < channels, i < nb_samples. */
typedef void (*XmaOutput)(void* user, const float* const* planes, int channels, int nb_samples);

/* extradata = the 34-byte little-endian XMA2WAVEFORMATEX extension. Returns NULL on failure (err filled). */
XmaDecoder* xma_open(int channels, int sample_rate, const uint8_t extradata[34], char* err, int errlen);
/* One demuxer packet (any size; ffmpeg's wav demuxer gives 4096 bytes). size 0 = drain (end of stream).
 * Returns 0, or a negative AVERROR of this packet (the ffmpeg CLI reports it and goes on: so may the caller). */
int xma_send(XmaDecoder* d, const uint8_t* data, int size, XmaOutput out, void* user);
void xma_close(XmaDecoder* d);

#ifdef __cplusplus
}
#endif
#endif
