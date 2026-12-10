#include "pc_game.h"
#include <dirent.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <algorithm>
#include "tex_decode.h"

namespace pcconv {

namespace {

bool IsDir(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
void ListNames(const std::string& dir, std::vector<std::string>* out) {
    out->clear();
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (struct dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n != "." && n != "..") out->push_back(n);
    }
    closedir(d);
    std::sort(out->begin(), out->end());
}
bool EndsWith(const std::string& s, const char* suf) {
    size_t n = strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}
// os.walk order: files of a folder (sorted), then its sub-folders (sorted).
void WalkBundles(const std::string& dir, std::vector<std::string>* out) {
    std::vector<std::string> names;
    ListNames(dir, &names);
    std::vector<std::string> dirs;
    for (size_t i = 0; i < names.size(); i++) {
        std::string p = dir + "/" + names[i];
        if (IsDir(p)) dirs.push_back(p);
        else if (EndsWith(names[i], ".bundle")) out->push_back(p);
    }
    for (size_t i = 0; i < dirs.size(); i++) WalkBundles(dirs[i], out);
}

bool Fail(std::string* err, const std::string& m) {
    if (err) *err = m;
    return false;
}

bool EndCheck(const Rd& r, const unityfs::Object& o, const char* what, std::string* err) {
    if (!r.ok || r.p != o.size) {
        char b[96];
        snprintf(b, sizeof b, "%s: layout mismatch (read %u of %u bytes)", what, (unsigned)r.p, (unsigned)o.size);
        return Fail(err, b);
    }
    return true;
}

double F(double x) { return (double)(float)x; }  // C# float arithmetic step

}  // namespace

std::string FileName(const std::string& name) {
    std::string s = name;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || strchr("<>:\"/\\|?*,", c)) s[i] = '_';
    }
    return s;
}

Game::~Game() { delete env_; }

bool Game::Open(const std::string& game_dir, std::string* err) {
    std::string d = game_dir;
    while (d.size() > 1 && (d[d.size() - 1] == '/' || d[d.size() - 1] == '\\')) d.erase(d.size() - 1);
    if (EndsWith(d, "_Data")) {
        data_dir = d;
        size_t sl = d.find_last_of("/\\");
        root = sl == std::string::npos ? "." : d.substr(0, sl);
    } else {
        std::vector<std::string> names, cands;
        ListNames(d, &names);
        for (size_t i = 0; i < names.size(); i++)
            if (EndsWith(names[i], "_Data") && IsDir(d + "/" + names[i])) cands.push_back(names[i]);
        if (cands.size() != 1) return Fail(err, "no single *_Data folder in " + d);
        root = d;
        data_dir = d + "/" + cands[0];
    }
    delete env_;
    env_ = new unityfs::Env(data_dir);
    files = env_->LoadPlayer();
    if (files.empty() || files[0]->unity_version.compare(0, 4, "2019") != 0)
        return Fail(err, "expected a Unity 2019.4 build (found " + (files.empty() ? std::string("?") : files[0]->unity_version) + ")");
    std::vector<std::string> bpaths;
    WalkBundles(data_dir + "/StreamingAssets/aa", &bpaths);
    for (size_t i = 0; i < bpaths.size(); i++) {
        std::vector<unityfs::SerializedFile*> got;
        std::string e;
        if (!env_->AddBundle(bpaths[i], &got, &e)) return Fail(err, bpaths[i] + ": " + e);
        bundles.insert(bundles.end(), got.begin(), got.end());
    }
    return true;
}

std::vector<Ref> Game::Objects(int cid, bool in_bundles) const {
    std::vector<Ref> out;
    const std::vector<unityfs::SerializedFile*>& v = in_bundles ? bundles : files;
    for (size_t i = 0; i < v.size(); i++)
        for (size_t k = 0; k < v[i]->objects.size(); k++)
            if (v[i]->objects[k].class_id == cid) out.push_back(Ref(v[i], &v[i]->objects[k]));
    return out;
}

Ref Game::ResolveRef(unityfs::SerializedFile* from, const unityfs::PPtr& p) const {
    unityfs::SerializedFile* owner = NULL;
    const unityfs::Object* o = from->Resolve(p, &owner);
    return o ? Ref(owner, o) : Ref();
}

