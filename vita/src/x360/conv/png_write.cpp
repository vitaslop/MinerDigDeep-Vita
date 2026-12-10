#include "png_write.h"

#include <cstdio>
#include <zlib.h>

namespace x360conv {

static void put32(std::vector<uint8_t>* o, uint32_t v) {
    o->push_back((uint8_t)(v >> 24)); o->push_back((uint8_t)(v >> 16)); o->push_back((uint8_t)(v >> 8)); o->push_back((uint8_t)v);
}

static void chunk(std::vector<uint8_t>* o, const char* type, const uint8_t* d, size_t n) {
    put32(o, (uint32_t)n);
    size_t at = o->size();
    o->insert(o->end(), type, type + 4);
    if (n) o->insert(o->end(), d, d + n);
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, &(*o)[at], (uInt)(n + 4));
    put32(o, (uint32_t)crc);
}

bool EncodePng(uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, int level, std::vector<uint8_t>* png) {
    const size_t stride = (size_t)w * 4;
    std::vector<uint8_t> raw;
    raw.reserve((stride + 1) * h);
    for (uint32_t y = 0; y < h; y++) {
        raw.push_back(0);
        size_t a = (size_t)y * stride, b = a + stride;  // python slice semantics: clamp to the data
        if (a > rgba.size()) a = rgba.size();
        if (b > rgba.size()) b = rgba.size();
        raw.insert(raw.end(), rgba.begin() + a, rgba.begin() + b);
    }
    uLongf zn = compressBound((uLong)raw.size());
    std::vector<uint8_t> z(zn);
    // python zlib.compress(data, 9) = deflateInit2(level, DEFLATED, 15, 8, default strategy) = compress2.
    if (compress2(&z[0], &zn, raw.empty() ? (const Bytef*)"" : &raw[0], (uLong)raw.size(), level) != Z_OK) return false;
    png->clear();
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    png->insert(png->end(), sig, sig + 8);
    uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                        (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 6, 0, 0, 0};
    chunk(png, "IHDR", ihdr, 13);
    chunk(png, "IDAT", &z[0], zn);
    chunk(png, "IEND", nullptr, 0);
    return true;
}

bool WritePng(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, int level, std::string* err) {
    std::vector<uint8_t> png;
    if (!EncodePng(w, h, rgba, level, &png)) { if (err) *err = "png: deflate failed"; return false; }
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { if (err) *err = "cannot write " + path; return false; }
    bool ok = fwrite(&png[0], 1, png.size(), f) == png.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok && err) *err = "write failed: " + path;
    return ok;
}

}  // namespace x360conv
