// Unity serialized-file / UnityFS bundle reader for the on-Vita PC converter (card L2j step 1).
// Port of vita/tools/convert/unity_raw.py (format 9..22, header+type table+object table, PPtr resolve,
// LZ4/LZ4HC block decompress, .resS/.resource stream reads). Only metadata is held in memory; object bytes and
// stream data are read from the file on demand (never load the 85 MB .resS whole). 32-bit safe: all sizes that may
// exceed 2 GB are explicit int64/uint64, no `long`.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace unityfs {

// FW: Unity asset reading (mixed with game logic: none)
struct TypeNode {  // one type-tree node (only present when the file carries trees, e.g. bundles)
    uint16_t version;
    uint8_t level;
    uint8_t type_flags;
    uint32_t type_str_off, name_str_off;
    int32_t byte_size, index, meta_flags;
};

struct Type {
    int32_t class_id;
    int32_t script_index;  // -1 when none
    bool has_script_hash;  // class 114 (MonoBehaviour)
    uint8_t script_hash[16];
    uint8_t old_hash[16];
    std::vector<TypeNode> nodes;  // empty without type tree
    std::string strings;          // tree string table
};

struct Object {
    int64_t path_id;
    uint64_t start;     // relative to the data section
    uint64_t offset;    // absolute offset in the file/buffer (data_off + start)
    uint32_t size;
    int32_t type_index;
    int32_t class_id;
    int32_t script_index;
};

struct PPtr {
    int32_t file_id;
    int64_t path_id;
};

struct ScriptRef {
    int32_t file_index;
    int64_t path_id;
};

class Env;

// Byte source: a file read on demand, or an in-memory buffer (bundle node).
class Source {
public:
    Source() : f_(NULL), size_(0) {}
    ~Source();
    bool OpenFile(const std::string& path);
    void OpenMemory(const std::vector<uint8_t>& buf);
    bool Read(uint64_t off, void* dst, size_t n) const;  // false on short read
    uint64_t size() const { return size_; }

private:
    Source(const Source&);
    Source& operator=(const Source&);
    FILE* f_;
    std::vector<uint8_t> mem_;
    uint64_t size_;
};

class SerializedFile {
public:
    SerializedFile() : version(0), big_endian(false), platform(0), has_typetree(false), data_off(0), env(NULL) {}
    // Parse the header + metadata of `path`; keeps the file open for ReadObject. false + err on failure.
    bool OpenFile(const std::string& name, const std::string& path, std::string* err);
    // Same for an in-memory buffer (bundle node). `siblings` = bundle nodes for .resS lookup (may be NULL).
    bool OpenMemory(const std::string& name, const std::vector<uint8_t>& buf, std::string* err);

    const Object* Find(int64_t path_id) const;
    // PPtr (fileID, pathID) -> Object or NULL; external files are loaded through env (may be NULL).
    const Object* Resolve(const PPtr& p, SerializedFile** owner) ;
    bool ReadObject(const Object& o, std::vector<uint8_t>* out) const;
    // L2j4: read n bytes at `rel` inside the object (headers of big textures/fonts without loading the pixels).
    bool ReadObjectPart(const Object& o, uint64_t rel, size_t n, void* dst) const;
    // StreamingInfo -> bytes: bundle sibling node, else a file next to the player files via env.
    bool ReadStream(uint64_t offset, uint32_t size, const std::string& path, std::vector<uint8_t>* out);

    std::string name;
    std::string unity_version;
    uint32_t version;
    bool big_endian;
    int32_t platform;
    bool has_typetree;
    uint64_t data_off;
    std::vector<Type> types;
    std::vector<Object> objects;
    std::vector<ScriptRef> scripts;
    std::vector<std::string> externals;
    Env* env;
    std::map<std::string, std::vector<uint8_t> >* resources;  // bundle sibling nodes (owned by Env)

private:
    bool Parse(const std::vector<uint8_t>& meta, std::string* err);
    Source src_;
    std::map<int64_t, size_t> by_id_;
};

struct BundleNode {
    std::string name;
    std::vector<uint8_t> data;
};

// LZ4 block decompress; false on corrupt input or size mismatch.
bool Lz4Block(const uint8_t* src, size_t srclen, uint8_t* dst, size_t dstlen);
// UnityFS bundle (compression none/LZ4/LZ4HC; LZMA -> error). Loads every node into memory (aa bundles are tiny).
bool ReadBundle(const std::string& path, std::vector<BundleNode>* nodes, std::string* err);

// The game's *_Data folder.
class Env {
public:
    explicit Env(const std::string& data_dir) : dir(data_dir) {}
    ~Env();
    SerializedFile* File(const std::string& name);  // by base name, cached; NULL if absent
    // Add a .bundle; returns its serialized nodes in node order (resS/resource nodes kept as siblings).
    bool AddBundle(const std::string& path, std::vector<SerializedFile*>* out, std::string* err);
    bool ReadRes(const std::string& base, uint64_t off, uint32_t size, std::vector<uint8_t>* out);
    // globalgamemanagers, globalgamemanagers.assets, resources.assets, level0.., sharedassets0.assets.. (build order)
    std::vector<SerializedFile*> LoadPlayer();

    std::string dir;

private:
    std::map<std::string, SerializedFile*> files_;
    std::map<std::string, FILE*> res_;
    std::vector<std::map<std::string, std::vector<uint8_t> >*> bundle_res_;
};

}  // namespace unityfs
