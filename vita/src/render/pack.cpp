#include "pack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MDD_HAVE_PNG
#include <png.h>
#endif

namespace mdd_render {
namespace {

// Minimal JSON reader: enough for sprites.json (objects, arrays, numbers, strings, bool/null).
struct J {
    enum T { NUL, NUM, STR, ARR, OBJ } t = NUL;
    double n = 0;
    std::string s;
    std::vector<J> a;
    std::vector<std::pair<std::string, J> > o;
    const J* get(const char* k) const {
        for (size_t i = 0; i < o.size(); i++) if (o[i].first == k) return &o[i].second;
        return nullptr;
    }
};

struct Parser {
    const char* p; const char* e; bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool lit(const char* w) { size_t n = strlen(w); if ((size_t)(e - p) >= n && !memcmp(p, w, n)) { p += n; return true; } return false; }
    std::string str() {
        std::string r; p++;  // opening quote
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                p++;
                switch (*p) {
                case 'n': r += '\n'; break;
                case 't': r += '\t'; break;
                case 'r': r += '\r'; break;
                case 'u': {  // BMP code point -> utf-8
                    unsigned c = 0;
                    for (int i = 1; i <= 4 && p + i < e; i++) { char h = p[i]; c = c * 16 + (h <= '9' ? h - '0' : (h | 32) - 'a' + 10); }
                    p += 4;
                    if (c < 0x80) r += (char)c;
                    else if (c < 0x800) { r += (char)(0xC0 | (c >> 6)); r += (char)(0x80 | (c & 63)); }
                    else { r += (char)(0xE0 | (c >> 12)); r += (char)(0x80 | ((c >> 6) & 63)); r += (char)(0x80 | (c & 63)); }
                    break; }
                default: r += *p;
                }
                p++;
            } else r += *p++;
        }
        if (p < e) p++; else ok = false;
        return r;
    }
    J val() {
        J v; ws();
        if (p >= e) { ok = false; return v; }
        if (*p == '{') {
            v.t = J::OBJ; p++; ws();
            if (p < e && *p == '}') { p++; return v; }
            while (ok) {
                ws(); if (p >= e || *p != '"') { ok = false; break; }
                std::string k = str(); ws();
                if (p >= e || *p != ':') { ok = false; break; }
                p++; v.o.push_back(std::make_pair(k, val())); ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == '}') { p++; break; }
                ok = false;
            }
        } else if (*p == '[') {
            v.t = J::ARR; p++; ws();
            if (p < e && *p == ']') { p++; return v; }
            while (ok) {
                v.a.push_back(val()); ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == ']') { p++; break; }
                ok = false;
            }
        } else if (*p == '"') { v.t = J::STR; v.s = str(); }
        else if (lit("true")) { v.t = J::NUM; v.n = 1; }
        else if (lit("false") || lit("null")) { v.t = J::NUL; }
        else {
            char* end; v.n = strtod(p, &end);
            if (end == p) ok = false; else { v.t = J::NUM; p = end; }
        }
        return v;
    }
};

double num(const J* j, double d = 0) { return j && j->t == J::NUM ? j->n : d; }
double arrnum(const J* j, size_t i, double d = 0) { return j && j->t == J::ARR && i < j->a.size() ? num(&j->a[i], d) : d; }

} // namespace

bool parse_index(const std::string& json, Pack* out, std::string* err) {
    Parser ps; ps.p = json.data(); ps.e = json.data() + json.size();
    J root = ps.val();
    if (!ps.ok || root.t != J::OBJ) { if (err) *err = "sprites.json: parse error"; return false; }
    const J* at = root.get("atlases"); const J* sp = root.get("sprites");
    if (!at || at->t != J::ARR || !sp || sp->t != J::ARR) { if (err) *err = "sprites.json: missing atlases/sprites"; return false; }
    out->atlases.clear(); out->sprites.clear(); out->byName.clear();
    for (size_t i = 0; i < at->a.size(); i++) {
        const J& a = at->a[i]; const J* f = a.get("file");
        AtlasInfo ai; ai.file = f ? f->s : ""; ai.w = (int)num(a.get("w")); ai.h = (int)num(a.get("h"));
        out->atlases.push_back(ai);
    }
    for (size_t i = 0; i < sp->a.size(); i++) {
        const J& s = sp->a[i]; const J* nm = s.get("name");
        SpriteInfo si;
        si.name = nm ? nm->s : "";
        si.atlas = (int)num(s.get("atlas"), -1);
        si.x = (int)num(s.get("x")); si.y = (int)num(s.get("y")); si.w = (int)num(s.get("w")); si.h = (int)num(s.get("h"));
        si.pivotX = (float)arrnum(s.get("pivot"), 0, 0.5); si.pivotY = (float)arrnum(s.get("pivot"), 1, 0.5);
        si.ppu = (float)num(s.get("ppu"), 100); si.offX = (float)arrnum(s.get("offset"), 0); si.offY = (float)arrnum(s.get("offset"), 1);
        for (int b = 0; b < 4; b++) si.border[b] = (float)arrnum(s.get("border"), b);
        if (si.atlas < 0 || si.atlas >= (int)out->atlases.size() || si.w <= 0 || si.h <= 0) { if (err) *err = "bad sprite " + si.name; return false; }
        out->byName[si.name] = (int)out->sprites.size();
        out->sprites.push_back(si);
    }
    return true;
}

bool Pack::load_index(const char* packDir, std::string* err) {
    dir = packDir;
    if (!dir.empty() && dir[dir.size() - 1] != '/' && dir[dir.size() - 1] != ':') dir += '/';
    std::string path = dir + "sprites.json";
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { if (err) *err = "cannot open " + path; return false; }
    std::string txt; char buf[16384]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) txt.append(buf, n);
    fclose(f);
    return parse_index(txt, this, err);
}

int Pack::find(const char* name) const {
    std::map<std::string, int>::const_iterator it = byName.find(name);
    return it == byName.end() ? -1 : it->second;
}

bool load_png(const char* path, Image* out, std::string* err) {
#ifdef MDD_HAVE_PNG
    FILE* f = fopen(path, "rb");
    if (!f) { if (err) *err = std::string("cannot open ") + path; return false; }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!png || !info) {
        fclose(f); if (png) png_destroy_read_struct(&png, nullptr, nullptr);
        if (err) *err = "libpng init";
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr); fclose(f);
        if (err) *err = std::string("png decode failed: ") + path;
        return false;
    }
    png_init_io(png, f);
    png_read_info(png, info);
    png_uint_32 w, h; int bd, ct;
    png_get_IHDR(png, info, &w, &h, &bd, &ct, nullptr, nullptr, nullptr);
    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    out->w = (int)w; out->h = (int)h;
    out->rgba.assign((size_t)w * h * 4, 0);
    std::vector<png_bytep> rows(h);
    for (png_uint_32 y = 0; y < h; y++) rows[y] = &out->rgba[(size_t)y * w * 4];
    png_read_image(png, &rows[0]);
    png_destroy_read_struct(&png, &info, nullptr);
    fclose(f);
    return true;
#else
    (void)path; (void)out;
    if (err) *err = "built without libpng";
    return false;
#endif
}

} // namespace mdd_render
