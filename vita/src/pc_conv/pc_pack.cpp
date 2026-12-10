// convert_pc_game: port of convert_raw.py main + convert.py/convert_ui.py cores (card L2j4).
// GAME: pack layout of Miner Dig Deep (atlases, strings, fonts, ui.json, particles.txt).
#include "pc_pack.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "../x360/conv/pyjson.h"
#include "fsb_vorbis.h"
#include "pc_game.h"
#include "pc_png.h"

using x360conv::PyJson;
using x360conv::PyJsonDump;
using namespace pcconv;

namespace {

const int kAtlas = 2048;

bool Fail(std::string* e, const std::string& m) {
    if (e) *e = m;
    return false;
}

bool MkDir(const std::string& p) { return mkdir(p.c_str(), 0777) == 0 || errno == EEXIST; }

bool WriteFile(const std::string& p, const void* d, size_t n) {
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return false;
    bool ok = n == 0 || fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}
bool WriteText(const std::string& p, const std::string& s) { return WriteFile(p, s.data(), s.size()); }

struct Progress {
    ProgressCb cb;
    void* user;
    void Step(const char* stage, int done, int total) const { if (cb) cb(stage, done, total, user); }
};

bool Engine(const std::string& n) {
    static const char* k[] = {"UISprite", "Background", "InputFieldBackground", "Knob", "Checkmark", "DropdownArrow", "UIMask"};
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (n == k[i]) return true;
    return false;
}

void Utf8Decode(const std::string& s, std::set<uint32_t>* out) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp = c;
        size_t n = 1;
        if (c >= 0xF0 && i + 3 < s.size() + 0) { cp = c & 7; n = 4; }
        else if (c >= 0xE0) { cp = c & 15; n = 3; }
        else if (c >= 0xC0) { cp = c & 31; n = 2; }
        if (n > 1) {
            if (i + n > s.size()) { n = 1; cp = c; }
            else for (size_t k = 1; k < n; k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 63);
        }
        out->insert(cp);
        i += n;
    }
}

