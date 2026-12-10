#include "pc_read.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

namespace pcconv {

static const Val kNone;

const Val& Val::at(const char* key) const {
    for (size_t i = 0; i < kv.size(); i++)
        if (kv[i].first == key) return kv[i].second;
    return kNone;
}
bool Val::has(const char* key) const {
    for (size_t i = 0; i < kv.size(); i++)
        if (kv[i].first == key) return true;
    return false;
}

// FW: Python-equal float32 shortest round-trip (struct.pack('<f') + '%.{p}g' search)
double F32s(double x) {
    float xf = (float)x;
    if (x != x) return x;
    for (int p = 1; p < 10; p++) {
        char buf[64];
        snprintf(buf, sizeof buf, "%.*g", p, x);
        double v = strtod(buf, NULL);
        if ((float)v == xf) {
            uint32_t a, b;
            float vf = (float)v;
            memcpy(&a, &vf, 4);
            memcpy(&b, &xf, 4);
            if (a == b) return v;
        }
    }
    return x;
}

namespace {

// Built-in type-tree string table (offsets with bit 31 set), copied from unity_raw.py _common().
const char kCommon[] =
    "AABB\0AnimationClip\0AnimationCurve\0AnimationState\0Array\0Base\0BitField\0bitset\0bool\0char\0ColorRGBA\0"
    "Component\0data\0deque\0double\0dynamic_array\0FastPropertyName\0first\0float\0Font\0GameObject\0"
    "Generic Mono\0GradientNEW\0GUID\0GUIStyle\0int\0list\0long long\0map\0Matrix4x4f\0MdFour\0MonoBehaviour\0"
    "MonoScript\0m_ByteSize\0m_Curve\0m_EditorClassIdentifier\0m_EditorHideFlags\0m_Enabled\0"
    "m_ExtensionPtr\0m_GameObject\0m_Index\0m_IsArray\0m_IsStatic\0m_MetaFlag\0m_Name\0m_ObjectHideFlags\0"
    "m_PrefabInternal\0m_PrefabParentObject\0m_Script\0m_StaticEditorFlags\0m_Type\0m_Version\0Object\0"
    "pair\0PPtr<Component>\0PPtr<GameObject>\0PPtr<Material>\0PPtr<MonoBehaviour>\0PPtr<MonoScript>\0"
    "PPtr<Object>\0PPtr<Prefab>\0PPtr<Sprite>\0PPtr<TextAsset>\0PPtr<Texture>\0PPtr<Texture2D>\0"
    "PPtr<Transform>\0Prefab\0Quaternionf\0Rectf\0RectInt\0RectOffset\0second\0set\0short\0size\0SInt16\0"
    "SInt32\0SInt64\0SInt8\0staticvector\0string\0TextAsset\0TextMesh\0Texture\0Texture2D\0Transform\0"
    "TypelessData\0UInt16\0UInt32\0UInt64\0UInt8\0unsigned int\0unsigned long long\0unsigned short\0vector\0"
    "Vector2f\0Vector3f\0Vector4f\0m_ScriptingClassIdentifier\0Gradient\0Type*\0int2_storage\0int3_storage\0"
    "BoundsInt\0m_CorrespondingSourceObject\0m_PrefabInstance\0m_PrefabAsset\0FileSize\0Hash128\0";

std::string NodeName(const unityfs::Type& t, uint32_t off) {
    if (off & 0x80000000u) {
        uint32_t o = off & 0x7fffffffu;
        if (o < sizeof(kCommon) - 1) return std::string(kCommon + o);
        char b[24];
        snprintf(b, sizeof b, "?%u", (unsigned)o);
        return b;
    }
    if (off >= t.strings.size()) return "?";
    const char* s = t.strings.c_str() + off;
    size_t m = t.strings.size() - off;
    return std::string(s, strnlen(s, m));
}

struct Node {
    int level;
    std::string type, name;
    int size, meta;
};

struct TreeReader {
    std::vector<Node> n;
    Rd r;
    int depth;
    bool bad;
    TreeReader() : depth(0), bad(false) {}

