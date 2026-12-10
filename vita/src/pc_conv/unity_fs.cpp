// Unity serialized-file / UnityFS reader. See unity_fs.h. Mirrors vita/tools/convert/unity_raw.py.
#include "unity_fs.h"

#include <string.h>
#include <algorithm>
#include <stdlib.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <dirent.h>
#endif

namespace unityfs {

namespace {

// Bounds-checked byte cursor over a buffer (any failure sets ok=false and returns 0).
struct Cur {
    const uint8_t* d;
    size_t n, p;
    bool be, ok;
    Cur(const uint8_t* d_, size_t n_, bool be_) : d(d_), n(n_), p(0), be(be_), ok(true) {}
    bool need(size_t k) {
        if (!ok || k > n || p > n - k) { ok = false; return false; }
        return true;
    }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = be ? ((uint32_t)d[p] << 24 | d[p + 1] << 16 | d[p + 2] << 8 | d[p + 3])
                        : ((uint32_t)d[p + 3] << 24 | d[p + 2] << 16 | d[p + 1] << 8 | d[p]);
        p += 4;
        return v;
    }
    int32_t i32() { return (int32_t)u32(); }
    uint64_t u64() {
        uint64_t a = u32(), b = u32();
        return be ? (a << 32 | b) : (b << 32 | a);
    }
    int64_t i64() { return (int64_t)u64(); }
    uint16_t u16() {
        if (!need(2)) return 0;
        uint16_t v = be ? (uint16_t)(d[p] << 8 | d[p + 1]) : (uint16_t)(d[p + 1] << 8 | d[p]);
        p += 2;
        return v;
    }
    uint8_t u8() { return need(1) ? d[p++] : 0; }
    void skip(size_t k) { if (need(k)) p += k; }
    void align(size_t a) { p = (p + a - 1) / a * a; if (p > n) ok = false; }
    std::string cstr() {
        std::string s;
        while (ok) {
            if (p >= n) { ok = false; break; }
            uint8_t c = d[p++];
            if (!c) break;
            s += (char)c;
        }
        return s;
    }
};

std::string BaseName(const std::string& s) {
    std::string t = s;
    for (size_t i = 0; i < t.size(); i++) if (t[i] == '\\') t[i] = '/';
    size_t k = t.rfind('/');
    return k == std::string::npos ? t : t.substr(k + 1);
}

bool StartsWith(const std::string& s, const char* p) { return s.compare(0, strlen(p), p) == 0; }
bool EndsWith(const std::string& s, const char* p) {
    size_t n = strlen(p);
    return s.size() >= n && s.compare(s.size() - n, n, p) == 0;
}

}  // namespace

// ---------- Source ----------

Source::~Source() { if (f_) fclose(f_); }

bool Source::OpenFile(const std::string& path) {
    f_ = fopen(path.c_str(), "rb");
    if (!f_) return false;
    fseek(f_, 0, SEEK_END);
    size_ = (uint64_t)ftell(f_);
    return true;
}

void Source::OpenMemory(const std::vector<uint8_t>& buf) {
    mem_ = buf;
    size_ = mem_.size();
}

bool Source::Read(uint64_t off, void* dst, size_t n) const {
    if (off > size_ || n > size_ - off) return false;
    if (!n) return true;
    if (f_) {
        if (fseek(f_, (long)off, SEEK_SET) != 0) return false;
        return fread(dst, 1, n, f_) == n;
    }
    memcpy(dst, &mem_[(size_t)off], n);
    return true;
}

// ---------- LZ4 ----------

