// Block addressing follows StfsPackage of Velocity (https://github.com/hetelek/Velocity, GPL-3.0); female/first-table packages only.
#include "stfs.h"

#include <cstdio>

namespace x360conv {

static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t le24(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16); }
static uint32_t be24(const uint8_t* p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

static const uint32_t BLOCK = 0x1000;

bool Stfs::OpenFile(const std::string& path, std::string* err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { if (err) *err = "cannot open " + path; return false; }
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
    fclose(f);
    return OpenMemory(std::move(data), err);
}

bool Stfs::OpenMemory(std::vector<uint8_t> data, std::string* err) {
    d_ = std::move(data);
    files_.clear();
    return parse(err);
}

uint64_t Stfs::backingData(uint32_t b) const {
    uint64_t s = (uint64_t)sex_;
    uint64_t r = ((uint64_t)((b + 0xAA) / 0xAA) << s) + b;
    if (b < 0xAA) return r;
    if (b < 0x70E4) return r + ((uint64_t)((b + 0x70E4) / 0x70E4) << s);
    return (1ull << s) + r + ((uint64_t)((b + 0x70E4) / 0x70E4) << s);
}

uint64_t Stfs::l0HashBlock(uint32_t b) const {
    if (b < 0xAA) return 0;
    uint64_t n = (uint64_t)(b / 0xAA) * (uint64_t)step0_ + ((uint64_t)((b / 0x70E4) + 1) << sex_);
    return b / 0x70E4 == 0 ? n : n + (1ull << sex_);
}

bool Stfs::nextBlock(uint32_t b, uint32_t* nb) const {
    // First table copy only, like stfs.py (all XBLIG LIVE packages seen are female).
    uint64_t addr = (l0HashBlock(b) << 12) + first_table_ + (uint64_t)(b % 0xAA) * 0x18;
    if (addr + 0x18 > d_.size()) return false;
    *nb = be24(&d_[(size_t)addr + 0x15]);
    return true;
}

bool Stfs::readBlocks(uint32_t start, uint32_t count, bool consecutive, std::vector<uint8_t>* out, std::string* err) const {
    out->clear();
    out->reserve((size_t)count * BLOCK);
    uint32_t b = start;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t a = blockAddr(b);
        // Python slices clamp at the end of the file: keep that (a short last block is legal there).
        if (a < d_.size()) {
            size_t e = (size_t)(a + BLOCK < d_.size() ? a + BLOCK : d_.size());
            out->insert(out->end(), d_.begin() + (size_t)a, d_.begin() + e);
        }
        if (consecutive) b++;
        else if (!nextBlock(b, &b)) { if (err) *err = "stfs: hash table past end of package"; return false; }
    }
    return true;
}

bool Stfs::parse(std::string* err) {
    const std::vector<uint8_t>& d = d_;
    if (d.size() < 0x1800) { if (err) *err = "stfs: file too small"; return false; }
    std::string magic(d.begin(), d.begin() + 4);
    if (magic != "CON " && magic != "LIVE" && magic != "PIRS") { if (err) *err = "not an STFS package"; return false; }
    header_size_ = be32(&d[0x340]);
    title_id_ = be32(&d[0x360]);
    display_name_.clear();
    for (size_t i = 0x411; i + 1 < 0x411 + 0x80; i += 2) {  // UTF-16BE -> UTF-8, stop at NUL
        unsigned c = ((unsigned)d[i] << 8) | d[i + 1];
        if (!c) break;
        if (c < 0x80) display_name_ += (char)c;
        else if (c < 0x800) { display_name_ += (char)(0xC0 | (c >> 6)); display_name_ += (char)(0x80 | (c & 63)); }
        else { display_name_ += (char)(0xE0 | (c >> 12)); display_name_ += (char)(0x80 | ((c >> 6) & 63)); display_name_ += (char)(0x80 | (c & 63)); }
    }
    const size_t vd = 0x379;
    if (d[vd] != 0x24) { if (err) *err = "stfs: unexpected volume descriptor (SVOD not supported)"; return false; }
    uint8_t sep = d[vd + 2];
    sex_ = (~sep) & 1;
    step0_ = sex_ == 0 ? 0xAB : 0xAC;
    ft_blocks_ = d[vd + 3] | ((uint32_t)d[vd + 4] << 8);
    ft_start_ = le24(&d[vd + 5]);
    total_blocks_ = be32(&d[vd + 0x1C]);
    first_table_ = ((uint64_t)header_size_ + 0xFFF) & ~(uint64_t)0xFFF;

    std::vector<uint8_t> raw;
    if (!readBlocks(ft_start_, ft_blocks_, false, &raw, err)) return false;
    for (size_t i = 0; i + 0x40 <= raw.size(); i += 0x40) {
        const uint8_t* e = &raw[i];
        uint8_t flags = e[0x28];
        unsigned nlen = flags & 0x3F;
        if (nlen == 0) continue;
        StfsEntry s;
        s.name.assign((const char*)e, nlen);
        s.consecutive = (flags & 0x40) != 0;
        s.dir = (flags & 0x80) != 0;
        s.blocks = le24(e + 0x29);
        s.start = le24(e + 0x2F);
        s.parent = (int16_t)(((uint16_t)e[0x32] << 8) | e[0x33]);
        s.size = be32(e + 0x34);
        files_.push_back(s);
    }
    for (size_t k = 0; k < files_.size(); k++) {
        std::vector<const std::string*> parts(1, &files_[k].name);
        int p = files_[k].parent;
        for (int guard = 0; p != -1 && guard < 64; guard++) {
            if (p < 0 || (size_t)p >= files_.size()) { if (err) *err = "stfs: bad parent index"; return false; }
            parts.push_back(&files_[(size_t)p].name);
            p = files_[(size_t)p].parent;
        }
        std::string path;
        for (size_t j = parts.size(); j-- > 0;) { path += *parts[j]; if (j) path += '/'; }
        files_[k].path = path;
    }
    return true;
}

bool Stfs::ReadFile(const StfsEntry& e, std::vector<uint8_t>* out, std::string* err) const {
    if (!readBlocks(e.start, e.blocks, e.consecutive, out, err)) return false;
    if (out->size() > e.size) out->resize(e.size);
    return true;
}

}  // namespace x360conv
