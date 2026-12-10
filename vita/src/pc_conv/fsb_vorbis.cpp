// See fsb_vorbis.h. Mirrors fsb_vorbis.py function by function (libogg 1.3 paging rules, Fmod5Sharp page layout).
#include "fsb_vorbis.h"

#include <stdio.h>
#include <string.h>
#include <zlib.h>
#include <algorithm>

namespace fsbv {

namespace {

const char kVendor[] = "Fmod5Sharp (Samboy063)";

inline uint32_t Rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint64_t Rd64(const uint8_t* p) { return Rd32(p) | ((uint64_t)Rd32(p + 4) << 32); }
inline void Wr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

bool Fail(std::string* err, const char* m) { if (err) *err = m; return false; }

struct Fsb {
    int channels;
    uint32_t rate;
    uint64_t samples;
    bool has_crc;
    uint32_t crc;
    size_t base, end;  // packet area [base,end)
};

bool ParseFsb5(const uint8_t* d, size_t n, Fsb* s, std::string* err) {
    if (n < 28 || memcmp(d, "FSB5", 4) != 0) return Fail(err, "not FSB5");
    uint32_t ver = Rd32(d + 4), ns = Rd32(d + 8), shs = Rd32(d + 12), nts = Rd32(d + 16), ds = Rd32(d + 20),
             mode = Rd32(d + 24);
    if (mode != 15 || ns != 1) return Fail(err, "unsupported FSB5 (not single-sample Vorbis)");
    size_t hs = ver == 1 ? 60 : 64;
    if (n < hs + 8) return Fail(err, "FSB5 truncated");
    uint64_t bf = Rd64(d + hs);
    static const uint32_t rates[10] = {0, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000};
    uint32_t ri = (uint32_t)((bf >> 1) & 15);
    if (ri < 1 || ri > 9) return Fail(err, "FSB5 bad rate code");
    s->rate = rates[ri];
    s->channels = (int)((bf >> 5) & 1) + 1;
    uint64_t data_off = ((bf >> 6) & 0xfffffff) * 16;
    s->samples = bf >> 34;
    s->has_crc = false;
    s->crc = 0;
    size_t p = hs + 8;
    bool more = (bf & 1) != 0;
    while (more) {
        if (p + 8 > n) return Fail(err, "FSB5 chunk truncated");
        uint32_t c = Rd32(d + p);
        more = (c & 1) != 0;
        uint32_t csz = (c >> 1) & 0xffffff, ct = c >> 25;
        if (ct == 1) s->channels = d[p + 4];
        else if (ct == 2) s->rate = Rd32(d + p + 4);
        else if (ct == 11) { s->crc = Rd32(d + p + 4); s->has_crc = true; }
        p += 4 + (size_t)csz;
    }
    uint64_t base = (uint64_t)hs + shs + nts + data_off, end = (uint64_t)hs + shs + nts + ds;
    if (end > n) end = n;
    if (base > end) base = end;
    s->base = (size_t)base;
    s->end = (size_t)end;
    return true;
}

int Bit(const std::vector<uint8_t>& s, int64_t b) { return (s[(size_t)(b >> 3)] >> (b & 7)) & 1; }

// n bits ending just below p, LSB-first field value
uint32_t Take(const std::vector<uint8_t>& s, int64_t p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)Bit(s, p - n + i) << i;
    return v;
}

// Mode blockflags (0=short, 1=long) read backwards from the framing bit, as the Python version.
bool ModeBlockflags(const std::vector<uint8_t>& setup, std::vector<int>* flags) {
    int64_t pos = (int64_t)setup.size() * 8 - 1;
    while (pos > 0 && !Bit(setup, pos)) pos--;
    int best = 0, cnt = 0;
    int64_t p = pos;
    std::vector<int> pushed;  // Python inserts at the front; we push back and reverse at the end
    while (p >= 41 + 6) {
        uint32_t mapping = Take(setup, p, 8), tt = Take(setup, p - 8, 16), wt = Take(setup, p - 24, 16),
                 bf = Take(setup, p - 40, 1);
        if (mapping > 63 || tt || wt) break;
        p -= 41;
        cnt++;
        pushed.push_back((int)bf);
        if ((int)Take(setup, p, 6) + 1 == cnt) best = cnt;
    }
    if (!best) return false;
    flags->assign(pushed.begin(), pushed.begin() + best);  // flags[-best:] of the reversed list
    std::reverse(flags->begin(), flags->end());
    return true;
}

uint32_t g_ogg_crc[256];
bool g_ogg_init = false;
void InitCrc() {
    if (g_ogg_init) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t r = i << 24;
        for (int k = 0; k < 8; k++) r = (r & 0x80000000u) ? ((r << 1) ^ 0x04c11db7u) : (r << 1);
        g_ogg_crc[i] = r;
    }
    g_ogg_init = true;
}

