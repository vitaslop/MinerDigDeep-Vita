// A 5x7 pixel font for the first-boot screen (K18): the game's own fonts come from the pack being converted, so the
// "Converting game files..." text needs one of its own. Upper case, digits and . / : - % only (lower case is folded).
#pragma once
#include <cstdint>

namespace x360 {

// Row bits, MSB of the low 5 bits = left column.
inline const uint8_t* bootGlyph(char ch) {
    static const uint8_t kSpace[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t kLetters[26][7] = {
        {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
        {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
        {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
        {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
        {17, 27, 21, 21, 17, 17, 17}, {17, 17, 25, 21, 19, 17, 17}, {14, 17, 17, 17, 17, 17, 14},
        {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
        {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
        {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
        {17, 17, 17, 10, 4, 4, 4},    {31, 1, 2, 4, 8, 16, 31}};
    static const uint8_t kDigits[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},    {14, 17, 1, 2, 4, 8, 31},
        {31, 2, 4, 2, 1, 17, 14},     {2, 6, 10, 18, 31, 2, 2},   {31, 16, 30, 1, 1, 17, 14},
        {6, 8, 16, 30, 17, 17, 14},   {31, 1, 2, 4, 8, 8, 8},     {14, 17, 17, 14, 17, 17, 14},
        {14, 17, 17, 15, 1, 2, 12}};
    static const uint8_t kDot[7] = {0, 0, 0, 0, 0, 12, 12}, kSlash[7] = {0, 1, 2, 4, 8, 16, 0};
    static const uint8_t kColon[7] = {0, 12, 12, 0, 12, 12, 0}, kDash[7] = {0, 0, 0, 31, 0, 0, 0};
    static const uint8_t kPercent[7] = {24, 25, 2, 4, 8, 19, 3};
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return kLetters[ch - 'A'];
    if (ch >= '0' && ch <= '9') return kDigits[ch - '0'];
    switch (ch) {
        case '.': return kDot;
        case '/': return kSlash;
        case ':': return kColon;
        case '-': return kDash;
        case '%': return kPercent;
        default: return kSpace;
    }
}

// Width in pixels of text at a scale (6 columns per character incl. the gap, minus the last gap).
inline int bootTextWidth(const char* s, int scale) {
    int n = 0;
    while (s[n]) n++;
    return n ? (n * 6 - 1) * scale : 0;
}

// Calls rect(x, y, w, h, user) for every horizontal run of lit pixels (top-left origin, scale x scale pixels each).
template <class F>
void bootTextRects(const char* s, int x, int y, int scale, F rect) {
    for (int i = 0; s[i]; i++, x += 6 * scale) {
        const uint8_t* g = bootGlyph(s[i]);
        for (int row = 0; row < 7; row++) {
            int col = 0;
            while (col < 5) {
                if (!(g[row] & (16 >> col))) { col++; continue; }
                int start = col;
                while (col < 5 && (g[row] & (16 >> col))) col++;
                rect(x + start * scale, y + row * scale, (col - start) * scale, scale);
            }
        }
    }
}

}  // namespace x360
