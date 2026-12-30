// Xbox 360 STFS (CON/LIVE/PIRS) package reader: port of vita/tools/convert360/stfs.py (same addressing, same results).
// Reads from the file on demand (header + file table at open, then one file's blocks per ReadFile): the package is
// never held in RAM. OpenMemory (tests) keeps a buffer instead.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

struct StfsEntry {
    std::string name, path;   // path = names joined with '/' up the parent chain
    bool consecutive = false, dir = false;
    uint32_t blocks = 0, start = 0, size = 0;
    int parent = -1;
};

// Kind of the last failure, beside the error string (which stays the detailed message).
enum class StfsError : uint8_t {
    None = 0,
    Open,      // the file cannot be opened, sized or read
    NotStfs,   // no CON /LIVE/PIRS magic, or smaller than a package header
    BadName,   // a file-table name that is too long or could leave the output folder
    CutShort,  // the package ends before a file, the file table or a hash table (interrupted copy)
    Corrupt,   // anything else: block index past the volume, bad parent, oversized table, SVOD
};

class Stfs {
public:
    Stfs() {}
    ~Stfs() { Close(); }
    Stfs(const Stfs&) = delete;
    Stfs& operator=(const Stfs&) = delete;
    void Close();
    bool OpenFile(const std::string& path, std::string* err);
    bool OpenMemory(std::vector<uint8_t> data, std::string* err);
    const std::vector<StfsEntry>& Files() const { return files_; }
    bool ReadFile(const StfsEntry& e, std::vector<uint8_t>* out, std::string* err) const;
    // FW: FW-STFS-CHUNKED-READ: same bytes as ReadFile, handed to sink in file order in pieces of chunk bytes (rounded up to 4 KB; the
    // last one is shorter), so peak memory is one piece, not the member. sink false = stop, returns false with LastError None. On a
    // damaged package the pieces before the damage were already delivered: write to a temporary file and rename on true.
    bool ReadChunks(const StfsEntry& e, size_t chunk, bool (*sink)(void* ctx, const uint8_t* p, size_t n), void* ctx, std::string* err) const;
    // For ranged reads (modules/xvc): the 4 KB package block (offset >> 12) of each data block of e, in file order.
    // Fails unless all e.size bytes lie inside the package. Reads hash tables through f, the caller's own handle on
    // the same package, so concurrent calls with different handles do not race. OpenFile only.
    bool MapBlocks(const StfsEntry& e, FILE* f, std::vector<uint32_t>* out, std::string* err) const;
    // Fails unless the whole file table lies inside the package (OpenFile checks this too).
    bool CheckTable(FILE* f, std::string* err) const;
    uint32_t TitleId() const { return title_id_; }
    const std::string& DisplayName() const { return display_name_; }  // UTF-8
    uint32_t ContentType() const { return content_type_; }   // header 0x344, big-endian
    const char* Magic() const { return magic_; }              // "CON ", "LIVE" or "PIRS"; "" when not open
    uint32_t TotalBlocks() const { return total_blocks_; }    // allocated block count of the volume descriptor
    // Set by OpenFile/OpenMemory/ReadFile/MapBlocks/CheckTable on failure, None on success (atomic: MapBlocks may
    // run on several threads; the last writer wins).
    StfsError LastError() const { return (StfsError)kind_.load(std::memory_order_relaxed); }

private:
    bool fail(StfsError k, std::string* err, const std::string& msg) const;
    // Reads n bytes at addr; *got < n at the end of the package (python slice semantics).
    bool readAt(uint64_t addr, size_t n, uint8_t* dst, size_t* got) const;
    uint64_t backingData(uint32_t b) const;
    uint64_t blockAddr(uint32_t b) const { return (backingData(b) << 12) + first_table_; }
    uint64_t l0HashBlock(uint32_t b) const;
    bool nextBlock(uint32_t b, uint32_t* nb) const;
    // next (optional): the block that follows the last one read
    bool readBlocks(uint32_t start, uint32_t count, bool consecutive, std::vector<uint8_t>* out, std::string* err, uint32_t* next = nullptr) const;
    bool parse(std::string* err);

    FILE* f_ = nullptr;
    std::vector<uint8_t> mem_;
    uint64_t size_ = 0;
    std::vector<StfsEntry> files_;
    uint32_t header_size_ = 0, title_id_ = 0, ft_blocks_ = 0, ft_start_ = 0, total_blocks_ = 0, content_type_ = 0;
    uint64_t first_table_ = 0;
    uint64_t block_limit_ = 0;  // allocated + unallocated blocks: a valid block index is below this
    char magic_[5] = {0, 0, 0, 0, 0};
    mutable std::atomic<uint8_t> kind_{0};
    int sex_ = 0, step0_ = 0;
    std::string display_name_;
};

}  // namespace x360conv