bool Lz4Block(const uint8_t* src, size_t n, uint8_t* dst, size_t dstlen) {
    size_t p = 0, o = 0;
    while (p < n) {
        unsigned tok = src[p++];
        size_t ll = tok >> 4;
        if (ll == 15) {
            for (;;) {
                if (p >= n) return false;
                unsigned b = src[p++];
                ll += b;
                if (b != 255) break;
            }
        }
        if (ll > n - p || ll > dstlen - o) return false;
        memcpy(dst + o, src + p, ll);
        p += ll;
        o += ll;
        if (p >= n) break;
        if (n - p < 2) return false;
        size_t off = src[p] | (src[p + 1] << 8);
        p += 2;
        size_t ml = tok & 15;
        if (ml == 15) {
            for (;;) {
                if (p >= n) return false;
                unsigned b = src[p++];
                ml += b;
                if (b != 255) break;
            }
        }
        ml += 4;
        if (!off || off > o || ml > dstlen - o) return false;
        for (size_t k = 0; k < ml; k++) dst[o + k] = dst[o + k - off];  // overlap-safe forward copy
        o += ml;
    }
    return o == dstlen;
}

static bool Decompress(const uint8_t* data, size_t n, uint32_t flags, size_t usize, std::vector<uint8_t>* out,
                       std::string* err) {
    uint32_t c = flags & 0x3f;
    out->resize(usize);
    if (c == 0) {
        if (n != usize) { *err = "stored size mismatch"; return false; }
        if (n) memcpy(&(*out)[0], data, n);
        return true;
    }
    if (c == 2 || c == 3) {
        if (!Lz4Block(data, n, usize ? &(*out)[0] : NULL, usize)) { *err = "lz4 corrupt"; return false; }
        return true;
    }
    *err = c == 1 ? "LZMA bundles not supported" : "unsupported compression";
    return false;
}

// ---------- bundle ----------

bool ReadBundle(const std::string& path, std::vector<BundleNode>* nodes, std::string* err) {
    Source src;
    if (!src.OpenFile(path)) { *err = "cannot open " + path; return false; }
    std::vector<uint8_t> all((size_t)src.size());  // bundles are tiny (aa: ~38 KB); whole file is fine here
    if (!all.empty() && !src.Read(0, &all[0], all.size())) { *err = "read error"; return false; }
    Cur r(all.data(), all.size(), true);
    if (r.cstr() != "UnityFS") { *err = "not UnityFS"; return false; }
    uint32_t ver = r.u32();
    r.cstr();
    r.cstr();
    r.i64();
    uint32_t csz = r.u32(), usz = r.u32(), flags = r.u32();
    if (ver >= 7) r.align(16);
    if (!r.ok) { *err = "short bundle header"; return false; }
    std::vector<uint8_t> info;
    if (flags & 0x80) {
        if (csz > all.size()) { *err = "bad block info size"; return false; }
        if (!Decompress(all.data() + all.size() - csz, csz, flags, usz, &info, err)) return false;
    } else {
        if (!r.need(csz)) { *err = "short block info"; return false; }
        if (!Decompress(all.data() + r.p, csz, flags, usz, &info, err)) return false;
        r.p += csz;
    }
    Cur in(info.data(), info.size(), true);
    in.skip(16);
    struct Blk { uint32_t u, c; uint16_t f; };
    std::vector<Blk> blocks(std::max<int32_t>(0, in.i32()));
    for (size_t i = 0; i < blocks.size() && in.ok; i++) { blocks[i].u = in.u32(); blocks[i].c = in.u32(); blocks[i].f = in.u16(); }
    struct Nd { int64_t off, sz; uint32_t fl; std::string name; };
    std::vector<Nd> nd(std::max<int32_t>(0, in.i32()));
    for (size_t i = 0; i < nd.size() && in.ok; i++) {
        nd[i].off = in.i64(); nd[i].sz = in.i64(); nd[i].fl = in.u32(); nd[i].name = in.cstr();
    }
    if (!in.ok) { *err = "bad block info"; return false; }
    if (flags & 0x200) r.align(16);
    std::vector<uint8_t> data;
    for (size_t i = 0; i < blocks.size(); i++) {
        if (!r.need(blocks[i].c)) { *err = "short block"; return false; }
        std::vector<uint8_t> b;
        if (!Decompress(all.data() + r.p, blocks[i].c, blocks[i].f, blocks[i].u, &b, err)) return false;
        r.p += blocks[i].c;
        data.insert(data.end(), b.begin(), b.end());
    }
    nodes->clear();
    for (size_t i = 0; i < nd.size(); i++) {
        if (nd[i].off < 0 || nd[i].sz < 0 || (uint64_t)nd[i].off + (uint64_t)nd[i].sz > data.size()) {
            *err = "node out of range";
            return false;
        }
        BundleNode bn;
        bn.name = nd[i].name;
        bn.data.assign(data.begin() + (size_t)nd[i].off, data.begin() + (size_t)(nd[i].off + nd[i].sz));
        nodes->push_back(bn);
    }
    return true;
}

