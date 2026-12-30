// FW: FW-XACT-BANK-OGG: the encoder behind xc_xact_ogg_enc (tools/xna_convert/xc_io.h); defined only with -DXVC_OGG_ENC
#ifndef XVC_XACT_OGG_H
#define XVC_XACT_OGG_H
#include <stdint.h>
/* PCM16 mono/stereo WAV as the XACT exporter writes it -> Ogg Vorbis at the same rate and channel count. loop_length > 0 adds
 * the comments LOOPSTART / LOOPLENGTH (sample frames). 0 = written; -1 = not such a WAV, encoder or write error (no file left). */
int xvc_xact_ogg_wav(const char* wav, const char* ogg, uint32_t loop_start, uint32_t loop_length);
#endif