    void Children(size_t i, std::vector<size_t>* out) const {
        int lv = n[i].level;
        for (size_t j = i + 1; j < n.size() && n[j].level > lv; j++)
            if (n[j].level == lv + 1) out->push_back(j);
    }
    static bool Prim(const std::string& t, int* sz, char* kind) {
        struct P { const char* n; int sz; char k; };  // k: i signed, u unsigned, f float, b bool
        static const P tab[] = {{"SInt8", 1, 'i'}, {"UInt8", 1, 'u'}, {"char", 1, 'u'}, {"bool", 1, 'b'},
            {"SInt16", 2, 'i'}, {"short", 2, 'i'}, {"UInt16", 2, 'u'}, {"unsigned short", 2, 'u'},
            {"SInt32", 4, 'i'}, {"int", 4, 'i'}, {"UInt32", 4, 'u'}, {"unsigned int", 4, 'u'}, {"Type*", 4, 'u'},
            {"SInt64", 8, 'i'}, {"long long", 8, 'i'}, {"UInt64", 8, 'u'}, {"unsigned long long", 8, 'u'},
            {"FileSize", 8, 'u'}, {"float", 4, 'f'}, {"double", 8, 'f'}};
        for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++)
            if (t == tab[i].n) { *sz = tab[i].sz; *kind = tab[i].k; return true; }
        return false;
    }
    void Value(size_t i, Val* v) {
        if (!r.ok || bad || ++depth > 64) { bad = true; depth--; return; }
        const Node& nd = n[i];
        std::vector<size_t> ch;
        Children(i, &ch);
        if (nd.type == "string") {
            v->k = Val::STR;
            v->s = r.str();
        } else if (!ch.empty() && n[ch[0]].type == "Array") {
            size_t arr = ch[0];
            std::vector<size_t> ac;
            Children(arr, &ac);
            if (ac.size() < 2) { bad = true; depth--; return; }
            size_t el = ac[1];
            int32_t cnt = r.count(1);
            std::vector<size_t> ec;
            Children(el, &ec);
            if ((n[el].type == "UInt8" || n[el].type == "char") && ec.empty()) {
                v->k = Val::BYTES;
                if (cnt >= 0 && r.need((size_t)cnt)) { v->s.assign((const char*)r.d + r.p, (size_t)cnt); r.p += (size_t)cnt; }
            } else {
                v->k = Val::LIST;
                for (int32_t k = 0; k < cnt && r.ok && !bad; k++) {
                    v->l.push_back(Val());
                    Value(el, &v->l.back());
                }
            }
            if ((n[arr].meta | nd.meta) & 0x4000) r.align();
        } else if (ch.empty()) {
            int sz = 0;
            char kind = 0;
            if (Prim(nd.type, &sz, &kind)) {
                uint64_t u = 0;
                if (sz == 1) u = r.u8();
                else if (sz == 2) u = r.u16();
                else if (sz == 4) u = r.u32();
                else u = r.u64();
                if (kind == 'f') {
                    v->k = Val::FLT;
                    if (sz == 4) { uint32_t b = (uint32_t)u; float f; memcpy(&f, &b, 4); v->f = f; }
                    else { double d; memcpy(&d, &u, 8); v->f = d; }
                } else {
                    v->k = Val::INT;
                    if (kind == 'i') {
                        if (sz == 1) v->i = (int8_t)u;
                        else if (sz == 2) v->i = (int16_t)u;
                        else if (sz == 4) v->i = (int32_t)u;
                        else v->i = (int64_t)u;
                    } else if (kind == 'b') v->i = u != 0;
                    else v->i = (int64_t)u;
                }
            } else if (nd.size > 0) {
                v->k = Val::BYTES;
                if (r.need((size_t)nd.size)) { v->s.assign((const char*)r.d + r.p, (size_t)nd.size); r.p += (size_t)nd.size; }
            }
            if (nd.meta & 0x4000) r.align();
        } else {
            v->k = Val::DICT;
            for (size_t c = 0; c < ch.size() && r.ok && !bad; c++) {
                v->kv.push_back(std::make_pair(n[ch[c]].name, Val()));
                Value(ch[c], &v->kv.back().second);
            }
            if (nd.meta & 0x4000) r.align();
        }
        depth--;
    }
};

}  // namespace

bool ReadTree(const unityfs::SerializedFile& sf, const unityfs::Object& o, Val* out, std::string* err) {
    if (o.type_index < 0 || (size_t)o.type_index >= sf.types.size() || sf.types[(size_t)o.type_index].nodes.empty()) {
        if (err) *err = "object has no type tree";
        return false;
    }
    const unityfs::Type& t = sf.types[(size_t)o.type_index];
    std::vector<uint8_t> buf;
    if (!sf.ReadObject(o, &buf)) { if (err) *err = "read failed"; return false; }
    TreeReader tr;
    for (size_t i = 0; i < t.nodes.size(); i++) {
        Node nd;
        nd.level = t.nodes[i].level;
        nd.type = NodeName(t, t.nodes[i].type_str_off);
        nd.name = NodeName(t, t.nodes[i].name_str_off);
        nd.size = t.nodes[i].byte_size;
        nd.meta = t.nodes[i].meta_flags;
        tr.n.push_back(nd);
    }
    tr.r = Rd(buf.empty() ? NULL : &buf[0], buf.size(), sf.big_endian);
    *out = Val();
    tr.Value(0, out);
    if (!tr.r.ok || tr.bad) { if (err) *err = "type tree read overran the object"; return false; }
    return true;
}

}  // namespace pcconv
