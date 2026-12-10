// The 360 pack's sounds (.xma, RIFF/XMA2 written by pack_native) for the audio module: decode to the mixer's format
// (44.1 kHz stereo s16). Clips are decoded whole; music is decoded while it streams (no PCM cache on ux0).
// Sources at 44.1 kHz pass straight through (= the decoder's output, = ffmpeg within 1 LSB); others are resampled with a
// windowed-sinc filter (the 360 resampled them in XAudio too; not bit-exact to any reference).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "audio/mixer.h"
#include "xma.h"

namespace x360conv {

// Parse a RIFF/XMA2 file image (from Xma2Riff) into format + packet data.
bool ParseXmaRiff(const std::vector<uint8_t>& riff, Xma2Info* info, std::vector<uint8_t>* data, std::string* err);

// Streaming float -> 44.1 kHz stereo s16 converter (mono is duplicated). Exact pass-through when in_rate == 44100.
class Resampler44k {
public:
    void Reset(int in_rate, int channels);
    void Push(const float* const* planes, int n);           // planar input
    void Finish();                                           // end of input: lets the filter tail out
    int Pull(int16_t* dst, int max_frames);                  // returns frames written
    int Pending() const;                                     // output frames available now
private:
    int rate_ = 44100, ch_ = 1;
    bool pass_ = true, done_ = false;
    double pos_ = 0, step_ = 1;                              // pos in input samples, relative to in_[0]
    std::vector<float> in_[2];
    float cutoff_ = 1;
};

}  // namespace x360conv

// C-style entry points matching audio/decode.h's plugin hooks: 0 on success.
int x360_xma_load_clip(const char* path, MixClip* out);      // out->data from malloc (free() it), stereo 44.1 kHz
int x360_xma_open_stream(const char* path, MixSource* src);
