// FW: xvc DXT encoder and XDXT/XDXL writer (origin: new; format: docs/DXT_TEXTURES.md)
#ifndef XVC_DXT_H
#define XVC_DXT_H
#include <stddef.h>
#include <stdint.h>

enum { XVC_XDXT_MAGIC = 0x54584458, XVC_XDXL_MAGIC = 0x4C584458 };

/* RGBA8 (R first) -> blocks: DXT1 (fmt 1) when every alpha is 255, else DXT5 (fmt 5). Level 0 only, edges clamped.
 * Returns malloc'ed blocks (free it) or NULL; *fmt and *len are set. */
uint8_t* xvc_dxt_encode(const uint8_t* rgba, uint32_t w, uint32_t h, int* fmt, size_t* len);
/* FW: FW-XVC-DXT-IN-XTEX: the same encoder with the format given (1 = DXT1, 5 = DXT5; any other = NULL), for every level of a
 * chain in the format its level 0 chose. xvc_dxt_opaque: 1 when all n pixels have alpha 255 (stops at the first that has not). */
uint8_t* xvc_dxt_encode_as(const uint8_t* rgba, uint32_t w, uint32_t h, int fmt, size_t* len);
int xvc_dxt_opaque(const uint8_t* rgba, size_t n);
/* FW: FW-TEXMIP-DXT: DXT1 keeping 1-bit alpha: as fmt 1, but blocks with a pixel below alpha 128 use the transparent mode */
uint8_t* xvc_dxt_encode_punch(const uint8_t* rgba, uint32_t w, uint32_t h, size_t* len);
/* The file image: 20-byte XDXT header + blocks (mips = 1), or with lz4 non-zero an XDXL image (header, u32 rawSize, one LZ4
 * block) when that is smaller; *is_xdxl tells which. malloc'ed; NULL on failure. */
uint8_t* xvc_dxt_pack(uint32_t w, uint32_t h, int fmt, const uint8_t* blocks, size_t len, int lz4, size_t* out_len, int* is_xdxl);
#endif
