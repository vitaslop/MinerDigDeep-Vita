// Layout maths (see ui_layout.h).
#include "ui_layout.h"
#include <math.h>
#include <algorithm>

namespace mdd_ui {

float canvas_max_content_scale(float sw, float sh, float dpi) {
    float px = sw / dpi * 72.0f, py = sh / dpi * 72.0f;
    const float mx = 670.0f, my = 360.0f;
    if (mx / my > px / py) return px / mx;
    return py / my;
}

CanvasScale canvas_scale(float sw, float sh, float dpi, float content) {
    float mx = canvas_max_content_scale(sw, sh, dpi);
    if (content > mx) content = mx;
    CanvasScale c;
    c.pxPerUnit = std::max(1.0f, dpi / 72.0f) * content;
    c.unitsW = sw / c.pxPerUnit;
    c.unitsH = sh / c.pxPerUnit;
    return c;
}

Slice9 slice9(const Rect& r, float sw, float sh, const float border[4], float sppu, float mul, float refPPU) {
    // Image.pixelsPerUnit = sprite.ppu / canvas.referencePixelsPerUnit; multiplied by pixelsPerUnitMultiplier.
    float ppu = sppu / refPPU * (mul > 0 ? mul : 1.0f);
    float L = border[0] / ppu, B = border[1] / ppu, R = border[2] / ppu, T = border[3] / ppu;
    // GetAdjustedBorders: per axis, if the combined border exceeds the rect size, scale both down.
    float sx = L + R, sy = T + B;
    if (sx > r.w && sx > 0) { float k = r.w / sx; L *= k; R *= k; }
    if (sy > r.h && sy > 0) { float k = r.h / sy; T *= k; B *= k; }
    Slice9 s;
    s.x[0] = r.x; s.x[1] = r.x + L; s.x[2] = r.x + r.w - R; s.x[3] = r.x + r.w;
    s.y[0] = r.y; s.y[1] = r.y + T; s.y[2] = r.y + r.h - B; s.y[3] = r.y + r.h;
    s.u[0] = 0; s.u[1] = border[0] / sw; s.u[2] = 1 - border[2] / sw; s.u[3] = 1;
    s.v[0] = 0; s.v[1] = border[3] / sh; s.v[2] = 1 - border[1] / sh; s.v[3] = 1;
    return s;
}

int nav_find(const std::vector<Rect>& rects, const std::vector<bool>& ok, int from, NavDir d) {
    if (from < 0 || from >= (int)rects.size()) return -1;
    // Unity works y-up; here y is down, so "up" is -y.
    float dx = d == NAV_LEFT ? -1.0f : d == NAV_RIGHT ? 1.0f : 0.0f;
    float dy = d == NAV_UP ? -1.0f : d == NAV_DOWN ? 1.0f : 0.0f;
    const Rect& f = rects[from];
    // GetPointOnRectEdge: centre + dir scaled so the point lies on the edge
    float px = f.cx() + dx * f.w * 0.5f, py = f.cy() + dy * f.h * 0.5f;
    float best = -INFINITY;
    int bi = -1;
    for (int i = 0; i < (int)rects.size(); i++) {
        if (i == from || !ok[i]) continue;
        float vx = rects[i].cx() - px, vy = rects[i].cy() - py;
        float dot = dx * vx + dy * vy;
        if (dot <= 0) continue;
        float score = dot / (vx * vx + vy * vy);
        if (score > best) { best = score; bi = i; }
    }
    return bi;
}

float scroll_to_show(float scroll, float viewH, float contentH, float top, float h) {
    if (top < scroll) scroll = top;
    else if (top + h > scroll + viewH) scroll = top + h - viewH;
    float mx = std::max(0.0f, contentH - viewH);
    return std::min(std::max(scroll, 0.0f), mx);
}

float scroll_to_centre(float viewH, float contentH, float top, float h) {
    if (contentH <= viewH) return 0;
    return std::min(std::max(top + h * 0.5f - viewH * 0.5f, 0.0f), contentH - viewH);
}

} // namespace mdd_ui
