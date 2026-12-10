// Same double arithmetic, in the same order, as vita_glyphs.py; hypot is computed like Python's (see pyHypot).
#include "vita_glyphs.h"

#include <cmath>
#include <functional>

namespace x360conv {

const char* const kVitaGlyphNames[14] = {"cross", "circle", "square", "triangle", "l", "r", "start", "select",
                                         "dpad_up", "dpad_down", "dpad_left", "dpad_right", "stick_left", "stick_right"};

namespace {

typedef std::pair<double, double> P;
typedef std::function<bool(double, double)> Shape;
const double W = 4.5;

// Python's math.hypot is correctly rounded for two finite args; std::hypot (glibc >= 2.35) is too. Newlib's may not
// be, so: sqrt of the rounded sum, then one Newton step against the exact x*x + y*y (fma error terms + TwoSum).
double pyHypot(double x, double y) {
    x = std::fabs(x);
    y = std::fabs(y);
    double xx = x * x, yy = y * y;
    double ex = std::fma(x, x, -xx), ey = std::fma(y, y, -yy);
    double s = xx + yy;
    double bb = s - xx, t = (xx - (s - bb)) + (yy - bb);  // TwoSum: xx + yy = s + t exactly
    double h = std::sqrt(s);
    if (h == 0) return 0;
    double res = std::fma(-h, h, s) + (t + ex + ey);       // x*x + y*y - h*h
    return h + res / (2 * h);
}

double segD(double px, double py, P a, P b) {
    double ax = a.first, ay = a.second, bx = b.first, by = b.second;
    double dx = bx - ax, dy = by - ay;
    double t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);
    t = std::max(0.0, std::min(1.0, t));
    return pyHypot(px - ax - t * dx, py - ay - t * dy);
}

double polyD(double px, double py, const std::vector<P>& pts, bool closed) {
    size_t n = pts.size(), m = closed ? n : n - 1;
    double best = INFINITY;
    for (size_t i = 0; i < m; i++) best = std::min(best, segD(px, py, pts[i], pts[(i + 1) % n]));
    return best;
}

bool inside(double px, double py, const std::vector<P>& pts) {
    bool c = false;
    size_t j = pts.size() - 1;
    for (size_t i = 0; i < pts.size(); i++) {
        if ((pts[i].second > py) != (pts[j].second > py) &&
            px < (pts[j].first - pts[i].first) * (py - pts[i].second) / (pts[j].second - pts[i].second) + pts[i].first)
            c = !c;
        j = i;
    }
    return c;
}

double pmax(double a, double b) { return b > a ? b : a; }  // python max(a, b): first wins ties
double pmin(double a, double b) { return b < a ? b : a; }

double rrect(double px, double py, double x0, double y0, double x1, double y1, double r) {
    double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    double qx = std::fabs(px - cx) - ((x1 - x0) / 2 - r), qy = std::fabs(py - cy) - ((y1 - y0) / 2 - r);
    return pyHypot(pmax(qx, 0), pmax(qy, 0)) + pmin(pmax(qx, qy), 0) - r;
}

Shape stroke(std::vector<P> pts, bool closed = false, double w = W) {
    return [pts, closed, w](double x, double y) { return polyD(x, y, pts, closed) <= w / 2; };
}
Shape ring(double cx, double cy, double r, double w = W) {
    return [=](double x, double y) { return std::fabs(pyHypot(x - cx, y - cy) - r) <= w / 2; };
}
Shape disc(double cx, double cy, double r) {
    return [=](double x, double y) { return pyHypot(x - cx, y - cy) <= r; };
}
Shape polyFill(std::vector<P> pts) {
    return [pts](double x, double y) { return inside(x, y, pts); };
}
Shape pillOutline(double x0, double y0, double x1, double y1) {
    double r = (y1 - y0) / 2;
    return [=](double x, double y) { return std::fabs(rrect(x, y, x0, y0, x1, y1, r)) <= 1.8; };
}

void letter(char ch, double cx, double cy, double h, std::vector<Shape>* out) {
    double w = h * 0.55;
    double x0 = cx - w / 2, x1 = cx + w / 2, y0 = cy - h / 2, y1 = cy + h / 2;
    if (ch == 'L') {
        out->push_back(stroke({P(x0, y0), P(x0, y1), P(x1, y1)}, false, 4.0));
        return;
    }
    out->push_back(stroke({P(x0, y1), P(x0, y0), P(x1 - 2, y0), P(x1, y0 + 3), P(x1, cy - 2), P(x1 - 2, cy), P(x0, cy)}, false, 4.0));
    out->push_back(stroke({P(x0 + 4, cy), P(x1, y1)}, false, 4.0));
}

bool shapes(const std::string& name, std::vector<Shape>* s) {
    const double c = 32.0;
    if (name == "cross") { s->push_back(stroke({P(18, 18), P(46, 46)})); s->push_back(stroke({P(46, 18), P(18, 46)})); return true; }
    if (name == "circle") { s->push_back(ring(c, c, 16)); return true; }
    if (name == "square") { s->push_back(stroke({P(18, 18), P(46, 18), P(46, 46), P(18, 46)}, true)); return true; }
    if (name == "triangle") { s->push_back(stroke({P(32, 15), P(49, 45), P(15, 45)}, true)); return true; }
    if (name == "l" || name == "r") {
        s->push_back(pillOutline(6, 20, 58, 44));
        letter(name == "l" ? 'L' : 'R', c, c, 14, s);
        return true;
    }
    if (name == "start") { s->push_back(pillOutline(6, 20, 58, 44)); s->push_back(polyFill({P(26, 25), P(40, 32), P(26, 39)})); return true; }
    if (name == "select") {
        s->push_back(pillOutline(6, 20, 58, 44));
        s->push_back([](double x, double y) { return (std::fabs(y - 28) <= 1.6 || std::fabs(y - 36) <= 1.6) && 22 <= x && x <= 42; });
        return true;
    }
    if (name.compare(0, 5, "dpad_") == 0) {
        std::string a = name.substr(5);
        std::vector<P> arm;
        if (a == "up") arm = {P(26, 6), P(38, 6), P(38, 26), P(26, 26)};
        else if (a == "down") arm = {P(26, 38), P(38, 38), P(38, 58), P(26, 58)};
        else if (a == "left") arm = {P(6, 26), P(26, 26), P(26, 38), P(6, 38)};
        else if (a == "right") arm = {P(38, 26), P(58, 26), P(58, 38), P(38, 38)};
        else return false;
        std::vector<P> cross = {P(26, 6), P(38, 6), P(38, 26), P(58, 26), P(58, 38), P(38, 38), P(38, 58), P(26, 58),
                                P(26, 38), P(6, 38), P(6, 26), P(26, 26)};
        s->push_back(stroke(cross, true, 3.0));
        s->push_back(polyFill(arm));
        return true;
    }
    if (name.compare(0, 6, "stick_") == 0) { s->push_back(ring(c, c, 22, 3.5)); s->push_back(disc(c, c, 9)); return true; }
    return false;
}

}  // namespace

bool RenderVitaGlyph(const std::string& name, std::vector<uint8_t>* buf) {
    std::vector<Shape> fs;
    if (!shapes(name, &fs)) return false;
    const int N = kVitaGlyphSize, SS = 3;
    buf->assign((size_t)N * N * 4, 0);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int hit = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    double px = x + (sx + 0.5) / SS, py = y + (sy + 0.5) / SS;
                    for (const Shape& f : fs) if (f(px, py)) { hit++; break; }
                }
            int a = (int)std::nearbyint(255.0 * hit / (SS * SS));  // python round(): ties to even
            uint8_t* o = &(*buf)[((size_t)y * N + x) * 4];
            o[0] = o[1] = o[2] = 255;
            o[3] = (uint8_t)a;
        }
    return true;
}

}  // namespace x360conv