// ---------- built-in classes ----------

bool Game::ReadTexInfo(const Ref& t, TexInfo* out, std::string* err) {
    size_t pre = t.o->size < 4096 ? t.o->size : 4096;
    std::vector<uint8_t> buf(pre);
    if (pre && !t.sf->ReadObjectPart(*t.o, 0, pre, &buf[0])) return Fail(err, "texture: read failed");
    Rd r(pre ? &buf[0] : NULL, pre, t.sf->big_endian);
    out->name = r.str();
    r.i32();
    r.b();
    r.align();
    out->w = r.i32();
    out->h = r.i32();
    r.i32();
    out->fmt = r.i32();
    out->mips = r.i32();
    r.skip(3);
    r.align();
    r.i32();
    r.i32();
    r.i32();
    r.skip(24);
    r.i32();
    r.i32();
    int32_t n = r.i32();
    if (!r.ok || n < 0) return Fail(err, "Texture2D " + out->name + ": bad header");
    out->n = (uint32_t)n;
    out->data_rel = (uint32_t)r.p;
    if (n) {
        if ((uint64_t)out->data_rel + (uint64_t)n > t.o->size) return Fail(err, "Texture2D " + out->name + ": data past object");
        uint64_t end = (out->data_rel + (uint64_t)n + 3) / 4 * 4;
        // Python checks the stream info after the data too: it must end exactly at the object end.
        std::vector<uint8_t> tail;
        if (end > t.o->size || t.o->size - end > 4096) return Fail(err, "Texture2D " + out->name + ": layout mismatch");
        tail.resize((size_t)(t.o->size - end));
        if (!tail.empty() && !t.sf->ReadObjectPart(*t.o, end, tail.size(), &tail[0])) return Fail(err, "texture: tail read failed");
        Rd tr(tail.empty() ? NULL : &tail[0], tail.size(), t.sf->big_endian);
        tr.u32(); tr.u32(); tr.str();
        if (!tr.ok || tr.p != tail.size()) return Fail(err, "Texture2D " + out->name + ": layout mismatch");
    } else {
        out->soff = r.u32();
        out->ssz = r.u32();
        out->spath = r.str();
        if (!EndCheck(r, *t.o, ("Texture2D " + out->name).c_str(), err)) return false;
    }
    return true;
}

bool Game::LoadTexRgba(const Ref& t, const TexInfo& info, std::vector<uint8_t>* rgba, std::string* err) {
    std::vector<uint8_t> raw;
    if (info.n) {
        raw.resize(info.n);
        if (!t.sf->ReadObjectPart(*t.o, info.data_rel, info.n, &raw[0])) return Fail(err, "texture data read failed");
    } else if (!t.sf->ReadStream(info.soff, info.ssz, info.spath, &raw)) {
        return Fail(err, "texture stream read failed: " + info.spath);
    }
    rgba->assign((size_t)info.w * (size_t)info.h * 4, 0);
    const char* e = NULL;
    if (!texdec::Decode(info.fmt, info.w, info.h, raw.empty() ? NULL : &raw[0], raw.size(), rgba->empty() ? NULL : &(*rgba)[0], &e))
        return Fail(err, std::string("texture ") + info.name + ": " + (e ? e : "decode failed"));
    return true;
}

