/* FW: PC content converter (origin: xna-games-collection/convert/ssheet.h) */
/* XNB sprite sheet reader (XNA SpriteSheet sample: ReflectiveReader<SpriteSheetRuntime.SpriteSheet> or SpriteSheetReader) and
 * .xsht writer. Content: Texture2D object, List<Rectangle> object, Dictionary<string,int> object. C99, uses xnb.c/lzx.c.
 *
 * .xsht (little endian): "XSH1" u32 nrects, nrects * {i32 x y w h}, u32 nnames, nnames * {u32 len, utf8 bytes, i32 index}.
 * The texture is written separately as .xtex. */
#ifndef SSHEET_H
#define SSHEET_H
#include <stdio.h>
#include "xnb.h"

enum { SSHEET_ERR_NOT_SHEET = -40 };   /* primary asset is not a sprite sheet (other codes are XNB_ERR_*) */

typedef struct { int32_t x, y, w, h; } SsRect;
typedef struct { char *name; int32_t index; } SsName;
typedef struct {
    XnbTexture tex;
    uint32_t nrects; SsRect *rects;
    uint32_t nnames; SsName *names;
} SpriteSheetXnb;

int ssheet_load_file(const char *path, int flags, SpriteSheetXnb *out);   /* XNB_OK, SSHEET_ERR_NOT_SHEET or XNB_ERR_* */
int ssheet_write_xsht_file(const SpriteSheetXnb *s, const char *path);    /* 0 on success */
void ssheet_free(SpriteSheetXnb *s);

#endif
