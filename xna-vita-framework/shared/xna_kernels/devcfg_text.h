// FW: devmenu save (origin: new, cards FW-DEVMENU-PERSIST / FW-DEVMENU-FLOAT)
// Text side of dev_tuning.cfg for both dev menus: find a key's text, merge changed rows into the old file, exact decimals held as
// integer units of 10^-decimals. No allocation, no I/O. Line rules match devtune::Table::Parse ('#'/';' comments, last duplicate wins).
#pragma once
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace xk {

const int kDevCfgMaxDecimals = 6;

inline bool DevCfgSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

// Splits text[a, b) into trimmed key and value ranges; false for blanks, comments and lines without key, '=' or value.
inline bool DevCfgSplit(const char* t, size_t a, size_t b, size_t* k0, size_t* k1, size_t* v0, size_t* v1) {
    while (a < b && DevCfgSpace(t[a])) a++;
    while (b > a && DevCfgSpace(t[b - 1])) b--;
    if (a >= b || t[a] == '#' || t[a] == ';') return false;
    size_t eq = a;
    while (eq < b && t[eq] != '=') eq++;
    if (eq >= b) return false;
    size_t ke = eq, vs = eq + 1;
    while (ke > a && DevCfgSpace(t[ke - 1])) ke--;
    while (vs < b && DevCfgSpace(t[vs])) vs++;
    if (ke == a || vs >= b) return false;
    *k0 = a; *k1 = ke; *v0 = vs; *v1 = b;
    return true;
}

// A name that survives a write and re-read as a key.
inline bool DevCfgKeyOk(const char* k) {
    if (!k || !*k || *k == '#' || *k == ';' || DevCfgSpace(*k) || DevCfgSpace(k[strlen(k) - 1])) return false;
    for (; *k; k++) if (*k == '=' || *k == '\n' || *k == '\r') return false;
    return true;
}

// Value text of key (last duplicate wins). false = absent or longer than out.
inline bool DevCfgFind(const char* text, size_t len, const char* key, char* out, size_t outN) {
    const size_t kl = strlen(key);
    bool found = false;
    for (size_t p = 0; p < len;) {
        size_t e = p, k0, k1, v0, v1;
        while (e < len && text[e] != '\n') e++;
        if (DevCfgSplit(text, p, e, &k0, &k1, &v0, &v1) && k1 - k0 == kl && !memcmp(text + k0, key, kl)) {
            found = v1 - v0 < outN;
            if (found) { memcpy(out, text + v0, v1 - v0); out[v1 - v0] = 0; }
        }
        p = e + 1;
    }
    return found;
}

// Old file text with keys[i] set to vals[i]: comments, order and other keys stay, missing keys go at the end.
// Returns the new length (out is terminated), 0 when it does not fit in cap: the caller must then leave the file alone.
inline size_t DevCfgMerge(const char* old, size_t len, const char* const* keys, const char* const* vals, int n, char* out, size_t cap) {
    size_t w = 0;
    bool fits = cap > 0;
    auto put = [&](const char* s, size_t l) {
        if (!fits || l >= cap - w) { fits = false; return; }
        memcpy(out + w, s, l);
        w += l;
    };
    for (size_t p = 0; p < len;) {
        size_t e = p, k0, k1, v0, v1;
        while (e < len && old[e] != '\n') e++;
        const size_t next = e < len ? e + 1 : e;
        int hit = -1;
        if (DevCfgSplit(old, p, e, &k0, &k1, &v0, &v1))
            for (int i = 0; i < n && hit < 0; i++)
                if (strlen(keys[i]) == k1 - k0 && !memcmp(old + k0, keys[i], k1 - k0)) hit = i;
        if (hit < 0) put(old + p, next - p);
        else { put(old + p, v0 - p); put(vals[hit], strlen(vals[hit])); put(old + v1, next - v1); }
        p = next;
    }
    for (int i = 0; i < n; i++) {
        bool have = false;
        for (size_t p = 0; p < len && !have;) {
            size_t e = p, k0, k1, v0, v1;
            while (e < len && old[e] != '\n') e++;
            have = DevCfgSplit(old, p, e, &k0, &k1, &v0, &v1) && strlen(keys[i]) == k1 - k0 && !memcmp(old + k0, keys[i], k1 - k0);
            p = e + 1;
        }
        if (have) continue;
        if (w && out[w - 1] != '\n') put("\n", 1);
        put(keys[i], strlen(keys[i])); put("=", 1); put(vals[i], strlen(vals[i])); put("\n", 1);
    }
    if (!fits) return 0;
    out[w] = 0;
    return w;
}

inline int DevCfgClampDecimals(int d) { return d < 0 ? 0 : d > kDevCfgMaxDecimals ? kDevCfgMaxDecimals : d; }
inline int DevCfgPow10(int d) { int p = 1; for (d = DevCfgClampDecimals(d); d > 0; d--) p *= 10; return p; }

inline int DevCfgFromFloat(float f, int decimals) {
    const double d = (double)f * DevCfgPow10(decimals);
    if (!(d == d)) return 0;   // NaN
    if (d >= 2000000000.0) return 2000000000;
    if (d <= -2000000000.0) return -2000000000;
    return (int)(d < 0 ? d - 0.5 : d + 0.5);
}
inline float DevCfgToFloat(int units, int decimals) { return (float)((double)units / DevCfgPow10(decimals)); }

inline void DevCfgFormat(int units, int decimals, char* out, size_t outN) {
    const int dec = DevCfgClampDecimals(decimals);
    const unsigned p = (unsigned)DevCfgPow10(dec), u = units < 0 ? 0u - (unsigned)units : (unsigned)units;
    if (dec == 0) snprintf(out, outN, "%s%u", units < 0 ? "-" : "", u);
    else snprintf(out, outN, "%s%u.%0*u", units < 0 ? "-" : "", u / p, dec, u % p);
}

// "[+-]digits[.digits]" to units; digits past `decimals` round half away from zero. false = anything else, or out of int range.
inline bool DevCfgParse(const char* s, int decimals, int* out) {
    const int dec = DevCfgClampDecimals(decimals);
    const bool neg = *s == '-';
    if (*s == '-' || *s == '+') s++;
    long long v = 0;
    int frac = -1, digits = 0;
    bool up = false;
    for (; *s; s++) {
        if (*s == '.' && frac < 0) { frac = 0; continue; }
        if (*s < '0' || *s > '9') return false;
        digits++;
        if (frac >= dec) { if (frac == dec) up = *s >= '5'; frac = dec + 1; continue; }
        v = v * 10 + (*s - '0');
        if (v > 2147483647LL) return false;
        if (frac >= 0) frac++;
    }
    if (!digits) return false;
    for (int i = frac < 0 ? 0 : frac; i < dec; i++) v *= 10;
    if (up) v++;
    if (v > 2147483647LL) return false;
    *out = (int)(neg ? -v : v);
    return true;
}

}  // namespace xk
