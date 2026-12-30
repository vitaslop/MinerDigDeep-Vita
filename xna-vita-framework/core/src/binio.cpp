// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/binio.cpp (copied; includes rewritten to <xna/...>).
#include <xna/binio.h>
#include <xna/loadtimer.h>  // FW: perf
#include <cstdio>
#include <cstring>

namespace xna {

void BinaryWriter::WriteSingle(float v) { uint32_t u; memcpy(&u, &v, 4); le(u, 4); }
void BinaryWriter::WriteDouble(double v) { uint64_t u; memcpy(&u, &v, 8); le(u, 8); }

void BinaryWriter::Write7BitEncodedInt(int32_t v) {
    uint32_t u = (uint32_t)v;
    while (u >= 0x80) { bytes_.push_back((uint8_t)(u | 0x80)); u >>= 7; }
    bytes_.push_back((uint8_t)u);
}

void BinaryWriter::WriteString(const std::string& s) {
    Write7BitEncodedInt((int32_t)s.size());
    WriteBytes(s.data(), s.size());
}

bool BinaryWriter::SaveToFile(const char* path) const {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    bool ok = bytes_.empty() || fwrite(bytes_.data(), 1, bytes_.size(), f) == bytes_.size();
    return (fclose(f) == 0) && ok;
}

uint8_t BinaryReader::ReadByte() {
    if (pos_ >= n_) { fail_ = true; return 0; }
    return p_[pos_++];
}

uint64_t BinaryReader::le(int n) {
    if (n_ - pos_ < (size_t)n) { fail_ = true; pos_ = n_; return 0; }
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint64_t)p_[pos_ + i] << (8 * i);
    pos_ += n;
    return v;
}

float BinaryReader::ReadSingle() { uint32_t u = (uint32_t)le(4); float f; memcpy(&f, &u, 4); return f; }
double BinaryReader::ReadDouble() { uint64_t u = le(8); double d; memcpy(&d, &u, 8); return d; }

int32_t BinaryReader::Read7BitEncodedInt() {
    uint32_t r = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        uint8_t b = ReadByte();
        if (fail_) return 0;
        if (shift == 28 && (b & 0xF0)) { fail_ = true; return 0; }  // .NET: 5th byte may only carry 4 bits
        r |= (uint32_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) return (int32_t)r;
    }
    fail_ = true;
    return 0;
}

std::string BinaryReader::ReadString() {
    int32_t len = Read7BitEncodedInt();
    if (fail_) return std::string();
    if (len < 0 || (size_t)len > n_ - pos_) { fail_ = true; pos_ = n_; return std::string(); }
    std::string s((const char*)p_ + pos_, (size_t)len);
    pos_ += (size_t)len;
    return s;
}

bool BinaryReader::ReadBytes(void* out, size_t n) {
    if (n_ - pos_ < n) { fail_ = true; pos_ = n_; return false; }
    memcpy(out, p_ + pos_, n);
    pos_ += n;
    return true;
}

bool ReadWholeFile(const char* path, std::vector<uint8_t>& out) {
    LoadStep step(xk::LoadTimer::kRead);  // FW: perf
    FILE* f = fopen(path, "rb");
    if (f) setvbuf(f, nullptr, _IONBF, 0);
    if (!f) return false;
    out.clear();
    if (fseek(f, 0, SEEK_END) == 0) {  // FW: single fread when the size is known
        const long sz = ftell(f);
        if (sz > 0 && fseek(f, 0, SEEK_SET) == 0) {
            out.resize((size_t)sz);
            out.resize(fread(out.data(), 1, (size_t)sz, f));
            const bool whole = out.size() == (size_t)sz;  // a short read is a failed read, not a short file
            fclose(f);
            load::Files(1, out.size());
            if (!whole) out.clear();
            return whole;
        }
        fseek(f, 0, SEEK_SET);
    }
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    const bool whole = !ferror(f);
    fclose(f);
    load::Files(1, out.size());
    if (!whole) out.clear();
    return whole;
}

}  // namespace xna
