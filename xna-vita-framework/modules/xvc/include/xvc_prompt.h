// FW: xvc Vita face-button painter for XvcRepaint (origin: tools/vita_prompts.py _face + Baby Maker Extreme 2 game/src/xvc_first_boot.cpp)
// Draws the same discs as `vita_prompts.py --repaint` while the first-boot converter runs, so a port lists rects instead of owning a painter:
//   static const XvcPromptCell cells[] = {{{0, 0, 50, 47}, XVC_PROMPT_CIRCLE, 0}, ...};
//   static const XvcPrompt abxy = {cells, 4, {1.25f, 0, XVC_PROMPT_ELLIPSE}};
//   static const XvcRepaint list[] = {{"*Buttons/abxy.xnb", 1, xvc_prompt_paint, (void*)&abxy}, {0, 0, 0, 0}};
// Header only: a port that does not include it links nothing new. Face buttons only (the other glyphs: tools/vita_prompts.py on the PC).
#ifndef XVC_PROMPT_H
#define XVC_PROMPT_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>

enum { XVC_PROMPT_CROSS, XVC_PROMPT_CIRCLE, XVC_PROMPT_SQUARE, XVC_PROMPT_TRIANGLE };
enum { XVC_PROMPT_CUT = 1,       /* the symbol is a transparent hole (--cut) */
       XVC_PROMPT_ELLIPSE = 2,   /* the disc fills a non-square cell (--fit ellipse) */
       XVC_PROMPT_NO_DISC = 4,   /* symbol only (--no-disc) */
       XVC_PROMPT_MONO = 8 };    /* light symbols (--mono) */

typedef struct XvcPromptCell {
    int rect[4]; /* x, y, w, h; all 0 = the whole image */
    int button;  /* XVC_PROMPT_CROSS.. */
    int find;    /* 1 = the disc is the bounding box of the pixels with alpha > 8 inside rect */
} XvcPromptCell;
typedef struct XvcPromptStyle {
    float symbol; /* symbol size factor (--symbol-size), 0 = 1.0 */
    float stroke; /* symbol stroke width factor (--stroke), 0 = 1.0 */
    int flags;    /* XVC_PROMPT_CUT.. */
} XvcPromptStyle;
typedef struct XvcPrompt {
    const XvcPromptCell* cells;
    int count;
    XvcPromptStyle style;
} XvcPrompt;

/* 1 when (x, y), in pixels from the disc centre, is on the symbol; s = symbol radius, hw = half the stroke width */
static inline int xvc_prompt_on_symbol(int button, double x, double y, double s, double hw) {
    static const double kSq[4][2] = {{-.40, -.40}, {.40, -.40}, {.40, .40}, {-.40, .40}};
    static const double kTr[3][2] = {{0.0, -.55}, {.50, .33}, {-.50, .33}};
    if (button == XVC_PROMPT_CROSS) {
        const double a = fabs(x + y) * 0.70710678118654752, b = fabs(x - y) * 0.70710678118654752, len = s * 0.56568542494923802;
        return (a <= hw && b <= len) || (b <= hw && a <= len);
    }
    if (button == XVC_PROMPT_CIRCLE) {
        const double r = sqrt(x * x + y * y);
        return r <= .47 * s && r >= .47 * s - 2 * hw;
    }
    const int n = button == XVC_PROMPT_SQUARE ? 4 : 3;
    const double(*c)[2] = button == XVC_PROMPT_SQUARE ? kSq : kTr;
    for (int i = 0; i < n; i++) {
        const double ax = c[i][0] * s, ay = c[i][1] * s, dx = c[(i + 1) % n][0] * s - ax, dy = c[(i + 1) % n][1] * s - ay;
        double t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const double ex = x - ax - t * dx, ey = y - ay - t * dy;
        if (ex * ex + ey * ey <= hw * hw) return 1;
    }
    return 0;
}