// ---------- serialized file ----------

bool SerializedFile::Parse(const std::vector<uint8_t>& meta, std::string* err) {
    Cur r(meta.data(), meta.size(), true);
    r.u32();  // metadata size
    r.u32();  // file size
    version = r.u32();
    uint64_t doff = r.u32();
    if (version < 9 || version > 22) { *err = "unsupported serialized version"; return false; }
    big_endian = r.u8() != 0;
    r.skip(3);
    if (version >= 22) {
        r.u32();
        r.i64();
        doff = (uint64_t)r.i64();
        r.i64();
    }
    data_off = doff;
    r.be = big_endian;
    unity_version = r.cstr();
    platform = r.i32();
    has_typetree = r.u8() != 0;
    int32_t nt = r.i32();
    if (!r.ok || nt < 0 || nt > 100000) { *err = "bad type count"; return false; }
    types.assign((size_t)nt, Type());
    for (int32_t i = 0; i < nt; i++) {
        Type& t = types[i];
        t.class_id = r.i32();
        r.u8();  // is stripped
        t.script_index = (int16_t)r.u16();
        t.has_script_hash = t.class_id == 114;
        memset(t.script_hash, 0, 16);
        if (t.has_script_hash) { if (r.need(16)) { memcpy(t.script_hash, r.d + r.p, 16); r.p += 16; } }
        if (r.need(16)) { memcpy(t.old_hash, r.d + r.p, 16); r.p += 16; }
        if (has_typetree) {
            int32_t nn = r.i32(), sl = r.i32();
            if (!r.ok || nn < 0 || sl < 0) { *err = "bad type tree"; return false; }
            t.nodes.resize((size_t)nn);
            for (int32_t k = 0; k < nn && r.ok; k++) {
                TypeNode& n = t.nodes[k];
                n.version = r.u16();
                n.level = r.u8();
                n.type_flags = r.u8();
                n.type_str_off = r.u32();
                n.name_str_off = r.u32();
                n.byte_size = r.i32();
                n.index = r.i32();
                n.meta_flags = r.i32();
                if (version >= 19) r.skip(8);
            }
            if (r.need((size_t)sl)) { t.strings.assign((const char*)r.d + r.p, (size_t)sl); r.p += (size_t)sl; }
            int32_t nd = r.i32();  // type dependencies (v21+)
            if (nd < 0) { *err = "bad deps"; return false; }
            r.skip((size_t)nd * 4);
        }
        if (!r.ok) { *err = "truncated type table"; return false; }
    }
    int32_t no = r.i32();
    if (!r.ok || no < 0) { *err = "bad object count"; return false; }
    objects.clear();
    objects.reserve((size_t)no);
    for (int32_t i = 0; i < no; i++) {
        Object o;
        r.align(4);
        o.path_id = r.i64();
        o.start = version >= 22 ? (uint64_t)r.i64() : r.u32();
        o.size = r.u32();
        o.type_index = r.i32();
        if (!r.ok || o.type_index < 0 || o.type_index >= nt) { *err = "bad object entry"; return false; }
        o.class_id = types[o.type_index].class_id;
        o.script_index = types[o.type_index].script_index;
        o.offset = data_off + o.start;
        objects.push_back(o);
    }
    int32_t ns = r.i32();
    if (!r.ok || ns < 0) { *err = "bad script count"; return false; }
    scripts.clear();
    for (int32_t i = 0; i < ns; i++) {
        ScriptRef s;
        s.file_index = r.i32();
        r.align(4);
        s.path_id = r.i64();
        scripts.push_back(s);
    }
    int32_t ne = r.i32();
    if (!r.ok || ne < 0) { *err = "bad external count"; return false; }
    externals.clear();
    for (int32_t i = 0; i < ne; i++) {
        r.cstr();
        r.skip(16);
        r.i32();
        externals.push_back(r.cstr());
    }
    if (!r.ok) { *err = "truncated metadata"; return false; }
    by_id_.clear();
    for (size_t i = 0; i < objects.size(); i++) by_id_[objects[i].path_id] = i;
    return true;
}

