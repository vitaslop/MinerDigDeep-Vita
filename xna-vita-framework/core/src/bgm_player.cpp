// FW: audio (origin: xna-vita-framework)
#include "../include/xna/bgm_player.h"
#include <cstdio>
#include <cstring>
#include "../include/xna/ogg.h"
#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "../../third_party/minimp3/minimp3.h"  // CC0, github.com/lieff/minimp3

namespace xna {
namespace {

uint32_t U32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool ReadAll(const std::string& path, std::string* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && out->size() < (1u << 22)) out->append(buf, n);
    std::fclose(f);
    return true;
}

// PCM16 mono/stereo, streamed from the file, linearly resampled.
class WavFile {
public:
    ~WavFile() { if (f_) std::fclose(f_); }
    bool Open(const std::string& path, int outRate) {
        f_ = std::fopen(path.c_str(), "rb");
        if (!f_) return false;
        uint8_t h[12];
        if (std::fread(h, 1, 12, f_) != 12 || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "WAVE", 4)) return false;
        bool fmt = false;
        uint8_t c[8];
        while (std::fread(c, 1, 8, f_) == 8) {
            const uint32_t size = U32(c + 4);
            if (size > 0x7ffffff0u) return false;
            if (!std::memcmp(c, "fmt ", 4)) {
                uint8_t d[16];
                if (size < 16 || std::fread(d, 1, 16, f_) != 16) return false;
                const int tag = U16(d);
                ch_ = U16(d + 2);
                const uint32_t rate = U32(d + 4);
                if ((tag != 1 && tag != 0xfffe) || U16(d + 14) != 16 || (ch_ != 1 && ch_ != 2) || rate < 8000 || rate > 192000) return false;
                step_ = (double)rate / (double)outRate;
                fmt = true;
                if (std::fseek(f_, (long)(size - 16 + (size & 1)), SEEK_CUR)) return false;
            } else if (!std::memcmp(c, "data", 4)) {
                if (!fmt) return false;
                data_ = std::ftell(f_);
                frames_ = size / (2u * (uint32_t)ch_);
                return frames_ > 0;
            } else if (std::fseek(f_, (long)(size + (size & 1)), SEEK_CUR)) {
                return false;
            }
        }
        return false;
    }
    bool Seek(uint64_t outFrame) {
        const double src = (double)outFrame * step_;
        if (src >= (double)frames_) return false;
        pos_ = src; first_ = 0; count_ = 0;
        return true;
    }
    size_t Read(int16_t* out, size_t frames) {
        size_t n = 0;
        for (; n < frames; n++) {
            const uint64_t i0 = (uint64_t)pos_;
            if (i0 >= frames_) break;
            const uint64_t i1 = i0 + 1 < frames_ ? i0 + 1 : i0;
            if ((i0 < first_ || i1 >= first_ + count_) && !Fill(i0)) break;
            if (i1 >= first_ + count_) break;  // truncated file
            const int16_t* a = &buf_[(size_t)(i0 - first_) * 2];
            const int16_t* b = &buf_[(size_t)(i1 - first_) * 2];
            const float f = (float)(pos_ - (double)i0);
            out[n * 2] = (int16_t)(a[0] + (b[0] - a[0]) * f);
            out[n * 2 + 1] = (int16_t)(a[1] + (b[1] - a[1]) * f);
            pos_ += step_;
        }
        return n;
    }
private:
    bool Fill(uint64_t from) {
        const size_t kFrames = 4096;
        uint8_t raw[kFrames * 4];
        const size_t bytes = 2u * (size_t)ch_;
        size_t want = kFrames;
        if (frames_ - from < want) want = (size_t)(frames_ - from);
        if (std::fseek(f_, data_ + (long)(from * bytes), SEEK_SET)) return false;
        const size_t got = std::fread(raw, bytes, want, f_);
        for (size_t i = 0; i < got; i++) {
            buf_[i * 2] = (int16_t)U16(raw + i * bytes);
            buf_[i * 2 + 1] = (int16_t)U16(raw + i * bytes + (ch_ == 2 ? 2 : 0));
        }
        first_ = from; count_ = got;
        return got > 0;
    }
    FILE* f_ = nullptr;
    int ch_ = 2;
    long data_ = 0;
    uint64_t frames_ = 0, first_ = 0, count_ = 0;
    double pos_ = 0, step_ = 1;
    int16_t buf_[4096 * 2];
};

