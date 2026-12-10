// LZX decoder after libmspack's lzxd.c, (C) 2003-2013 Stuart Caie, LGPL-2.1. Output is one growing buffer (no window wrap).
#include "lzx.h"

namespace x360conv {

namespace {

const int NUM_CHARS = 256, MIN_MATCH = 2, NUM_PRIMARY_LENGTHS = 7, NUM_SECONDARY_LENGTHS = 249, PRETREE_NUM = 20;

struct Tables {
    int extra[52];
    uint32_t base[52];
    Tables() {
        int j = 0;
        for (int i = 0; i < 51; i += 2) {
            extra[i] = extra[i + 1] = j;
            if (i != 0 && j < 17) j++;
        }
        base[0] = 0;
        for (int i = 0; i < 51; i++) base[i + 1] = base[i] + (1u << extra[i]);
    }
};
const Tables T;

struct Bits {
    const uint8_t* d;
    size_t p, end;
    uint64_t buf = 0;
    int left = 0;
    Bits(const uint8_t* data, size_t pos, size_t e) : d(data), p(pos), end(e) {}
    void ensure(int n) {
        while (left < n) {
            uint32_t w = (p + 1 < end) ? (uint32_t)(d[p] | (d[p + 1] << 8)) : 0;  // zeros past the chunk end
            p += 2;
            buf = (buf << 16) | w;
            left += 16;
        }
    }
    uint32_t peek(int n) const { return (uint32_t)(buf >> (left - n)); }
    void remove(int n) { left -= n; buf &= (left ? ((1ull << left) - 1) : 0); }
    uint32_t read(int n) {
        if (n == 0) return 0;
        ensure(n);
        uint32_t v = peek(n);
        remove(n);
        return v;
    }
};

struct Tree {
    int max = 0;
    std::vector<int32_t> table;  // sym | len << 16, -1 = no code
    bool build(const uint8_t* lens, int n, std::string* err) {
        max = 0;
        for (int i = 0; i < n; i++) if (lens[i] > max) max = lens[i];
        table.clear();
        if (max == 0) return true;
        size_t size = (size_t)1 << max;
        table.assign(size, -1);
        uint32_t code = 0;
        for (int ln = 1; ln <= max; ln++) {
            for (int sym = 0; sym < n; sym++) {
                if (lens[sym] != ln) continue;
                int shift = max - ln;
                size_t start = (size_t)code << shift;
                if (start + ((size_t)1 << shift) > size) { *err = "lzx: over-subscribed huffman table"; return false; }
                int32_t entry = sym | (ln << 16);
                for (size_t k = start; k < start + ((size_t)1 << shift); k++) table[k] = entry;
                code++;
            }
            code <<= 1;
        }
        return true;
    }
    bool sym(Bits& b, int* out, std::string* err) const {
        if (table.empty()) { *err = "lzx: symbol read from an empty tree"; return false; }
        b.ensure(max);
        int32_t e = table[b.peek(max)];
        if (e < 0) { *err = "lzx: bad huffman code"; return false; }
        b.remove(e >> 16);
        *out = e & 0xFFFF;
        return true;
    }
};

class Decoder {
public:
    explicit Decoder(std::vector<uint8_t>* out) : out_(*out) {
        main_elements_ = NUM_CHARS + 32 * 8;  // window_bits 16 -> 32 position slots
        main_lens_.assign(main_elements_, 0);
        len_lens_.assign(NUM_SECONDARY_LENGTHS, 0);
    }
    bool chunk(const uint8_t* data, size_t data_size, size_t pos, size_t block_size, size_t frame_size, std::string* err);

private:
    bool readLens(Bits& b, std::vector<uint8_t>& lens, int first, int last, std::string* err);
    std::vector<uint8_t>& out_;
    int main_elements_;
    std::vector<uint8_t> main_lens_, len_lens_;
    uint32_t R_[3] = {1, 1, 1};
    bool header_read_ = false;
    int64_t block_remaining_ = 0;
    uint32_t block_type_ = 0, block_length_ = 0;
    Tree main_, length_, aligned_;
};

bool Decoder::readLens(Bits& b, std::vector<uint8_t>& lens, int first, int last, std::string* err) {
    uint8_t pl[PRETREE_NUM];
    for (int i = 0; i < PRETREE_NUM; i++) pl[i] = (uint8_t)b.read(4);
    Tree pre;
    if (!pre.build(pl, PRETREE_NUM, err)) return false;
    int x = first;
    const int n = (int)lens.size();
    while (x < last) {
        int z;
        if (!pre.sym(b, &z, err)) return false;
        if (z == 17 || z == 18) {
            int y = z == 17 ? (int)b.read(4) + 4 : (int)b.read(5) + 20;
            for (int k = 0; k < y; k++) {
                if (x >= n) { *err = "lzx: length run past table"; return false; }
                lens[x++] = 0;
            }
        } else if (z == 19) {
            int y = (int)b.read(1) + 4;
            if (!pre.sym(b, &z, err)) return false;
            if (x >= n) { *err = "lzx: length run past table"; return false; }
            int v = ((lens[x] - z) % 17 + 17) % 17;
            for (int k = 0; k < y; k++) {
                if (x >= n) { *err = "lzx: length run past table"; return false; }
                lens[x++] = (uint8_t)v;
            }
        } else {
            lens[x] = (uint8_t)(((lens[x] - z) % 17 + 17) % 17);
            x++;
        }
    }
    return true;
}

bool Decoder::chunk(const uint8_t* data, size_t data_size, size_t pos, size_t block_size, size_t frame_size,
                    std::string* err) {
    Bits b(data, pos, pos + block_size);
    std::vector<uint8_t>& out = out_;
    const size_t target = out.size() + frame_size;
    if (!header_read_) {
        if (b.read(1)) { *err = "lzx: Intel E8 translation not supported"; return false; }
        header_read_ = true;
    }
    uint32_t* R = R_;
    while (out.size() < target) {
        if (block_remaining_ == 0) {
            if (block_type_ == 3) {
                if (block_length_ & 1) b.p += 1;
                b.buf = 0;
                b.left = 0;
            }
            block_type_ = b.read(3);
            uint32_t hi = b.read(16), lo = b.read(8);
            block_length_ = (hi << 8) | lo;
            block_remaining_ = block_length_;
            uint32_t bt = block_type_;
            if (bt == 2) {
                uint8_t al[8];
                for (int i = 0; i < 8; i++) al[i] = (uint8_t)b.read(3);
                if (!aligned_.build(al, 8, err)) return false;
            }
            if (bt == 1 || bt == 2) {
                if (!readLens(b, main_lens_, 0, 256, err)) return false;
                if (!readLens(b, main_lens_, 256, main_elements_, err)) return false;
                if (!main_.build(&main_lens_[0], main_elements_, err)) return false;
                if (!readLens(b, len_lens_, 0, NUM_SECONDARY_LENGTHS, err)) return false;
                if (!length_.build(&len_lens_[0], NUM_SECONDARY_LENGTHS, err)) return false;
            } else if (bt == 3) {
                b.ensure(16);
                if (b.left > 16) b.p -= 2;
                b.left = 0;
                b.buf = 0;
                for (int k = 0; k < 3; k++) {
                    if (b.p + 4 > data_size) { *err = "lzx: truncated uncompressed header"; return false; }
                    R[k] = data[b.p] | ((uint32_t)data[b.p + 1] << 8) | ((uint32_t)data[b.p + 2] << 16) |
                           ((uint32_t)data[b.p + 3] << 24);
                    b.p += 4;
                }
            } else {
                *err = "lzx: bad block type";
                return false;
            }
        }
        size_t want = target - out.size();
        size_t run = (int64_t)want < block_remaining_ ? want : (size_t)block_remaining_;
        const size_t start = out.size();
        if (block_type_ == 3) {
            if (b.p + run > data_size) { *err = "lzx: uncompressed block past end of data"; return false; }
            out.insert(out.end(), data + b.p, data + b.p + run);
            b.p += run;
        } else {
            const bool al = block_type_ == 2;
            const size_t end = start + run;
            while (out.size() < end) {
                int m;
                if (!main_.sym(b, &m, err)) return false;
                if (m < NUM_CHARS) { out.push_back((uint8_t)m); continue; }
                m -= NUM_CHARS;
                int ml = m & NUM_PRIMARY_LENGTHS;
                if (ml == NUM_PRIMARY_LENGTHS) {
                    int l;
                    if (!length_.sym(b, &l, err)) return false;
                    ml += l;
                }
                ml += MIN_MATCH;
                uint32_t mo = (uint32_t)(m >> 3);
                if (mo > 2) {
                    if (!al) {
                        if (mo != 3) mo = T.base[mo] - 2 + b.read(T.extra[mo]);
                        else mo = 1;
                    } else {
                        int extra = T.extra[mo];
                        mo = T.base[mo] - 2;
                        int a;
                        if (extra > 3) {
                            mo += b.read(extra - 3) << 3;
                            if (!aligned_.sym(b, &a, err)) return false;
                            mo += (uint32_t)a;
                        } else if (extra == 3) {
                            if (!aligned_.sym(b, &a, err)) return false;
                            mo += (uint32_t)a;
                        } else if (extra > 0) {
                            mo += b.read(extra);
                        } else {
                            mo = 1;
                        }
                    }
                    R[2] = R[1];
                    R[1] = R[0];
                    R[0] = mo;
                } else if (mo == 0) {
                    mo = R[0];
                } else if (mo == 1) {
                    mo = R[1];
                    R[1] = R[0];
                    R[0] = mo;
                } else {
                    mo = R[2];
                    R[2] = R[0];
                    R[0] = mo;
                }
                if (mo > out.size()) { *err = "lzx: match before start of data"; return false; }
                size_t src = out.size() - mo;
                for (int k = 0; k < ml; k++) out.push_back(out[src + (size_t)k]);  // overlap-safe, = python
            }
        }
        block_remaining_ -= (int64_t)(out.size() - start);
        if (block_remaining_ < 0) { *err = "lzx: match ran past block end"; return false; }
    }
    return true;
}

}  // namespace

bool LzxDecompressXnb(const uint8_t* data, size_t data_size, size_t pos, size_t end, size_t out_size,
                      std::vector<uint8_t>* out, std::string* err) {
    std::string e;
    if (!err) err = &e;
    out->clear();
    out->reserve(out_size + 0x8000);
    Decoder dec(out);
    size_t produced_goal = 0;
    if (end > data_size) end = data_size;
    while (pos < end) {
        if (pos + 2 > data_size) { *err = "lzx: truncated chunk header"; return false; }
        uint32_t hi = data[pos], lo = data[pos + 1];
        size_t block_size = (hi << 8) | lo;
        size_t frame_size = 0x8000;
        if (hi == 0xFF) {
            if (pos + 5 > data_size) { *err = "lzx: truncated chunk header"; return false; }
            frame_size = (lo << 8) | data[pos + 2];
            block_size = ((size_t)data[pos + 3] << 8) | data[pos + 4];
            pos += 5;
        } else {
            pos += 2;
        }
        if (block_size == 0 || frame_size == 0) break;
        produced_goal += frame_size;
        if (produced_goal > out->size()) {
            if (!dec.chunk(data, data_size, pos, block_size, produced_goal - out->size(), err)) return false;
        }
        pos += block_size;
    }
    if (out->size() < out_size) { *err = "lzx: short output"; return false; }
    out->resize(out_size);
    return true;
}

}  // namespace x360conv
