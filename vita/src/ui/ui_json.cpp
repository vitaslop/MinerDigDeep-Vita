// Minimal JSON reader (see ui_json.h).
#include "ui_json.h"
#include "ui_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mdd_ui {

const JVal* JVal::get(const char* key) const {
    if (type != OBJ) return 0;
    for (size_t i = 0; i < obj.size(); i++) if (obj[i].first == key) return &obj[i].second;
    return 0;
}

namespace {
struct P {
    const std::string& s;
    size_t i;
    std::string err;
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++; }
    bool fail(const char* m) { if (err.empty()) { char b[64]; snprintf(b, sizeof b, "%s at %u", m, (unsigned)i); err = b; } return false; }
    bool str(std::string* o) {
        if (s[i] != '"') return fail("expected string");
        i++;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { *o += c; continue; }
            if (i >= s.size()) return fail("bad escape");
            char e = s[i++];
            switch (e) {
            case 'n': *o += '\n'; break;
            case 't': *o += '\t'; break;
            case 'r': *o += '\r'; break;
            case 'b': *o += '\b'; break;
            case 'f': *o += '\f'; break;
            case 'u': {
                if (i + 4 > s.size()) return fail("bad \\u");
                uint32_t cp = (uint32_t)strtoul(s.substr(i, 4).c_str(), 0, 16);
                i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    uint32_t lo = (uint32_t)strtoul(s.substr(i + 2, 4).c_str(), 0, 16);
                    i += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8_append(*o, cp);
                break;
            }
            default: *o += e;
            }
        }
        if (i >= s.size()) return fail("unterminated string");
        i++;
        return true;
    }
    bool val(JVal* v, int depth) {
        if (depth > 64) return fail("too deep");
        ws();
        if (i >= s.size()) return fail("unexpected end");
        char c = s[i];
        if (c == '{') {
            v->type = JVal::OBJ;
            i++;
            ws();
            if (i < s.size() && s[i] == '}') { i++; return true; }
            for (;;) {
                ws();
                std::pair<std::string, JVal> kv;
                if (!str(&kv.first)) return false;
                ws();
                if (i >= s.size() || s[i] != ':') return fail("expected :");
                i++;
                if (!val(&kv.second, depth + 1)) return false;
                v->obj.push_back(kv);
                ws();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == '}') { i++; return true; }
                return fail("expected , or }");
            }
        }
        if (c == '[') {
            v->type = JVal::ARR;
            i++;
            ws();
            if (i < s.size() && s[i] == ']') { i++; return true; }
            for (;;) {
                v->arr.push_back(JVal());
                if (!val(&v->arr.back(), depth + 1)) return false;
                ws();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == ']') { i++; return true; }
                return fail("expected , or ]");
            }
        }
        if (c == '"') { v->type = JVal::STR; return str(&v->str); }
        if (s.compare(i, 4, "true") == 0) { v->type = JVal::BOOL; v->b = true; i += 4; return true; }
        if (s.compare(i, 5, "false") == 0) { v->type = JVal::BOOL; i += 5; return true; }
        if (s.compare(i, 4, "null") == 0) { v->type = JVal::NUL; i += 4; return true; }
        char* end = 0;
        v->num = strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) return fail("bad value");
        v->type = JVal::NUM;
        i = end - s.c_str();
        return true;
    }
};
} // namespace

bool json_parse(const std::string& text, JVal* out, std::string* err) {
    P p = {text, 0, std::string()};
    *out = JVal();
    bool ok = p.val(out, 0);
    if (!ok && err) *err = p.err;
    return ok;
}

bool json_load(const std::string& path, JVal* out, std::string* err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { if (err) *err = "cannot open " + path; return false; }
    std::string t;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) t.append(buf, n);
    fclose(f);
    return json_parse(t, out, err);
}

} // namespace mdd_ui
