// Little-endian byte reader/writer matching .NET BinaryReader/BinaryWriter for the types the saves use.
#pragma once
#include <stdint.h>
#include <string.h>
#include <vector>

namespace mdd {

struct ByteWriter {
    std::vector<uint8_t> buf;
    void u8(uint8_t v) { buf.push_back(v); }
    void boolean(bool v) { buf.push_back(v ? 1 : 0); }
    void u32(uint32_t v) { for (int i = 0; i < 4; i++) buf.push_back((uint8_t)(v >> (8 * i))); }
    void i32(int32_t v) { u32((uint32_t)v); }
    void u64(uint64_t v) { for (int i = 0; i < 8; i++) buf.push_back((uint8_t)(v >> (8 * i))); }
    void i64(int64_t v) { u64((uint64_t)v); }
    void f32(float v) { uint32_t u; memcpy(&u, &v, 4); u32(u); }
    void f64(double v) { uint64_t u; memcpy(&u, &v, 8); u64(u); }
    void bytes(const uint8_t* p, size_t n) { buf.insert(buf.end(), p, p + n); }
};

// Reads past the end set `eof` (C# EndOfStreamException) and return 0.
struct ByteReader {
    const uint8_t* p;
    size_t n, pos;
    bool eof;
    ByteReader(const uint8_t* data, size_t size) : p(data), n(size), pos(0), eof(false) {}
    bool need(size_t k) {
        if (eof || n - pos < k) { eof = true; return false; }
        return true;
    }
    uint8_t u8() { if (!need(1)) return 0; return p[pos++]; }
    bool boolean() { return u8() != 0; } // BinaryReader.ReadBoolean
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = (uint32_t)p[pos] | (uint32_t)p[pos + 1] << 8 | (uint32_t)p[pos + 2] << 16 | (uint32_t)p[pos + 3] << 24;
        pos += 4;
        return v;
    }
    int32_t i32() { return (int32_t)u32(); }
    uint64_t u64() {
        if (!need(8)) return 0;
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= (uint64_t)p[pos + i] << (8 * i);
        pos += 8;
        return v;
    }
    int64_t i64() { return (int64_t)u64(); }
    float f32() { uint32_t u = u32(); float v; memcpy(&v, &u, 4); return v; }
    double f64() { uint64_t u = u64(); double v; memcpy(&v, &u, 8); return v; }
    // BinaryReader.ReadBytes(count): returns fewer bytes at the end of the stream, no exception.
    void bytes_upto(size_t count, std::vector<uint8_t>& out) {
        size_t k = n - pos < count ? n - pos : count;
        out.assign(p + pos, p + pos + k);
        pos += k;
    }
};

} // namespace mdd
