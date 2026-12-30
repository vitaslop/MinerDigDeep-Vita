/* FW: PC content converter (origin: xna-games-collection/convert/xwb.h) */
/* Xbox 360 XACT wave bank (.xwb, big-endian, magic bytes 'DNBW') reader + PCM16 WAV exporter. XMA entries decode via sfx.c (libavcodec). */
/* Build xwb.c with -DXWB_PCM_ONLY to link without libavcodec (and without sfx.c / wma.c): PCM export and the XMA2 raw export work;
   decoding a compressed entry, the xWMA raw export and xwb_xwav2_to_wav return XWB_ERR_UNSUPPORTED. */
#ifndef XWB_H
#define XWB_H
#include <stdint.h>
#include <stdio.h>
#include "sfx.h"

enum { XWB_PCM = 0, XWB_XMA = 1, XWB_ADPCM = 2, XWB_WMA = 3 };
enum { XWB_OK = 0, XWB_ERR_IO = -1, XWB_ERR_FORMAT = -2, XWB_ERR_UNSUPPORTED = -3, XWB_ERR_NOMEM = -4, XWB_ERR_RANGE = -5, XWB_ERR_DECODE = -6 };

typedef struct {
    int tag, channels, rate, bits;       /* tag: XWB_* ; bits 8 or 16 (PCM) */
    uint32_t align;                      /* raw wBlockAlign field (index into XACT tables for WMA) */
    uint32_t duration;                   /* samples per channel (entry metadata) */
    uint32_t offset, length;             /* bytes, relative to the WAVEDATA segment */
    uint32_t loop_start, loop_length;    /* samples, 0,0 = none */
    uint32_t seek_blocks, seek_samples;  /* XMA: block count and total samples from the SEEKTABLES segment (0 if absent) */
} XwbEntry;

typedef struct {
    FILE *f;
    int version, header_version, count, streaming;
    uint32_t bank_flags, entry_size, align, wave_off, wave_len, seek_len;
    char name[65];
    uint8_t *meta, *seek;
    uint32_t last_samples;               /* samples per channel written by the last successful xwb_export */
    SfxInfo last_info;
    uint32_t last_bad_blocks;            /* WMA blocks the decoder rejected in the last successful xwb_export */
    int last_wma_avg, last_wma_flags;    /* wmav2 parameters chosen by the last WMA xwb_export (avg bytes/s, flags2) */
    XcOut last_out;                      /* FW: XwbResult.out of the last xwb_export; have = 0 after xwb_export_raw */
    double last_decode_ms;               /* FW: wall ms of the decode of the last xwb_export (0 for PCM) */
} Xwb;

/* FW: xact parallel decode: xwb_export split in two. xwb_read_payload (touches the Xwb stream: caller thread only) loads one entry's payload;
 * xwb_decode_payload is pure (no Xwb, no shared state once xwb_warm ran) so several can run on threads. xwb_export = both, same result. */
typedef struct {
    int rc;                              /* XWB_OK or XWB_ERR_* */
    uint32_t samples, bad;               /* samples per channel written; WMA blocks the decoder rejected */
    int wma_set, wma_avg, wma_flags;     /* wma_set: the xWMA parameters were chosen (also when the decode then failed) */
    SfxInfo info; double decode_ms;
    XcOut out;                           /* FW: the file as written, when it was written whole */
} XwbResult;
int xwb_read_payload(Xwb *x, int idx, XwbEntry *e, uint8_t **buf);   /* the caller frees buf; same errors and checks as xwb_export */
void xwb_decode_payload(const XwbEntry *e, const uint8_t *buf, const char *wavPath, XwbResult *r);
void xwb_cool(void);   /* FW: frees the decoders the xWMA settings trial keeps between waves */
void xwb_warm(void);   /* once, on one thread, before xwb_decode_payload runs on two: libavcodec's static tables init is not thread-safe here */

int xwb_open(Xwb *x, const char *path);
void xwb_close(Xwb *x);
int xwb_count(Xwb *x);
int xwb_entry(Xwb *x, int idx, XwbEntry *e);
int xwb_export(Xwb *x, int idx, const char *wavPath);
int xwb_export_raw(Xwb *x, int idx, const char *path);   /* XMA2/WMA entry -> .xwav2 (XWV1 header + raw payload, no decode) */
#ifndef XWB_PCM_ONLY
/* FW: FW-XVC-TMF-SPEED: xwb_export_raw's xWMA parameter trial in steps: _load (caller thread), _trial (pure, any thread after xwb_warm), xwb_write_raw (caller thread) */
int xwb_wma_trial_load(Xwb *x, int idx, XwbEntry *e, uint8_t **buf, uint32_t *head, int *ba, int *si);
void xwb_wma_trial(const XwbEntry *e, const uint8_t *buf, int ba, int si, int *avg, int *flags);
int xwb_write_raw(Xwb *x, int idx, const char *path, int avg, int flags);
/* FW: FW-XVC-TMF-SPEED: xwb_export_raw with one read and one write: _load (caller thread) returns the file image with room for its header, _finish (pure, any
 * thread after xwb_warm) runs the xWMA trial, fills the header in and writes the file. The caller frees img. Same bytes as xwb_export_raw. */
int xwb_raw_load(Xwb *x, int idx, XwbEntry *e, uint8_t **img);
void xwb_raw_finish(const XwbEntry *e, uint8_t *img, const char *path, XwbResult *r);
#endif
int xwb_xwav2_to_wav(const char *xwPath, const char *wavPath);   /* decode an .xwav2 back to PCM16 wav (test/reference) */
/* writes <dir>/<NNN>.wav for PCM entries and <dir>/<NNN>.xwav2 for XMA2/WMA entries (dir must exist); returns the number exported, skips ADPCM */
int xwb_export_all(Xwb *x, const char *dir);
const char *xwb_strerror(int code);
#endif