bool Game::ReadSprite(const Ref& o, SpriteData* s, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "sprite read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    s->name = r.str();
    for (int i = 0; i < 4; i++) s->rect[i] = r.f32();
    for (int i = 0; i < 2; i++) s->offset[i] = F32s(r.f32());
    for (int i = 0; i < 4; i++) s->border[i] = F32s(r.f32());
    s->ppu = F32s(r.f32());
    for (int i = 0; i < 2; i++) s->pivot[i] = F32s(r.f32());
    r.u32();
    r.b();
    r.align();
    r.skip(24);
    for (int32_t c = r.count(4), i = 0; i < c && r.ok; i++) r.str();  // m_AtlasTags
    r.pptr();
    unityfs::PPtr tp = r.pptr();
    s->tex = ResolveRef(o.sf, tp);
    if (!s->tex.ok() || s->tex.o->class_id != CID_TEXTURE2D) return Fail(err, "sprite " + s->name + ": texture not found");
    r.pptr();
    for (int32_t c = r.count(16), i = 0; i < c && r.ok; i++) { r.pptr(); r.str(); }  // secondaryTextures
    { int32_t c = r.count(48); r.skip((size_t)c * 48); }                               // m_SubMeshes
    { size_t k; r.span(&k); }                                                          // m_IndexBuffer
    r.u32();
    { int32_t c = r.count(4); r.skip((size_t)c * 4); }                                 // m_Channels
    { size_t k; r.span(&k); }                                                          // m_DataSize
    { int32_t c = r.count(64); r.skip((size_t)c * 64); }                               // m_Bindpose
    for (int i = 0; i < 4; i++) s->texture_rect[i] = r.f32();
    for (int i = 0; i < 2; i++) s->texture_rect_offset[i] = r.f32();
    r.f32(); r.f32();  // atlas_rect_offset
    r.u32();           // settings
    for (int i = 0; i < 4; i++) r.f32();  // uv_transform
    r.f32();
    for (int32_t c = r.count(4), i = 0; i < c && r.ok; i++) { int32_t k = r.count(8); r.skip((size_t)k * 8); }  // m_PhysicsShape
    if (r.i32() != 0 && r.ok) return Fail(err, "sprite " + s->name + ": bones not supported");
    return EndCheck(r, *o.o, ("Sprite " + s->name).c_str(), err);
}

// Player Sprite -> rect/pivot/offset/border as AssetRipper writes them (float32 op order of raw_game.sprite_as_exported).
SpriteRec Game::ExportSprite(const SpriteData& s) {
    SpriteRec e;
    e.name = s.name;
    double R[4], T[4], P[2], piv[2], off[2], trim[4];
    for (int i = 0; i < 4; i++) { R[i] = F(s.rect[i]); T[i] = F(s.texture_rect[i]); }
    for (int i = 0; i < 2; i++) P[i] = F(s.pivot[i]);
    const double* tro = s.texture_rect_offset;
    for (int i = 0; i < 2; i++) {
        piv[i] = F(F(F(P[i] * R[2 + i]) - tro[i]) / T[2 + i]);
        off[i] = F(F(piv[i] - 0.5) * T[2 + i]);
    }
    trim[0] = tro[0];
    trim[1] = tro[1];
    trim[2] = F(F(R[2] - tro[0]) - T[2]);
    trim[3] = F(F(R[3] - tro[1]) - T[3]);
    for (int i = 0; i < 4; i++) {
        double v = s.border[i];
        e.border[i] = F32s(v != 0 ? F(v - trim[i]) : v);
        e.rect[i] = T[i];
    }
    for (int i = 0; i < 2; i++) { e.pivot[i] = F32s(piv[i]); e.offset[i] = F32s(off[i]); }
    e.ppu = s.ppu;
    e.tex = s.tex;
    return e;
}

bool Game::ReadAudio(const Ref& o, std::string* name, std::vector<uint8_t>* fsb, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "audio read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    *name = r.str();
    r.skip(20);
    r.skip(2);
    r.align();
    r.i32();
    r.skip(3);
    r.align();
    std::string src = r.str();
    uint64_t off = r.u64(), sz = r.u64();
    r.i32();
    if (!EndCheck(r, *o.o, ("AudioClip " + *name).c_str(), err)) return false;
    if (sz > 0x7fffffffu || !o.sf->ReadStream(off, (uint32_t)sz, src, fsb)) return Fail(err, "AudioClip " + *name + ": stream read failed");
    return true;
}

bool Game::ReadFont(const Ref& o, std::string* name, std::vector<uint8_t>* data, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "font read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    *name = r.str();
    r.f32(); r.pptr(); r.f32(); r.pptr(); r.i32(); r.f32(); r.i32(); r.i32(); r.i32();
    for (int32_t c = r.count(41), i = 0; i < c && r.ok; i++) { r.skip(40); r.b(); r.align(); }  // m_CharacterRects
    { int32_t c = r.count(8); r.skip((size_t)c * 8); }                                        // m_KerningValues
    r.f32();
    size_t k = 0;
    const uint8_t* p = r.span(&k);
    if (!r.ok) return Fail(err, "Font " + *name + ": layout mismatch");
    data->assign(p, p + k);
    return true;
}

