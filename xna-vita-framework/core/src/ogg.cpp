// FW: audio. See xna/ogg.h. Resampling and chunk-edge handling follow the TMF OggMusic (the edge-sample fix is kept).
#define STB_VORBIS_HEADER_ONLY
#include "../../third_party/stb_vorbis/stb_vorbis.c"
#include "../include/xna/ogg.h"

namespace xna {

bool DecodeOggMemory(const uint8_t* data, size_t size, std::vector<int16_t>* pcm, int* channels, int* rate) {
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_memory(data, (int)size, &err, nullptr);
    if (!v) return false;
    stb_vorbis_info i = stb_vorbis_get_info(v);
    if (i.channels != 1 && i.channels != 2) { stb_vorbis_close(v); return false; }
    pcm->clear();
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

struct OggStream::Impl {
    stb_vorbis* v = nullptr;
    int ch = 2, srcRate = 44100, outRate = 48000;
    double pos = 0;
    std::vector<int16_t> in;
    int inFrames = 0;
    bool eof = false;
    std::vector<uint8_t> file;
};

OggStream::OggStream() : p_(new Impl) {}
OggStream::~OggStream() { if (p_->v) stb_vorbis_close(p_->v); delete p_; }

bool OggStream::Open(const uint8_t* data, size_t size, int outRate) {
    Impl& s = *p_;
    s.file.assign(data, data + size);
    int err = 0;
    s.v = stb_vorbis_open_memory(s.file.data(), (int)s.file.size(), &err, nullptr);
    if (!s.v) return false;
    stb_vorbis_info i = stb_vorbis_get_info(s.v);
    s.ch = i.channels; s.srcRate = (int)i.sample_rate; s.outRate = outRate;
    s.in.assign((4096 + 1) * 2, 0);
    return s.ch == 1 || s.ch == 2;
}

bool OggStream::Fill() {
    Impl& s = *p_;
    if (s.eof) return false;
    int16_t l = s.in[0], r = s.in[1];  // slot 0 keeps the last frame of the previous chunk for edge interpolation; save before decoding
    if (s.inFrames > 0) { l = s.in[(size_t)(s.inFrames - 1) * 2]; r = s.in[(size_t)(s.inFrames - 1) * 2 + 1]; }
    int n = stb_vorbis_get_samples_short_interleaved(s.v, 2, s.in.data() + 2, (int)s.in.size() - 2);
    if (n <= 0) { s.eof = true; return false; }
    if (s.inFrames > 0) { s.in[0] = l; s.in[1] = r; s.pos -= s.inFrames - 1; }
    else { s.in[0] = s.in[2]; s.in[1] = s.in[3]; s.pos += 1; }
    s.inFrames = n + 1;
    return true;
}

size_t OggStream::ReadStereo(int16_t* out, size_t frames) {
    Impl& s = *p_;
    double step = (double)s.srcRate / (double)s.outRate;
    size_t n = 0;
    if (s.inFrames == 0 && !Fill()) return 0;
    for (; n < frames; n++) {
        int i0 = (int)s.pos;
        while (i0 + 1 >= s.inFrames) {
            if (!Fill()) { if (i0 >= s.inFrames) return n; break; }
            i0 = (int)s.pos;
        }
        int i1 = i0 + 1 < s.inFrames ? i0 + 1 : i0;
        float f = (float)(s.pos - i0);
        out[n * 2] = (int16_t)(s.in[(size_t)i0 * 2] + (s.in[(size_t)i1 * 2] - s.in[(size_t)i0 * 2]) * f);
        out[n * 2 + 1] = (int16_t)(s.in[(size_t)i0 * 2 + 1] + (s.in[(size_t)i1 * 2 + 1] - s.in[(size_t)i0 * 2 + 1]) * f);
        s.pos += step;
    }
    return n;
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
