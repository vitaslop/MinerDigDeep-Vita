// FW: shared by the built-in conversion kinds
#ifndef XVC_KIND_H
#define XVC_KIND_H
#include <string.h>
#include "report.h"
#include "xnb.h"
#include "xvc.h"

/* an XNB kind claims its reader, and unreadable headers so their error is reported as xna_convert does */
static inline int xvc_reader_has(const char* reader, const char* name) { return reader && (!*reader || strstr(reader, name)); }
int xvc_pad_dxt_height(XnbTexture* t, unsigned mult); /* FW: pad a DXT sheet to a height multiple: 1 padded, 0 untouched, -1 no memory */
int xvc_write_xtex(const XnbTexture* tx, const char* out);
extern int xvc_xtex_level; /* zlib level of the pack, set by the job (XvcJob.tex_level), default 6 */
#ifdef XVC_LIBDEFLATE
/* FW: FW-XVC-LIBDEFLATE (default off: port.json first_boot_libdeflate): .xtex payloads are packed by libdeflate, which needs the whole
 * input and output in memory. A texture above MAX bytes (a mip chain above MAX/2: it is gathered first) stays on zlib streaming, so
 * one worker holds at most EXTRA more: the output (mip chain: gathered levels + output) below MAX, and under 1 MB of compressor. */
#ifndef XVC_LIBDEFLATE_MAX
#define XVC_LIBDEFLATE_MAX ((size_t)4 << 20)
#endif
#define XVC_LIBDEFLATE_EXTRA(unpacked) \
    (((uint64_t)(unpacked) < XVC_LIBDEFLATE_MAX ? (uint64_t)(unpacked) : (uint64_t)XVC_LIBDEFLATE_MAX) + ((uint64_t)1 << 20))
#endif
const XvcJob* xvc_job_of(const XvcCtx* c);       // FW: FW-XVC-MDD-ADOPT: the running job (kinds read their opt-in switches)
const XvcRepaint* xvc_repaint(const XvcCtx* c); /* the current file's XvcJob.repaint entry, or NULL */
const char* xvc_rel(const XvcCtx* c);           /* its source-relative path, set while xvc_repaint is */
const char* xvc_out_rel(const XvcCtx* c);       /* FW: FW-XVC-STRIP-PREFIX: its output path below out_dir (= xvc_rel unless XvcJob.content_root) */
const XvcTexOpt* xvc_texopt(const XvcCtx* c);   /* XvcJob.tex or NULL */
int xvc_write_dxt(XvcCtx* c, const XnbTexture* t, int lz4); /* 0 written, 1 not handled (write .xtex), -1 error */
int xvc_texture_override(XvcCtx* c);                       /* 0 copied, 1 none, -1 error */
int xvc_mip_levels(uint32_t w, uint32_t h); /* a full chain down to 1x1 */
/* the whole chain of XNB `in` as XTZM (XTM1 when zlib does not help): 0 written, 1 chain unreadable, -1 write error */
int xvc_write_xtex_mips(const char* in, const char* out);
/* FW: FW-XVC-DXT-IN-XTEX (XvcTexOpt.dxt 3): as xvc_write_xtex / xvc_write_xtex_mips, but a Color texture whose level 0 is a
 * multiple of 4 in both sizes is written as DXT1 (level 0 opaque) or DXT5 blocks, format 2 / 4, in the same containers.
 * Every other texture: the bytes the plain functions write. */
int xvc_write_xtex_dxt(const XnbTexture* tx, const char* out);
int xvc_write_xtex_mips_dxt(const char* in, const char* out);
/* FW: FW-TEXMIP-DXT (XvcTexOpt.dxt_mips): a one-level DXT1/DXT5 texture with power-of-two sides, loaded as blocks (top), written
 * with a full chain (level 0 = its blocks) as XTZM / XTM1: 0 written, 1 not that kind of texture (nothing claimed), -1 error */
int xvc_write_xtex_dxtmips(XvcCtx* c, const XnbTexture* top);
/* FW: FW-PASS-D17: load level 0 of XNB `in` and, with try_chain, write a full chain over the same stream (see xvc_xtex.c); enc = the _dxt writer */
int xvc_load_texture_chain(XvcCtx* c, int enc, int try_chain, XnbTexture* t, int* w);
FILE* xvc_fopen_out(const char* path, const char* mode); /* a failure logs path and errno */
void xvc_song_line(XvcCtx* c, const char* path);
void xvc_note_optional(XvcCtx* c, int failures);
// FW: xvc xact side slot: report lines that are safe from any job thread (buffered on the side thread, replayed at commit)
XvcCtx* xvc_note_ctx(void); /* the context of the calling thread */
void xvc_rep(XvcCtx* c, RepCat cat, const char* path, int wave, const char* fmt, ...) __attribute__((format(printf, 5, 6)));
int xvc_rep_has(XvcCtx* c, const char* path);
static inline void xvc_fail_write(XvcCtx* c, const char* what) {
    char why[96];
    xvc_discard(c);
    snprintf(why, sizeof why, "%s failed (cannot write the output)", what);
    xvc_fail(c, what, -1, why);
}
#endif
