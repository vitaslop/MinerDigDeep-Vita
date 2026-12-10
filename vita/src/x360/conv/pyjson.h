// Minimal JSON writer that reproduces Python's json.dump output byte for byte (float repr, escapes, indent, sort_keys),
// so the converted pack equals pack360.py --native.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace x360conv {

struct PyJson {
    enum Type { Null, Int, Float, Str, List, Obj } t = Null;
    int64_t i = 0;
    double f = 0;
    std::string s;                                       // UTF-8
    std::vector<PyJson> items;                           // List
    std::vector<std::pair<std::string, PyJson> > kv;     // Obj, in insertion order

    static PyJson MakeInt(int64_t v) { PyJson j; j.t = Int; j.i = v; return j; }
    static PyJson MakeFloat(double v) { PyJson j; j.t = Float; j.f = v; return j; }
    static PyJson MakeStr(const std::string& v) { PyJson j; j.t = Str; j.s = v; return j; }
    static PyJson MakeList() { PyJson j; j.t = List; return j; }
    static PyJson MakeObj() { PyJson j; j.t = Obj; return j; }
    PyJson& Add(const PyJson& v) { items.push_back(v); return items.back(); }
    PyJson& Set(const std::string& k, const PyJson& v);  // replaces an existing key (python dict assignment)
};

// Python float.__repr__ ("0.5", "12.0", "1e-05", "-0.0", "inf" as Infinity in json).
std::string PyFloatRepr(double v);

// json.dumps(v, ensure_ascii=?, separators=(',', ':')) when indent < 0, else json.dumps(v, indent=indent, sort_keys=?)
std::string PyJsonDump(const PyJson& v, int indent, bool sort_keys, bool ensure_ascii);

}  // namespace x360conv
