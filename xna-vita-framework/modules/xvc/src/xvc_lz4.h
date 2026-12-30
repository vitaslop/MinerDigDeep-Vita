// FW: xvc LZ4 block codec (origin: new, own code; format = lz4 block, same rules as tools/dxt_lz4.js)
#ifndef XVC_LZ4_H
#define XVC_LZ4_H
#include <stddef.h>
#include <stdint.h>
/* Worst case size of the compressed block for n input bytes. */
size_t xvc_lz4_bound(size_t n);
/* One LZ4 block into dst (cap bytes). Returns the size, 0 if it does not fit or memory ran out. */
size_t xvc_lz4_compress(const uint8_t* src, size_t n, uint8_t* dst, size_t cap);
/* Returns the decoded size (must be exactly out_n for a valid block), 0 on a malformed block. */
size_t xvc_lz4_decompress(const uint8_t* src, size_t n, uint8_t* dst, size_t out_n);
#endif