bool Game::ReadTextAsset(const Ref& o, std::string* name, std::vector<uint8_t>* data, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "textasset read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    *name = r.str();
    size_t k = 0;
    const uint8_t* p = r.span(&k);
    if (!EndCheck(r, *o.o, ("TextAsset " + *name).c_str(), err)) return false;
    data->assign(p, p + k);
    return true;
}

// ---------- MonoBehaviour ----------

std::string Game::ScriptName(const Ref& m) {
    uint8_t h[28];
    if (m.o->size < 28 || !m.sf->ReadObjectPart(*m.o, 0, 28, h)) return std::string();
    Rd r(h, 28, m.sf->big_endian);
    r.pptr();
    r.u8();
    r.align();
    unityfs::PPtr sp = r.pptr();
    std::pair<const unityfs::SerializedFile*, std::pair<int32_t, int64_t> > key(m.sf, std::make_pair(sp.file_id, sp.path_id));
    std::map<std::pair<const unityfs::SerializedFile*, std::pair<int32_t, int64_t> >, std::string>::iterator it = scripts_.find(key);
    if (it != scripts_.end()) return it->second;
    std::string name;
    Ref so = ResolveRef(m.sf, sp);
    if (so.ok()) {
        std::vector<uint8_t> b;
        if (so.sf->ReadObject(*so.o, &b)) {
            Rd sr(b.empty() ? NULL : &b[0], b.size(), so.sf->big_endian);
            sr.str();
            sr.i32();
            sr.skip(16);
            name = sr.str();
            if (!sr.ok) name.clear();
        }
    }
    scripts_[key] = name;
    return name;
}

std::vector<Ref> Game::Monos(const std::string& cls) {
    if (!mono_built_) {
        mono_built_ = true;
        std::vector<Ref> all = Objects(CID_MONOBEHAVIOUR, false);
        for (size_t i = 0; i < all.size(); i++) mono_[ScriptName(all[i])].push_back(all[i]);
    }
    std::map<std::string, std::vector<Ref> >::iterator it = mono_.find(cls);
    return it == mono_.end() ? std::vector<Ref>() : it->second;
}

bool Game::OpenMono(const Ref& o, std::vector<uint8_t>* buf, Rd* r, std::string* name, std::string* err) {
    if (!o.sf->ReadObject(*o.o, buf)) return Fail(err, "mono read failed");
    *r = Rd(buf->empty() ? NULL : &(*buf)[0], buf->size(), o.sf->big_endian);
    r->pptr();
    r->u8();
    r->align();
    r->pptr();
    *name = r->str();
    if (!r->ok) return Fail(err, "mono header overrun");
    return true;
}

// ---------- particle effects ----------

bool Game::ReadGameObject(const Ref& o, GoData* g, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "gameobject read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    g->comps.clear();
    for (int32_t c = r.count(12), i = 0; i < c && r.ok; i++) g->comps.push_back(ResolveRef(o.sf, r.pptr()));
    r.u32();
    g->name = r.str();
    r.u16();
    g->active = r.b();
    return EndCheck(r, *o.o, "GameObject", err);
}

bool Game::ReadTransform(const Ref& o, TrData* t, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "transform read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    t->go = ResolveRef(o.sf, r.pptr());
    for (int i = 0; i < 4; i++) t->rot[i] = r.f32();
    for (int i = 0; i < 3; i++) t->pos[i] = r.f32();
    for (int i = 0; i < 3; i++) r.f32();
    t->children.clear();
    for (int32_t c = r.count(12), i = 0; i < c && r.ok; i++) t->children.push_back(ResolveRef(o.sf, r.pptr()));
    t->father = r.pptr();
    return EndCheck(r, *o.o, "Transform", err);
}

