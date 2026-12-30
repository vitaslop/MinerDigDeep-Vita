// FW: replacement effects on the device (origin: tools/xna_convert/fxlib.py + effect_dump.c + `fxlib.sh content`). C interface.
// Writes out_dir/fxlib (fx_<Effect>_v/f.cg, fxlib_map.txt, FX_REPORT.txt) from the source's Effect XNBs, byte for byte as the
// PC tool does from the same files. The shaders derive from the game's parameter names: generated on the player's device only.
// Off unless a job names it: XvcJob.fxlib = &fx with fx.run = xvc_fxlib_run. Link xvc_fxlib.c (+ xnb.c, lzx.c, xvc_source).
// Effects are taken in NTFS path order (the order the PC pipeline sees a game folder on a Windows drive).
#ifndef XVC_FXLIB_H
#define XVC_FXLIB_H
#include "xvc.h"
#include "xvc_source.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The job's step, also callable alone. Replaces out_dir/fxlib; a source without Effect XNBs leaves none.
 * report: NULL, or the open CONVERT_REPORT.txt to append the section to. Returns the number of map entries, -1 = failed
 * (err = why). fx->lib_dir holds tools/xna_convert/fxlib/{mesh_v,mesh_f,post_f,post_blur_v,particle3d_v}.cg (a port ships them). */
int xvc_fxlib_run(const XvcFxlib* fx, const XvcSource* src, const char* out_dir, FILE* report, char* err, size_t errn);

/* FW: FW-XVC-FXOVER-KEY: the override folder's files (exactly those the run copies over content/fxlib: *.cg and fxlib_map.txt) as a
 * repaint-key part. override_hash: FNV-1a 64 over the sorted names and bytes; returns the file count (0 = no folder or no files,
 * *hash untouched), -1 = a file cannot be read. override_line: writes "option:fx_override:<16 hex>\n"; 1 = written, 0 = none (out
 * empty), -1 = unreadable. key_strip_override: removes that line from a key in place. override_apply: copies the same files from
 * `from` over `to` (temp file + rename each); returns the count, -1 = failed (err = why). */
int xvc_fxlib_override_hash(const char* dir, uint64_t* hash);
int xvc_fxlib_override_line(const char* dir, char* out, size_t outn);
void xvc_fxlib_key_strip_override(char* key);
int xvc_fxlib_override_apply(const char* from, const char* to, char* err, size_t errn);

#ifdef __cplusplus
}
#endif
#endif
