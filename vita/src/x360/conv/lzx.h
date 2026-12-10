// LZX decoder for XNA-compressed XNBs: port of vita/tools/convert360/lzx.py (64 KB window, bit stream restarts per chunk).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

// XNA chunked LZX stream data[pos:end] -> out (exactly out_size bytes). False + err on corrupt input.
bool LzxDecompressXnb(const uint8_t* data, size_t data_size, size_t pos, size_t end, size_t out_size,
                      std::vector<uint8_t>* out, std::string* err);

}  // namespace x360conv
