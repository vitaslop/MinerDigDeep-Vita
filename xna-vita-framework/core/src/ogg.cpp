// FW: audio. See xna/ogg.h. Resampling and chunk-edge handling follow the TMF OggMusic (the edge-sample fix is kept).
#define STB_VORBIS_HEADER_ONLY
#include "../../third_party/stb_vorbis/stb_vorbis.c"
#include "../include/xna/heap_fit.h"
#include "../include/xna/ogg.h"
#include "../../shared/xna_kernels/xk_ogg.h"   // chunk refill and resampling, shared with the transpiler's OggMusic

namespace xna {

bool DecodeOggMemory(const uint8_t* data, size_t size, std::vector<int16_t>* pcm, int* channels, int* rate) {
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_memory(data, (int)size, &err, nullptr);
    if (!v) return false;
    stb_vorbis_info i = stb_vorbis_get_info(v);
    if (i.channels != 1 && i.channels != 2) { stb_vorbis_close(v); return false; }
    pcm->clear();
    unsigned total = stb_vorbis_stream_length_in_samples(v);   // C15: one allocation instead of repeated growth
    if (total && !HeapFits((size_t)total * (size_t)i.channels * sizeof(int16_t))) { stb_vorbis_close(v); return false; }  // no sound, not the end of the app
    if (total) pcm->reserve((size_t)total * (size_t)i.channels);
    std::vector<int16_t> buf(4096 * (size_t)i.channels);
    for (;;) {
        int n = stb_vorbis_get_samples_short_interleaved(v, i.channels, buf.data(), (int)buf.size());
        if (n <= 0) break;
        pcm->insert(pcm->end(), buf.begin(), buf.begin() + (size_t)n * (size_t)i.channels);
    }
    *channels = i.channels;
    *rate = (int)i.sample_rate;
    stb_vorbis_close(v);
    return true;
}

struct OggStream::Impl : xk::PcmWindow {
    stb_vorbis* v = nullptr;
    int ch = 2, srcRate = 44100, outRate = 48000;
    std::vector<int16_t> in;
    std::vector<uint8_t> file;
    void Drop() { if (v) stb_vorbis_close(v); v = nullptr; }
};

OggStream::OggStream() : p_(new Impl) {}
OggStream::~OggStream() { p_->Drop(); delete p_; }

bool OggStream::Open(const uint8_t* data, size_t size, int outRate) {
    p_->Drop();
    p_->file.assign(data, data + size);
    return OpenFile(*p_, outRate);
}
bool OggStream::Open(std::vector<uint8_t>&& file, int outRate) {
    p_->Drop();
    p_->file = std::move(file);
    return OpenFile(*p_, outRate);
}
bool OggStream::OpenPath(const char* path, int outRate) {
    int err = 0;
    p_->Drop();
    p_->v = stb_vorbis_open_filename(path, &err, nullptr);
    return OpenFile(*p_, outRate);
}
bool OggStream::OpenFile(Impl& s, int outRate) {
    int err = 0;
    if (!s.v) s.v = stb_vorbis_open_memory(s.file.data(), (int)s.file.size(), &err, nullptr);
    if (!s.v) return false;
    stb_vorbis_info i = stb_vorbis_get_info(s.v);
    s.ch = i.channels; s.srcRate = (int)i.sample_rate; s.outRate = outRate;
    s.in.assign((4096 + 1) * 2, 0);
    return s.ch == 1 || s.ch == 2;
}

bool OggStream::Fill() {
    Impl& s = *p_;
    return xk::pcm_fill(s, s.in.data(), (int)s.in.size(), [&s](int16_t* out, int shorts) { return stb_vorbis_get_samples_short_interleaved(s.v, 2, out, shorts); });
}

size_t OggStream::ReadStereo(int16_t* out, size_t frames) {
    Impl& s = *p_;
    return xk::pcm_read(s, s.in.data(), (double)s.srcRate / (double)s.outRate, out, frames, [this] { return Fill(); });
}

bool OggStream::Rewind() {
    Impl& s = *p_;
    s.eof = false; s.inFrames = 0; s.pos = 0;
    return stb_vorbis_seek_start(s.v) != 0;
}

bool OggStream::Seek(uint64_t outFrame) {
    Impl& s = *p_;
    if (!s.v || s.outRate <= 0) return false;
    const uint64_t src = outFrame * (uint64_t)s.srcRate / (uint64_t)s.outRate;
    if (src >= stb_vorbis_stream_length_in_samples(s.v)) return false;
    s.eof = false; s.inFrames = 0; s.pos = 0;
    return stb_vorbis_seek(s.v, (unsigned int)src) != 0;
}

}  // namespace xna
