// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/binio.h (copied; includes rewritten to <xna/...>).
// .NET BinaryWriter/BinaryReader semantics over memory buffers (little-endian, 7-bit-encoded string length, UTF-8).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xna {

class BinaryWriter {
public:
    void Write(bool v) { bytes_.push_back(v ? 1 : 0); }
    void WriteByte(uint8_t v) { bytes_.push_back(v); }
    void WriteSByte(int8_t v) { bytes_.push_back((uint8_t)v); }
    void WriteInt16(int16_t v) { le((uint16_t)v, 2); }
    void WriteUInt16(uint16_t v) { le(v, 2); }
    void WriteInt32(int32_t v) { le((uint32_t)v, 4); }
    void WriteUInt32(uint32_t v) { le(v, 4); }
    void WriteInt64(int64_t v) { le((uint64_t)v, 8); }
    void WriteSingle(float v);
    void WriteDouble(double v);
    void Write7BitEncodedInt(int32_t v);
    void WriteString(const std::string& utf8);  // length prefix = byte count, 7-bit encoded
    void WriteBytes(const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; bytes_.insert(bytes_.end(), b, b + n); }
    const std::vector<uint8_t>& data() const { return bytes_; }
    size_t size() const { return bytes_.size(); }
    bool SaveToFile(const char* path) const;  // plain write; safe-write/backup is save_store's job
private:
    void le(uint64_t v, int n) { for (int i = 0; i < n; i++) bytes_.push_back((uint8_t)(v >> (8 * i))); }
    std::vector<uint8_t> bytes_;
};

// Reading past the end (or a malformed string length) sets fail() and returns 0 / "" instead of throwing.
class BinaryReader {
public:
    BinaryReader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    explicit BinaryReader(const std::vector<uint8_t>& v) : p_(v.data()), n_(v.size()) {}
    bool ReadBoolean() { return ReadByte() != 0; }
    uint8_t ReadByte();
    int8_t ReadSByte() { return (int8_t)ReadByte(); }
    int16_t ReadInt16() { return (int16_t)(uint16_t)le(2); }
    uint16_t ReadUInt16() { return (uint16_t)le(2); }
    int32_t ReadInt32() { return (int32_t)(uint32_t)le(4); }
    uint32_t ReadUInt32() { return (uint32_t)le(4); }
    int64_t ReadInt64() { return (int64_t)le(8); }
    float ReadSingle();
    double ReadDouble();
    int32_t Read7BitEncodedInt();
    std::string ReadString();
    bool ReadBytes(void* out, size_t n);
    bool fail() const { return fail_; }
    size_t position() const { return pos_; }
    size_t remaining() const { return n_ - pos_; }
private:
    uint64_t le(int n);
    const uint8_t* p_;
    size_t n_, pos_ = 0;
    bool fail_ = false;
};

bool ReadWholeFile(const char* path, std::vector<uint8_t>& out);

}  // namespace xna
