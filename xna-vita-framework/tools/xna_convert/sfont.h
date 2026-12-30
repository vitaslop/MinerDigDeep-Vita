/* FW: PC content converter (origin: xna-games-collection/convert/sfont.h) */
/* XNB SpriteFont reader (XNA 3.1 v4 / XNA 4.0 v5, Xbox 360, optional LZX) and .xfnt writer. C99, uses xnb.c/lzx.c.
 *
 * .xfnt layout (all little endian):
 *   "XFN1"  u32 glyph_count  i32 line_spacing  f32 spacing  u32 default_char (0xFFFFFFFF = none)
 *   u32 tex_offset (byte offset of the texture payload from file start)  u32 reserved(0) u32 reserved(0)   (header = 32 bytes)
 *   glyph_count * 48 bytes, in the font's own order (XNA writes them sorted by char, so binary search works):
 *     u32 char, i32 x y w h (rect in texture), i32 cx cy cw ch (cropping), f32 kern_a kern_b kern_c
 *   texture payload = the .xtex format (loader/convert_job.h): "XTX1" u32 w h XnbFormat size, raw pixels.
 */
#ifndef SFONT_H
#define SFONT_H
#include <stdio.h>
#include "xnb.h"

enum { SFONT_ERR_NOT_FONT = -20 };   /* primary asset is not a SpriteFont (other codes are XNB_ERR_*) */

typedef struct { int32_t x, y, w, h; } SfRect;
typedef struct { float a, b, c; } SfKern;   /* XNA Vector3: left bearing, width, right bearing */

typedef struct {
    XnbTexture tex;          /* glyph sheet (flags as given to sfont_load; format RGBA8 or DXT with XNB_PASS_DXT) */
    uint32_t count;          /* number of glyphs; the four arrays below all have this length */
    SfRect *glyph;           /* rect of each glyph in the texture */
    SfRect *crop;            /* cropping rect of each glyph (offset of the glyph inside its cell) */
    uint32_t *chr;           /* char map: UTF-16 code unit of each glyph */
    SfKern *kern;            /* kerning (a, b, c) of each glyph */
    int32_t line_spacing;
    float spacing;
    int has_default;         /* default character present */
    uint32_t default_char;
    int version;             /* XNB version (4 or 5) */
} SpriteFont;

int sfont_load(XnbReadFn rd, void *ud, int flags, SpriteFont *out);   /* returns XNB_OK or XNB_ERR_* / SFONT_ERR_* */
int sfont_load_file(const char *path, int flags, SpriteFont *out);
void sfont_free(SpriteFont *f);
int sfont_find(const SpriteFont *f, uint32_t ch);                     /* glyph index of ch, or -1 (does not use default) */
int sfont_write_xfnt(const SpriteFont *f, FILE *fp);                  /* 0 on success */
int sfont_write_xfnt_file(const SpriteFont *f, const char *path);
const char *sfont_strerror(int code);

#endif
