// Unity Texture2D pixel decoders for the on-Vita PC converter (card L2j step 2).
// Port of vita/tools/convert/tex_decode.py (RGBA32, ARGB32, RGB24, Alpha8, DXT1, DXT5, BC7). Decodes one texture
// into a caller buffer (w*h*4 bytes, RGBA8, TOP-DOWN rows, storage already flipped); no heap use.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace texdec {

enum { FMT_ALPHA8 = 1, FMT_RGB24 = 3, FMT_RGBA32 = 4, FMT_ARGB32 = 5, FMT_DXT1 = 10, FMT_DXT5 = 12, FMT_BC7 = 25 };

// FW: texture decode (mixed with game logic: none)
// `data`/`len` = mip 0 bytes. `out` must hold w*h*4 bytes. Returns false (+ *err) on unsupported format, too-short
// data, or a BC7 mode-2 block (its 3-subset partitions 16..63 are not tabled, same as the Python).
// Sizes are size_t: fine for the 32-bit Vita up to 16384x16384.
bool Decode(int fmt, int w, int h, const uint8_t* data, size_t len, uint8_t* out, const char** err);

}  // namespace texdec
