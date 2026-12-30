// FW: FW-XACT-BANK-OGG: a bank wave's WAV -> Ogg Vorbis for XvcJob.xact_ogg. Empty unless built with -DXVC_OGG_ENC (then it
// needs libvorbisenc); without it xact_ogg writes WAV and says so in the report.
#include "xvc_xact_ogg.h"
#ifdef XVC_OGG_ENC
#include <string.h>
#include "xc_io.h"
#include "xvc_ogg_enc.h"

typedef struct { FILE* f; int ch; uint32_t left; int bad; } WavIn;

static uint32_t le32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int read_wav(void* user, int16_t* pcm, int frames) {
    WavIn* w = (WavIn*)user;
    uint8_t b[XVC_OGG_CHUNK * 4];
    uint32_t want = (uint32_t)frames < w->left ? (uint32_t)frames : w->left;
    if (!want) return 0;
    if (fread(b, (size_t)w->ch * 2, want, w->f) != want) { w->bad = 1; return 0; }
    for (uint32_t i = 0; i < want * (uint32_t)w->ch; i++) pcm[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8);
    w->left -= want;
    return (int)want;
}

int xvc_xact_ogg_wav(const char* wav, const char* ogg, uint32_t loop_start, uint32_t loop_length) {
    /* the exporter's own files: a 44-byte header, then PCM16 */
    uint8_t h[44];
    FILE* in = fopen(wav, "rb");
    if (!in) return -1;
    int rc = -1;
    if (fread(h, 1, 44, in) == 44 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVEfmt ", 8) && le32(h + 16) == 16 && h[20] == 1 && !h[21] &&
        (h[22] == 1 || h[22] == 2) && !h[23] && h[34] == 16 && !h[35] && !memcmp(h + 36, "data", 4)) {
        WavIn w = { in, h[22], le32(h + 40) / (h[22] * 2u), 0 };
        const uint32_t frames = w.left;
        char start[40], length[40];
        const char* tags[3] = { start, length, NULL };
        snprintf(start, sizeof start, "LOOPSTART=%u", (unsigned)loop_start);
        snprintf(length, sizeof length, "LOOPLENGTH=%u", (unsigned)loop_length);
        FILE* out = xc_fopen_out(ogg);
        uint64_t done = 0;
        if (out) {
            rc = xvc_ogg_encode(read_wav, &w, w.ch, (int)le32(h + 24), loop_length ? tags : NULL, out, &done);
            if (fclose(out) || w.bad || done != frames) rc = -1;
        }
        if (rc) remove(ogg);
    }
    fclose(in);
    return rc;
}
#endif
