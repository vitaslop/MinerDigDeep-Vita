// FW: conversion kind: Model XNB -> .xmdl (+ .xtag)
#include <stdlib.h>
#include "model.h"
#include "xvc_kind.h"

static int match(const char* reader, const char* path) { (void)path; return xvc_reader_has(reader, "ModelReader"); }
static int convert(XvcCtx* c) {
    Model md;
    model_keep_tangents = xvc_job_of(c)->model_tangents != 0; /* FW: ZG-VB-GETDATA: the model kind runs on one thread */
    model_keep_tag = xvc_job_of(c)->model_keep_tag != 0;
    int rc = model_load_file(xvc_in(c), &md);
    if (rc == MODEL_ERR_NOT_MODEL) return XVC_NOT_MINE;
    if (rc == MODEL_KEEP) {
        xvc_keep_xnb(c);
        xvc_count(c, XVC_N_KEPT, 1);
        rep_add(REP_KEPT, xvc_in(c), -1, "Model: %s; XNB kept, uncompressed", model_why());
        return XVC_DONE;
    }
    if (rc) { xvc_fail_xnb(c, "model", rc, model_why()); return XVC_DONE; }
    const char* to = xvc_out(c, ".xmdl");
    if (!to || model_write_xmdl_file(&md, to)) xvc_fail_write(c, "model write");
    else {
        xvc_count(c, XVC_N_MODEL, 1);
        if (md.tagxnb) {
            const char* tg = xvc_out(c, ".xtag");
            FILE* tf = tg ? xvc_fopen_out(tg, "wb") : NULL;
            int bad = !tf || fwrite(md.tagxnb, 1, md.ntagxnb, tf) != md.ntagxnb;
            if (tf && fclose(tf)) bad = 1;
            if (bad) xvc_fail_write(c, "model tag write");
        }
        if (md.tagdropped) rep_add(REP_LOSS, xvc_in(c), -1, "Model: Model.Tag not kept (%s)", md.tagdropped);
        if (md.tagslost) rep_add(REP_LOSS, xvc_in(c), -1, "Model: mesh and part tags not kept (more than 32 readers)");
        if (md.partial) rep_add(REP_LOSS, xvc_in(c), -1, "Model: shared resources after an unreadable effect not parsed (default materials)");
        if (md.skipped) rep_add(REP_LOSS, xvc_in(c), -1, "Model: parts without vertices or primitives left out");
    }
    model_free(&md);
    return XVC_DONE;
}
/* FW: version 2 = ModelMesh.Tag and ModelMeshPart.Tag are in the .xmdl: finished content redoes its models once (copied and
 * kept files are not redone: signature_with in xvc_manifest.c). A change that makes match() take MORE files must also change the
 * constant in xvc_kinds_signature(), or old raw copies of those files stay. */
const XvcKind xvc_kind_model = { "model", 2, match, convert, 0, 0 };
