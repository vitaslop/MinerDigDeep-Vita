// Fonts, strings, formatting and rich-text layout (see ui_text.h).
#include "ui_text.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>

namespace mdd_ui {

// ---------- files ----------
static bool read_file(const std::string& path, std::string* out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out->resize(n > 0 ? (size_t)n : 0);
    size_t got = n > 0 ? fread(&(*out)[0], 1, (size_t)n, f) : 0;
    fclose(f);
    return got == out->size();
}

// ---------- fonts ----------
template <class T> static bool rd(const uint8_t*& p, const uint8_t* e, T* v) {
    if ((size_t)(e - p) < sizeof(T)) return false;
    memcpy(v, p, sizeof(T));
    p += sizeof(T);
    return true;
}

bool font_parse(const uint8_t* data, size_t size, Font* f, std::string* err) {
    const uint8_t* p = data;
    const uint8_t* e = data + size;
    if (size < 4 || memcmp(p, "MDF1", 4) != 0) { if (err) *err = "not MDF1"; return false; }
    p += 4;
    uint16_t aw, ah;
    uint32_t ng, nc, nk;
    bool ok = rd(p, e, &f->point) && rd(p, e, &f->lineHeight) && rd(p, e, &f->ascent) && rd(p, e, &f->descent) &&
              rd(p, e, &f->padding) && rd(p, e, &aw) && rd(p, e, &ah) && rd(p, e, &ng) && rd(p, e, &nc) && rd(p, e, &nk);
    if (!ok || (size_t)(e - p) != (size_t)ng * 32 + (size_t)nc * 8 + (size_t)nk * 32) {
        if (err) *err = "MDF1 size mismatch";
        return false;
    }
    f->aw = aw;
    f->ah = ah;
    f->glyphs.resize(ng);
    for (uint32_t i = 0; i < ng; i++) {
        Glyph& g = f->glyphs[i];
        rd(p, e, &g.index); rd(p, e, &g.w); rd(p, e, &g.h); rd(p, e, &g.bx); rd(p, e, &g.by); rd(p, e, &g.adv);
        rd(p, e, &g.x); rd(p, e, &g.y); rd(p, e, &g.rw); rd(p, e, &g.rh);
    }
    f->charCode.resize(nc);
    f->charSlot.resize(nc);
    for (uint32_t i = 0; i < nc; i++) {
        rd(p, e, &f->charCode[i]);
        rd(p, e, &f->charSlot[i]);
        if (f->charSlot[i] >= ng || (i && f->charCode[i] <= f->charCode[i - 1])) { if (err) *err = "bad char table"; return false; }
    }
    f->kerns.resize(nk);
    for (uint32_t i = 0; i < nk; i++) {
        Kern& k = f->kerns[i];
        rd(p, e, &k.a); rd(p, e, &k.b); rd(p, e, &k.ax); rd(p, e, &k.ay); rd(p, e, &k.aadv);
        rd(p, e, &k.bx); rd(p, e, &k.by); rd(p, e, &k.badv);
    }
    std::sort(f->kerns.begin(), f->kerns.end(),
              [](const Kern& x, const Kern& y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
    return true;
}

int Font::find(uint32_t cp) const {
    std::vector<uint32_t>::const_iterator it = std::lower_bound(charCode.begin(), charCode.end(), cp);
    if (it == charCode.end() || *it != cp) return -1;
    return (int)charSlot[it - charCode.begin()];
}

const Kern* Font::kern(uint32_t a, uint32_t b) const {
    Kern key;
    key.a = a;
    key.b = b;
    std::vector<Kern>::const_iterator it = std::lower_bound(kerns.begin(), kerns.end(), key,
        [](const Kern& x, const Kern& y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
    if (it == kerns.end() || it->a != a || it->b != b) return 0;
    return &*it;
}

bool FontSet::find(uint32_t cp, int* font, int* slot) const {
    for (size_t i = 0; i < fonts.size(); i++) {
        int s = fonts[i].find(cp);
        if (s >= 0) { *font = (int)i; *slot = s; return true; }
    }
    return false;
}

// fonts.json is written by convert_ui.py: only the "slug" values (in order) are needed.
bool FontSet::load(const std::string& dir, std::string* err) {
    std::string js;
    if (!read_file(dir + "fonts/fonts.json", &js)) { if (err) *err = "fonts/fonts.json missing"; return false; }
    fonts.clear();
    atlasFiles.clear();
    size_t p = 0;
    while ((p = js.find("\"slug\"", p)) != std::string::npos) {
        size_t q1 = js.find('"', js.find(':', p) + 1);
        size_t q2 = js.find('"', q1 + 1);
        std::string slug = js.substr(q1 + 1, q2 - q1 - 1);
        p = q2;
        std::string bin;
        if (!read_file(dir + "fonts/" + slug + ".fnt", &bin)) { if (err) *err = "missing " + slug + ".fnt"; return false; }
        Font f;
        f.name = slug;
        if (!font_parse((const uint8_t*)bin.data(), bin.size(), &f, err)) return false;
        fonts.push_back(f);
        atlasFiles.push_back("fonts/" + slug + ".sdf.png");
    }
    if (fonts.empty()) { if (err) *err = "no fonts"; return false; }
    return true;
}

// ---------- strings ----------
bool parse_mds1(const std::string& bin, std::vector<std::string>* out, std::string* err) {
    if (bin.size() < 8 || bin.compare(0, 4, "MDS1") != 0) { if (err) *err = "not MDS1"; return false; }
    uint32_t n;
    memcpy(&n, bin.data() + 4, 4);
    size_t base = 8 + 4 * ((size_t)n + 1);
    if (bin.size() < base) { if (err) *err = "MDS1 truncated"; return false; }
    out->resize(n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a, b;
        memcpy(&a, bin.data() + 8 + 4 * i, 4);
        memcpy(&b, bin.data() + 12 + 4 * i, 4);
        if (a > b || base + b > bin.size()) { if (err) *err = "MDS1 offsets"; return false; }
        (*out)[i] = bin.substr(base + a, b - a);
    }
    return true;
}

bool Strings::parse(const std::string& keysTxt, const std::string& bin, const std::string& fbBin, std::string* err) {
    keys.clear();
    index.clear();
    size_t s = 0;
    while (s < keysTxt.size()) {
        size_t e = keysTxt.find('\n', s);
        if (e == std::string::npos) e = keysTxt.size();
        std::string k = keysTxt.substr(s, e - s);
        if (!k.empty() && k[k.size() - 1] == '\r') k.erase(k.size() - 1);
        index[k] = (int)keys.size();
        keys.push_back(k);
        s = e + 1;
    }
    if (!parse_mds1(bin, &text, err)) return false;
    fallback.clear();
    if (!fbBin.empty() && !parse_mds1(fbBin, &fallback, err)) return false;
    if (text.size() != keys.size()) { if (err) *err = "string count != key count"; return false; }
    return true;
}

bool Strings::load(const std::string& dir, const char* locale, std::string* err) {
    std::string k, b, fb;
    if (!read_file(dir + "strings/keys.txt", &k) || !read_file(dir + "strings/" + locale + ".bin", &b)) {
        if (err) *err = std::string("strings for ") + locale + " missing";
        return false;
    }
    if (strcmp(locale, "en") != 0) read_file(dir + "strings/en.bin", &fb);
    this->locale = locale;
    return parse(k, b, fb, err);
}

// GAME: H9g wording uses only glyphs in the pack's font subsets (zh-Hant follows the game's 礦洞 for a save)
const char* port_text(int id, const std::string& locale) {
    static const char* const en[PT_COUNT] = {
        "This save could not be loaded.",
        "This save was damaged. Its last good copy was loaded.",
        "360 version",
        "Play the Xbox 360 version? Your game is saved first."};
    static const char* const zh[PT_COUNT] = {
        "無法打開此礦洞。",
        "此礦洞的存取有誤，已改用上次最後一個可以打開的記錄。",
        "360 版",
        "要玩 Xbox 360 版嗎？你的遊戲會被存取。"};
    static const char* const cs[PT_COUNT] = {
        "Tuto uloženou hru se nepodařilo načíst.",
        "Uložená hra byla poškozená. Byla načtena její poslední funkční kopie.",
        "Verze 360",
        "Hrát verzi pro Xbox 360? Hra se nejprve uloží."};
    if (id < 0 || id >= PT_COUNT) return "";
    if (locale == "zh-Hant") return zh[id];
    if (locale == "cs") return cs[id];
    return en[id];
}

std::string Strings::get(const char* key) const {
    std::map<std::string, int>::const_iterator it = index.find(key);
    if (it == index.end()) return key;
    const std::string& t = text[it->second];
    if (!t.empty() || (size_t)it->second >= fallback.size()) return t;
    return fallback[it->second];
}

// ---------- SmartFormat subset ----------
FmtArg fmt_str(const char* name, const std::string& v) { FmtArg a; a.name = name; a.str = v; return a; }
FmtArg fmt_num(const char* name, long long v) {
    FmtArg a;
    a.name = name;
    a.num = v;
    a.isNum = true;
    char b[32];
    snprintf(b, sizeof b, "%lld", v);
    a.str = b;
    return a;
}
FmtArg fmt_bool(const char* name, bool v) {
    FmtArg a;
    a.name = name;
    a.b = v;
    a.isBool = true;
    a.str = v ? "True" : "False";
    return a;
}

static const FmtArg* find_arg(const std::vector<FmtArg>& args, const std::string& n) {
    for (size_t i = 0; i < args.size(); i++) if (args[i].name == n) return &args[i];
    return 0;
}

// Splits "a|b|c" at top-level '|' (ignoring nested braces).
static std::vector<std::string> split_branches(const std::string& s) {
    std::vector<std::string> out;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '{') depth++;
        else if (s[i] == '}') depth--;
        else if (s[i] == '|' && depth == 0) { out.push_back(s.substr(start, i - start)); start = i + 1; }
    }
    out.push_back(s.substr(start));
    return out;
}

std::string smart_format(const std::string& f, const std::vector<FmtArg>& args) {
    std::string out;
    for (size_t i = 0; i < f.size(); i++) {
        char c = f[i];
        if (c != '{') { out += c; continue; }
        int depth = 1;
        size_t j = i + 1;
        while (j < f.size() && depth) {
            if (f[j] == '{') depth++;
            else if (f[j] == '}') depth--;
            if (depth) j++;
        }
        if (j >= f.size()) { out += f.substr(i); break; }
        std::string body = f.substr(i + 1, j - i - 1);
        i = j;
        size_t colon = body.find(':');
        std::string name = body.substr(0, colon);
        const FmtArg* a = find_arg(args, name);
        if (colon == std::string::npos) { out += a ? a->str : "{" + body + "}"; continue; }
        std::string rest = body.substr(colon + 1);
        if (rest.compare(0, 7, "plural:") == 0) {
            std::vector<std::string> br = split_branches(rest.substr(7));
            long long n = a ? a->num : 0;
            // English plural rule: one for 1, other otherwise (SmartFormat picks by the current culture)
            std::string pick = br.size() >= 2 ? (n == 1 ? br[0] : br[1]) : br[0];
            out += smart_format(pick, args);
            continue;
        }
        std::vector<std::string> br = split_branches(rest);
        bool truth = a && (a->isBool ? a->b : a->isNum ? a->num != 0 : !a->str.empty());
        std::string pick = truth ? br[0] : (br.size() > 1 ? br[1] : std::string());
        out += smart_format(pick, args);
    }
    return out;
}

// ---------- Localisation.cs ----------
std::string fetch_count(long long n) {
    char b[32];
    snprintf(b, sizeof b, "\xC3\x97%lld", n);
    return b;
}
std::string fetch_x_of_total(long long x, long long t) {
    char b[64];
    snprintf(b, sizeof b, "%lld\xE2\x80\x8A/\xE2\x80\x8A%lld", x, t);
    return b;
}
std::string fetch_percent(int p) {
    char b[32];
    snprintf(b, sizeof b, "%d%%", p);
    return b;
}
std::string fetch_money(long long m) {
    // en currency format "c": $1,234.00, negative "-$5.00" (.NET Core) - the game never shows negatives.
    bool neg = m < 0;
    unsigned long long v = neg ? 0ULL - (unsigned long long)m : (unsigned long long)m;
    char d[32];
    snprintf(d, sizeof d, "%llu", v);
    std::string g;
    int n = (int)strlen(d);
    for (int i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0) g += ',';
        g += d[i];
    }
    return (neg ? "-$" : "$") + g;
}
std::string fetch_date(int64_t ticks) {
    // DateTime.ToString("s") date part, proleptic Gregorian from 0001-01-01 (civil_from_days).
    long long z = ticks / 864000000000LL - 719162 + 719468;  // days since 1970-01-01, shifted to 0000-03-01
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    long long dd = doy - (153 * mp + 2) / 5 + 1;
    long long mm = mp < 10 ? mp + 3 : mp - 9;
    if (mm <= 2) y++;
    char b[32];
    snprintf(b, sizeof b, "%04lld-%02lld-%02lld", y, mm, dd);
    return b;
}
bool fetch_time_duration(const Strings& s, int64_t ticks, std::string* out) {
    const long long sec = 10000000LL;
    struct { long long unit; const char* key; } t[] = {
        {86400 * sec, "time duration days"}, {3600 * sec, "time duration hours"},
        {60 * sec, "time duration minutes"}, {sec, "time duration seconds"}};
    for (int i = 0; i < 4; i++) {
        if (ticks >= t[i].unit) {  // TotalX >= 1.0, value = (long)TotalX
            std::vector<FmtArg> a(1, fmt_num("value", ticks / t[i].unit));
            *out = smart_format(s.get(t[i].key), a);
            return true;
        }
    }
    return false;
}

// ---------- UTF-8 ----------
uint32_t utf8_next(const std::string& s, size_t* i) {
    unsigned char c = (unsigned char)s[*i];
    int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
    (*i)++;
    for (int k = 0; k < n && *i < s.size(); k++, (*i)++) cp = (cp << 6) | ((unsigned char)s[*i] & 0x3F);
    return cp;
}
void utf8_append(std::string& s, uint32_t cp) {
    if (cp < 0x80) s += (char)cp;
    else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
        s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F));
    } else {
        s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 0x3F));
        s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F));
    }
}

