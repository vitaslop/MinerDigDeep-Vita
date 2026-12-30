// FW: conversion kind: .wma song -> .wav (needs libavcodec). Leave it out to copy songs as they are (--keep-wma).
#include <strings.h>
#include "wma.h"
#include "xvc_kind.h"

static int match(const char* reader, const char* path) {
    size_t n = strlen(path);
    return !reader && n > 4 && !strcasecmp(path + n - 4, ".wma");
}
static int convert(XvcCtx* c) {
    WmaInfo wi;
    const char* to = xvc_out(c, ".wav");
    int rc = to ? wma_asf_to_wav(xvc_in(c), to, &wi) : WMA_ERR_IO;
    if (rc) {
        char why[200];
        xvc_discard(c);
        snprintf(why, sizeof why, "song (.wma): %s (error %d, codec tag 0x%x)", wma_strerror(rc), rc, to ? (unsigned)wi.codec_tag : 0u);
        xvc_fail(c, "song", rc, why);
        return XVC_DONE;
    }
    xvc_count(c, XVC_N_SONG, 1);
    xvc_song_line(c, xvc_out_final(c, ".wav"));
    /* xvc_rep: buffered on a song lane (XVC-SONG-LANES) */
    if (!wi.samples) xvc_rep(c, REP_NOOUTPUT, xvc_in(c), -1, "song (.wma): WAV with no samples");
    else if (wi.bad) xvc_rep(c, REP_DAMAGED, xvc_in(c), -1, "song (.wma): damaged or missing data skipped");
    return XVC_DONE;
}
const XvcKind xvc_kind_song = { "song", 1, match, convert, 0, 0 };