// libogg-style stream writer (a page closes past 4096 bytes once it holds 4 packets). Streams pages to the sink.
class OggWriter {
public:
    explicit OggWriter(OggSink* sink) : sink_(sink), serial_(1), seq_(0), bos_(false), eos_(false), cont_(false), ok_(true) {
        InitCrc();
    }
    bool ok() const { return ok_; }
    void Packet(const uint8_t* data, size_t n, int64_t granule, bool eos) {
        size_t full = n / 255;
        for (size_t i = 0; i < full; i++) { lacing_.push_back(255); granules_.push_back(-1); }
        lacing_.push_back((uint8_t)(n % 255));
        granules_.push_back(granule);
        body_.insert(body_.end(), data, data + n);
        if (eos) eos_ = true;
    }
    void Flush(bool force) {
        while (FlushI(force || (eos_ && !lacing_.empty()) || !bos_)) {}
    }

private:
    void Page(size_t nvals, int64_t granule, size_t nbytes, int flags) {
        std::vector<uint8_t> page(27 + nvals + nbytes);
        uint8_t* h = &page[0];
        memcpy(h, "OggS", 4);
        h[4] = 0;
        h[5] = (uint8_t)flags;
        Wr32(h + 6, (uint32_t)(uint64_t)granule);
        Wr32(h + 10, (uint32_t)((uint64_t)granule >> 32));
        Wr32(h + 14, serial_);
        Wr32(h + 18, seq_);
        Wr32(h + 22, 0);
        h[26] = (uint8_t)nvals;
        memcpy(h + 27, &lacing_[0], nvals);
        if (nbytes) memcpy(h + 27 + nvals, &body_[0], nbytes);
        uint32_t c = 0;
        for (size_t i = 0; i < page.size(); i++) c = (c << 8) ^ g_ogg_crc[(c >> 24) ^ page[i]];
        Wr32(h + 22, c);
        if (ok_ && !sink_->Write(&page[0], page.size())) ok_ = false;
        seq_++;
        lacing_.erase(lacing_.begin(), lacing_.begin() + nvals);
        granules_.erase(granules_.begin(), granules_.begin() + nvals);
        body_.erase(body_.begin(), body_.begin() + nbytes);
    }
    bool FlushI(bool force) {
        const int nfill = 4096;
        size_t maxv = std::min<size_t>(255, lacing_.size());
        if (!maxv) return false;
        int64_t gran = -1;
        size_t vals = 0;
        if (!bos_) {  // initial header page: the first packet alone
            while (vals < maxv) {
                vals++;
                if (lacing_[vals - 1] < 255) break;
            }
            gran = 0;
        } else {
            int acc = 0, done = 0, just = 0;
            while (vals < maxv) {
                if (acc > nfill && just >= 4) { force = true; break; }
                acc += lacing_[vals];
                if (lacing_[vals] < 255) { gran = granules_[vals]; done++; just = done; }
                else just = 0;
                vals++;
            }
            if (vals == 255) force = true;
        }
        if (!force) return false;
        int fl = (bos_ ? 0 : 2) | (cont_ ? 1 : 0) | ((eos_ && vals == lacing_.size()) ? 4 : 0);
        cont_ = lacing_[vals - 1] == 255;
        size_t nbytes = 0;
        for (size_t i = 0; i < vals; i++) nbytes += lacing_[i];
        Page(vals, gran, nbytes, fl);
        bos_ = true;
        return true;
    }

    OggSink* sink_;
    uint32_t serial_, seq_;
    bool bos_, eos_, cont_, ok_;
    std::vector<uint8_t> lacing_, body_;
    std::vector<int64_t> granules_;
};

}  // namespace

bool Fsb5SetupCrc(const uint8_t* fsb, size_t n, uint32_t* crc, std::string* err) {
    Fsb s;
    if (!ParseFsb5(fsb, n, &s, err)) return false;
    if (!s.has_crc) return Fail(err, "FSB5 has no setup CRC chunk");
    *crc = s.crc;
    return true;
}

