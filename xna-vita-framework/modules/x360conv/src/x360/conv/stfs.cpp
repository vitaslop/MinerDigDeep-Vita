// Block addressing follows Velocity's StfsPackage via stfs.py; only female/first-table packages are read (as in Python).
#include "stfs.h"

#include <cstdio>
#include <cstring>

namespace x360conv {

static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t le24(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16); }
static uint32_t be24(const uint8_t* p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

static const uint32_t BLOCK = 0x1000;

void Stfs::Close() {
    if (f_) fclose(f_);
    f_ = nullptr;
    mem_.clear();
    size_ = 0;
    files_.clear();
    total_blocks_ = content_type_ = 0;
    block_limit_ = 0;
    magic_[0] = 0;
}

bool Stfs::fail(StfsError k, std::string* err, const std::string& msg) const {
    kind_.store((uint8_t)k, std::memory_order_relaxed);
    if (err) *err = msg;
    return false;
}

bool Stfs::OpenFile(const std::string& path, std::string* err) {
    Close();
    f_ = fopen(path.c_str(), "rb");
    if (!f_) return fail(StfsError::Open, err, "cannot open " + path);
    if (fseek(f_, 0, SEEK_END) != 0) { Close(); return fail(StfsError::Open, err, "cannot seek " + path); }
    long n = ftell(f_);
    if (n < 0) { Close(); return fail(StfsError::Open, err, "cannot size " + path); }
    size_ = (uint64_t)n;
    if (!parse(err)) { Close(); return false; }
    return true;
}

bool Stfs::OpenMemory(std::vector<uint8_t> data, std::string* err) {
    Close();
    mem_ = std::move(data);
    size_ = mem_.size();
    return parse(err);
}

bool Stfs::readAt(uint64_t addr, size_t n, uint8_t* dst, size_t* got) const {
    *got = 0;
    if (addr >= size_) return true;
    if (addr + n > size_) n = (size_t)(size_ - addr);
    if (f_) {
        if (fseek(f_, (long)addr, SEEK_SET) != 0) return false;
        *got = fread(dst, 1, n, f_);
        return *got == n;
    }
    memcpy(dst, &mem_[(size_t)addr], n);
    *got = n;
    return true;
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
    uint8_t e[3];
    size_t got;
    if (addr + 0x18 > size_ || !readAt(addr + 0x15, 3, e, &got) || got != 3) return false;
    *nb = be24(e);
    return true;
}

bool Stfs::readBlocks(uint32_t start, uint32_t count, bool consecutive, std::vector<uint8_t>* out, std::string* err, uint32_t* next) const {
    out->clear();
    // FW: a damaged count must not make us reserve gigabytes
    if (count > size_ / BLOCK + 1) return fail(StfsError::CutShort, err, "stfs: block count past end of package");
    out->reserve((size_t)count * BLOCK);
    uint32_t b = start;
    uint64_t run_addr = 0;
    size_t run_len = 0;   // pending contiguous run of whole blocks, flushed with one read
    auto flush = [&]() -> bool {
        if (!run_len) return true;
        size_t at = out->size(), got = 0;
        out->resize(at + run_len);
        bool ok = readAt(run_addr, run_len, &(*out)[at], &got);
        out->resize(at + got);  // python slices clamp at the end of the file: a short last block is legal there
        run_len = 0;
        return ok;
    };
    for (uint32_t i = 0; i < count; i++) {
        // FW: a file table or hash chain pointing past the volume must not read whatever lies there
        if (b >= block_limit_) return fail(StfsError::Corrupt, err, "stfs: block index past end of volume");
        uint64_t a = blockAddr(b);
        if (run_len && a == run_addr + run_len) run_len += BLOCK;
        else {
            if (!flush()) return fail(StfsError::Open, err, "stfs: read error");
            run_addr = a;
            run_len = BLOCK;
        }
        if (run_len >= 64 * BLOCK && !flush()) return fail(StfsError::Open, err, "stfs: read error");
        if (consecutive) b++;
        else if (!nextBlock(b, &b)) return fail(StfsError::CutShort, err, "stfs: hash table past end of package");
    }
    if (!flush()) return fail(StfsError::Open, err, "stfs: read error");
    if (next) *next = b;
    return true;
}

bool Stfs::MapBlocks(const StfsEntry& e, FILE* f, std::vector<uint32_t>* out, std::string* err) const {
    out->clear();
    const uint32_t need = e.size / BLOCK + (e.size % BLOCK ? 1 : 0);
    const std::string cut = "stfs: file cut short (package incomplete): " + e.path;
    if (need > e.blocks || need > size_ / BLOCK + 1) return fail(StfsError::CutShort, err, cut);
    out->reserve(need);
    uint8_t table[BLOCK];
    uint64_t table_at = ~(uint64_t)0;  // package offset of the hash table held in `table`
    uint32_t b = e.start;
    for (uint32_t i = 0; i < need; i++) {
        if (b >= block_limit_) return fail(StfsError::Corrupt, err, "stfs: block index past end of volume: " + e.path);
        const uint64_t a = blockAddr(b);
        const uint32_t bytes = i + 1 == need ? e.size - i * BLOCK : BLOCK;
        if (a + bytes > size_) return fail(StfsError::CutShort, err, cut);
        out->push_back((uint32_t)(a >> 12));
        if (i + 1 == need) break;
        if (e.consecutive) { b++; continue; }
        // same entry as nextBlock(), with the whole table block cached
        const uint64_t t = (l0HashBlock(b) << 12) + first_table_;
        const uint32_t off = (b % 0xAA) * 0x18;
        if (t + off + 0x18 > size_) return fail(StfsError::CutShort, err, "stfs: hash table past end of package");
        if (t != table_at) {
            const size_t n = size_ - t < BLOCK ? (size_t)(size_ - t) : (size_t)BLOCK;
            if (fseek(f, (long)t, SEEK_SET) != 0 || fread(table, 1, n, f) != n) return fail(StfsError::Open, err, "stfs: read error");
            table_at = t;
        }
        b = be24(table + off + 0x15);
    }
    kind_.store((uint8_t)StfsError::None, std::memory_order_relaxed);
    return true;
}

bool Stfs::CheckTable(FILE* f, std::string* err) const {
    StfsEntry t;
    t.path = "file table";
    t.start = ft_start_;
    t.blocks = ft_blocks_;
    t.size = ft_blocks_ * BLOCK;
    std::vector<uint32_t> blocks;
    return MapBlocks(t, f, &blocks, err);
}

bool Stfs::parse(std::string* err) {
    if (size_ < 0x1800) return fail(StfsError::NotStfs, err, "stfs: file too small");
    std::vector<uint8_t> d(0x1000);  // header: everything parse() reads lies below 0x500
    size_t got = 0;
    if (!readAt(0, d.size(), &d[0], &got) || got != d.size()) return fail(StfsError::Open, err, "stfs: cannot read the header");
    std::string magic(d.begin(), d.begin() + 4);
    if (magic != "CON " && magic != "LIVE" && magic != "PIRS") return fail(StfsError::NotStfs, err, "not an STFS package");
    memcpy(magic_, magic.data(), 4);
    magic_[4] = 0;
    header_size_ = be32(&d[0x340]);
    content_type_ = be32(&d[0x344]);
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
    if (d[vd] != 0x24) return fail(StfsError::Corrupt, err, "stfs: unexpected volume descriptor (SVOD not supported)");
    uint8_t sep = d[vd + 2];
    sex_ = (~sep) & 1;
    step0_ = sex_ == 0 ? 0xAB : 0xAC;
    ft_blocks_ = d[vd + 3] | ((uint32_t)d[vd + 4] << 8);
    ft_start_ = le24(&d[vd + 5]);
    total_blocks_ = be32(&d[vd + 0x1C]);
    // FW: freed blocks move from the allocated to the unallocated count while keeping their index, so the bound
    // is the sum (equal to the allocated count in packages that were never edited)
    block_limit_ = (uint64_t)total_blocks_ + be32(&d[vd + 0x20]);
    first_table_ = ((uint64_t)header_size_ + 0xFFF) & ~(uint64_t)0xFFF;

    std::vector<uint8_t> raw;
    // FW: 1024 blocks = 65536 entries; a damaged count must not reserve up to 256 MB for the table
    if (ft_blocks_ > 1024) return fail(StfsError::Corrupt, err, "stfs: file table too large");
    if (!readBlocks(ft_start_, ft_blocks_, false, &raw, err)) return false;
    // FW: readBlocks clamps at the end of the package; a cut table would silently list fewer files
    if (raw.size() != (size_t)ft_blocks_ * BLOCK) return fail(StfsError::CutShort, err, "stfs: file cut short (package incomplete): file table");
    for (size_t i = 0; i + 0x40 <= raw.size(); i += 0x40) {
        const uint8_t* e = &raw[i];
        uint8_t flags = e[0x28];
        unsigned nlen = flags & 0x3F;
        if (nlen == 0) continue;
        if (nlen > 0x28) return fail(StfsError::BadName, err, "stfs: bad file name");  // the name field is 0x28 bytes; longer would read the entry's own fields
        StfsEntry s;
        s.name.assign((const char*)e, nlen);
        // FW: names become output file names; one that could leave the output folder rejects the package
        if (s.name == "." || s.name == ".." || s.name.find_first_of(std::string("/\\:\0", 4)) != std::string::npos)
            return fail(StfsError::BadName, err, "stfs: bad file name");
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
            if (p < 0 || (size_t)p >= files_.size()) return fail(StfsError::Corrupt, err, "stfs: bad parent index");
            parts.push_back(&files_[(size_t)p].name);
            p = files_[(size_t)p].parent;
        }
        std::string path;
        for (size_t j = parts.size(); j-- > 0;) { path += *parts[j]; if (j) path += '/'; }
        files_[k].path = path;
    }
    kind_.store((uint8_t)StfsError::None, std::memory_order_relaxed);
    return true;
}

