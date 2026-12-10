#include "pyjson.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace x360conv {

PyJson& PyJson::Set(const std::string& k, const PyJson& v) {
    for (size_t n = 0; n < kv.size(); n++)
        if (kv[n].first == k) { kv[n].second = v; return kv[n].second; }
    kv.push_back(std::make_pair(k, v));
    return kv.back().second;
}

std::string PyFloatRepr(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-Infinity" : "Infinity";
    std::string sign = std::signbit(v) ? "-" : "";
    double a = std::fabs(v);
    if (a == 0) return sign + "0.0";
    // Shortest round-trip digits (= Python's repr, David Gay mode 0).
    char buf[64];
    std::string digits;
    int exp10 = 0;
    for (int p = 1; p <= 17; p++) {
        snprintf(buf, sizeof buf, "%.*e", p - 1, a);
        if (strtod(buf, nullptr) != a && p < 17) continue;
        char* e = strchr(buf, 'e');
        exp10 = atoi(e + 1);
        for (char* c = buf; c < e; c++) if (*c >= '0' && *c <= '9') digits += *c;
        break;
    }
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    int decpt = exp10 + 1;
    int nd = (int)digits.size();
    std::string out;
    if (decpt <= -4 || decpt > 16) {
        out = digits.substr(0, 1);
        if (nd > 1) out += "." + digits.substr(1);
        int e = decpt - 1;
        snprintf(buf, sizeof buf, "e%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
        out += buf;
    } else if (decpt <= 0) {
        out = "0." + std::string((size_t)-decpt, '0') + digits;
    } else if (decpt >= nd) {
        out = digits + std::string((size_t)(decpt - nd), '0') + ".0";
    } else {
        out = digits.substr(0, (size_t)decpt) + "." + digits.substr((size_t)decpt);
    }
    return sign + out;
}

static void putStr(std::string* o, const std::string& s, bool ensure_ascii) {
    *o += '"';
    for (size_t k = 0; k < s.size(); k++) {
        unsigned char c = (unsigned char)s[k];
        switch (c) {
            case '"': *o += "\\\""; continue;
            case '\\': *o += "\\\\"; continue;
            case '\n': *o += "\\n"; continue;
            case '\r': *o += "\\r"; continue;
            case '\t': *o += "\\t"; continue;
            case '\b': *o += "\\b"; continue;
            case '\f': *o += "\\f"; continue;
            default: break;
        }
        char buf[16];
        if (c < 0x20 || (c == 0x7F && ensure_ascii)) { snprintf(buf, sizeof buf, "\\u%04x", c); *o += buf; continue; }
        if (c < 0x80 || !ensure_ascii) { *o += (char)c; continue; }
        // ensure_ascii: decode UTF-8, write \uXXXX (surrogate pairs above the BMP)
        unsigned cp = 0;
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        cp = c & (n == 3 ? 7 : n == 2 ? 15 : 31);
        for (int j = 0; j < n && k + 1 < s.size(); j++) cp = (cp << 6) | ((unsigned char)s[++k] & 63);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            snprintf(buf, sizeof buf, "\\u%04x\\u%04x", 0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
        } else {
            snprintf(buf, sizeof buf, "\\u%04x", cp);
        }
        *o += buf;
    }
    *o += '"';
}

static void dump(std::string* o, const PyJson& v, int indent, int level, bool sort_keys, bool ascii) {
    switch (v.t) {
        case PyJson::Null: *o += "null"; return;
        case PyJson::Int: *o += std::to_string((long long)v.i); return;
        case PyJson::Float: *o += PyFloatRepr(v.f); return;
        case PyJson::Str: putStr(o, v.s, ascii); return;
        default: break;
    }
    const bool list = v.t == PyJson::List;
    size_t n = list ? v.items.size() : v.kv.size();
    if (n == 0) { *o += list ? "[]" : "{}"; return; }
    std::vector<size_t> order(n);
    for (size_t k = 0; k < n; k++) order[k] = k;
    if (!list && sort_keys)
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return v.kv[a].first < v.kv[b].first; });
    *o += list ? '[' : '{';
    std::string nl = indent >= 0 ? "\n" + std::string((size_t)(indent * (level + 1)), ' ') : "";
    for (size_t k = 0; k < n; k++) {
        if (k) *o += ',';
        *o += nl;
        if (list) {
            dump(o, v.items[order[k]], indent, level + 1, sort_keys, ascii);
        } else {
            putStr(o, v.kv[order[k]].first, ascii);
            *o += indent >= 0 ? ": " : ":";
            dump(o, v.kv[order[k]].second, indent, level + 1, sort_keys, ascii);
        }
    }
    if (indent >= 0) *o += "\n" + std::string((size_t)(indent * level), ' ');
    *o += list ? ']' : '}';
}

std::string PyJsonDump(const PyJson& v, int indent, bool sort_keys, bool ensure_ascii) {
    std::string o;
    dump(&o, v, indent, 0, sort_keys, ensure_ascii);
    return o;
}

}  // namespace x360conv
