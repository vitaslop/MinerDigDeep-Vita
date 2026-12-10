// Text for the UI: packed TMP fonts (MDF1, convert_ui.py), string tables (MDS1, convert.py), the SmartFormat subset
// the game's strings use, Localisation.cs number formatting, and TMP-style rich-text layout. No GL: host-testable.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <map>

namespace mdd_ui {

struct Glyph {
    uint32_t index;
    float w, h, bx, by, adv;      // font units (= atlas px at pointSize)
    uint16_t x, y, rw, rh;        // atlas rect, top-left origin
};
struct Kern {
    uint32_t a, b;                // glyph slots
    float ax, ay, aadv, bx, by, badv;
};
struct Font {
    std::string name;
    float point = 0, lineHeight = 0, ascent = 0, descent = 0, padding = 0;
    int aw = 0, ah = 0;
    std::vector<Glyph> glyphs;
    std::vector<uint32_t> charCode, charSlot;   // sorted by code
    std::vector<Kern> kerns;                    // sorted by (a, b)
    int find(uint32_t cp) const;                // glyph slot or -1
    const Kern* kern(uint32_t a, uint32_t b) const;
};
bool font_parse(const uint8_t* data, size_t size, Font* out, std::string* err);

// Fonts in TMP fallback order (fonts.json): the first is the default font.
struct FontSet {
    std::vector<Font> fonts;
    bool find(uint32_t cp, int* font, int* slot) const;
    bool load(const std::string& packDir, std::string* err);   // fonts/fonts.json + fonts/<slug>.fnt
    std::vector<std::string> atlasFiles;                         // fonts/<slug>.sdf.png per font
};

// String table of one locale with English as the fallback (Unity Localization fallback to en).
struct Strings {
    std::vector<std::string> keys;
    std::vector<std::string> text, fallback;
    std::map<std::string, int> index;
    std::string locale;   // the loaded table ("en", "zh-Hant", "cs")
    bool parse(const std::string& keysTxt, const std::string& bin, const std::string& fallbackBin, std::string* err);
    bool load(const std::string& packDir, const char* locale, std::string* err);
    // Missing key -> the key itself (visible, like Unity's "No translation found" but shorter).
    std::string get(const char* key) const;
    bool has(const char* key) const { return index.count(key) != 0; }
};
bool parse_mds1(const std::string& bin, std::vector<std::string>* out, std::string* err);

// GAME: H9g strings the port adds (no key in the game's tables): a small in-source table, English fallback.
enum PortText { PT_SAVE_NOT_LOADED, PT_SAVE_BACKUP_LOADED, PT_360_VERSION, PT_360_CONFIRM, PT_COUNT };
const char* port_text(int id, const std::string& locale);

// SmartFormat subset used by the tables: {name}, {name:yes|no} (bool / non-empty / non-zero), {name:plural:one|many}.
// Nested placeholders inside the branches are expanded too ("{is_being_played:Now|{date}}").
struct FmtArg {
    std::string name, str;
    long long num = 0;
    bool isNum = false, isBool = false, b = false;
};
FmtArg fmt_str(const char* name, const std::string& v);
FmtArg fmt_num(const char* name, long long v);
FmtArg fmt_bool(const char* name, bool v);
std::string smart_format(const std::string& fmt, const std::vector<FmtArg>& args);

// Localisation.cs helpers ("en" culture as the game forces).
std::string fetch_count(long long n);                 // "×n"
std::string fetch_x_of_total(long long x, long long t);   // "x<hair>/<hair>t"
std::string fetch_percent(int p);                     // "p%"
std::string fetch_money(long long m);                 // "$1,234" (".00" removed)
std::string fetch_date(int64_t utcTicks);             // "yyyy-MM-dd"
// FetchTimeDuration: false (= C# null) below one second.
bool fetch_time_duration(const Strings& s, int64_t ticks, std::string* out);

uint32_t utf8_next(const std::string& s, size_t* i);
void utf8_append(std::string& s, uint32_t cp);

enum { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };
struct TextStyle {
    float size = 14;               // TMP font size in canvas units
    uint32_t color = 0xff262626;   // 0xAARRGGBB
    int align = ALIGN_LEFT;
    bool wrap = true;
    float maxWidth = 0;            // 0 = no wrapping
};
struct PlacedGlyph {
    int font, slot;
    float x, y, w, h;              // canvas units, y down, top-left of the glyph rect
    uint32_t color;
    bool bold;
};
struct TextLayout {
    std::vector<PlacedGlyph> glyphs;
    float width = 0, height = 0;   // bounding box of the lines (height = lines * line advance)
    int lines = 0;
};
// Rich text: <b>, <size=N%>|<size=N>, <color=#RRGGBB[AA]>, <align="left|center|right">, closing tags; \n breaks,
// \r ignored. Unknown tags stay literal like TMP. Word wrap at spaces, and between CJK characters.
void layout_text(const FontSet& fs, const std::string& text, const TextStyle& st, TextLayout* out);

} // namespace mdd_ui