bool Stfs::ReadFile(const StfsEntry& e, std::vector<uint8_t>* out, std::string* err) const {
    if (!readBlocks(e.start, e.blocks, e.consecutive, out, err)) return false;
    if (out->size() > e.size) out->resize(e.size);
    // FW: a package cut short (interrupted copy) read as short or empty files with no error
    if (out->size() != e.size) return fail(StfsError::CutShort, err, "stfs: file cut short (package incomplete): " + e.path);
    kind_.store((uint8_t)StfsError::None, std::memory_order_relaxed);
    return true;
}

bool Stfs::ReadChunks(const StfsEntry& e, size_t chunk, bool (*sink)(void*, const uint8_t*, size_t), void* ctx, std::string* err) const {
    const std::string cut = "stfs: file cut short (package incomplete): " + e.path;
    const uint32_t need = e.size / BLOCK + (e.size % BLOCK ? 1 : 0);
    if (need > e.blocks || need > size_ / BLOCK + 1) return fail(StfsError::CutShort, err, cut);
    const size_t per = chunk / BLOCK + (chunk % BLOCK || !chunk ? 1 : 0);
    std::vector<uint8_t> buf;
    uint32_t b = e.start;
    for (uint32_t done = 0; done < need;) {
        const uint32_t n = per < need - done ? (uint32_t)per : need - done;
        const size_t left = (size_t)e.size - (size_t)done * BLOCK, want = left < (size_t)n * BLOCK ? left : (size_t)n * BLOCK;
        if (!readBlocks(b, n, e.consecutive, &buf, err, &b)) return false;
        if (buf.size() < want) return fail(StfsError::CutShort, err, cut);
        done += n;
        if (!sink(ctx, buf.data(), want)) { kind_.store((uint8_t)StfsError::None, std::memory_order_relaxed); return false; }
    }
    kind_.store((uint8_t)StfsError::None, std::memory_order_relaxed);
    return true;
}

}  // namespace x360conv
