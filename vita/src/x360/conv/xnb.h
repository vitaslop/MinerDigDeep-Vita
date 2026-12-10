// XNB (XNA 3.1, Xbox 360) container + Texture2D / SpriteFont / SoundEffect readers: port of convert360/xnb.py.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

struct XnbTexture {
    int32_t format = 0;          // XNA 3.1 SurfaceFormat value
    uint32_t w = 0, h = 0;
    std::vector<std::vector<uint8_t> > levels;
};
const char* SurfaceFormatName(int32_t fmt);  // "Color", "Dxt3", ...; nullptr if unknown (python prints the number)

struct XnbRect { int32_t x, y, w, h; };
struct XnbFont {
    XnbTexture texture;
    std::vector<XnbRect> glyphs, cropping;
    std::vector<std::string> chars;     // each one UTF-8 encoded character
    int32_t line_spacing = 0;
    float spacing = 0;
    std::vector<float> kerning;          // 3 per glyph (A, B, C)
    bool has_default = false;
    std::string default_char;
};

struct XnbSound {
    std::vector<uint8_t> format, data;   // format = big-endian WAVEFORMATEX (+XMA2 extension) as stored
    int32_t loop_start = 0, loop_length = 0, duration_ms = 0;
};

class Xnb {
public:
    bool Parse(const uint8_t* raw, size_t n, std::string* err);
    // Primary object type reader short name ("Texture2DReader", ...); "" for a null object.
    std::string ReadTypeId();
    bool ReadTexture2D(XnbTexture* t);
    bool ReadSpriteFont(XnbFont* f);
    bool ReadSoundEffect(XnbSound* s);
    const std::vector<uint8_t>& Body() const { return body_; }
    size_t Pos() const { return p_; }
    bool Ok() const { return ok_; }

private:
    bool need(size_t n) { if (p_ + n > body_.size()) ok_ = false; return ok_; }
    uint8_t u8() { return need(1) ? body_[p_++] : 0; }
    uint32_t u32();
    int32_t i32() { return (int32_t)u32(); }
    float f32();
    uint32_t v7();
    std::string str(size_t n);
    std::string readChar();
    template <class F> bool readList(F elem);

    std::vector<uint8_t> body_;
    std::vector<std::string> readers_;
    size_t p_ = 0;
    bool ok_ = true;
};

}  // namespace x360conv
