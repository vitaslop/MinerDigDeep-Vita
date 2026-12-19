// FW: content (private). Shared by content.cpp and content_preload.cpp. content.cpp must not use std::thread: games with
// their own CMake that never call PreloadTexture then link without pthread (MDD, 12-11).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xna {
class Backend;
namespace detail {

// What can be done to a texture off the main thread: the file reads and the decoding. No GPU calls.
struct Prepared {
    std::vector<uint8_t> blocks;  // DXT data, empty if there is none or it is bad
    int dw = 0, dh = 0, fmt = 0, mips = 0;
    std::vector<uint8_t> px;      // decoded image file, empty if not decoded
    int w = 0, h = 0;
    bool opaque = false;          // all alpha 255 (scanned on the worker)
};
void ReadDxt(const std::string& path, Prepared* p);
void DecodeFile(Backend* be, const std::string& path, Prepared* p);

struct TexturePreloader {
    virtual ~TexturePreloader() {}
    virtual bool ready(const std::string& key) = 0;
    // Hands the prepared data over. false = never asked for, or not started yet (the caller then loads it itself).
    virtual bool take(const std::string& key, Prepared* out) = 0;
    virtual size_t pendingBytes() = 0;  // decoded bytes waiting for take()
};

}  // namespace detail
}  // namespace xna
