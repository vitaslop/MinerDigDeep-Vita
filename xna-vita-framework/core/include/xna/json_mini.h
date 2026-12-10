// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/json_mini.h (copied; includes rewritten to <xna/...>).
// Minimal JSON reader for the pack360 manifest and font files (objects, arrays, numbers, strings with \u escapes, bool, null).
#pragma once
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace xna {
namespace json {

struct Value {
    enum Type { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> a;
    std::map<std::string, Value> o;
    const Value* get(const std::string& k) const {
        if (t != Obj) return nullptr;
        std::map<std::string, Value>::const_iterator it = o.find(k);
        return it == o.end() ? nullptr : &it->second;
    }
    double num(double def = 0) const { return t == Num ? n : def; }
    std::string str() const { return t == Str ? s : std::string(); }
};

class Parser {
public:
    Parser(const char* p, size_t n) : p_(p), e_(p + n) {}
    bool parse(Value* out) { ws(); bool ok = value(out); ws(); return ok && ok_ && p_ == e_; }
private:
    const char* p_;
    const char* e_;
    bool ok_ = true;
    void ws() { while (p_ < e_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) p_++; }
    bool lit(const char* w) {
        const char* q = p_;
        while (*w) { if (q >= e_ || *q != *w) return false; q++; w++; }
        p_ = q;
        return true;
    }
    static void utf8(std::string* s, unsigned cp) {
        if (cp < 0x80) *s += (char)cp;
        else if (cp < 0x800) { *s += (char)(0xC0 | (cp >> 6)); *s += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { *s += (char)(0xE0 | (cp >> 12)); *s += (char)(0x80 | ((cp >> 6) & 63)); *s += (char)(0x80 | (cp & 63)); }
        else { *s += (char)(0xF0 | (cp >> 18)); *s += (char)(0x80 | ((cp >> 12) & 63)); *s += (char)(0x80 | ((cp >> 6) & 63)); *s += (char)(0x80 | (cp & 63)); }
    }
    bool hex4(unsigned* v) {
        if (e_ - p_ < 4) return false;
        unsigned r = 0;
        for (int i = 0; i < 4; i++) {
            char c = *p_++;
            r <<= 4;
            if (c >= '0' && c <= '9') r |= c - '0';
            else if (c >= 'a' && c <= 'f') r |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') r |= c - 'A' + 10;
            else return false;
        }
        *v = r;
        return true;
    }
    bool str(std::string* out) {
        if (p_ >= e_ || *p_ != '"') return false;
        p_++;
        while (p_ < e_ && *p_ != '"') {
            char c = *p_++;
            if (c != '\\') { *out += c; continue; }
            if (p_ >= e_) return false;
            char d = *p_++;
            switch (d) {
            case 'n': *out += '\n'; break;
            case 'r': *out += '\r'; break;
            case 't': *out += '\t'; break;
            case 'b': *out += '\b'; break;
            case 'f': *out += '\f'; break;
            case 'u': {
                unsigned cp;
                if (!hex4(&cp)) return false;
                if (cp >= 0xD800 && cp < 0xDC00 && e_ - p_ >= 6 && p_[0] == '\\' && p_[1] == 'u') {
                    p_ += 2;
                    unsigned lo;
                    if (!hex4(&lo)) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(out, cp);
                break;
            }
            default: *out += d; break;  // " \ /
            }
        }
        if (p_ >= e_) return false;
        p_++;
        return true;
    }
    bool value(Value* v) {
        if (p_ >= e_) return false;
        char c = *p_;
        if (c == '{') {
            p_++; v->t = Value::Obj; ws();
            if (p_ < e_ && *p_ == '}') { p_++; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(&k)) return false;
                ws();
                if (p_ >= e_ || *p_++ != ':') return false;
                ws();
                if (!value(&v->o[k])) return false;
                ws();
                if (p_ >= e_) return false;
                if (*p_ == ',') { p_++; continue; }
                if (*p_ == '}') { p_++; return true; }
                return false;
            }
        }
        if (c == '[') {
            p_++; v->t = Value::Arr; ws();
            if (p_ < e_ && *p_ == ']') { p_++; return true; }
            for (;;) {
                ws();
                v->a.push_back(Value());
                if (!value(&v->a.back())) return false;
                ws();
                if (p_ >= e_) return false;
                if (*p_ == ',') { p_++; continue; }
                if (*p_ == ']') { p_++; return true; }
                return false;
            }
        }
        if (c == '"') { v->t = Value::Str; return str(&v->s); }
        if (lit("true")) { v->t = Value::Bool; v->b = true; return true; }
        if (lit("false")) { v->t = Value::Bool; v->b = false; return true; }
        if (lit("null")) { v->t = Value::Null; return true; }
        char* endp = nullptr;
        double d = strtod(p_, &endp);
        if (endp == p_ || endp > e_) return false;
        v->t = Value::Num; v->n = d; p_ = endp;
        return true;
    }
};

inline bool Parse(const std::string& text, Value* out) { Parser p(text.data(), text.size()); return p.parse(out); }

}  // namespace json
}  // namespace xna