namespace {

#include "pc_layouts.inc"

struct Field {
    std::string name, kind;  // kind: leaf type, "{" struct, "[" vector of structs
    bool align;
    std::vector<Field> sub;
    Field() : align(false) {}
};

void ParseLayout(const char* text, std::vector<Field>* root) {
    std::vector<std::vector<Field>*> stack;
    std::vector<Field>* cur = root;
    const char* p = text;
    while (*p) {
        const char* e = strchr(p, '\n');
        std::string line = e ? std::string(p, e) : std::string(p);
        p = e ? e + 1 : p + strlen(p);
        std::vector<std::string> t;
        size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && isspace((unsigned char)line[i])) i++;
            size_t j = i;
            while (j < line.size() && !isspace((unsigned char)line[j])) j++;
            if (j > i) t.push_back(line.substr(i, j - i));
            i = j;
        }
        if (t.empty()) continue;
        if (t.back() == "{" || t.back() == "[") {
            Field f;
            f.name = t[0];
            f.kind = t.back();
            cur->push_back(f);
            stack.push_back(cur);
            cur = &cur->back().sub;
        } else if (t[0] == "}" || t[0] == "]") {
            cur = stack.back();
            stack.pop_back();
        } else {
            Field f;
            f.name = t[0];
            f.kind = t[1];
            f.align = t.size() > 2 && t[2] == "A";
            cur->push_back(f);
        }
    }
}

Val FltV(double d) { Val v; v.k = Val::FLT; v.f = d; return v; }
Val IntV(int64_t i) { Val v; v.k = Val::INT; v.i = i; return v; }
Val& Put(Val* d, const char* k) {
    d->k = Val::DICT;
    d->kv.push_back(std::make_pair(std::string(k), Val()));
    return d->kv.back().second;
}
Val FltList(Rd& r, int n) {
    Val v;
    v.k = Val::LIST;
    for (int i = 0; i < n; i++) v.l.push_back(FltV(r.f32()));
    return v;
}
Val ReadCurve(Rd& r) {
    Val c;
    Val& keys = Put(&c, "m_Curve");
    keys.k = Val::LIST;
    for (int32_t n = r.count(28), i = 0; i < n && r.ok; i++) {
        Val k;
        Put(&k, "time") = FltV(r.f32());
        Put(&k, "value") = FltV(r.f32());
        Put(&k, "inSlope") = FltV(r.f32());
        Put(&k, "outSlope") = FltV(r.f32());
        Put(&k, "weightedMode") = IntV(r.i32());
        Put(&k, "inWeight") = FltV(r.f32());
        Put(&k, "outWeight") = FltV(r.f32());
        keys.l.push_back(k);
    }
    Put(&c, "m_PreInfinity") = IntV(r.i32());
    Put(&c, "m_PostInfinity") = IntV(r.i32());
    Put(&c, "m_RotationOrder") = IntV(r.i32());
    return c;
}
Val ReadGradient(Rd& r) {
    Val g;
    char nm[24];
    for (int i = 0; i < 8; i++) { snprintf(nm, sizeof nm, "key%d", i); Put(&g, nm) = FltList(r, 4); }
    for (int i = 0; i < 8; i++) { snprintf(nm, sizeof nm, "ctime%d", i); Put(&g, nm) = IntV(r.u16()); }
    for (int i = 0; i < 8; i++) { snprintf(nm, sizeof nm, "atime%d", i); Put(&g, nm) = IntV(r.u16()); }
    Put(&g, "m_Mode") = IntV(r.i32());
    Put(&g, "m_NumColorKeys") = IntV(r.u8());
    Put(&g, "m_NumAlphaKeys") = IntV(r.u8());
    r.align();
    return g;
}

Val ReadLeaf(Rd& r, const std::string& t) {
    if (t == "f") return FltV(r.f32());
    if (t == "i") return IntV(r.i32());
    if (t == "u") return IntV(r.u32());
    if (t == "b") return IntV(r.u8());
    if (t == "h") return IntV(r.i16());
    if (t == "H2") { Val v; v.k = Val::LIST; v.l.push_back(IntV(r.u16())); v.l.push_back(IntV(r.u16())); return v; }
    if (t == "P") { Val v; v.k = Val::PPTR; v.file = r.i32(); v.i = r.i64(); return v; }
    if (t == "V2") return FltList(r, 2);
    if (t == "V3") return FltList(r, 3);
    if (t == "V4" || t == "C") return FltList(r, 4);
    if (t == "MMC") {
        Val m;
        Put(&m, "minMaxState") = IntV(r.i16());
        r.align();
        Put(&m, "scalar") = FltV(r.f32());
        Put(&m, "minScalar") = FltV(r.f32());
        Put(&m, "maxCurve") = ReadCurve(r);
        Put(&m, "minCurve") = ReadCurve(r);
        return m;
    }
    if (t == "MMG") {
        Val m;
        Put(&m, "minMaxState") = IntV(r.i16());
        r.align();
        Put(&m, "minColor") = FltList(r, 4);
        Put(&m, "maxColor") = FltList(r, 4);
        Put(&m, "maxGradient") = ReadGradient(r);
        Put(&m, "minGradient") = ReadGradient(r);
        return m;
    }
    r.ok = false;
    return Val();
}

