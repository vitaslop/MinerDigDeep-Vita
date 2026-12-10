// Byte cursor, generic value tree and type-tree reader for the on-Vita PC converter (card L2j4).
// Port of unity_raw.py R / read_tree. No exceptions (the Vita build uses -fno-exceptions): a failed read sets ok=false.
#ifndef PC_CONV_PC_READ_H
#define PC_CONV_PC_READ_H

#include <stdint.h>
#include <string.h>
#include <string>
#include <utility>
#include <vector>
#include "unity_fs.h"

namespace pcconv {

// FW: bounds-checked little/big endian cursor over an object buffer
struct Rd {
    const uint8_t* d;
    size_t n, p;
    bool be, ok;
    Rd() : d(NULL), n(0), p(0), be(false), ok(true) {}
    Rd(const uint8_t* d_, size_t n_, bool be_) : d(d_), n(n_), p(0), be(be_), ok(true) {}
    bool need(size_t k) {
        if (!ok || k > n || p > n - k) { ok = false; return false; }
        return true;
    }
    uint8_t u8() { return need(1) ? d[p++] : 0; }
    bool b() { return u8() != 0; }
    uint16_t u16() {
        if (!need(2)) return 0;
        uint16_t v = be ? (uint16_t)(d[p] << 8 | d[p + 1]) : (uint16_t)(d[p + 1] << 8 | d[p]);
        p += 2;
        return v;
    }
    int16_t i16() { return (int16_t)u16(); }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = be ? ((uint32_t)d[p] << 24 | (uint32_t)d[p + 1] << 16 | (uint32_t)d[p + 2] << 8 | d[p + 3])
                        : ((uint32_t)d[p + 3] << 24 | (uint32_t)d[p + 2] << 16 | (uint32_t)d[p + 1] << 8 | d[p]);
        p += 4;
        return v;
    }
    int32_t i32() { return (int32_t)u32(); }
    uint64_t u64() {
        uint64_t a = u32(), b2 = u32();
        return be ? (a << 32 | b2) : (b2 << 32 | a);
    }
    int64_t i64() { return (int64_t)u64(); }
    float f32() {
        uint32_t v = u32();
        float f;
        memcpy(&f, &v, 4);
        return f;
    }
    void skip(size_t k) { if (need(k)) p += k; }
    void align(size_t a = 4) {
        if (!ok) return;
        size_t q = (p + a - 1) / a * a;
        if (q > n) { ok = false; return; }
        p = q;
    }
    // int32 length + bytes + align4
    std::string str() {
        int32_t len = i32();
        if (len < 0 || !need((size_t)len)) { ok = false; return std::string(); }
        std::string s((const char*)d + p, (size_t)len);
        p += (size_t)len;
        align();
        return s;
    }
    // byte array (int32 length + bytes + align4) as a view into the buffer
    const uint8_t* span(size_t* len) {
        int32_t k = i32();
        *len = 0;
        if (k < 0 || !need((size_t)k)) { ok = false; return NULL; }
        const uint8_t* q = d + p;
        p += (size_t)k;
        *len = (size_t)k;
        align();
        return q;
    }
    unityfs::PPtr pptr() {
        unityfs::PPtr x;
        x.file_id = i32();
        x.path_id = i64();
        return x;
    }
    // element count of an array whose elements take at least min_elem bytes each
    int32_t count(size_t min_elem = 1) {
        int32_t c = i32();
        if (c < 0 || (min_elem && (size_t)c > (n - (p > n ? n : p)) / min_elem)) { ok = false; return 0; }
        return c;
    }
};

// Generic parsed value (type-tree objects, fixed-layout ParticleSystem data).
struct Val {
    enum Kind { NONE, INT, FLT, STR, BYTES, LIST, DICT, PPTR };
    Kind k;
    int64_t i;      // INT, PPTR path id
    int32_t file;   // PPTR file id
    double f;       // FLT
    std::string s;  // STR, BYTES
    std::vector<Val> l;
    std::vector<std::pair<std::string, Val> > kv;
    Val() : k(NONE), i(0), file(0), f(0) {}
    const Val& at(const char* key) const;
    bool has(const char* key) const;
    double num() const { return k == FLT ? f : (double)i; }
    int64_t integer() const { return k == FLT ? (int64_t)f : i; }
    size_t size() const { return l.size(); }
    const Val& operator[](size_t n) const { return l[n]; }
};

// Type-tree object -> Val (arrays -> LIST, strings -> STR, byte arrays -> BYTES). false + err on a bad tree/short data.
bool ReadTree(const unityfs::SerializedFile& sf, const unityfs::Object& o, Val* out, std::string* err);

// Python float -> float32 -> shortest decimal that round-trips (what AssetRipper's YAML holds), as a double.
double F32s(double x);

}  // namespace pcconv

#endif
