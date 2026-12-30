// FW: core (FW-LIT-SPRITE-SHADER), see lit_sprite.h.
#include <xna/lit_sprite.h>
#include <algorithm>
#include <cmath>

namespace xna {

static float Chan(uint32_t c, int shift) { return (float)((c >> shift) & 255u) * (1.0f / 255.0f); }
static uint32_t Byte(float v) { return (uint32_t)(std::min(std::max(v, 0.0f), 1.0f) * 255.0f + 0.5f); }
static float Mix(float a, float b, float t) { return a + (b - a) * t; }
static float Edge(const Vertex& a, const Vertex& b) { const float dx = b.x - a.x, dy = b.y - a.y; return std::sqrt(dx * dx + dy * dy); }
static int Cells(float edge, float cell) {
    const float n = std::ceil(edge / std::max(cell, 1.0f));
    return n >= 96.0f ? 96 : n > 1.0f ? (int)n : 1;   // NaN = 1
}

static uint32_t LightAt(const SpriteLightSet& s, float x, float y, const float tint[4]) {
    float c[3] = {s.ambient[0] * tint[0], s.ambient[1] * tint[1], s.ambient[2] * tint[2]};
    for (int i = 0; i < s.count; i++) {
        const SpriteLight& l = s.lights[i];
        const float dx = l.x - x, dy = l.y - y, dist = std::sqrt(std::max(dx * dx + dy * dy + l.z * l.z, 1e-4f));
        float w = std::min(std::max(l.z / dist, 0.0f), 1.0f);
        if (l.falloff > 0.0f) {
            const float t = 1.0f - dist * l.invRange;
            if (t <= 0.0f) continue;
            w *= l.falloff == 1.0f ? std::min(t, 1.0f) : std::pow(std::min(t, 1.0f), l.falloff);
        }
        c[0] += l.r * w; c[1] += l.g * w; c[2] += l.b * w;
    }
    return Byte(c[0] * 0.5f) | Byte(c[1] * 0.5f) << 8 | Byte(c[2] * 0.5f) << 16 | Byte(tint[3]) << 24;
}

void LightQuads(const SpriteLightSet& s, const Vertex* q, int quadCount, std::vector<Vertex>* out) {
    std::vector<Vertex> rows[2];   // the grid rows above and below the current cell row
    for (int k = 0; k < quadCount; k++, q += 4) {
        const float x0 = std::min(std::min(q[0].x, q[1].x), std::min(q[2].x, q[3].x)), x1 = std::max(std::max(q[0].x, q[1].x), std::max(q[2].x, q[3].x));
        const float y0 = std::min(std::min(q[0].y, q[1].y), std::min(q[2].y, q[3].y)), y1 = std::max(std::max(q[0].y, q[1].y), std::max(q[2].y, q[3].y));
        if (x1 <= 0 || y1 <= 0 || x0 >= s.width || y0 >= s.height) continue;
        const int nx = Cells(std::max(Edge(q[0], q[1]), Edge(q[3], q[2])), s.cell), ny = Cells(std::max(Edge(q[0], q[3]), Edge(q[1], q[2])), s.cell);
        float tint[4][4];
        for (int v = 0; v < 4; v++) for (int c = 0; c < 4; c++) tint[v][c] = Chan(q[v].rgba, c * 8);
        auto row = [&](int j, std::vector<Vertex>& r) {
            r.resize((size_t)nx + 1);
            const float t = (float)j / (float)ny;
            for (int i = 0; i <= nx; i++) {
                const float u = (float)i / (float)nx;
                auto at = [&](float a, float b, float c, float d) { return Mix(Mix(a, b, u), Mix(d, c, u), t); };
                Vertex& o = r[(size_t)i];
                o.x = at(q[0].x, q[1].x, q[2].x, q[3].x); o.y = at(q[0].y, q[1].y, q[2].y, q[3].y);
                o.u = at(q[0].u, q[1].u, q[2].u, q[3].u); o.v = at(q[0].v, q[1].v, q[2].v, q[3].v);
                float c[4];
                for (int n = 0; n < 4; n++) c[n] = at(tint[0][n], tint[1][n], tint[2][n], tint[3][n]);
                o.rgba = LightAt(s, o.x, o.y, c);
            }
        };
        row(0, rows[0]);
        for (int j = 0; j < ny; j++) {
            row(j + 1, rows[1]);
            for (int i = 0; i < nx; i++) {
                const Vertex c[4] = {rows[0][(size_t)i], rows[0][(size_t)i + 1], rows[1][(size_t)i + 1], rows[1][(size_t)i]};
                const bool off = (c[0].x <= 0 && c[1].x <= 0 && c[2].x <= 0 && c[3].x <= 0) || (c[0].y <= 0 && c[1].y <= 0 && c[2].y <= 0 && c[3].y <= 0) ||
                                 (c[0].x >= s.width && c[1].x >= s.width && c[2].x >= s.width && c[3].x >= s.width) ||
                                 (c[0].y >= s.height && c[1].y >= s.height && c[2].y >= s.height && c[3].y >= s.height);
                if (!off) out->insert(out->end(), c, c + 4);
            }
            rows[0].swap(rows[1]);
        }
    }
}

}  // namespace xna