// ---------- rich text layout ----------
namespace {
struct Ch {
    uint32_t cp;
    float size;
    uint32_t color;
    bool bold;
    int align;
    int font, slot;   // -1 = missing glyph
    float adv;        // advance incl. kerning with the previous char, units
};
bool is_cjk(uint32_t c) { return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x3000 && c <= 0x303F); }

uint32_t parse_hex_color(const std::string& v, uint32_t cur) {
    std::string h = v;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6 && h.size() != 8) return cur;
    unsigned long x = strtoul(h.c_str(), 0, 16);
    if (h.size() == 6) return 0xff000000u | (uint32_t)x;
    return (uint32_t)(((x & 0xff) << 24) | (x >> 8));   // RRGGBBAA -> AARRGGBB
}
std::string unquote(std::string v) {
    if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'')) v = v.substr(1, v.size() - 2);
    return v;
}
} // namespace

void layout_text(const FontSet& fs, const std::string& text, const TextStyle& st, TextLayout* out) {
    out->glyphs.clear();
    out->width = out->height = 0;
    out->lines = 0;
    if (fs.fonts.empty()) return;
    const Font& f0 = fs.fonts[0];
    // 1. parse tags into styled characters (char 10 = hard break)
    std::vector<Ch> cs;
    std::vector<float> sizeStack(1, st.size);
    std::vector<uint32_t> colStack(1, st.color);
    int bold = 0, align = st.align;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '<') {
            size_t e = text.find('>', i);
            if (e != std::string::npos) {
                std::string tag = text.substr(i + 1, e - i - 1);
                std::string nm = tag, val;
                size_t eq = tag.find('=');
                if (eq != std::string::npos) { nm = tag.substr(0, eq); val = unquote(tag.substr(eq + 1)); }
                bool known = true;
                if (nm == "b") bold++;
                else if (nm == "/b") bold = bold ? bold - 1 : 0;
                else if (nm == "size" && !val.empty()) {
                    float v = (float)atof(val.c_str());
                    sizeStack.push_back(val[val.size() - 1] == '%' ? st.size * v / 100.0f : v);
                } else if (nm == "/size") { if (sizeStack.size() > 1) sizeStack.pop_back(); }
                else if (nm == "color" && !val.empty()) colStack.push_back(parse_hex_color(val, colStack.back()));
                else if (nm == "/color") { if (colStack.size() > 1) colStack.pop_back(); }
                else if (nm == "align") align = val == "left" ? ALIGN_LEFT : val == "right" ? ALIGN_RIGHT : val == "center" ? ALIGN_CENTER : align;
                else if (nm == "/align") align = st.align;
                // GAME: L2p TMP tags we do not lay out (Privacy/Legal text uses <indent=20pt>): strip, don't draw raw
                else if (nm == "indent" || nm == "/indent" || nm == "line-indent" || nm == "/line-indent" || nm == "margin" ||
                         nm == "/margin" || nm == "i" || nm == "/i" || nm == "u" || nm == "/u" || nm == "s" || nm == "/s" ||
                         nm == "nobr" || nm == "/nobr" || nm == "mark" || nm == "/mark" || nm == "cspace" || nm == "/cspace") {}
                else known = false;
                if (known) { i = e + 1; continue; }
            }
        }
        uint32_t cp = utf8_next(text, &i);
        if (cp == '\r') continue;
        Ch c;
        c.cp = cp;
        c.size = sizeStack.back();
        c.color = colStack.back();
        c.bold = bold > 0;
        c.align = align;
        c.font = c.slot = -1;
        c.adv = 0;
        if (cp != '\n') {
            int fi, sl;
            if (fs.find(cp, &fi, &sl)) {
                c.font = fi;
                c.slot = sl;
                const Font& f = fs.fonts[fi];
                c.adv = f.glyphs[sl].adv * c.size / f.point;
            } else if (cp == 0x200A || cp == 0x200B) {
                c.adv = cp == 0x200A ? c.size * 0.1f : 0;  // hair space / zero width when no font has them
            } else {
                int fi2, sl2;  // missing glyph: advance like a space (TMP draws a box; we draw nothing)
                if (fs.find(' ', &fi2, &sl2)) c.adv = fs.fonts[fi2].glyphs[sl2].adv * c.size / fs.fonts[fi2].point;
            }
            if (c.bold) c.adv += 0.07f * c.size;  // TMP boldSpacing 7 * em/100
            if (!cs.empty() && cs.back().font == c.font && c.font >= 0) {
                const Kern* k = fs.fonts[c.font].kern(cs.back().slot, c.slot);
                if (k) cs.back().adv += k->aadv * c.size / fs.fonts[c.font].point;
            }
        }
        cs.push_back(c);
    }
    // 2. break into lines
    struct Line { size_t a, b; float w; float size; int align; };
    std::vector<Line> lines;
    float maxW = st.wrap ? st.maxWidth : 0;
    size_t a = 0;
    while (a <= cs.size()) {
        float x = 0;
        size_t i = a, lastBreak = (size_t)-1;
        bool hard = false;
        for (; i < cs.size(); i++) {
            if (cs[i].cp == '\n') { hard = true; break; }
            if (maxW > 0 && x + cs[i].adv > maxW + 0.01f && i > a && cs[i].cp != ' ') {
                if (lastBreak != (size_t)-1) i = lastBreak;
                break;
            }
            x += cs[i].adv;
            if (cs[i].cp == ' ') lastBreak = i + 1;
            else if (is_cjk(cs[i].cp) || (i + 1 < cs.size() && is_cjk(cs[i + 1].cp))) lastBreak = i + 1;
        }
        Line L;
        L.a = a;
        L.b = i;
        // trailing spaces do not count for alignment (TMP ignores them for the line width)
        size_t tb = i;
        while (tb > a && cs[tb - 1].cp == ' ') tb--;
        L.w = 0;
        L.size = 0;
        for (size_t k = a; k < tb; k++) { L.w += cs[k].adv; L.size = std::max(L.size, cs[k].size); }
        if (L.size == 0) L.size = (i < cs.size()) ? cs[i].size : (cs.empty() ? st.size : cs.back().size);
        L.align = a < cs.size() ? cs[a].align : align;
        lines.push_back(L);
        if (i >= cs.size()) break;
        a = hard ? i + 1 : i;
        while (!hard && a < cs.size() && cs[a].cp == ' ') a++;  // a wrapped line does not start with spaces
        if (hard && a == cs.size()) {  // text ending in \n still has an (empty) last line
            Line E = {a, a, 0, cs.back().size, cs.back().align};
            lines.push_back(E);
            break;
        }
    }
    // 3. place glyphs
    float top = 0;
    float boxW = maxW > 0 ? maxW : 0;
    for (size_t li = 0; li < lines.size(); li++) boxW = std::max(boxW, maxW > 0 ? maxW : lines[li].w);
    for (size_t li = 0; li < lines.size(); li++) {
        const Line& L = lines[li];
        float baseline = top + f0.ascent * L.size / f0.point;
        float x = L.align == ALIGN_CENTER ? (boxW - L.w) * 0.5f : L.align == ALIGN_RIGHT ? boxW - L.w : 0;
        for (size_t k = L.a; k < L.b; k++) {
            const Ch& c = cs[k];
            if (c.font >= 0) {
                const Font& f = fs.fonts[c.font];
                const Glyph& g = f.glyphs[c.slot];
                float s = c.size / f.point;
                if (g.rw > 0 && g.rh > 0) {
                    PlacedGlyph p;
                    p.font = c.font;
                    p.slot = c.slot;
                    p.x = x + g.bx * s;
                    p.y = baseline - g.by * s;
                    p.w = g.rw * s;
                    p.h = g.rh * s;
                    p.color = c.color;
                    p.bold = c.bold;
                    out->glyphs.push_back(p);
                }
            }
            x += c.adv;
        }
        out->width = std::max(out->width, L.w);
        top += f0.lineHeight * L.size / f0.point;
    }
    out->height = top;
    out->lines = (int)lines.size();
}

} // namespace mdd_ui