/* Clears the cell and draws one button into it (8 x 8 samples per pixel). rgba has imgw pixels per row; the cell must lie inside it. */
static inline void xvc_prompt_draw(uint8_t* rgba, uint32_t imgw, int x0, int y0, int w, int h, int button, const XvcPromptStyle* st) {
    static const int kCol[4][3] = {{124, 164, 240}, {255, 102, 102}, {240, 150, 215}, {64, 220, 170}};
    static const int kDisc[3] = {34, 34, 40}, kRim[3] = {150, 150, 160}, kLight[3] = {225, 225, 232};
    const int m = w < h ? w : h, ell = (st->flags & XVC_PROMPT_ELLIPSE) != 0;
    const int gw = ell ? w : m, gh = ell ? h : m, ox = (w - gw) / 2, oy = (h - gh) / 2; /* the drawn part of the cell */
    const double rx = gw / 2.0 - 1, ry = gh / 2.0 - 1, s = (rx < ry ? rx : ry) * (st->symbol > 0 ? st->symbol : 1);
    const double hw = 0.095 * s * (st->stroke > 0 ? st->stroke : 1);
    const int* sym = (st->flags & XVC_PROMPT_MONO) ? kLight : kCol[button & 3];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int acc[3] = {0, 0, 0}, n = 0;
            for (int k = 0; k < 64 && rx > 0 && ry > 0; k++) {
                const double px = x - ox + (k % 8 + .5) / 8 - gw / 2.0, py = y - oy + (k / 8 + .5) / 8 - gh / 2.0;
                const double r2 = px * px / (rx * rx) + py * py / (ry * ry);
                const int* c = NULL;
                if (xvc_prompt_on_symbol(button & 3, px, py, s, hw)) c = (st->flags & XVC_PROMPT_CUT) ? NULL : sym;
                else if (!(st->flags & XVC_PROMPT_NO_DISC) && r2 <= 1) c = r2 <= 0.81 ? kDisc : kRim;
                if (!c) continue;
                for (int j = 0; j < 3; j++) acc[j] += c[j];
                n++;
            }
            uint8_t* p = rgba + ((size_t)(y0 + y) * imgw + (size_t)(x0 + x)) * 4;
            for (int j = 0; j < 3; j++) p[j] = (uint8_t)(n ? (acc[j] + n / 2) / n : 0);
            p[3] = (uint8_t)((n * 255 + 32) / 64);
        }
}

/* XvcRepaint.paint; user = const XvcPrompt*. Every cell is checked before the first pixel changes: 1 = not the expected image. */
static inline int xvc_prompt_paint(void* user, const char* path, uint8_t* rgba, uint32_t w, uint32_t h) {
    const XvcPrompt* p = (const XvcPrompt*)user;
    (void)path;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < p->count; i++) {
            const XvcPromptCell* c = &p->cells[i];
            int x = c->rect[0], y = c->rect[1], cw = c->rect[2], ch = c->rect[3];
            if (!cw && !ch) { x = y = 0; cw = (int)w; ch = (int)h; }
            if (x < 0 || y < 0 || cw < 4 || ch < 4 || cw > (int)w - x || ch > (int)h - y) return 1;
            if (c->find) {
                int ax = x + cw, ay = y + ch, bx = -1, by = -1;
                for (int v = y; v < y + ch; v++)
                    for (int u = x; u < x + cw; u++)
                        if (rgba[((size_t)v * w + (size_t)u) * 4 + 3] > 8) {
                            if (u < ax) ax = u;
                            if (v < ay) ay = v;
                            if (u > bx) bx = u;
                            if (v > by) by = v;
                        }
                if (bx - ax < 3 || by - ay < 3) return 1;
                x = ax; y = ay; cw = bx - ax + 1; ch = by - ay + 1;
            }
            if (pass) xvc_prompt_draw(rgba, w, x, y, cw, ch, c->button, &p->style);
        }
    return 0;
}
#endif
