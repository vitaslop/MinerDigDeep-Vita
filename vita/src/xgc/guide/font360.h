// The user's own Xbox 360 dashboard fonts, baked by ports_work/fonts360/bake360.py into a private pack that is loaded
// from ux0:data/xcc/fonts360/ (never in the VPK or in git). Without the pack everything draws as before.
// Pack: "XF36", u32 W, H, nx; float px[6]; u16 xcp[nx] (nx even, ascending); GGlyph ascii[6][95]; GGlyph extra[6][nx];
// W*H alpha bytes. Faces 0..4 regular, ascending sizes (sampled near 1:1); 5 bold.
#pragma once
#include "guide_font.h"   // GGlyph
#define F360_FACES 6

typedef struct {
    int W, H, nx;
    float px[F360_FACES];
    const unsigned short *xcp;
    const GGlyph *ascii, *extra;   // [F360_FACES][95], [F360_FACES][nx]
    void *tex;                     // vita2d_texture
} Font360;

static inline int f360_face(const Font360 *F, float size, int bold) {
    if (bold) return F360_FACES - 1;
    int f = 0; while (f < F360_FACES - 2 && F->px[f] < size * .96f) f++;
    return f;
}
static inline int f360_utf8(const char **p) {   // next UTF-8 code point (1-3 byte forms; anything else -> 0xFFFF)
    const unsigned char *s = (const unsigned char *)*p; unsigned c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (s[0] & 0xC0) == 0x80) { c = ((c & 31) << 6) | (s[0] & 63); s++; }
    else if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) { c = ((c & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63); s += 2; }
    else if (c >= 0x80) { while ((*s & 0xC0) == 0x80) s++; c = 0xFFFF; }
    *p = (const char *)s; return (int)c;
}
static inline const GGlyph *f360_glyph(const Font360 *F, int face, int c) {   // NULL: not in the pack
    if (c >= 32 && c <= 126) return F->ascii + face * 95 + c - 32;
    if (c == '\n') return F->ascii + face * 95;
    for (int lo = 0, hi = F->nx - 1; lo <= hi;) { int m = (lo + hi) / 2; if (F->xcp[m] == c) return F->extra + face * F->nx + m; if (F->xcp[m] < c) lo = m + 1; else hi = m - 1; }
    return 0;
}
static inline int f360_covers(const Font360 *F, const char *s) {   // 0: the whole string is drawn with the old font
    while (*s) if (!f360_glyph(F, 0, f360_utf8(&s))) return 0;
    return 1;
}
const Font360 *ui_font360(void) __attribute__((weak));   // dash_ui.c: the current dashboard's font, or NULL
