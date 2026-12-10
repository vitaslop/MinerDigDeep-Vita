// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sprite_font.h (copied; includes rewritten to <xna/...>).
// SpriteFont (XNA 3.1 bitmap font): glyph rects on one page texture, per-glyph crop offset, kerning A (left bearing),
// B (width), C (right bearing), font Spacing and LineSpacing. Layout/MeasureString follow the XNA algorithm.
#pragma once
#include <functional>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <xna/backend.h>
#include <xna/texture.h>

namespace xna {

class SpriteFont {
public:
    struct Glyph {
        Rectangle rect;      // on the page
        Rectangle cropping;  // x,y = offset of the glyph inside the line cell
        float A = 0, B = 0, C = 0;
    };
    // Takes ownership of `page` when ownsPage.
    SpriteFont(Texture2D* page, bool ownsPage, float lineSpacing, float spacing, int defaultChar);
    ~SpriteFont();
    SpriteFont(const SpriteFont&) = delete;
    SpriteFont& operator=(const SpriteFont&) = delete;
    // font.json text (pack360 fonts/<name>.json) -> glyph table; false on a parse error.
    static bool ParseJson(const std::string& json, SpriteFont* font, std::string* err);

    void AddGlyph(uint32_t ch, const Glyph& g);
    float LineSpacing() const { return lineSpacing_; }
    float Spacing() const { return spacing_; }
    const Texture2D* Page() const { return page_; }
    int GlyphCount() const { return (int)glyphs_.size(); }
    const Glyph* Find(uint32_t ch) const;  // default char fallback; nullptr if neither exists

    // XNA SpriteFont.MeasureString: width of the widest line (incl. right bearing of its last glyph), height = lines * LineSpacing.
    Vector2 MeasureString(const std::string& utf8) const;
    // Opt-in FNA/libcna rule (default off = old behaviour): empty string -> (0,0); last line height = max(LineSpacing, tallest glyph cropping height); first glyph uses abs(A); width includes negative right bearing.
    static bool& XnaExactMeasure() { static bool on = false; return on; }
    // Calls emit(page rect, text-space top-left of the glyph) for every drawable glyph (spaces with an empty rect are included).
    void Layout(const std::string& utf8, const std::function<void(const Rectangle&, Vector2)>& emit) const;
    // Same algorithm without std::function (no heap allocation per call): emit is any callable (rect, Vector2). Defined below.
    template <class F> void LayoutT(const std::string& utf8, F&& emit) const;

    void SetLineSpacing(float v) { lineSpacing_ = v; }
    void SetSpacing(float v) { spacing_ = v; }
    void SetDefaultChar(int c) { defaultChar_ = c; }

private:
    friend class ContentManager;
    Texture2D* page_ = nullptr;
    bool ownsPage_ = false;
    float lineSpacing_ = 0, spacing_ = 0;
    int defaultChar_ = -1;
    std::map<uint32_t, Glyph> glyphs_;
    const Glyph* ascii_[128] = {};  // direct pointers into glyphs_ (map nodes are stable) for code points < 128
};

// UTF-8 decode of one code point at s[i]; advances i. Invalid bytes yield U+FFFD.
uint32_t Utf8Next(const std::string& s, size_t* i);

template <class F> void SpriteFont::LayoutT(const std::string& s, F&& emit) const {
    Vector2 off(0, 0);
    bool first = true;
    for (size_t i = 0; i < s.size();) {
        uint32_t ch = Utf8Next(s, &i);
        if (ch == '\r') continue;
        if (ch == '\n') { off.X = 0; off.Y += lineSpacing_; first = true; continue; }
        const Glyph* g = Find(ch);
        if (!g) continue;
        if (first) { off.X = std::max(g->A, 0.0f); first = false; }
        else off.X += spacing_ + g->A;
        if (g->rect.Width > 0 && g->rect.Height > 0)
            emit(g->rect, Vector2(off.X + (float)g->cropping.X, off.Y + (float)g->cropping.Y));
        off.X += g->B + g->C;
    }
}

}  // namespace xna
