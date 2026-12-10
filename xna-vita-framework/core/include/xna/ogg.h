// FW: audio (origin: total-miner-forge-vita/engine/vita/vita_ogg_music.h, stb_vorbis v1.25 in third_party/stb_vorbis).
// Ogg Vorbis decoding for SoundEffect/Song sources. Pure C++, host-testable. Mono or stereo files only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace xna {

// Whole file -> interleaved signed 16-bit PCM at the file's own rate. false on a bad/unsupported file (not 1 or 2 channels).
bool DecodeOggMemory(const uint8_t* data, size_t size, std::vector<int16_t>* pcm, int* channels, int* rate);

// Streaming stereo source at outRate (mono is duplicated, other rates linearly resampled). Keeps its own copy of the file.
class OggStream {
public:
    OggStream();
    ~OggStream();
    OggStream(const OggStream&) = delete;
    OggStream& operator=(const OggStream&) = delete;
    bool Open(const uint8_t* data, size_t size, int outRate);
    size_t ReadStereo(int16_t* out, size_t frames);  // frames delivered; 0 = end of stream
    bool Rewind();
    bool Seek(uint64_t outFrame);  // position in outRate frames; past the end -> false
private:
    bool Fill();
    struct Impl;
    Impl* p_;
};

}  // namespace xna