void ReadFields(Rd& r, const std::vector<Field>& fs, Val* d, int depth) {
    d->k = Val::DICT;
    for (size_t i = 0; i < fs.size() && r.ok; i++) {
        const Field& f = fs[i];
        Val& v = Put(d, f.name.c_str());
        if (f.kind == "{") {
            ReadFields(r, f.sub, &v, depth + 1);
        } else if (f.kind == "[") {
            v.k = Val::LIST;
            for (int32_t n = r.count(1), k = 0; k < n && r.ok; k++) {
                v.l.push_back(Val());
                ReadFields(r, f.sub, &v.l.back(), depth + 1);
            }
        } else {
            v = ReadLeaf(r, f.kind);
            if (f.align) r.align();
        }
    }
}

const std::vector<Field>& Layout(const char* text) {
    static std::map<const char*, std::vector<Field> > cache;
    std::map<const char*, std::vector<Field> >::iterator it = cache.find(text);
    if (it == cache.end()) {
        std::vector<Field> root;
        ParseLayout(text, &root);
        it = cache.insert(std::make_pair(text, root)).first;
    }
    return it->second;
}

}  // namespace

bool Game::ReadParticleSystem(const Ref& o, Val* v, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "particle system read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    ReadFields(r, Layout(kPsLayout), v, 0);
    return EndCheck(r, *o.o, "ParticleSystem", err);
}

bool Game::ReadParticleRenderer(const Ref& o, std::vector<Ref>* materials, int* sorting, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "particle renderer read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    Val d;
    ReadFields(r, Layout(kRendererPrefix), &d, 0);
    if (!r.ok) return Fail(err, "ParticleSystemRenderer: layout mismatch (short)");
    int64_t sl = d.at("m_SortingLayer").integer();
    if (sl != 0 && sl > 64) return Fail(err, "ParticleSystemRenderer: layout mismatch (sorting layer)");
    materials->clear();
    const Val& ms = d.at("m_Materials");
    for (size_t i = 0; i < ms.size(); i++) {
        unityfs::PPtr p;
        p.file_id = ms[i].at("item").file;
        p.path_id = ms[i].at("item").i;
        Ref m = ResolveRef(o.sf, p);
        if (m.ok() && m.o->class_id != CID_MATERIAL) return Fail(err, "ParticleSystemRenderer: layout mismatch (materials)");
        materials->push_back(m);
    }
    *sorting = (int)d.at("m_SortingOrder").integer();
    return true;
}

bool Game::ReadMaterial(const Ref& o, MatData* m, std::string* err) {
    std::vector<uint8_t> buf;
    if (!o.sf->ReadObject(*o.o, &buf)) return Fail(err, "material read failed");
    Rd r(buf.empty() ? NULL : &buf[0], buf.size(), o.sf->big_endian);
    m->name = r.str();
    r.pptr();
    r.str();
    r.u32();
    r.skip(2);
    r.align();
    r.i32();
    for (int32_t c = r.count(8), i = 0; i < c && r.ok; i++) { r.str(); r.str(); }
    for (int32_t c = r.count(4), i = 0; i < c && r.ok; i++) r.str();
    for (int32_t c = r.count(4), i = 0; i < c && r.ok; i++) {
        std::string k = r.str();
        unityfs::PPtr p = r.pptr();
        m->tex[k] = ResolveRef(o.sf, p);
        for (int j = 0; j < 4; j++) r.f32();
    }
    for (int32_t c = r.count(8), i = 0; i < c && r.ok; i++) { r.str(); r.f32(); }
    for (int32_t c = r.count(20), i = 0; i < c && r.ok; i++) {
        std::string k = r.str();
        std::vector<double> col;
        for (int j = 0; j < 4; j++) col.push_back(r.f32());
        m->col[k] = col;
    }
    return EndCheck(r, *o.o, ("Material " + m->name).c_str(), err);
}

}  // namespace pcconv