bool FindSetupHeaders(const std::string& dll_path, const std::vector<uint32_t>& crcs, SetupMap* out, std::string* err) {
    const size_t kMax = 16384, kChunk = 1u << 20;
    FILE* f = fopen(dll_path.c_str(), "rb");
    if (!f) return Fail(err, "cannot open player dll");
    std::vector<uint32_t> want(crcs.begin(), crcs.end());
    std::sort(want.begin(), want.end());
    want.erase(std::unique(want.begin(), want.end()), want.end());
    std::vector<uint8_t> buf(kChunk + kMax);
    size_t have = 0;  // valid bytes in buf
    bool eof = false;
    while (!want.empty()) {
        if (!eof) {
            have += fread(&buf[have], 1, buf.size() - have, f);
            if (have < buf.size()) eof = true;
        }
        size_t limit = eof ? have : kChunk;  // candidates start before `limit`; the rest is lookahead
        for (size_t i = 0; i + 7 <= have && i < limit && !want.empty(); i++) {
            if (buf[i] != 5 || memcmp(&buf[i + 1], "vorbis", 6) != 0) continue;
            uLong c = crc32(0, &buf[i], 7);
            size_t top = std::min(kMax, have - i);
            for (size_t k = 7; k < top; k++) {
                c = crc32(c, &buf[i + k], 1);
                std::vector<uint32_t>::iterator it = std::lower_bound(want.begin(), want.end(), (uint32_t)c);
                if (it != want.end() && *it == (uint32_t)c) {
                    (*out)[(uint32_t)c].assign(&buf[i], &buf[i] + k + 1);
                    want.erase(it);
                    break;
                }
            }
        }
        if (eof) break;
        memmove(&buf[0], &buf[kChunk], have - kChunk);
        have -= kChunk;
    }
    fclose(f);
    return true;
}

bool Fsb5ToOgg(const uint8_t* fsb, size_t n, const SetupMap& setup_map, OggSink* sink, std::string* err) {
    Fsb s;
    if (!ParseFsb5(fsb, n, &s, err)) return false;
    if (!s.has_crc) return Fail(err, "FSB5 has no setup CRC chunk");
    SetupMap::const_iterator si = setup_map.find(s.crc);
    if (si == setup_map.end()) return Fail(err, "setup header not found in player dll");
    const std::vector<uint8_t>& setup = si->second;
    std::vector<int> flags;
    if (!ModeBlockflags(setup, &flags)) return Fail(err, "vorbis setup: no mode header found");
    unsigned mbits = 0;
    while (((size_t)1 << mbits) < flags.size()) mbits++;  // (len-1).bit_length()

    OggWriter w(sink);
    uint8_t id[30];
    memcpy(id, "\x01vorbis", 7);
    Wr32(id + 7, 0);
    id[11] = (uint8_t)s.channels;
    Wr32(id + 12, s.rate);
    Wr32(id + 16, 0);
    Wr32(id + 20, 0);
    Wr32(id + 24, 0);
    id[28] = 0xb8;
    id[29] = 1;
    w.Packet(id, 30, 0, false);
    std::vector<uint8_t> com;
    size_t vl = strlen(kVendor);
    const uint8_t* hdr3 = (const uint8_t*)"\x03vorbis";
    com.insert(com.end(), hdr3, hdr3 + 7);
    uint8_t t4[4];
    Wr32(t4, (uint32_t)vl);
    com.insert(com.end(), t4, t4 + 4);
    com.insert(com.end(), (const uint8_t*)kVendor, (const uint8_t*)kVendor + vl);
    Wr32(t4, 0);
    com.insert(com.end(), t4, t4 + 4);
    com.push_back(1);
    w.Packet(&com[0], com.size(), 0, false);
    w.Packet(&setup[0], setup.size(), 0, false);
    w.Flush(true);

    // packets: [u16 len][bytes]... until len==0 or end (Python slices truncate at the end)
    std::vector<std::pair<size_t, size_t> > pk;  // offset,len
    for (size_t q = s.base; q + 2 <= s.end;) {
        size_t len = fsb[q] | (fsb[q + 1] << 8);
        if (len == 0) break;
        pk.push_back(std::make_pair(q + 2, std::min(len, s.end - (q + 2))));
        q += 2 + len;
    }
    int64_t gran = 0;
    int prev = 0;
    for (size_t i = 0; i < pk.size(); i++) {
        const uint8_t* p = fsb + pk[i].first;
        unsigned mode = (mbits && pk[i].second) ? ((p[0] >> 1) & ((1u << mbits) - 1)) : 0;
        if (mode >= flags.size()) return Fail(err, "packet mode out of range");
        int bs = flags[mode] ? 2048 : 256;
        gran = prev == 0 ? 0 : gran + (prev + bs) / 4;
        prev = bs;
        bool last = i + 1 == pk.size();
        w.Packet(p, pk[i].second, last ? (int64_t)s.samples : gran, last);
        w.Flush(false);
        if (!w.ok()) return Fail(err, "sink write failed");
    }
    w.Flush(true);
    if (!w.ok()) return Fail(err, "sink write failed");
    return true;
}

}  // namespace fsbv
