// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sprite_font.cpp (copied; includes rewritten to <xna/...>).
#include <xna/sprite_font.h>
#include <algorithm>
#include <cmath>
#include <xna/json_mini.h>

namespace xna {

uint32_t Utf8Next(const std::string& s, size_t* i) {
    unsigned char c = (unsigned char)s[*i];
    (*i)++;
    int extra = 0;
    uint32_t cp = c;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0) { extra = 1; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; cp = c & 0x07; }
    else return 0xFFFD;
    for (int k = 0; k < extra; k++) {
        if (*i >= s.size() || ((unsigned char)s[*i] & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | ((unsigned char)s[*i] & 0x3F);
        (*i)++;
    }
    return cp;
}

SpriteFont::SpriteFont(Texture2D* page, bool ownsPage, float lineSpacing, float spacing, int defaultChar)
    : page_(page), ownsPage_(ownsPage), lineSpacing_(lineSpacing), spacing_(spacing), defaultChar_(defaultChar) {}

SpriteFont::~SpriteFont() {
    if (ownsPage_) delete page_;
}

void SpriteFont::AddGlyph(uint32_t ch, const Glyph& g) {
    glyphs_[ch] = g;
    if (ch < 128) ascii_[ch] = &glyphs_[ch];
}

const SpriteFont::Glyph* SpriteFont::Find(uint32_t ch) const {
    if (ch < 128 && ascii_[ch]) return ascii_[ch];
    std::map<uint32_t, Glyph>::const_iterator it = glyphs_.find(ch);
    if (it != glyphs_.end()) return &it->second;
    if (defaultChar_ >= 0) {
        it = glyphs_.find((uint32_t)defaultChar_);
        if (it != glyphs_.end()) return &it->second;
    }
    return nullptr;
}

bool SpriteFont::ParseJson(const std::string& text, SpriteFont* font, std::string* err) {
    json::Value root;
    if (!json::Parse(text, &root) || root.t != json::Value::Obj) { if (err) *err = "font json: parse error"; return false; }
    const json::Value* gl = root.get("glyphs");
    if (!gl || gl->t != json::Value::Arr) { if (err) *err = "font json: no glyphs"; return false; }
    if (const json::Value* v = root.get("line_spacing")) font->lineSpacing_ = (float)v->num();
    if (const json::Value* v = root.get("spacing")) font->spacing_ = (float)v->num();
    font->defaultChar_ = -1;
    if (const json::Value* v = root.get("default_char")) {
        if (v->t == json::Value::Str && !v->s.empty()) { size_t i = 0; font->defaultChar_ = (int)Utf8Next(v->s, &i); }
    }
    for (size_t k = 0; k < gl->a.size(); k++) {
        const json::Value& g = gl->a[k];
        const json::Value* ch = g.get("char");
        const json::Value* rc = g.get("rect");
        const json::Value* cr = g.get("crop");
        const json::Value* kn = g.get("kern");
        if (!ch || ch->t != json::Value::Str || ch->s.empty() || !rc || rc->a.size() < 4 || !cr || cr->a.size() < 4 || !kn || kn->a.size() < 3) {
            if (err) *err = "font json: bad glyph entry";
            return false;
        }
        Glyph out;
        out.rect = Rectangle((int)rc->a[0].num(), (int)rc->a[1].num(), (int)rc->a[2].num(), (int)rc->a[3].num());
        out.cropping = Rectangle((int)cr->a[0].num(), (int)cr->a[1].num(), (int)cr->a[2].num(), (int)cr->a[3].num());
        out.A = (float)kn->a[0].num(); out.B = (float)kn->a[1].num(); out.C = (float)kn->a[2].num();
        size_t i = 0;
        font->AddGlyph(Utf8Next(ch->s, &i), out);
    }
    return true;
}

Vector2 SpriteFont::MeasureString(const std::string& s) const {
    if (strict_xna) {  // FW: XNA 4.0 rule, checked against the binary (tests/oracle); wins over XnaExactMeasure
        if (s.empty()) return Vector2(0, 0);
        float x = 0, h = lineSpacing_, bearing = 0, width = 0;
        int lines = 0;
        bool first = true;
        for (size_t i = 0; i < s.size();) {
            uint32_t ch = Utf8Next(s, &i);
            if (ch == '\r') continue;
            if (ch == '\n') { width = std::max(x + std::max(bearing, 0.0f), width); x = 0; bearing = 0; h = lineSpacing_; first = true; lines++; continue; }
            const Glyph* g = Find(ch);
            if (!g) continue;
            if (first) x += std::max(g->A, 0.0f) + g->B; else x += spacing_ + bearing + g->A + g->B;
            bearing = g->C;
            h = std::max(h, (float)g->cropping.Height);
            first = false;
        }
        return Vector2(std::max(x + std::max(bearing, 0.0f), width), h + (float)lines * lineSpacing_);
    }
    if (XnaExactMeasure()) {  // FW: FNA SpriteFont.MeasureString rule (opt-in)
        if (s.empty()) return Vector2(0, 0);
        Vector2 r(0, 0);
        float cur = 0, lastH = lineSpacing_;
        bool first = true;
        for (size_t i = 0; i < s.size();) {
            uint32_t ch = Utf8Next(s, &i);
            if (ch == '\r') continue;
            if (ch == '\n') { r.X = std::max(r.X, cur); r.Y += lineSpacing_; cur = 0; lastH = lineSpacing_; first = true; continue; }
            const Glyph* g = Find(ch);
            if (!g) continue;
            if (first) { cur += std::fabs(g->A); first = false; } else cur += spacing_ + g->A;
            cur += g->B + g->C;
            if ((float)g->cropping.Height > lastH) lastH = (float)g->cropping.Height;
        }
        r.X = std::max(r.X, cur);
        r.Y += lastH;
        return r;
    }
    Vector2 size(0, lineSpacing_);
    float x = 0;
    bool first = true;
    for (size_t i = 0; i < s.size();) {
        uint32_t ch = Utf8Next(s, &i);
        if (ch == '\r') continue;
        if (ch == '\n') { x = 0; size.Y += lineSpacing_; first = true; continue; }
        const Glyph* g = Find(ch);
        if (!g) continue;
        if (first) { x = std::max(g->A, 0.0f); first = false; }
        else x += spacing_ + g->A;
        x += g->B;
        float proposed = x + std::max(g->C, 0.0f);
        if (proposed > size.X) size.X = proposed;
        x += g->C;
    }
    return size;
}

void SpriteFont::Layout(const std::string& s, const std::function<void(const Rectangle&, Vector2)>& emit) const { LayoutT(s, emit); }

}  // namespace xna
