// RGBA8 PNG writer equal to decode.py write_png (filter 0 on every row, one IDAT, zlib level 9 = byte-identical with the
// same zlib). A lower level decodes to the same pixels and is faster on the Vita.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

bool EncodePng(uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, int level, std::vector<uint8_t>* png);
bool WritePng(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, int level, std::string* err);

}  // namespace x360conv
