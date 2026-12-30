// FW: conversion kind: Texture2D XNB -> .xtex (opt-in: .dxt/.dxl, override files)
#include "xvc_kind.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
// FW: xvc per-texture timing, only with env XVC_TEX_TRACE (stderr)
static double tr_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; }
static int tex_trace(void) { static int v = -1; int x = __atomic_load_n(&v, __ATOMIC_RELAXED); if (x < 0) { x = getenv("XVC_TEX_TRACE") != NULL; __atomic_store_n(&v, x, __ATOMIC_RELAXED); } return x; } /* read once; texture threads share it */
#define g_trace tex_trace()

static int match(const char* reader, const char* path) { (void)path; return xvc_reader_has(reader, "Texture2DReader"); }
/* the texture as the job's options want it: 0 written, -1 error */
static int write_tex(XvcCtx* c, const XnbTexture* t) {
    const XvcTexOpt* o = xvc_texopt(c);
    if (o && o->dxt == 3) return xvc_write_xtex_dxt(t, xvc_out(c, ".xtex")); /* FW: FW-XVC-DXT-IN-XTEX */
    if (o && o->dxt) {
        int rc = xvc_write_dxt(c, t, o->dxt == 2);
        if (rc <= 0) return rc;
        xvc_discard(c);
    }
    return xvc_write_xtex(t, xvc_out(c, ".xtex"));
}
/* 0 = done; 1 = not painted, convert as usual */
static int repaint(XvcCtx* c, const XvcRepaint* r) {
    XnbTexture t;
    if (xnb_load_texture_file(xvc_in(c), 0, &t) != XNB_OK) return 1; /* the usual path reports it */
    if (t.format != XNB_FMT_COLOR || r->paint(r->user, xvc_rel(c), t.pixels, t.width, t.height)) {
        xnb_free_texture(&t);
        return 1;
    }
    if (write_tex(c, &t)) xvc_fail_write(c, "texture write"); else xvc_count(c, XVC_N_TEXTURE, 1);
    xnb_free_texture(&t);
    return 0;
}
static int convert(XvcCtx* c) {
    const XvcRepaint* r = xvc_repaint(c);
    const XvcTexOpt* o = xvc_texopt(c);
    if (o && o->override_dir) {
        int ov = xvc_texture_override(c);
        if (ov == 0) { xvc_count(c, XVC_N_TEXTURE, 1); return XVC_DONE; }
        if (ov < 0) { xvc_fail_write(c, "texture override"); return XVC_DONE; }
    }
    if (r && xvc_serial_only(c)) return XVC_DONE;
    if (r && !repaint(c, r)) return XVC_DONE;
    XnbTexture t;
    const double t0 = tr_ms();
    int w = 1; /* 1 = level 0 only */
    /* opt-in, and only a full chain: the runtime allocates every level down to 1x1 */
    const int in_xtex = o && o->dxt == 3; /* FW: FW-XVC-DXT-IN-XTEX: blocks inside the .xtex keep the chain */
    /* FW: FW-PASS-D17: one decode of level 0 for both the check and the chain writer (was decoded, freed, decoded again) */
    /* FW: FW-TEXMIP-DXT: 2 = dxt_mips without keep_mips: a shipped DXT chain is kept too (Color chains are not) */
    const int try_chain = o && o->dxt && !in_xtex ? 0 : xvc_keep_mips(c) ? 1 : o && o->dxt_mips ? 2 : 0;
    int rc = xvc_load_texture_chain(c, in_xtex, try_chain, &t, &w);
    const double t1 = tr_ms();
    if (rc == XNB_ERR_NOT_TEXTURE) return XVC_NOT_MINE;
    if (rc != XNB_OK) { xvc_fail_xnb(c, "texture", rc, xnb_strerror(rc)); return XVC_DONE; }
    const double t2 = tr_ms();
    /* FW: FW-TEXMIP-DXT, opt-in: a one-level DXT texture gets a chain; not eligible = 1, converted as usual */
    if (w == 1 && o && o->dxt_mips && !(o->dxt == 1 || o->dxt == 2)) w = xvc_write_xtex_dxtmips(c, &t);
    if (w == 1) w = write_tex(c, &t);
    if (g_trace) fprintf(stderr, "textrace %s decode %.1f ms pack %.1f ms (%ux%u)\n", xvc_rel(c), t1 - t0, tr_ms() - t2, t.width, t.height);
    if (w) xvc_fail_write(c, "texture write"); else xvc_count(c, XVC_N_TEXTURE, 1);
    if (t.src_format == XNB_FMT_NBYTE4) rep_add(REP_LOSS, xvc_in(c), -1, "Texture2D: NormalizedByte4 stored as Color (a shader must read it as 2 * value - 1)");
    xnb_free_texture(&t);
    return XVC_DONE;
}
const XvcKind xvc_kind_texture = { "texture", 1, match, convert, 1, 1 };
