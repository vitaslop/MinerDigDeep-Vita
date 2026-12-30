// FW: conversion kind: SpriteFont XNB -> .xfnt
#include <stdlib.h>
#include "sfont.h"
#include "xvc_kind.h"

// FW: first_boot_font_pad (origin: baby-maker-extreme tools/fonts_pad.py): 0 = off (default), else the multiple the DXT glyph sheet's height is
// padded to with transparent rows. Glyph rects stay as they are; the runtime takes the UV scale from the texture's size.
int xvc_font_pad = 0;

int xvc_pad_dxt_height(XnbTexture* t, unsigned mult) {
    if (!t || mult == 0 || !t->pixels || t->height == 0) return 0;
    size_t bpb;
    uint8_t blk[16] = {0};
    if (t->format == XNB_FMT_DXT1) { bpb = 8; memset(blk + 4, 0xFF, 4); }  // all index 3 with color0 <= color1: transparent black
    else if (t->format == XNB_FMT_DXT3 || t->format == XNB_FMT_DXT5) bpb = 16;  // all zero: alpha 0
    else return 0;
    uint32_t H = (t->height + mult - 1) / mult * mult;
    if (H == t->height) return 0;
    size_t bw = (t->width + 3) / 4, have = (t->height + 3) / 4, want = (H + 3) / 4;
    if (t->pixel_size < bw * have * bpb) return -1;
    uint8_t* np = (uint8_t*)realloc(t->pixels, bw * want * bpb);
    if (!np) return -1;
    for (size_t i = bw * have; i < bw * want; i++) memcpy(np + i * bpb, blk, bpb);
    t->pixels = np;
    t->pixel_size = bw * want * bpb;
    t->height = H;
    return 1;
}

static int match(const char* reader, const char* path) { (void)path; return xvc_reader_has(reader, "SpriteFontReader"); }
static int convert(XvcCtx* c) {
    SpriteFont sf;
    int rc = sfont_load_file(xvc_in(c), XNB_PASS_DXT, &sf);
    if (rc == SFONT_ERR_NOT_FONT) return XVC_NOT_MINE;
    if (rc != XNB_OK) { xvc_fail_xnb(c, "font", rc, sfont_strerror(rc)); return XVC_DONE; }
    if (xvc_font_pad > 0 && xvc_pad_dxt_height(&sf.tex, (unsigned)xvc_font_pad) < 0) {
        sfont_free(&sf);
        xvc_fail(c, "font", -1, "font sheet padding ran out of memory");
        return XVC_DONE;
    }
    const char* to = xvc_out(c, ".xfnt");
    if (!to || sfont_write_xfnt_file(&sf, to)) xvc_fail_write(c, "font write"); else xvc_count(c, XVC_N_FONT, 1);
    sfont_free(&sf);
    return XVC_DONE;
}
const XvcKind xvc_kind_font = { "font", 1, match, convert, 1, 0 };
