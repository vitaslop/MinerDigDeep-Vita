/* FW: PC content converter (origin: xna-games-collection/convert/xnb.h) */
/* XNB Texture2D reader for Xbox 360 XNB files (v4 = XNA 3.1, v5 = XNA 4.0). C99, no external libs.
 * Streaming: the file is read through a callback; LZX bodies are decoded frame by frame into a 64 KB
 * ring, so peak memory is about (mip0 as stored) + (RGBA8 output when decoding) + ~150 KB. */
#ifndef XNB_H
#define XNB_H
#include <stddef.h>
#include <stdint.h>

typedef size_t (*XnbReadFn)(void *ud, void *dst, size_t n);   /* returns bytes read (< n at EOF) */

/* ---- lzx.c ---- */
typedef struct LzxStream LzxStream;
LzxStream *lzx_open(XnbReadFn rd, void *ud, uint32_t out_size);
size_t lzx_read(LzxStream *z, void *dst, size_t n);           /* decoded bytes; short count = end or error */
int lzx_failed(const LzxStream *z);
void lzx_close(LzxStream *z);

/* ---- xnb.c ---- */
enum { XNB_OK = 0, XNB_ERR_IO = -1, XNB_ERR_FORMAT = -2, XNB_ERR_UNSUPPORTED = -3, XNB_ERR_NOMEM = -4,
       XNB_ERR_NOT_TEXTURE = -5, XNB_ERR_LZX = -6 };

typedef enum { XNB_FMT_UNKNOWN = 0, XNB_FMT_COLOR, XNB_FMT_DXT1, XNB_FMT_DXT3, XNB_FMT_DXT5,
               XNB_FMT_BGR565, XNB_FMT_BGRA5551, XNB_FMT_BGRA4444, XNB_FMT_ALPHA8,
               XNB_FMT_NBYTE4 } XnbFormat;   /* XNA 4.0 NormalizedByte4: only as src_format; pixels come out as COLOR, -1..1 -> 0..255 */

#define XNB_PASS_DXT 1   /* keep DXT1/3/5 as blocks (little-endian, untiled) instead of decoding to RGBA8 */
#define XNB_RAW      2   /* debug: no 360 byte swap */
#define XNB_UNTILE   4   /* debug: also untile Xenos 32x32 tiling (not used by real files) */

typedef struct {
    int version, platform, compressed;
    XnbFormat src_format;   /* format stored in the file */
    XnbFormat format;       /* format of pixels: XNB_FMT_COLOR (RGBA8, R first) or DXT1/3/5 with XNB_PASS_DXT */
    uint32_t width, height, mips;
    uint32_t stored_size;   /* bytes of mip 0 as stored in the file */
    uint8_t *pixels;        /* malloc'ed; free with xnb_free_texture */
    size_t pixel_size;
    uint32_t peak_bytes;    /* approximate peak heap used while loading (for the report) */
} XnbTexture;


/* Generic stream over an XNB (header + optional LZX body + type reader list). After xnb_stream_open the next bytes are the
 * primary object's content (after its type id, which is in primary_id). Used by xnb_load_texture and sfont.c. */
typedef struct XnbStream {
    XnbReadFn rd; void *ud; LzxStream *z; int err;
    int version, platform, compressed;
    uint32_t nreaders, primary_id;
    int has_nullable;       /* a NullableReader is in the type reader list */
    int skip_mips;          /* set by the caller: also consume mips 1.. (needed when more data follows the texture) */
    char reader0[96];       /* name of the first type reader (primary object's reader) */
    uint32_t nshared;       /* shared resource count (objects that follow the primary object) */
    uint32_t nrn;           /* number of names stored in rn (min(nreaders, 32)); rn[i] = full type reader name of type id i+1 (cut at 159 chars) */
    char rn[32][160];
    char *names; size_t nnames; uint32_t name_at[32];   /* FW: uncut names of rn, only after xnb_stream_open_names; see xnb_stream_name */
} XnbStream;
int xnb_stream_open(XnbStream *s, XnbReadFn rd, void *ud);
/* FW: FW-XVC-KODU-UIMESH2: the same, and keeps the uncut names (generic readers pass 159 characters) for code that writes the table again */
int xnb_stream_open_names(XnbStream *s, XnbReadFn rd, void *ud);
const char *xnb_stream_name(const XnbStream *s, uint32_t i);   /* i < nrn: the uncut name when kept, else rn[i] */
void xnb_stream_close(XnbStream *s);
uint32_t xnb_stream_u8(XnbStream *s);
uint32_t xnb_stream_u32(XnbStream *s);
uint32_t xnb_stream_v7(XnbStream *s);                 /* 7-bit encoded int */
size_t xnb_stream_read(XnbStream *s, void *dst, size_t n);
int xnb_stream_status(const XnbStream *s);            /* XNB_OK or XNB_ERR_IO / XNB_ERR_LZX if a read failed */
int xnb_read_texture_body(XnbStream *s, int flags, XnbTexture *out);   /* Texture2D content (after the type id) */
/* mip level 1.. , in order, after xnb_read_texture_body(top): out = top at that size; free it before the next one */
int xnb_read_texture_level(XnbStream *s, int flags, const XnbTexture *top, uint32_t level, XnbTexture *out);
/* FW: surface header for custom converter kinds (TextureCube, Texture2D[] elements); XnbStream.skip_mips must be 0.
 * TextureCube (is_cube = 1, after the type id): for face 0..5, for level 0..mips-1: xnb_read_texture_level(s, flags, &top, level, &img),
 * xnb_free_texture(&img). Texture2D[]: count = xnb_stream_u32; per element xnb_stream_v7 (type id), this call with is_cube = 0, then
 * levels 0..mips-1. Level 0 is read by xnb_read_texture_level too (unlike after xnb_read_texture_body). Same 360 swaps and flags
 * as Texture2D (measured on Texture2D files only). */
int xnb_read_surface_desc(XnbStream *s, int is_cube, XnbTexture *top);
int xnb_load_texture(XnbReadFn rd, void *ud, int flags, XnbTexture *out);
int xnb_load_texture_file(const char *path, int flags, XnbTexture *out);
void xnb_free_texture(XnbTexture *t);
const char *xnb_strerror(int code);

#endif
