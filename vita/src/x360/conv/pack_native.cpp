// Mirrors pack360.py build_native(): same keys, file names, manifest fields and JSON formatting.
#include "pack_native.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <vector>

#include "png_write.h"
#include "pyjson.h"
#include "stfs.h"
#include "surface.h"
#include "vita_glyphs.h"
#include "xma.h"
#include "xnb.h"

namespace x360conv {

namespace {

std::string lower(std::string s) {
    for (size_t i = 0; i < s.size(); i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] - 'A' + 'a');
    return s;
}

bool mkdirs(const std::string& dir) {
    std::string cur;
    for (size_t i = 0; i <= dir.size(); i++) {
        if (i == dir.size() || dir[i] == '/') {
            if (!cur.empty() && cur != "." && cur.back() != ':') {
                struct stat st;
                if (stat(cur.c_str(), &st) != 0 && mkdir(cur.c_str(), 0777) != 0 && errno != EEXIST) return false;
            }
        }
        if (i < dir.size()) cur += dir[i];
    }
    return true;
}

std::string dirOf(const std::string& p) {
    size_t s = p.rfind('/');
    return s == std::string::npos ? std::string() : p.substr(0, s);
}

std::string baseOf(const std::string& p) {
    size_t s = p.rfind('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

bool writeFile(const std::string& path, const void* d, size_t n, ConvStats* st, std::string* err) {
    if (!mkdirs(dirOf(path))) { *err = "cannot create folder for " + path; return false; }
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { *err = "cannot write " + path; return false; }
    bool ok = n == 0 || fwrite(d, 1, n, f) == n;
    ok = (fclose(f) == 0) && ok;
    if (!ok) { *err = "write failed: " + path; return false; }
    st->bytes_written += (long long)n;
    return true;
}

PyJson rectList(const XnbRect& r) {
    PyJson l = PyJson::MakeList();
    l.Add(PyJson::MakeInt(r.x)); l.Add(PyJson::MakeInt(r.y)); l.Add(PyJson::MakeInt(r.w)); l.Add(PyJson::MakeInt(r.h));
    return l;
}

std::string fontJson(const XnbFont& sf) {
    PyJson m = PyJson::MakeObj();
    m.Set("line_spacing", PyJson::MakeInt(sf.line_spacing));
    m.Set("spacing", PyJson::MakeFloat((double)sf.spacing));
    m.Set("default_char", sf.has_default ? PyJson::MakeStr(sf.default_char) : PyJson());
    PyJson g = PyJson::MakeList();
    size_t n = std::min(std::min(sf.chars.size(), sf.glyphs.size()), std::min(sf.cropping.size(), sf.kerning.size() / 3));
    for (size_t i = 0; i < n; i++) {
        PyJson e = PyJson::MakeObj();
        e.Set("char", PyJson::MakeStr(sf.chars[i]));
        e.Set("rect", rectList(sf.glyphs[i]));
        e.Set("crop", rectList(sf.cropping[i]));
        PyJson k = PyJson::MakeList();
        for (int j = 0; j < 3; j++) k.Add(PyJson::MakeFloat((double)sf.kerning[i * 3 + j]));
        e.Set("kern", k);
        g.Add(e);
    }
    m.Set("glyphs", g);
    return PyJsonDump(m, -1, false, false);
}

struct Item { std::string dir, name; const StfsEntry* e; };

}  // namespace

bool ConvertPackage(const std::string& package_path, const std::string& out_dir, const ConvOptions& opt,
                    ConvStats* stats_out, std::string* err_out) {
    std::string e2;
    std::string* err = err_out ? err_out : &e2;
    ConvStats st;
    Stfs pkg;
    if (!pkg.OpenFile(package_path, err)) return false;
    // Content folder: the shallowest directory named exactly "Content" (pack360.py takes the first one os.walk finds).
    const StfsEntry* content = nullptr;
    for (const StfsEntry& e : pkg.Files()) {
        if (!e.dir || e.name != "Content") continue;
        if (!content || std::count(e.path.begin(), e.path.end(), '/') < std::count(content->path.begin(), content->path.end(), '/'))
            content = &e;
    }
    if (!content) { *err = "no Content folder in the package"; return false; }
    const std::string cprefix = content->path + "/";
    const std::string parent = dirOf(content->path);
    const std::string res_prefix = parent.empty() ? "Resources/" : parent + "/Resources/";

    std::vector<Item> items;
    for (const StfsEntry& e : pkg.Files()) {
        if (e.dir || e.path.compare(0, cprefix.size(), cprefix) != 0) continue;
        std::string ln = lower(e.name);
        if (ln.size() < 4 || ln.compare(ln.size() - 4, 4, ".xnb") != 0) continue;
        Item it;
        it.dir = dirOf(e.path);
        it.name = e.name;
        it.e = &e;
        items.push_back(it);
    }
    // sorted(os.walk()) then sorted(names): directory path first, then file name (later duplicates win, as in python).
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.dir != b.dir ? a.dir < b.dir : a.name < b.name;
    });

