// Xbox 360 STFS (CON/LIVE/PIRS) package reader: port of vita/tools/convert360/stfs.py (same addressing, same results).
// The whole package is held in memory (~10 MB for Miner Dig Deep); files are copied out on request.
#pragma once
#include <cstddef>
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

class Stfs {
public:
    bool OpenFile(const std::string& path, std::string* err);
    bool OpenMemory(std::vector<uint8_t> data, std::string* err);
    const std::vector<StfsEntry>& Files() const { return files_; }
    bool ReadFile(const StfsEntry& e, std::vector<uint8_t>* out, std::string* err) const;
    uint32_t TitleId() const { return title_id_; }
    const std::string& DisplayName() const { return display_name_; }  // UTF-8

private:
    uint64_t backingData(uint32_t b) const;
    uint64_t blockAddr(uint32_t b) const { return (backingData(b) << 12) + first_table_; }
    uint64_t l0HashBlock(uint32_t b) const;
    bool nextBlock(uint32_t b, uint32_t* nb) const;
    bool readBlocks(uint32_t start, uint32_t count, bool consecutive, std::vector<uint8_t>* out, std::string* err) const;
    bool parse(std::string* err);

    std::vector<uint8_t> d_;
    std::vector<StfsEntry> files_;
    uint32_t header_size_ = 0, title_id_ = 0, ft_blocks_ = 0, ft_start_ = 0, total_blocks_ = 0;
    uint64_t first_table_ = 0;
    int sex_ = 0, step0_ = 0;
    std::string display_name_;
};

}  // namespace x360conv