// MPEG layer 3, streamed from the file, linearly resampled. Seeking walks the frame headers (exact for VBR too).
class Mp3File {
public:
    ~Mp3File() { if (f_) std::fclose(f_); }
    bool Open(const std::string& path, int outRate) {
        f_ = std::fopen(path.c_str(), "rb");
        if (!f_) return false;
        uint8_t h[10];
        if (std::fread(h, 1, 10, f_) == 10 && !std::memcmp(h, "ID3", 3))  // skip the tag (and its cover art)
            start_ = 10 + ((long)(h[6] & 127) << 21 | (long)(h[7] & 127) << 14 | (long)(h[8] & 127) << 7 | (long)(h[9] & 127));
        outRate_ = outRate;
        return Restart() && Append() && step_ > 0;
    }
    bool Seek(uint64_t outFrame) {
        const uint64_t target = (uint64_t)((double)outFrame * step_);
        if (!Restart()) return false;
        uint64_t before = 0;
        for (;;) {
            const int n = Next(nullptr);
            if (n <= 0) return false;
            if (before + (uint64_t)n > target) { off_ -= last_; break; }  // decode that frame again
            before += (uint64_t)n;
        }
        pos_ = (double)(target - before);
        return true;
    }
    size_t Read(int16_t* out, size_t frames) {
        size_t n = 0;
        for (; n < frames; n++) {
            while ((size_t)pos_ + 1 >= in_.size() / 2) {
                const size_t drop = (size_t)pos_ < in_.size() / 2 ? (size_t)pos_ : in_.size() / 2;
                in_.erase(in_.begin(), in_.begin() + (long)(drop * 2));
                pos_ -= (double)drop;
                if (!Append()) break;
            }
            const size_t have = in_.size() / 2, i0 = (size_t)pos_;
            if (i0 >= have) break;
            const size_t i1 = i0 + 1 < have ? i0 + 1 : i0;
            const float f = (float)(pos_ - (double)i0);
            out[n * 2] = (int16_t)(in_[i0 * 2] + (in_[i1 * 2] - in_[i0 * 2]) * f);
            out[n * 2 + 1] = (int16_t)(in_[i0 * 2 + 1] + (in_[i1 * 2 + 1] - in_[i0 * 2 + 1]) * f);
            pos_ += step_;
        }
        return n;
    }
private:
    bool Restart() {
        mp3dec_init(&dec_);
        in_.clear();
        pos_ = 0; off_ = len_ = 0;
        return std::fseek(f_, start_, SEEK_SET) == 0;
    }
    // Next frame: samples per channel (0 = end). pcm null = header only.
    int Next(int16_t* pcm) {
        for (;;) {
            if (len_ - off_ < sizeof buf_ / 2) {
                std::memmove(buf_, buf_ + off_, len_ - off_);
                len_ -= off_;
                off_ = 0;
                len_ += std::fread(buf_ + len_, 1, sizeof buf_ - len_, f_);
            }
            mp3dec_frame_info_t info;
            const int n = mp3dec_decode_frame(&dec_, buf_ + off_, (int)(len_ - off_), pcm, &info);
            last_ = (size_t)info.frame_bytes;
            off_ += last_;
            if (n > 0) {
                ch_ = info.channels;
                step_ = (double)info.hz / (double)outRate_;
                return n;
            }
            if (info.frame_bytes <= 0) return 0;  // otherwise skipped junk or a frame without its reservoir
        }
    }
    bool Append() {
        int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
        const int n = Next(pcm);
        for (int i = 0; i < n; i++) {
            in_.push_back(pcm[i * ch_]);
            in_.push_back(pcm[i * ch_ + ch_ - 1]);
        }
        return n > 0;
    }
    FILE* f_ = nullptr;
    long start_ = 0;
    int outRate_ = 48000, ch_ = 2;
    double pos_ = 0, step_ = 0;
    size_t off_ = 0, len_ = 0, last_ = 0;
    mp3dec_t dec_;
    std::vector<int16_t> in_;
    uint8_t buf_[32 * 1024];
};

}  // namespace

struct BgmPlayer::Track {
    std::unique_ptr<WavFile> wav;
    std::unique_ptr<OggStream> ogg;
    std::unique_ptr<Mp3File> mp3;
    size_t Read(int16_t* out, size_t frames) { return wav ? wav->Read(out, frames) : mp3 ? mp3->Read(out, frames) : ogg->ReadStereo(out, frames); }
    bool Seek(uint64_t frame) { return wav ? wav->Seek(frame) : mp3 ? mp3->Seek(frame) : ogg->Seek(frame); }
};

BgmPlayer::BgmPlayer() {}
BgmPlayer::~BgmPlayer() {}