bool SerializedFile::OpenFile(const std::string& nm, const std::string& path, std::string* err) {
    name = nm;
    if (!src_.OpenFile(path)) { *err = "cannot open " + path; return false; }
    uint8_t h[48];
    size_t hn = (size_t)std::min<uint64_t>(sizeof h, src_.size());
    if (hn < 20 || !src_.Read(0, h, hn)) { *err = "short file"; return false; }
    Cur c(h, hn, true);
    c.skip(8);
    uint32_t ver = c.u32();
    uint64_t doff = c.u32();
    if (ver >= 22) {
        if (hn < 48) { *err = "short file"; return false; }
        c.p = 20;
        c.u32();  // metadata size
        c.u64();  // file size
        doff = c.u64();
    }
    // The metadata ends before the data section, so read [0, data_off) (small: <= ~0.3 MB for the player files).
    if (doff > src_.size() || doff > (64u << 20)) { *err = "bad data offset"; return false; }
    std::vector<uint8_t> meta((size_t)doff);
    if (!src_.Read(0, &meta[0], meta.size())) { *err = "read error"; return false; }
    return Parse(meta, err);
}

bool SerializedFile::OpenMemory(const std::string& nm, const std::vector<uint8_t>& buf, std::string* err) {
    name = nm;
    src_.OpenMemory(buf);
    return Parse(buf, err);  // Parse stops at the end of metadata; trailing data is ignored
}

const Object* SerializedFile::Find(int64_t path_id) const {
    std::map<int64_t, size_t>::const_iterator it = by_id_.find(path_id);
    return it == by_id_.end() ? NULL : &objects[it->second];
}

const Object* SerializedFile::Resolve(const PPtr& p, SerializedFile** owner) {
    if (owner) *owner = NULL;
    if (p.path_id == 0) return NULL;
    SerializedFile* sf = this;
    if (p.file_id != 0) {
        if (p.file_id < 0 || (size_t)p.file_id > externals.size() || !env) return NULL;
        sf = env->File(externals[(size_t)p.file_id - 1]);
        if (!sf) return NULL;
    }
    if (owner) *owner = sf;
    return sf->Find(p.path_id);
}

bool SerializedFile::ReadObject(const Object& o, std::vector<uint8_t>* out) const {
    out->resize(o.size);
    return src_.Read(o.offset, o.size ? &(*out)[0] : NULL, o.size);
}

bool SerializedFile::ReadObjectPart(const Object& o, uint64_t rel, size_t n, void* dst) const {
    if (rel > o.size || n > o.size - rel) return false;
    return src_.Read(o.offset + rel, dst, n);
}

bool SerializedFile::ReadStream(uint64_t offset, uint32_t size, const std::string& path, std::vector<uint8_t>* out) {
    out->clear();
    if (!size) return true;
    std::string base = BaseName(path);
    if (resources) {
        std::map<std::string, std::vector<uint8_t> >::iterator it = resources->find(base);
        if (it != resources->end()) {
            if (offset > it->second.size() || size > it->second.size() - offset) return false;
            out->assign(it->second.begin() + (size_t)offset, it->second.begin() + (size_t)offset + size);
            return true;
        }
    }
    return env ? env->ReadRes(base, offset, size, out) : false;
}

// ---------- Env ----------

Env::~Env() {
    for (std::map<std::string, SerializedFile*>::iterator i = files_.begin(); i != files_.end(); ++i) delete i->second;
    for (std::map<std::string, FILE*>::iterator i = res_.begin(); i != res_.end(); ++i) fclose(i->second);
    for (size_t i = 0; i < bundle_res_.size(); i++) delete bundle_res_[i];
}

