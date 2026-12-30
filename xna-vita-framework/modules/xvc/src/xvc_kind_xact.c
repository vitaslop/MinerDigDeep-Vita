// FW: conversion kind: XACT .xwb/.xsb/.xgs -> the runtime's waves folder and raw banks (needs libavcodec)
#include <strings.h>
#include <sys/stat.h>
#include "xact_export.h"
#include "xc_io.h"
#include "xsb.h"
#include "xvc_kind.h"

static int ends(const char* p, const char* ext) {
    size_t n = strlen(p);
    return n > 4 && !strcasecmp(p + n - 4, ext);
}
static int match(const char* reader, const char* path) {
    return !reader && (ends(path, ".xwb") || ends(path, ".xsb") || ends(path, ".xgs"));
}
static void note(XcXactIssue kind, const char* input, int wave, const char* why) {
    // FW: xvc xact side slot: via the calling thread's context (buffered when it is the side thread)
    static const int rep[] = { [XC_XACT_ERROR] = REP_FAILED, [XC_XACT_SKIPPED] = REP_NOOUTPUT, [XC_XACT_DAMAGED] = REP_DAMAGED, [XC_XACT_LEFTOUT] = REP_LEFTOUT };
    xvc_rep(xvc_note_ctx(), rep[kind], input, wave, "%s", why);
}
static int convert(XvcCtx* c) {
    XcXactStats st;
    memset(&st, 0, sizeof st);
    const char *in = xvc_in(c), *out = xvc_out_final(c, NULL); /* the exporter writes its own temporary files */
    if (xc_xact_note != note) xc_xact_note = note; // FW: xvc xact side slot: written once, not on every call (two threads may call)
    xc_xact_file(in, out, (long)xvc_in_size(c), &st);
    if (xc_cancelled()) return XVC_DONE;
    xvc_count(c, XVC_N_BANK, st.banks);
    xvc_count(c, XVC_N_WAVE, st.waves);
    xvc_count(c, XVC_N_XSB, st.xsb);
    xvc_count(c, XVC_N_LONG, st.long_skipped);
    xvc_count(c, XVC_N_XACTFAIL, st.fail);
    xvc_note_optional(c, st.fail);
    if (ends(in, ".xgs")) { /* xna_convert also lists the settings file as a plain copy */
        xvc_count(c, XVC_N_COPIED, 1);
        xvc_rep(c, REP_COPIED, in, -1, "file type %s", strrchr(in, '.'));
        return XVC_DONE;
    }
    /* the exporter can pass over a file without counting it */
    char want[1100];
    struct stat b;
    int bank = ends(in, ".xwb"), ok;
    if (bank) { snprintf(want, sizeof want, "%s.waves/bank.txt", out); ok = !stat(want, &b); }
    else ok = !stat(out, &b) && (uint64_t)b.st_size == xvc_in_size(c);
    if (!ok && !xvc_rep_has(c, in))
        xvc_rep(c, REP_NOOUTPUT, in, -1, "XACT %s bank: the exporter wrote nothing (path too long for it?)", bank ? "wave" : "sound");
    if (ok && !bank) { /* copied unchanged: say so if the cue parser cannot read it (Windows banks) */
        Xsb x;
        int rc = xsb_open(&x, in);
        if (rc != XSB_OK) xvc_rep(c, REP_NOOUTPUT, in, -1, "XACT sound bank copied as is but not readable: %s (error %d)", xsb_strerror(rc), rc);
        else xsb_close(&x);
    }
    return XVC_DONE;
}
const XvcKind xvc_kind_xact = { "xact", 1, match, convert, 0, 0 };
