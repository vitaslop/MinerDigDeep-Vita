// FW: conversion kind: animation clip XNB -> .xanm, the XNB kept beside it for games with their own reader
#include "anim.h"
#include "xvc_kind.h"

static int match(const char* reader, const char* path) { (void)path; return reader != NULL; } /* many reader names */
static int convert(XvcCtx* c) {
    Anim an;
    int rc = anim_load_file(xvc_in(c), &an);
    if (rc == ANIM_ERR_NOT_ANIM) return XVC_NOT_MINE;
    if (rc) { xvc_fail_xnb(c, "animation", rc, anim_strerror(rc)); return XVC_DONE; }
    const char* to = xvc_out(c, ".xanm");
    if (!to || anim_write_xanm_file(&an, to)) xvc_fail_write(c, "animation write"); else xvc_count(c, XVC_N_ANIM, 1);
    anim_free(&an);
    xvc_keep_xnb(c);
    return XVC_DONE;
}
const XvcKind xvc_kind_anim = { "anim", 1, match, convert, 0, 0 };
