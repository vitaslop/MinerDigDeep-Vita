// FW: conversion kind: .wma song -> .ogg (needs libavcodec and libvorbisenc). Opt-in: name it in XvcJob.kinds before
// (or instead of) xvc_kind_song; no built-in table lists it. For a player that needs .ogg or for space; it costs first
// boot time over .wav. Same quality setting as tools/xna_convert/convert.sh (-q 5); always stereo.
#include <strings.h>
#include "wma.h"
#include "xvc_kind.h"
#include "xvc_ogg_enc.h"

static int match(const char* reader, const char* path) {
    size_t n = strlen(path);
    return !reader && n > 4 && !strcasecmp(path + n - 4, ".wma");
}

static int read_wma(void* s, int16_t* pcm, int frames) { return wma_stream_read((WmaStream*)s, pcm, frames); }

static int convert(XvcCtx* c) {
    int rate = 0, err = 0, tag = 0;
    WmaStream* s = wma_stream_open_ex(xvc_in(c), &rate, &err, &tag);
    if (!s) { /* FW: XVC-BME1-LAYOUT: same text as xvc_kind_song.c (wmav2 0x161 and wmapro 0x162 decode; others are unsupported) */
        char why[200];
        snprintf(why, sizeof why, "song (.wma): %s (error %d, codec tag 0x%x)", wma_strerror(err), err, (unsigned)tag);
        xvc_fail(c, "song", err ? err : WMA_ERR_UNSUPPORTED, why);
        return XVC_DONE;
    }
    const char* to = xvc_out(c, ".ogg");
    FILE* f = to ? xvc_fopen_out(to, "wb") : NULL;
    uint64_t frames = 0;
    int rc = f ? xvc_ogg_encode(read_wma, s, 2, rate, NULL, f, &frames) : -1;
    if (f && fclose(f)) rc = -1;
    wma_stream_close(s);
    if (rc) {
        xvc_fail_write(c, "song write");
        return XVC_DONE;
    }
    xvc_count(c, XVC_N_SONG, 1);
    xvc_song_line(c, xvc_out_final(c, ".ogg"));
    if (!frames) xvc_rep(c, REP_NOOUTPUT, xvc_in(c), -1, "song (.wma): OGG with no samples"); /* buffered on a song lane */
    return XVC_DONE;
}
const XvcKind xvc_kind_song_ogg = { "song_ogg", 1, match, convert, 0, 0 };
