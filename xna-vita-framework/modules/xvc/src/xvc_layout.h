// FW: xvc BME2-layout post step (origin: new; replaces tools/make_manifest.js + dxt_manifest.js + the manual audio flatten)
#ifndef XVC_LAYOUT_H
#define XVC_LAYOUT_H
#include <stdio.h>
#include "xvc.h"
/* Reads the finished out_dir; 0 = ok, -1 = failed (err filled, errno set when known). Same result for the same tree. */
int xvc_layout_run(const XvcLayout* l, const char* out_dir, FILE* report, char* err, size_t errn);
/* FW: pack360-native-1 post step (src/xvc_pack360.c); xvc_layout_run calls it when XvcLayout.pack360 is set */
int xvc_pack360_run(const char* out_dir, FILE* report, char* err, size_t errn);
/* FW: first_boot_zrgba: pack360 also writes <name>.zrgba for PNGs with w or h >= min_dim (0 = off; needs -DXVC_ZRGBA + libzstd) */
void xvc_pack360_set_zrgba(int min_dim);
/* FW: FW-XVC-MDD-ADOPT: nodup = no "sound/sound/" (XvcLayout.pack360_sound_nodup); loop = read <name>.loop sidecars (XvcJob.sound_loop) and list .xma */
void xvc_pack360_set_sound(int nodup, int loop);
void xvc_pack360_set_png_level(int level); /* FW: PNG deflate level of the pack360 pass (default 6) */
/* FW: FW-XVC-MANIFEST-FONTS: the glyph page of an .xfnt as a PNG (written to png.tmp, then renamed); 0 = ok (*w, *h set),
 * 1 = .xfnt not readable, -1 = cannot write the PNG */
int xvc_pack360_font_page(const char* xfnt, const char* png, uint32_t* w, uint32_t* h);
#endif
