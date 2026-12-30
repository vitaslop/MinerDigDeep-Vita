// FW: conversion kind: sprite sheet XNB -> .xtex + .xsht
#include "ssheet.h"
#include "xvc_kind.h"

static int match(const char* reader, const char* path) { (void)path; return reader != NULL; } /* game reader names */
static int convert(XvcCtx* c) {
    SpriteSheetXnb ss;
    int rc = ssheet_load_file(xvc_in(c), XNB_PASS_DXT, &ss);
    if (rc == SSHEET_ERR_NOT_SHEET) return XVC_NOT_MINE;
    if (rc != XNB_OK) { xvc_fail_xnb(c, "sprite sheet", rc, xnb_strerror(rc)); return XVC_DONE; }
    const char* tex = xvc_out(c, ".xtex");
    const char* sheet = xvc_out(c, ".xsht");
    if (xvc_write_xtex(&ss.tex, tex) || !sheet || ssheet_write_xsht_file(&ss, sheet)) xvc_fail_write(c, "sprite sheet write");
    else xvc_count(c, XVC_N_SHEET, 1);
    ssheet_free(&ss);
    return XVC_DONE;
}
const XvcKind xvc_kind_sheet = { "sheet", 1, match, convert, 1, 1 };