void Utf8Put(uint32_t cp, std::string* o) {
    if (cp < 0x80) *o += (char)cp;
    else if (cp < 0x800) { *o += (char)(0xC0 | cp >> 6); *o += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { *o += (char)(0xE0 | cp >> 12); *o += (char)(0x80 | ((cp >> 6) & 63)); *o += (char)(0x80 | (cp & 63)); }
    else { *o += (char)(0xF0 | cp >> 18); *o += (char)(0x80 | ((cp >> 12) & 63)); *o += (char)(0x80 | ((cp >> 6) & 63)); *o += (char)(0x80 | (cp & 63)); }
}

PyJson JI(int64_t v) { return PyJson::MakeInt(v); }
PyJson JF(double v) { return PyJson::MakeFloat(v); }
PyJson JS(const std::string& v) { return PyJson::MakeStr(v); }
PyJson JFList(const double* v, int n) {
    PyJson l = PyJson::MakeList();
    for (int i = 0; i < n; i++) l.Add(JF(v[i]));
    return l;
}

// One decoded texture kept at a time.
struct TexCache {
    Game* g;
    Key key;
    bool have;
    TexInfo info;
    std::vector<uint8_t> px;
    explicit TexCache(Game* gg) : g(gg), have(false) {}
    bool Get(const Ref& t, std::string* err) {
        Key k = KeyOf(t);
        if (have && k == key) return true;
        Clear();
        if (!g->ReadTexInfo(t, &info, err) || !g->LoadTexRgba(t, info, &px, err)) return false;
        key = k;
        have = true;
        return true;
    }
    void Clear() {
        have = false;
        std::vector<uint8_t>().swap(px);
    }
};

struct Item {
    int bx, by, bw, bh;
    int atlas, ax, ay;
};
struct Atl {
    int x, y, sh, w;
    bool solo;
    std::vector<int> place;
};

// ---- TMP font assets ----
struct TG { uint32_t index; float w, h, bx, by, adv; int32_t x, y, rw, rh; };
struct TK { uint32_t g1, g2; float v[6]; };
struct Tmp {
    std::string name;
    float point, line, asc, desc, padding;
    int aw, ah;
    std::vector<TG> glyphs;
    std::vector<std::pair<uint32_t, uint32_t> > chars;
    std::vector<TK> kerns;
    std::vector<Key> fallback;
    Ref atlas;
};

bool ReadTmp(Game& g, const Ref& o, Tmp* t, std::string* err) {
    std::vector<uint8_t> buf;
    Rd r;
    std::string nm;
    if (!g.OpenMono(o, &buf, &r, &nm, err)) return false;
    t->name = nm;
    r.i32(); r.pptr(); r.i32();
    r.str(); r.str(); r.pptr(); r.i32();
    r.str(); r.str();
    int32_t point = r.i32();
    r.f32();
    float fv[15];
    for (int i = 0; i < 15; i++) fv[i] = r.f32();
    t->point = (float)point;
    t->line = fv[0];
    t->asc = fv[1];
    t->desc = fv[5];
    for (int32_t n = r.count(48), i = 0; i < n && r.ok; i++) {
        TG gl;
        gl.index = r.u32();
        gl.w = r.f32(); gl.h = r.f32(); gl.bx = r.f32(); gl.by = r.f32(); gl.adv = r.f32();
        gl.x = r.i32(); gl.y = r.i32(); gl.rw = r.i32(); gl.rh = r.i32();
        r.f32();
        int32_t ai = r.i32();
        if (ai == 0) t->glyphs.push_back(gl);
    }
    for (int32_t n = r.count(16), i = 0; i < n && r.ok; i++) {
        int32_t et = r.i32();
        uint32_t u = r.u32(), gi = r.u32();
        r.f32();
        if (et == 1) t->chars.push_back(std::make_pair(u, gi));
    }
    std::vector<unityfs::PPtr> atl;
    for (int32_t n = r.count(12), i = 0; i < n && r.ok; i++) atl.push_back(r.pptr());
    r.i32();
    r.u8(); r.align();
    r.u8(); r.align();
    { int32_t c = r.count(16); r.skip((size_t)c * 16); }
    { int32_t c = r.count(16); r.skip((size_t)c * 16); }
    r.str();
    r.skip(80);
    r.pptr();
    t->aw = r.i32(); t->ah = r.i32();
    int32_t pad = r.i32();
    r.i32();
    t->padding = (float)pad;
    if (r.i32() != 0 && r.ok) return Fail(err, nm + ": legacy m_glyphInfoList not empty");
    if (r.i32() != 0 && r.ok) return Fail(err, nm + ": legacy kerning table not empty");
    for (int32_t n = r.count(44), i = 0; i < n && r.ok; i++) {
        TK k;
        k.g1 = r.u32();
        k.v[0] = r.f32(); k.v[1] = r.f32(); k.v[2] = r.f32(); r.f32();
        k.g2 = r.u32();
        k.v[3] = r.f32(); k.v[4] = r.f32(); k.v[5] = r.f32(); r.f32();
        r.i32();
        t->kerns.push_back(k);
    }
    for (int32_t n = r.count(12), i = 0; i < n && r.ok; i++) r.pptr();  // legacy fallbackFontAssets
    std::vector<unityfs::PPtr> fb;
    for (int32_t n = r.count(12), i = 0; i < n && r.ok; i++) fb.push_back(r.pptr());
    if (!r.ok) return Fail(err, nm + ": TMP_FontAsset layout mismatch");
    for (size_t i = 0; i < fb.size(); i++) {
        Ref f = g.ResolveRef(o.sf, fb[i]);
        if (f.ok()) t->fallback.push_back(KeyOf(f));
    }
    if (!atl.empty()) t->atlas = g.ResolveRef(o.sf, atl[0]);
    if (t->atlas.ok()) {
        TexInfo ti;
        if (!g.ReadTexInfo(t->atlas, &ti, err)) return false;
        if (ti.w != t->aw || ti.h != t->ah) return Fail(err, nm + ": TMP layout mismatch (atlas size)");
    }
    return true;
}

std::string Slug(const std::string& n) {
    std::string o;
    bool pend = false;
    for (size_t i = 0; i < n.size(); i++) {
        char c = n[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (ok) { if (pend && !o.empty()) o += '_'; pend = false; o += c; }
        else pend = true;
    }
    return o;
}

void PutF(std::vector<uint8_t>* o, float f) { uint8_t b[4]; memcpy(b, &f, 4); o->insert(o->end(), b, b + 4); }
void PutU32(std::vector<uint8_t>* o, uint32_t v) { for (int i = 0; i < 4; i++) o->push_back((uint8_t)(v >> (8 * i))); }
void PutU16(std::vector<uint8_t>* o, uint32_t v) { o->push_back((uint8_t)v); o->push_back((uint8_t)(v >> 8)); }

bool WriteFnt(const std::string& path, const Tmp& f, int* nchar, int* nkern, std::string* err) {
    std::map<uint32_t, int> slot;
    for (size_t i = 0; i < f.glyphs.size(); i++) slot[f.glyphs[i].index] = (int)i;
    std::vector<std::pair<uint32_t, uint32_t> > chars;
    for (size_t i = 0; i < f.chars.size(); i++) {
        std::map<uint32_t, int>::iterator it = slot.find(f.chars[i].second);
        if (it != slot.end()) chars.push_back(std::make_pair(f.chars[i].first, (uint32_t)it->second));
    }
    std::sort(chars.begin(), chars.end());
    std::vector<const TK*> ks;
    for (size_t i = 0; i < f.kerns.size(); i++)
        if (slot.count(f.kerns[i].g1) && slot.count(f.kerns[i].g2)) ks.push_back(&f.kerns[i]);
    std::vector<uint8_t> o;
    o.push_back('M'); o.push_back('D'); o.push_back('F'); o.push_back('1');
    PutF(&o, f.point); PutF(&o, f.line); PutF(&o, f.asc); PutF(&o, f.desc); PutF(&o, f.padding);
    PutU16(&o, (uint32_t)f.aw); PutU16(&o, (uint32_t)f.ah);
    PutU32(&o, (uint32_t)f.glyphs.size()); PutU32(&o, (uint32_t)chars.size()); PutU32(&o, (uint32_t)ks.size());
    for (size_t i = 0; i < f.glyphs.size(); i++) {
        const TG& g = f.glyphs[i];
        PutU32(&o, g.index);
        PutF(&o, g.w); PutF(&o, g.h); PutF(&o, g.bx); PutF(&o, g.by); PutF(&o, g.adv);
        PutU16(&o, (uint32_t)g.x); PutU16(&o, (uint32_t)(f.ah - (g.y + g.rh))); PutU16(&o, (uint32_t)g.rw); PutU16(&o, (uint32_t)g.rh);
    }
    for (size_t i = 0; i < chars.size(); i++) { PutU32(&o, chars[i].first); PutU32(&o, chars[i].second); }
    for (size_t i = 0; i < ks.size(); i++) {
        PutU32(&o, (uint32_t)slot[ks[i]->g1]);
        PutU32(&o, (uint32_t)slot[ks[i]->g2]);
        for (int k = 0; k < 6; k++) PutF(&o, ks[i]->v[k]);
    }
    *nchar = (int)chars.size();
    *nkern = (int)ks.size();
    if (!WriteFile(path, &o[0], o.size())) return Fail(err, "cannot write " + path);
    return true;
}

struct FileSink : fsbv::OggSink {
    FILE* f;
    uint64_t n;
    FileSink() : f(NULL), n(0) {}
    virtual bool Write(const uint8_t* d, size_t k) {
        n += k;
        return fwrite(d, 1, k, f) == k;
    }
};

bool IsOtto(const std::vector<uint8_t>& d) { return d.size() >= 4 && memcmp(&d[0], "OTTO", 4) == 0; }

// ---- stages ----

struct Ctx {
    Game g;
    std::string out;
    Progress prog;
    std::vector<SpriteRec> sprites;  // sorted by file
    std::map<Key, std::string> names;
    std::set<Key> font_tex;
    PyJson man;
};

bool PackSprites(Ctx& c, std::string* err) {
    Game& g = c.g;
    std::map<Key, TexInfo> tinfo;
    std::vector<Item> items;
    std::set<Key> used;
    for (size_t i = 0; i < c.sprites.size(); i++) {
        const SpriteRec& s = c.sprites[i];
        Key k = KeyOf(s.tex);
        std::map<Key, TexInfo>::iterator it = tinfo.find(k);
        if (it == tinfo.end()) {
            TexInfo ti;
            if (!g.ReadTexInfo(s.tex, &ti, err)) return false;
            it = tinfo.insert(std::make_pair(k, ti)).first;
        }
        int W = it->second.w, H = it->second.h;
        double x = s.rect[0], y = s.rect[1], w = s.rect[2], h = s.rect[3];
        int x0 = std::max(0, (int)floor(x + 1e-3));
        int x1 = std::min(W, (int)ceil(x + w - 1e-3));
        int ytop = std::max(0, H - (int)ceil(y + h - 1e-3));
        int ybot = std::min(H, H - (int)floor(y + 1e-3));
        Item t;
        t.bx = x0; t.by = ytop; t.bw = x1 - x0; t.bh = ybot - ytop;
        t.atlas = 0; t.ax = 0; t.ay = 0;
        items.push_back(t);
        used.insert(k);
    }
    std::vector<int> order(items.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
    struct Cmp {
        const std::vector<Item>* it;
        bool operator()(int a, int b) const {
            const Item& p = (*it)[a];
            const Item& q = (*it)[b];
            if (p.bh != q.bh) return p.bh > q.bh;
            return p.bw > q.bw;
        }
    } cmp;
    cmp.it = &items;
    std::stable_sort(order.begin(), order.end(), cmp);
    std::vector<Atl> atl;
    Atl fresh;
    fresh.x = fresh.y = fresh.sh = 0;
    fresh.w = kAtlas;
    fresh.solo = false;
    atl.push_back(fresh);
    for (size_t oi = 0; oi < order.size(); oi++) {
        int k = order[oi];
        int bw = items[k].bw, bh = items[k].bh, pw = bw + 2, ph = bh + 2;
        if (pw > kAtlas || ph > kAtlas) {
            Atl s;
            s.x = s.y = 0; s.sh = bh; s.w = bw; s.solo = true;
            s.place.push_back(k);
            atl.push_back(s);
            items[k].atlas = (int)atl.size() - 1;
            items[k].ax = items[k].ay = 0;
            atl.push_back(fresh);
            continue;
        }
        if (atl.back().x + pw > kAtlas) { atl.back().y += atl.back().sh; atl.back().x = 0; atl.back().sh = 0; }
        if (atl.back().y + ph > kAtlas) atl.push_back(fresh);
        Atl& a = atl.back();
        items[k].atlas = (int)atl.size() - 1;
        items[k].ax = a.x + 1;
        items[k].ay = a.y + 1;
        a.place.push_back(k);
        a.x += pw;
        a.sh = std::max(a.sh, ph);
    }
    std::vector<Atl> keep;
    for (size_t i = 0; i < atl.size(); i++)
        if (!atl[i].place.empty()) {
            for (size_t j = 0; j < atl[i].place.size(); j++) items[atl[i].place[j]].atlas = (int)keep.size();
            keep.push_back(atl[i]);
        }
    PyJson ainfo = PyJson::MakeList();
    TexCache tc(&g);
    for (size_t ai = 0; ai < keep.size(); ai++) {
        c.prog.Step("atlas", (int)ai, (int)keep.size());
        Atl& a = keep[ai];
        int hgt = a.y + a.sh, H2 = hgt;
        if (!a.solo) { H2 = 1; while (H2 < hgt) H2 *= 2; }
        std::vector<uint8_t> buf((size_t)a.w * (size_t)H2 * 4, 0);
        std::vector<int> pl = a.place;
        struct SrcLess {
            const std::vector<SpriteRec>* s;
            bool operator()(int p, int q) const { return KeyOf((*s)[p].tex) < KeyOf((*s)[q].tex); }
        } sl;
        sl.s = &c.sprites;
        std::stable_sort(pl.begin(), pl.end(), sl);
        for (size_t pi = 0; pi < pl.size(); pi++) {
            int k = pl[pi];
            const Item& it = items[k];
            if (it.bw <= 0 || it.bh <= 0) continue;
            if (!tc.Get(c.sprites[k].tex, err)) return false;
            size_t stride = (size_t)tc.info.w * 4;
            if ((size_t)(it.bx + it.bw) > (size_t)tc.info.w || (size_t)(it.by + it.bh) > (size_t)tc.info.h)
                return Fail(err, "sprite " + c.sprites[k].name + ": box outside texture");
            for (int dy = a.solo ? 0 : -1; dy < (a.solo ? it.bh : it.bh + 1); dy++) {
                const uint8_t* seg = &tc.px[(size_t)(it.by + std::min(std::max(dy, 0), it.bh - 1)) * stride + (size_t)it.bx * 4];
                size_t n = (size_t)it.bw * 4;
                if (a.solo) {
                    memcpy(&buf[(size_t)dy * (size_t)a.w * 4], seg, n);
                } else {
                    uint8_t* d = &buf[(size_t)(it.ay + dy) * (size_t)a.w * 4 + (size_t)(it.ax - 1) * 4];
                    memcpy(d, seg, 4);
                    memcpy(d + 4, seg, n);
                    memcpy(d + 4 + n, seg + n - 4, 4);
                }
            }
        }
        char fn[32];
        snprintf(fn, sizeof fn, "atlas_%d.png", (int)ai);
        PngOut png;
        if (!png.Open(c.out + "/" + fn, a.w, H2, 6, 6)) return Fail(err, std::string("cannot write ") + fn);
        for (int y = 0; y < H2; y++)
            if (!png.Row(&buf[(size_t)y * (size_t)a.w * 4])) return Fail(err, std::string("write failed ") + fn);
        if (!png.Close()) return Fail(err, std::string("write failed ") + fn);
        PyJson e = PyJson::MakeObj();
        e.Set("file", JS(fn)); e.Set("w", JI(a.w)); e.Set("h", JI(H2)); e.Set("bytes", JI((int64_t)png.bytes()));
        ainfo.Add(e);
    }
    tc.Clear();
    // sprite index (dedup '#n' in sprite order, sorted by name)
    std::vector<std::pair<std::string, PyJson> > index;
    std::map<std::string, int> seen;
    for (size_t i = 0; i < c.sprites.size(); i++) {
        const SpriteRec& s = c.sprites[i];
        std::string n = s.name;
        int cnt = ++seen[n];
        if (cnt > 1) { char b[16]; snprintf(b, sizeof b, "#%d", cnt); n += b; }
        c.names[KeyOf(s.self)] = n;
        PyJson e = PyJson::MakeObj();
        e.Set("name", JS(n));
        e.Set("atlas", JI(items[i].atlas)); e.Set("x", JI(items[i].ax)); e.Set("y", JI(items[i].ay));
        e.Set("w", JI(items[i].bw)); e.Set("h", JI(items[i].bh));
        e.Set("pivot", JFList(s.pivot, 2)); e.Set("ppu", JF(s.ppu));
        e.Set("offset", JFList(s.offset, 2)); e.Set("border", JFList(s.border, 4));
        index.push_back(std::make_pair(n, e));
    }
    std::stable_sort(index.begin(), index.end(), [](const std::pair<std::string, PyJson>& p, const std::pair<std::string, PyJson>& q) { return p.first < q.first; });
    PyJson sp = PyJson::MakeList();
    for (size_t i = 0; i < index.size(); i++) sp.Add(index[i].second);
    // loose textures
    if (!MkDir(c.out + "/textures")) return Fail(err, "cannot create textures/");
    std::vector<std::pair<std::string, Ref> > cand;
    std::vector<Ref> texs = g.Objects(CID_TEXTURE2D, false);
    for (size_t i = 0; i < texs.size(); i++) {
        TexInfo ti;
        if (!g.ReadTexInfo(texs[i], &ti, err)) return false;
        if (Engine(ti.name) || c.font_tex.count(KeyOf(texs[i])) || ti.name == "Font Texture") continue;
        cand.push_back(std::make_pair(FileName(ti.name) + ".png", texs[i]));
    }
    std::stable_sort(cand.begin(), cand.end(), [](const std::pair<std::string, Ref>& p, const std::pair<std::string, Ref>& q) { return p.first < q.first; });
    PyJson loose = PyJson::MakeList();
    for (size_t i = 0; i < cand.size(); i++) {
        c.prog.Step("textures", (int)i, (int)cand.size());
        if (used.count(KeyOf(cand[i].second))) continue;
        if (!tc.Get(cand[i].second, err)) return false;
        PngOut png;
        if (!png.Open(c.out + "/textures/" + cand[i].first, tc.info.w, tc.info.h, 6, 6)) return Fail(err, "cannot write " + cand[i].first);
        for (int y = 0; y < tc.info.h; y++)
            if (!png.Row(&tc.px[(size_t)y * (size_t)tc.info.w * 4])) return Fail(err, "write failed " + cand[i].first);
        if (!png.Close()) return Fail(err, "write failed " + cand[i].first);
        loose.Add(JS(cand[i].first));
    }
    tc.Clear();
    PyJson sj = PyJson::MakeObj();
    sj.Set("atlases", ainfo); sj.Set("sprites", sp); sj.Set("textures", loose);
    if (!WriteText(c.out + "/sprites.json", PyJsonDump(sj, -1, false, true))) return Fail(err, "cannot write sprites.json");
    c.man.Set("atlases", ainfo);
    c.man.Set("sprite_count", JI((int64_t)index.size()));
    c.man.Set("loose_textures", loose);
    return true;
}

struct Strings {
    std::vector<std::pair<int64_t, std::string> > keys;
    std::map<int64_t, std::string> keymap;                // id -> key (last wins)
    std::map<std::string, std::string> charsets;          // "<loc>.charset.txt" -> utf-8 text
};

bool PackStrings(Ctx& c, Strings* S, std::string* err) {
    Game& g = c.g;
    bool have_keys = false;
    std::vector<std::pair<std::string, std::map<int64_t, std::string> > > tables;
    std::vector<Ref> monos = g.Objects(CID_MONOBEHAVIOUR, true);
    for (size_t i = 0; i < monos.size(); i++) {
        Val d;
        if (!ReadTree(*monos[i].sf, *monos[i].o, &d, err)) return false;
        if (d.k != Val::DICT) continue;
        if (d.has("m_Entries") && d.has("m_TableCollectionName")) {
            S->keys.clear();
            const Val& e = d.at("m_Entries");
            for (size_t k = 0; k < e.size(); k++) S->keys.push_back(std::make_pair(e[k].at("m_Id").integer(), e[k].at("m_Key").s));
            have_keys = true;
        } else if (d.has("m_TableData") && d.has("m_Name") && d.at("m_Name").s.compare(0, 5, "Text_") == 0) {
            std::map<int64_t, std::string> m;
            const Val& e = d.at("m_TableData");
            for (size_t k = 0; k < e.size(); k++) m[e[k].at("m_Id").integer()] = e[k].at("m_Localized").s;
            tables.push_back(std::make_pair(d.at("m_Name").s.substr(5), m));
        }
    }
    if (!have_keys) return Fail(err, "localization shared table not found");
    std::stable_sort(tables.begin(), tables.end(), [](const std::pair<std::string, std::map<int64_t, std::string> >& a,
                                                     const std::pair<std::string, std::map<int64_t, std::string> >& b) {
        return "Text_" + a.first + ".asset" < "Text_" + b.first + ".asset";
    });
    for (size_t i = 0; i < S->keys.size(); i++) S->keymap[S->keys[i].first] = S->keys[i].second;
    std::string sd = c.out + "/strings";
    if (!MkDir(sd)) return Fail(err, "cannot create strings/");
    std::string kt;
    for (size_t i = 0; i < S->keys.size(); i++) { if (i) kt += '\n'; kt += S->keys[i].second; }
    kt += '\n';
    if (!WriteText(sd + "/keys.txt", kt)) return Fail(err, "cannot write keys.txt");
    PyJson st = PyJson::MakeObj(), locs = PyJson::MakeObj();
    st.Set("keys", JI((int64_t)S->keys.size()));
    for (size_t t = 0; t < tables.size(); t++) {
        const std::string& loc = tables[t].first;
        const std::map<int64_t, std::string>& d = tables[t].second;
        std::vector<uint8_t> o;
        o.push_back('M'); o.push_back('D'); o.push_back('S'); o.push_back('1');
        PutU32(&o, (uint32_t)S->keys.size());
        uint32_t off = 0;
        int translated = 0;
        PutU32(&o, 0);
        std::string blob;
        for (size_t i = 0; i < S->keys.size(); i++) {
            std::map<int64_t, std::string>::const_iterator it = d.find(S->keys[i].first);
            if (it != d.end()) {
                blob += it->second;
                off += (uint32_t)it->second.size();
                if (!it->second.empty()) translated++;
            }
            PutU32(&o, off);
        }
        o.insert(o.end(), blob.begin(), blob.end());
        if (!WriteFile(sd + "/" + loc + ".bin", &o[0], o.size())) return Fail(err, "cannot write " + loc + ".bin");
        std::set<uint32_t> cs;
        for (std::map<int64_t, std::string>::const_iterator it = d.begin(); it != d.end(); ++it) Utf8Decode(it->second, &cs);
        std::string ct;
        for (std::set<uint32_t>::const_iterator it = cs.begin(); it != cs.end(); ++it) Utf8Put(*it, &ct);
        if (!WriteText(sd + "/" + loc + ".charset.txt", ct)) return Fail(err, "cannot write charset");
        S->charsets[loc + ".charset.txt"] = ct;
        PyJson m = PyJson::MakeObj();
        m.Set("translated", JI(translated)); m.Set("chars", JI((int64_t)cs.size())); m.Set("bytes", JI((int64_t)o.size()));
        locs.Set(loc, m);
    }
    st.Set("locales", locs);
    c.man.Set("strings", st);
    return true;
}

bool PackAudio(Ctx& c, std::string* err) {
    Game& g = c.g;
    std::vector<Ref> clips = g.Objects(CID_AUDIOCLIP, false);
    std::vector<std::pair<std::string, size_t> > names;
    std::vector<uint32_t> crcs;
    for (size_t i = 0; i < clips.size(); i++) {
        c.prog.Step("audio-scan", (int)i, (int)clips.size());
        std::string nm;
        std::vector<uint8_t> fsb;
        if (!g.ReadAudio(clips[i], &nm, &fsb, err)) return false;
        uint32_t crc;
        if (!fsbv::Fsb5SetupCrc(fsb.empty() ? NULL : &fsb[0], fsb.size(), &crc, err)) return false;
        crcs.push_back(crc);
        names.push_back(std::make_pair(FileName(nm) + ".ogg", i));
    }
    fsbv::SetupMap heads;
    if (!fsbv::FindSetupHeaders(g.root + "/UnityPlayer.dll", crcs, &heads, err)) return false;
    std::stable_sort(names.begin(), names.end(), [](const std::pair<std::string, size_t>& a, const std::pair<std::string, size_t>& b) { return a.first < b.first; });
    if (!MkDir(c.out + "/audio")) return Fail(err, "cannot create audio/");
    PyJson lst = PyJson::MakeList();
    for (size_t i = 0; i < names.size(); i++) {
        c.prog.Step("audio", (int)i, (int)names.size());
        std::string nm;
        std::vector<uint8_t> fsb;
        if (!g.ReadAudio(clips[names[i].second], &nm, &fsb, err)) return false;
        FileSink sink;
        sink.f = fopen((c.out + "/audio/" + names[i].first).c_str(), "wb");
        if (!sink.f) return Fail(err, "cannot write " + names[i].first);
        bool ok = fsbv::Fsb5ToOgg(fsb.empty() ? NULL : &fsb[0], fsb.size(), heads, &sink, err);
        if (fclose(sink.f) != 0) ok = false;
        if (!ok) return Fail(err, err && !err->empty() ? *err : "ogg write failed: " + names[i].first);
        PyJson e = PyJson::MakeObj();
        e.Set("file", JS(names[i].first)); e.Set("bytes", JI((int64_t)sink.n));
        lst.Add(e);
    }
    c.man.Set("audio", lst);
    return true;
}

bool PackFontFiles(Ctx& c, std::string* err) {
    Game& g = c.g;
    if (!MkDir(c.out + "/fonts")) return Fail(err, "cannot create fonts/");
    std::vector<Ref> fonts = g.Objects(CID_FONT, false);
    std::vector<std::pair<std::string, int64_t> > lst;
    for (size_t i = 0; i < fonts.size(); i++) {
        std::string nm;
        std::vector<uint8_t> d;
        if (!g.ReadFont(fonts[i], &nm, &d, err)) return false;
        std::string fn = FileName(nm) + (IsOtto(d) ? ".otf" : ".ttf");
        if (!WriteFile(c.out + "/fonts/" + fn, d.empty() ? NULL : &d[0], d.size())) return Fail(err, "cannot write " + fn);
        lst.push_back(std::make_pair(fn, (int64_t)d.size()));
    }
    std::stable_sort(lst.begin(), lst.end(), [](const std::pair<std::string, int64_t>& a, const std::pair<std::string, int64_t>& b) { return a.first < b.first; });
    PyJson l = PyJson::MakeList();
    for (size_t i = 0; i < lst.size(); i++) {
        PyJson e = PyJson::MakeObj();
        e.Set("file", JS(lst[i].first)); e.Set("bytes", JI(lst[i].second));
        l.Add(e);
    }
    c.man.Set("fonts", l);
    return true;
}

// UI part: TMP fonts (SDF png + .fnt + fonts.json), presentation tables, legal text, ui.json.
bool PackUi(Ctx& c, const std::map<Key, Tmp>& tmp, const std::vector<Key>& tmp_order_in, const Strings& S, std::string* err) {
    Game& g = c.g;
    // default font: TMP_Settings
    Key dflt;
    bool have_default = false;
    std::vector<Ref> ts = g.Monos("TMP_Settings");
    if (!ts.empty()) {
        std::vector<uint8_t> buf;
        Rd r;
        std::string nm;
        if (!g.OpenMono(ts[0], &buf, &r, &nm, err)) return false;
        r.skip(36);
        unityfs::PPtr p = r.pptr();
        if (!r.ok) return Fail(err, "TMP Settings: short");
        Ref t = g.ResolveRef(ts[0].sf, p);
        if (!t.ok() || g.ScriptName(t) != "TMP_FontAsset") return Fail(err, "TMP Settings: default font asset not found (layout mismatch)");
        dflt = KeyOf(t);
        have_default = true;
    }
    if (!have_default) return Fail(err, "TMP Settings not found");
    std::vector<Key> order;
    std::set<Key> in_order;
    struct V {
        const std::map<Key, Tmp>* tmp;
        std::vector<Key>* order;
        std::set<Key>* in;
        void Visit(const Key& k) {
            std::map<Key, Tmp>::const_iterator it = tmp->find(k);
            if (it == tmp->end() || in->count(k)) return;
            in->insert(k);
            order->push_back(k);
            for (size_t i = 0; i < it->second.fallback.size(); i++) Visit(it->second.fallback[i]);
        }
    } vis;
    vis.tmp = &tmp; vis.order = &order; vis.in = &in_order;
    vis.Visit(dflt);
    std::vector<Key> byname = tmp_order_in;
    std::stable_sort(byname.begin(), byname.end(), [&tmp](const Key& a, const Key& b) { return tmp.find(a)->second.name < tmp.find(b)->second.name; });
    for (size_t i = 0; i < byname.size(); i++) vis.Visit(byname[i]);
    if (!MkDir(c.out + "/fonts")) return Fail(err, "cannot create fonts/");
    PyJson listing = PyJson::MakeList();
    std::set<uint32_t> allchars;
    TexCache tc(&g);
    for (size_t oi = 0; oi < order.size(); oi++) {
        c.prog.Step("fonts", (int)oi, (int)order.size());
        const Tmp& f = tmp.find(order[oi])->second;
        if (!f.atlas.ok()) continue;  // atlas missing, skipped
        if (!tc.Get(f.atlas, err)) return false;
        if (tc.info.w != f.aw || tc.info.h != f.ah) return Fail(err, "font " + f.name + ": atlas size mismatch");
        std::string slug = Slug(f.name);
        PngOut png;
        if (!png.Open(c.out + "/fonts/" + slug + ".sdf.png", tc.info.w, tc.info.h, 0, 9)) return Fail(err, "cannot write " + slug + ".sdf.png");
        std::vector<uint8_t> row((size_t)tc.info.w);
        for (int y = 0; y < tc.info.h; y++) {
            const uint8_t* s = &tc.px[(size_t)y * (size_t)tc.info.w * 4];
            for (int x = 0; x < tc.info.w; x++) row[(size_t)x] = s[x * 4 + 3];
            if (!png.Row(&row[0])) return Fail(err, "write failed " + slug + ".sdf.png");
        }
        if (!png.Close()) return Fail(err, "write failed " + slug + ".sdf.png");
        int nc = 0, nk = 0;
        if (!WriteFnt(c.out + "/fonts/" + slug + ".fnt", f, &nc, &nk, err)) return false;
        PyJson e = PyJson::MakeObj();
        e.Set("name", JS(f.name)); e.Set("slug", JS(slug)); e.Set("glyphs", JI((int64_t)f.glyphs.size()));
        e.Set("chars", JI(nc)); e.Set("kerns", JI(nk));
        PyJson at = PyJson::MakeList();
        at.Add(JI(tc.info.w)); at.Add(JI(tc.info.h));
        e.Set("atlas", at); e.Set("padding", JF(f.padding)); e.Set("point", JF(f.point));
        e.Set("png_bytes", JI((int64_t)png.bytes()));
        listing.Add(e);
        for (size_t i = 0; i < f.chars.size(); i++) allchars.insert(f.chars[i].first);
    }
    tc.Clear();
    PyJson fj = PyJson::MakeObj();
    fj.Set("fonts", listing);
    if (!WriteText(c.out + "/fonts/fonts.json", PyJsonDump(fj, 1, false, true))) return Fail(err, "cannot write fonts.json");
    PyJson miss = PyJson::MakeObj();
    for (std::map<std::string, std::string>::const_iterator it = S.charsets.begin(); it != S.charsets.end(); ++it) {
        std::set<uint32_t> cs, bad;
        Utf8Decode(it->second, &cs);
        Utf8Decode(std::string("\xC3\x97 $,.%0123456789"), &cs);
        for (std::set<uint32_t>::const_iterator k = cs.begin(); k != cs.end(); ++k)
            if (!allchars.count(*k) && *k != '\n' && *k != '\r' && *k != '\t') bad.insert(*k);
        std::string s;
        for (std::set<uint32_t>::const_iterator k = bad.begin(); k != bad.end(); ++k) Utf8Put(*k, &s);
        miss.Set(it->first.substr(0, it->first.size() - strlen(".charset.txt")), JS(s));
    }
    // presentation tables
    PyJson items = PyJson::MakeList(), res = PyJson::MakeList();
    struct Loc {
        static int64_t Read(Rd& r) { r.str(); int64_t k = r.i64(); r.str(); r.i32(); return k; }
    };
    struct Icon {
        static std::string Name(Ctx& c, const Ref& i) {
            if (!i.ok()) return std::string();
            std::map<Key, std::string>::const_iterator it = c.names.find(KeyOf(i));
            return it == c.names.end() ? std::string() : it->second;
        }
        static std::string Key2(const Strings& S, int64_t k) {
            std::map<int64_t, std::string>::const_iterator it = S.keymap.find(k);
            return it == S.keymap.end() ? std::string() : it->second;
        }
    };
    std::vector<Ref> ipl = g.Monos("ItemPresentationList");
    for (size_t m = 0; m < ipl.size(); m++) {
        std::vector<uint8_t> buf;
        Rd r;
        std::string nm;
        if (!g.OpenMono(ipl[m], &buf, &r, &nm, err)) return false;
        std::vector<std::pair<int32_t, int32_t> > kl;
        for (int32_t n = r.count(8), i = 0; i < n && r.ok; i++) { int32_t a = r.i32(), b = r.i32(); kl.push_back(std::make_pair(a, b)); }
        PyJson cur = PyJson::MakeList();
        int32_t np = r.count(24);
        if (r.ok && (size_t)np != kl.size()) return Fail(err, "ItemPresentationList: key/presentation count mismatch");
        for (int32_t i = 0; i < np && r.ok; i++) {
            Ref icon = g.ResolveRef(ipl[m].sf, r.pptr());
            r.pptr();
            int64_t nk = Loc::Read(r), dk = Loc::Read(r);
            if (!r.ok) break;
            PyJson e = PyJson::MakeObj();
            e.Set("type", JI(kl[(size_t)i].first)); e.Set("level", JI(kl[(size_t)i].second));
            e.Set("icon", JS(Icon::Name(c, icon))); e.Set("name", JS(Icon::Key2(S, nk))); e.Set("desc", JS(Icon::Key2(S, dk)));
            cur.Add(e);
        }
        if (!r.ok) return Fail(err, "ItemPresentationList: layout mismatch");
        items = cur;
    }
    std::vector<Ref> rpl = g.Monos("ResourcePresentationList");
    for (size_t m = 0; m < rpl.size(); m++) {
        std::vector<uint8_t> buf;
        Rd r;
        std::string nm;
        if (!g.OpenMono(rpl[m], &buf, &r, &nm, err)) return false;
        std::vector<int32_t> rk;
        for (int32_t n = r.count(4), i = 0; i < n && r.ok; i++) rk.push_back(r.i32());
        std::vector<std::pair<int32_t, PyJson> > cur;
        int32_t np = r.count(24);
        if (r.ok && (size_t)np != rk.size()) return Fail(err, "ResourcePresentationList: key/presentation count mismatch");
        for (int32_t i = 0; i < np && r.ok; i++) {
            Ref icon = g.ResolveRef(rpl[m].sf, r.pptr());
            r.pptr();
            int64_t nk = Loc::Read(r);
            if (!r.ok) break;
            PyJson e = PyJson::MakeObj();
            e.Set("resource", JI(rk[(size_t)i])); e.Set("icon", JS(Icon::Name(c, icon))); e.Set("name", JS(Icon::Key2(S, nk)));
            cur.push_back(std::make_pair(rk[(size_t)i], e));
        }
        if (!r.ok) return Fail(err, "ResourcePresentationList: layout mismatch");
        std::stable_sort(cur.begin(), cur.end(), [](const std::pair<int32_t, PyJson>& a, const std::pair<int32_t, PyJson>& b) { return a.first < b.first; });
        res = PyJson::MakeList();
        for (size_t i = 0; i < cur.size(); i++) res.Add(cur[i].second);
    }
    // legal text: the one TextAsset a UIInfoViewInterface field points at (raw scan, layout independent)
    std::set<Key> hits;
    std::vector<Ref> uis = g.Monos("UIInfoViewInterface");
    for (size_t m = 0; m < uis.size(); m++) {
        std::vector<uint8_t> raw;
        if (!uis[m].sf->ReadObject(*uis[m].o, &raw)) return Fail(err, "legal: read failed");
        for (size_t p = 0; p + 12 <= raw.size(); p += 4) {
            int32_t fid;
            int64_t pid;
            memcpy(&fid, &raw[p], 4);
            memcpy(&pid, &raw[p + 4], 8);
            if (fid >= 0 && (size_t)fid <= uis[m].sf->externals.size() && pid != 0) {
                unityfs::PPtr pp;
                pp.file_id = fid;
                pp.path_id = pid;
                Ref t = g.ResolveRef(uis[m].sf, pp);
                if (t.ok() && t.o->class_id == CID_TEXTASSET) hits.insert(KeyOf(t));
            }
        }
    }
    std::string legal;
    if (hits.size() == 1) {
        const Key& k = *hits.begin();
        Ref t(const_cast<unityfs::SerializedFile*>(k.first), k.first->Find(k.second));
        std::string nm;
        std::vector<uint8_t> d;
        if (!t.o || !g.ReadTextAsset(t, &nm, &d, err)) return false;
        if (!WriteFile(c.out + "/ui_legal.txt", d.empty() ? NULL : &d[0], d.size())) return Fail(err, "cannot write ui_legal.txt");
        legal = "ui_legal.txt";
    }
    PyJson ui = PyJson::MakeObj();
    ui.Set("items", items); ui.Set("resources", res); ui.Set("missing_chars", miss); ui.Set("legal", JS(legal));
    if (!WriteText(c.out + "/ui.json", PyJsonDump(ui, 0, false, false))) return Fail(err, "cannot write ui.json");
    return true;
}

}  // namespace

bool convert_pc_game(const char* game_dir, const char* out_dir, ProgressCb cb, void* user, std::string* err) {
    Ctx* cp = new Ctx();
    Ctx& c = *cp;
    struct Free { Ctx* p; ~Free() { delete p; } } guard = {cp};
    c.prog.cb = cb;
    c.prog.user = user;
    c.out = out_dir;
    c.man = PyJson::MakeObj();
    while (c.out.size() > 1 && (c.out[c.out.size() - 1] == '/' || c.out[c.out.size() - 1] == '\\')) c.out.erase(c.out.size() - 1);
    Game& g = c.g;
    c.prog.Step("open", 0, 1);
    if (!g.Open(game_dir, err)) return false;
    if (!MkDir(c.out)) return Fail(err, "cannot create " + c.out);
    // collect: sprites, TMP fonts
    c.prog.Step("collect", 0, 1);
    std::vector<Ref> sp = g.Objects(CID_SPRITE, false);
    for (size_t i = 0; i < sp.size(); i++) {
        SpriteData sd;
        if (!g.ReadSprite(sp[i], &sd, err)) return false;
        SpriteRec s = Game::ExportSprite(sd);
        if (Engine(s.name)) continue;
        s.file = FileName(s.name) + ".asset";
        s.self = sp[i];
        c.sprites.push_back(s);
    }
    std::stable_sort(c.sprites.begin(), c.sprites.end(), [](const SpriteRec& a, const SpriteRec& b) { return a.file < b.file; });
    std::map<Key, Tmp> tmp;
    std::vector<Key> tmp_keys;
    std::vector<Ref> tm = g.Monos("TMP_FontAsset");
    for (size_t i = 0; i < tm.size(); i++) {
        Tmp t;
        if (!ReadTmp(g, tm[i], &t, err)) return false;
        Key k = KeyOf(tm[i]);
        if (!tmp.count(k)) tmp_keys.push_back(k);
        if (t.atlas.ok()) c.font_tex.insert(KeyOf(t.atlas));
        tmp[k] = t;
    }
    if (!PackSprites(c, err)) return false;
    Strings S;
    if (!PackStrings(c, &S, err)) return false;
    if (!PackAudio(c, err)) return false;
    if (!PackFontFiles(c, err)) return false;
    c.prog.Step("manifest", 0, 1);
    if (!WriteText(c.out + "/pack.json", PyJsonDump(c.man, 1, false, true))) return Fail(err, "cannot write pack.json");
    if (!PackUi(c, tmp, tmp_keys, S, err)) return false;
    c.prog.Step("particles", 0, 1);
    std::string pt;
    if (!BuildParticles(g, c.sprites, c.names, &pt, err)) return false;
    if (!WriteText(c.out + "/particles.txt", pt)) return Fail(err, "cannot write particles.txt");
    c.prog.Step("done", 1, 1);
    return true;
}
