// Xbox 360 XNB surfaces -> RGBA8 (port of decode.py texture_rgba / dxt_rgba): Color is stored A,R,G,B; DXT blocks are
// big-endian 16-bit words. Level 0 only (the pack drops mips).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "xnb.h"

namespace x360conv {

bool DxtToRgba(const uint8_t* d, size_t n, uint32_t w, uint32_t h, int32_t format, std::vector<uint8_t>* out);
bool TextureToRgba(const XnbTexture& t, std::vector<uint8_t>* out, std::string* err);

}  // namespace x360conv
