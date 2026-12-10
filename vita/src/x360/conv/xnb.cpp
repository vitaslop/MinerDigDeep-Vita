#include "xnb.h"

#include <cstring>

#include "lzx.h"

namespace x360conv {

const char* SurfaceFormatName(int32_t fmt) {
    switch (fmt) {
        case 1: return "Color"; case 2: return "Bgr32"; case 4: return "Rgba32"; case 9: return "Bgr565";
        case 10: return "Bgra5551"; case 12: return "Bgra4444"; case 15: return "Alpha8"; case 28: return "Dxt1";
        case 29: return "Dxt2"; case 30: return "Dxt3"; case 31: return "Dxt4"; case 32: return "Dxt5";
        default: return nullptr;
    }
}

static uint32_t rd32le(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

bool Xnb::Parse(const uint8_t* raw, size_t n, std::string* err) {
    ok_ = true;
    p_ = 0;
    readers_.clear();
    if (n < 10 || memcmp(raw, "XNB", 3) != 0) { if (err) *err = "not an XNB"; return false; }
    uint8_t flags = raw[5];
    size_t size = rd32le(raw + 6);
    if (flags & 0x80) {
        if (n < 14) { if (err) *err = "xnb: truncated"; return false; }
        size_t usize = rd32le(raw + 10);
        if (!LzxDecompressXnb(raw, n, 14, size, usize, &body_, err)) return false;
    } else {
        if (size > n) size = n;
        body_.assign(raw + 10, raw + (size > 10 ? size : 10));
    }
    uint32_t count = v7();
    for (uint32_t i = 0; i < count && ok_; i++) {
        readers_.push_back(str(v7()));
        i32();
    }
    v7();  // shared resource count
    if (!ok_) { if (err) *err = "xnb: truncated header"; return false; }
    return true;
}

uint32_t Xnb::u32() {
    if (!need(4)) return 0;
    uint32_t v = rd32le(&body_[p_]);
    p_ += 4;
    return v;
}

float Xnb::f32() {
    uint32_t u = u32();
    float f;
    memcpy(&f, &u, 4);
    return f;
}

uint32_t Xnb::v7() {
    uint32_t r = 0;
    for (int s = 0; s < 35 && ok_; s += 7) {
        uint8_t b = u8();
        r |= (uint32_t)(b & 0x7F) << s;
        if (!(b & 0x80)) return r;
    }
    ok_ = false;
    return 0;
}

std::string Xnb::str(size_t n) {
    if (!need(n)) return std::string();
    std::string s((const char*)&body_[p_], n);
    p_ += n;
    return s;
}

std::string Xnb::readChar() {  // .NET BinaryReader.ReadChar: one UTF-8 character
    if (!need(1)) return std::string();
    uint8_t b = body_[p_];
    size_t n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
    return str(n);
}

std::string Xnb::ReadTypeId() {
    uint32_t tid = v7();
    if (tid == 0 || tid > readers_.size()) return std::string();
    const std::string& name = readers_[tid - 1];
    std::string first = name.substr(0, name.find(','));
    size_t dot = first.rfind('.');
    return dot == std::string::npos ? first : first.substr(dot + 1);
}

bool Xnb::ReadTexture2D(XnbTexture* t) {
    t->format = i32();
    t->w = u32();
    t->h = u32();
    uint32_t mips = u32();
    t->levels.clear();
    for (uint32_t i = 0; i < mips && ok_; i++) {
        uint32_t n = u32();
        if (!need(n)) break;
        t->levels.push_back(std::vector<uint8_t>(body_.begin() + p_, body_.begin() + p_ + n));
        p_ += n;
    }
    return ok_ && !t->levels.empty();
}

template <class F> bool Xnb::readList(F elem) {
    if (ReadTypeId().empty()) return false;
    uint32_t n = u32();
    for (uint32_t i = 0; i < n && ok_; i++) elem();
    return ok_;
}

bool Xnb::ReadSpriteFont(XnbFont* f) {
    if (ReadTypeId() != "Texture2DReader") { ok_ = false; return false; }
    if (!ReadTexture2D(&f->texture)) return false;
    auto rect = [this]() { XnbRect r; r.x = i32(); r.y = i32(); r.w = i32(); r.h = i32(); return r; };
    if (!readList([&]() { f->glyphs.push_back(rect()); })) return false;
    if (!readList([&]() { f->cropping.push_back(rect()); })) return false;
    if (!readList([&]() { f->chars.push_back(readChar()); })) return false;
    f->line_spacing = i32();
    f->spacing = f32();
    if (!readList([&]() { float a = f32(), b = f32(), c = f32(); f->kerning.push_back(a); f->kerning.push_back(b); f->kerning.push_back(c); }))
        return false;
    f->has_default = false;
    if (!ReadTypeId().empty()) {
        if (u8()) { f->has_default = true; f->default_char = readChar(); }
    }
    return ok_;
}

bool Xnb::ReadSoundEffect(XnbSound* s) {
    uint32_t n = u32();
    if (!need(n)) return false;
    s->format.assign(body_.begin() + p_, body_.begin() + p_ + n);
    p_ += n;
    n = u32();
    if (!need(n)) return false;
    s->data.assign(body_.begin() + p_, body_.begin() + p_ + n);
    p_ += n;
    s->loop_start = i32();
    s->loop_length = i32();
    s->duration_ms = i32();
    return ok_;
}

}  // namespace x360conv
