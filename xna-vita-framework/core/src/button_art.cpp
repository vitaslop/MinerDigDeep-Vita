// FW: button art (origin: TMF B89, route A xna_sprite.cpp). Same words and glyph shapes as route A.
#include <xna/button_art.h>
#include <xna/texture.h>
#include <cmath>
#include <cstring>

namespace xna {

static ButtonStyle g_style = ButtonStyle::Vita;
void SetButtonStyle(ButtonStyle s) { g_style = s; }
ButtonStyle GetButtonStyle() { return g_style; }

void VitaButtonPixels(FaceButton b, int w, int h, std::vector<uint8_t>& out) {
    out.assign(w > 0 && h > 0 ? (size_t)w * (size_t)h * 4 : 0, 0);
    static const float col[4][3] = {{0.45f, 0.62f, 1.0f}, {1.0f, 0.38f, 0.38f}, {1.0f, 0.55f, 0.85f}, {0.35f, 0.9f, 0.55f}};
    const int which = (int)b, SS = 3;
    if (which < 0 || which > 3) return;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float disc = 0, sym = 0;
        for (int sy = 0; sy < SS; sy++) for (int sx = 0; sx < SS; sx++) {
            const float u = (((float)x + ((float)sx + 0.5f) / SS) / (float)w) * 2 - 1;
            const float v = (((float)y + ((float)sy + 0.5f) / SS) / (float)h) * 2 - 1;
            const float r = std::sqrt(u * u + v * v), t = 0.13f;
            if (r <= 0.96f) disc += 1;
            bool on;
            if (which == 0) on = (std::fabs(u - v) < t * 1.41f || std::fabs(u + v) < t * 1.41f) && std::fabs(u) < 0.5f && std::fabs(v) < 0.5f;
            else if (which == 1) on = std::fabs(r - 0.5f) < t * 0.85f;
            else if (which == 2) { const float m = std::fmax(std::fabs(u), std::fabs(v)); on = m < 0.48f && m > 0.48f - t * 1.5f; }
            else {  // triangle outline: apex (0,-0.55), base y 0.42
                const float a = (v + 0.55f) / 0.97f;
                const bool inside = v > -0.55f && v < 0.42f && std::fabs(u) < a * 0.55f;
                const bool inner = v > -0.55f + t * 1.9f && v < 0.42f - t * 1.3f && std::fabs(u) < (a - t * 1.9f / 0.97f) * 0.55f - 0.02f;
                on = inside && !inner;
            }
            if (on && r <= 0.96f) sym += 1;
        }
        const float a = disc / (SS * SS), m = sym / (SS * SS);
        uint8_t* o = &out[((size_t)y * (size_t)w + (size_t)x) * 4];
        const float base[3] = {0.12f, 0.12f, 0.14f};
        for (int c = 0; c < 3; c++) o[c] = (uint8_t)((base[c] * (1 - m) + col[which][c] * m) * 255 + 0.5f);   // straight alpha: SpriteBatch multiplies it in
        o[3] = (uint8_t)(a * 255 + 0.5f);
    }
}

bool ApplyButtonStyle(Texture2D& t, FaceButton b) {
    if (g_style != ButtonStyle::Vita || t.Width() < 8 || t.Height() < 8) return false;
    std::vector<uint8_t> px;
    VitaButtonPixels(b, t.Width(), t.Height(), px);
    t.SetData(px.data());
    return true;
}

static bool word_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

std::string ButtonText(const std::string& s) {
    if (g_style != ButtonStyle::Vita) return s;
    static const char* const kWords[][2] = {{"Left Trigger", "L button"}, {"Right Trigger", "R button"}, {"left trigger", "L button"},
        {"right trigger", "R button"}, {"triggers", "L/R buttons"}, {"Triggers", "L/R buttons"}};
    static const char* const kPre[] = {"Press ", "press ", "pressing ", "Pressing ", "tap ", "Tap ", "Hold ", "hold "};
    auto match = [&](size_t i, const char* w) -> size_t { const size_t k = std::strlen(w); return s.compare(i, k, w) == 0 ? k : 0; };
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t k = 0;
        for (const auto& w : kWords) if ((k = match(i, w[0])) != 0) { out += w[1]; break; }
        if (!k) for (const char* p : kPre) {
            const size_t m = match(i, p);
            if (!m || i + m >= s.size() || (i + m + 1 < s.size() && word_char(s[i + m + 1]))) continue;
            const char c = s[i + m];
            const char* name = c == 'A' ? "Cross" : c == 'B' ? "Circle" : c == 'X' ? "Square" : c == 'Y' ? "Triangle" : nullptr;
            if (!name) continue;
            out += p; out += name; k = m + 1;
            break;
        }
        if (k) i += k; else out += s[i++];
    }
    return out;
}

}  // namespace xna