SerializedFile* Env::File(const std::string& name) {
    std::string base = BaseName(name);
    std::map<std::string, SerializedFile*>::iterator it = files_.find(base);
    if (it != files_.end()) return it->second;
    if (StartsWith(name, "library/") || base == "unity default resources" || base == "unity_builtin_extra") return NULL;
    SerializedFile* sf = new SerializedFile();
    std::string err;
    sf->env = this;
    sf->resources = NULL;
    if (!sf->OpenFile(base, dir + "/" + base, &err)) { delete sf; return NULL; }
    files_[base] = sf;
    return sf;
}

bool Env::AddBundle(const std::string& path, std::vector<SerializedFile*>* out, std::string* err) {
    std::vector<BundleNode> nodes;
    if (!ReadBundle(path, &nodes, err)) return false;
    std::map<std::string, std::vector<uint8_t> >* res = new std::map<std::string, std::vector<uint8_t> >();
    bundle_res_.push_back(res);
    for (size_t i = 0; i < nodes.size(); i++) (*res)[nodes[i].name] = nodes[i].data;
    for (size_t i = 0; i < nodes.size(); i++) {
        if (EndsWith(nodes[i].name, ".resS") || EndsWith(nodes[i].name, ".resource")) continue;
        SerializedFile* sf = new SerializedFile();
        std::string e2;
        sf->env = this;
        sf->resources = res;
        if (!sf->OpenMemory(nodes[i].name, nodes[i].data, &e2)) { delete sf; continue; }  // like the Python reader
        files_[nodes[i].name] = sf;
        out->push_back(sf);
    }
    return true;
}

bool Env::ReadRes(const std::string& base, uint64_t off, uint32_t size, std::vector<uint8_t>* out) {
    std::map<std::string, FILE*>::iterator it = res_.find(base);
    FILE* f;
    if (it == res_.end()) {
        f = fopen((dir + "/" + base).c_str(), "rb");
        if (!f) return false;
        res_[base] = f;
    } else {
        f = it->second;
    }
    out->resize(size);
    if (fseek(f, (long)off, SEEK_SET) != 0) return false;
    return fread(&(*out)[0], 1, size, f) == size;
}

static bool ListDir(const std::string& dir, std::vector<std::string>* names) {
#ifdef _WIN32
    return false;  // host tests run under WSL/Linux; the Vita has dirent too
#else
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    while (struct dirent* e = readdir(d)) names->push_back(e->d_name);
    closedir(d);
    return true;
#endif
}

std::vector<SerializedFile*> Env::LoadPlayer() {
    std::vector<std::string> names;
    names.push_back("globalgamemanagers");
    names.push_back("globalgamemanagers.assets");
    names.push_back("resources.assets");
    std::vector<std::string> fs;
    ListDir(dir, &fs);
    const char* pres[2] = {"level", "sharedassets"};
    for (int k = 0; k < 2; k++) {
        std::string pre = pres[k];
        std::vector<int> idx;
        for (size_t i = 0; i < fs.size(); i++) {
            const std::string& f = fs[i];
            if (!StartsWith(f, pre.c_str()) || EndsWith(f, ".resS") || EndsWith(f, ".resource")) continue;
            std::string rest = f.substr(pre.size());
            size_t dot = rest.find('.');
            std::string num = rest.substr(0, dot);
            if (num.empty() || num.find_first_not_of("0123456789") != std::string::npos) continue;
            idx.push_back(atoi(num.c_str()));
        }
        std::sort(idx.begin(), idx.end());
        for (size_t i = 0; i < idx.size(); i++) {
            char b[64];
            snprintf(b, sizeof b, "%s%d%s", pre.c_str(), idx[i], k == 1 ? ".assets" : "");
            names.push_back(b);
        }
    }
    std::vector<SerializedFile*> out;
    for (size_t i = 0; i < names.size(); i++) {
        SerializedFile* sf = File(names[i]);
        if (sf) out.push_back(sf);
    }
    return out;
}

}  // namespace unityfs