unsigned BgmPlayer::Random(unsigned n) {
    rng_ = rng_ * 1103515245u + 12345u;
    return (rng_ >> 16) % n;
}

// Play order: file order, or with shuffle the current track first and the rest shuffled.
void BgmPlayer::BuildOrder() {
    const int n = (int)st_.tracks.size();
    order_.resize((size_t)n);
    for (int i = 0; i < n; i++) order_[(size_t)i] = i;
    at_ = (size_t)st_.index;
    if (!st_.shuffle) return;
    std::swap(order_[0], order_[(size_t)st_.index]);
    for (int i = n - 1; i > 1; i--) std::swap(order_[(size_t)i], order_[1 + Random((unsigned)i)]);
    at_ = 0;
}

bool BgmPlayer::OpenCurrent(uint64_t startFrame) {
    track_.reset();
    played_ = 0;
    const std::string& p = st_.tracks[(size_t)st_.index];
    std::string ext = p.size() > 4 ? p.substr(p.size() - 4) : std::string();
    for (char& c : ext) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    std::unique_ptr<Track> t(new Track);
    if (ext == ".wav") {
        t->wav.reset(new WavFile);
        if (!t->wav->Open(p, rate_)) return false;
    } else if (ext == ".mp3") {
        t->mp3.reset(new Mp3File);
        if (!t->mp3->Open(p, rate_)) return false;
    } else if (ext == ".ogg") {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> data(size > 0 && size <= (32 << 20) ? (size_t)size : 0);  // OggStream keeps the file in memory
        const bool ok = !data.empty() && std::fread(data.data(), 1, data.size(), f) == data.size();
        std::fclose(f);
        t->ogg.reset(new OggStream);
        if (!ok || !t->ogg->Open(data.data(), data.size(), rate_)) return false;
    } else {
        return false;
    }
    if (startFrame) {
        if (t->Seek(startFrame)) played_ = startFrame;
        else if (!t->Seek(0)) return false;
    }
    track_ = std::move(t);
    return true;
}

// Moves to the next playable track. `failed`: the current one could not play, so repeat-one must not retry it.
bool BgmPlayer::Advance(bool failed) {
    track_.reset();
    for (size_t tries = 0; tries < st_.tracks.size(); tries++) {
        if (st_.repeat == 2) {
            if (failed) return false;
        } else if (at_ + 1 < order_.size()) {
            st_.index = order_[++at_];
        } else if (st_.repeat == 1) {
            if (st_.shuffle) BuildOrder(), at_ = order_.size() > 1 ? 1 : 0;
            else at_ = 0;
            st_.index = order_[at_];
        } else {
            return false;
        }
        if (OpenCurrent(0)) return true;
        failed = true;
    }
    return false;
}

bool BgmPlayer::Load(const std::string& statePath, int outRate, unsigned shuffleSeed) {
    track_.reset();
    st_ = BgmState();
    path_ = statePath;
    rate_ = outRate;
    rng_ = shuffleSeed;
    std::string text;
    // A kill between Save's remove and rename leaves only the (complete) .tmp.
    if (outRate <= 0 || (!ReadAll(statePath, &text) && !ReadAll(statePath + ".tmp", &text))) return false;
    st_ = ParseBgmState(text);
    if (!st_.enabled || st_.tracks.empty()) return false;
    BuildOrder();
    const uint64_t start = (uint64_t)st_.posMs * (uint64_t)rate_ / 1000u;
    if (OpenCurrent(st_.posMs < 24LL * 3600 * 1000 ? start : 0)) return true;
    return Advance(true);
}

size_t BgmPlayer::Read(int16_t* stereo, size_t frames) {
    size_t done = 0;
    int empty = 0;  // a track that opens but yields nothing must not spin
    while (done < frames && track_) {
        const size_t n = track_->Read(stereo + done * 2, frames - done);
        done += n;
        played_ += n;
        if (done == frames) break;
        empty = n ? 0 : empty + 1;
        if (empty > (int)st_.tracks.size()) { track_.reset(); break; }
        Advance(false);
    }
    return done;
}

bool BgmPlayer::Save(size_t unheard) {
    if (path_.empty() || st_.tracks.empty()) return false;
    const uint64_t heard = played_ > unheard ? played_ - unheard : 0;
    st_.posMs = track_ ? (long long)(heard * 1000u / (uint64_t)rate_) : 0;
    const std::string text = WriteBgmState(st_), tmp = path_ + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0 || !ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path_.c_str());  // newlib may refuse to rename over a file
    return std::rename(tmp.c_str(), path_.c_str()) == 0;
}

}  // namespace xna