    const std::string out = out_dir.empty() || out_dir.back() == '/' ? out_dir : out_dir + "/";
    if (!mkdirs(out.substr(0, out.size() ? out.size() - 1 : 0))) { *err = "cannot create " + out_dir; return false; }
    PyJson man = PyJson::MakeObj();
    man.Set("format", PyJson::MakeStr("pack360-native-1"));
    PyJson& ent = man.Set("entries", PyJson::MakeObj());
    std::vector<uint8_t> raw, rgba, riff;
    int done = 0;
    for (const Item& it : items) {
        std::string rel = it.e->path.substr(cprefix.size());
        rel = rel.substr(0, rel.size() - 4);
        const std::string key = lower(rel);
        if (opt.progress) opt.progress(done, (int)items.size(), key.c_str(), opt.user);
        done++;
        if (!pkg.ReadFile(*it.e, &raw, err)) return false;
        Xnb x;
        if (!x.Parse(raw.empty() ? nullptr : &raw[0], raw.size(), err)) { *err = key + ": " + *err; return false; }
        std::string t = x.ReadTypeId();
        if (t == "Texture2DReader") {
            XnbTexture tx;
            if (!x.ReadTexture2D(&tx)) { *err = key + ": bad Texture2D"; return false; }
            if (!TextureToRgba(tx, &rgba, err)) { *err = key + ": " + *err; return false; }
            std::string f = "textures/" + key + ".png";
            std::vector<uint8_t> png;
            if (!EncodePng(tx.w, tx.h, rgba, opt.png_level, &png)) { *err = key + ": png deflate failed"; return false; }
            if (!writeFile(out + f, &png[0], png.size(), &st, err)) return false;
            PyJson j = PyJson::MakeObj();
            j.Set("kind", PyJson::MakeStr("texture"));
            j.Set("file", PyJson::MakeStr(f));
            j.Set("w", PyJson::MakeInt(tx.w));
            j.Set("h", PyJson::MakeInt(tx.h));
            const char* fn = SurfaceFormatName(tx.format);
            j.Set("src_format", PyJson::MakeStr(fn ? fn : std::to_string(tx.format)));
            ent.Set(key, j);
            st.textures++;
        } else if (t == "SpriteFontReader") {
            XnbFont sf;
            if (!x.ReadSpriteFont(&sf)) { *err = key + ": bad SpriteFont"; return false; }
            if (!TextureToRgba(sf.texture, &rgba, err)) { *err = key + ": " + *err; return false; }
            std::string base = baseOf(key);
            std::vector<uint8_t> png;
            if (!EncodePng(sf.texture.w, sf.texture.h, rgba, opt.png_level, &png)) { *err = key + ": png deflate failed"; return false; }
            if (!writeFile(out + "fonts/" + base + ".png", &png[0], png.size(), &st, err)) return false;
            std::string js = fontJson(sf);
            if (!writeFile(out + "fonts/" + base + ".json", js.data(), js.size(), &st, err)) return false;
            PyJson j = PyJson::MakeObj();
            j.Set("kind", PyJson::MakeStr("font"));
            j.Set("file", PyJson::MakeStr("fonts/" + base + ".json"));
            j.Set("png", PyJson::MakeStr("fonts/" + base + ".png"));
            j.Set("w", PyJson::MakeInt(sf.texture.w));
            j.Set("h", PyJson::MakeInt(sf.texture.h));
            j.Set("glyphs", PyJson::MakeInt((int64_t)sf.chars.size()));
            ent.Set(key, j);
            st.fonts++;
        } else if (t == "SoundEffectReader") {
            XnbSound se;
            if (!x.ReadSoundEffect(&se)) { *err = key + ": bad SoundEffect"; return false; }
            Xma2Info info;
            if (!Xma2Riff(se.format, se.data, &riff, &info, err)) { *err = key + ": " + *err; return false; }
            std::string stem = key.compare(0, 6, "sound/") == 0 ? key.substr(6) : key;
            std::string ext = opt.sound == SoundMode::PcmWav ? "wav" : "xma";
            std::string f = "sound/" + stem + "." + ext;
            if (opt.sound == SoundMode::PcmWav) {
                std::vector<int16_t> pcm;
                if (!XmaDecodeS16(info, se.data, &pcm, err)) { *err = key + ": " + *err; return false; }
                if (!mkdirs(dirOf(out + f)) || !WriteWavS16(out + f, info.channels, (int)info.rate, pcm, err)) {
                    if (err->empty()) *err = "cannot write " + out + f;
                    return false;
                }
                st.bytes_written += 44 + (long long)pcm.size() * 2;
            } else if (!writeFile(out + f, &riff[0], riff.size(), &st, err)) {
                return false;
            }
            std::string mext = opt.manifest_sound_ext.empty() ? ext : opt.manifest_sound_ext;
            PyJson j = PyJson::MakeObj();
            j.Set("kind", PyJson::MakeStr("sound"));
            j.Set("file", PyJson::MakeStr("sound/" + stem + "." + mext));
            j.Set("channels", PyJson::MakeInt(info.channels));
            j.Set("rate", PyJson::MakeInt(opt.manifest_rate ? opt.manifest_rate : (int64_t)info.rate));
            j.Set("src_rate", PyJson::MakeInt(info.rate));
            j.Set("duration_ms", PyJson::MakeInt(se.duration_ms));
            j.Set("loop_start", PyJson::MakeInt(se.loop_start));
            j.Set("loop_length", PyJson::MakeInt(se.loop_length));
            ent.Set(key, j);
            st.sounds++;
        }
        // EffectReader (.fxo, Xenos bytecode) is not shipped, as in pack360.py.
    }
    static const char* const kRes[2] = {"scenery.xml", "trial_map.sav"};
    for (const char* fn : kRes) {
        const StfsEntry* r = nullptr;
        for (const StfsEntry& e : pkg.Files()) if (!e.dir && e.path == res_prefix + fn) r = &e;
        if (!r) { *err = std::string("missing Resources/") + fn + " next to Content"; return false; }
        if (!pkg.ReadFile(*r, &raw, err)) return false;
        if (!writeFile(out + "Resources/" + fn, raw.empty() ? nullptr : &raw[0], raw.size(), &st, err)) return false;
        PyJson j = PyJson::MakeObj();
        j.Set("kind", PyJson::MakeStr("data"));
        j.Set("file", PyJson::MakeStr(std::string("Resources/") + fn));
        j.Set("bytes", PyJson::MakeInt((int64_t)raw.size()));
        ent.Set(std::string("resources/") + fn, j);
        st.data++;
    }
    // K12's generated Vita button symbols (vita_glyphs.add_glyphs): not counted in "counts", as in pack360.py.
    for (const char* nm : kVitaGlyphNames) {
        std::vector<uint8_t> png;
        if (!RenderVitaGlyph(nm, &rgba) || !EncodePng(kVitaGlyphSize, kVitaGlyphSize, rgba, opt.png_level, &png)) {
            *err = std::string("glyph ") + nm + " failed";
            return false;
        }
        std::string f = std::string("textures/vita glyphs/") + nm + ".png";
        if (!writeFile(out + f, &png[0], png.size(), &st, err)) return false;
        PyJson j = PyJson::MakeObj();
        j.Set("kind", PyJson::MakeStr("texture"));
        j.Set("file", PyJson::MakeStr(f));
        j.Set("w", PyJson::MakeInt(kVitaGlyphSize));
        j.Set("h", PyJson::MakeInt(kVitaGlyphSize));
        j.Set("src_format", PyJson::MakeStr("generated"));
        ent.Set(std::string("vita glyphs/") + nm, j);
    }
    PyJson counts = PyJson::MakeObj();
    counts.Set("texture", PyJson::MakeInt(st.textures));
    counts.Set("font", PyJson::MakeInt(st.fonts));
    counts.Set("sound", PyJson::MakeInt(st.sounds));
    man.Set("counts", counts);
    std::string mj = PyJsonDump(man, 1, true, true);
    std::string tmp = out + "manifest.json.tmp", fin = out + "manifest.json";
    if (!writeFile(tmp, mj.data(), mj.size(), &st, err)) return false;
    remove(fin.c_str());  // sceIoRename does not replace an existing file
    if (rename(tmp.c_str(), fin.c_str()) != 0) { *err = "cannot rename " + tmp; return false; }
    if (opt.progress) opt.progress(done, (int)items.size(), "", opt.user);
    if (stats_out) *stats_out = st;
    return true;
}

}  // namespace x360conv
