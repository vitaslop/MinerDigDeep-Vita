// XMA2 sound data from XNB SoundEffects: RIFF/XMA2 container (= decode.py xma2_riff), PCM helpers, and the decoder seam.
// The decoder itself is FFmpeg 8.0.1's xma2 (wmaprodec.c, LGPL-2.1+) vendored in vita/third_party/xma, compiled in
// when MDD_HAVE_XMA is defined. Without it, XmaDecodeS16 returns false.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

struct Xma2Info {
    uint16_t tag = 0, channels = 0, block_align = 0, bits = 0, cb_size = 0;
    uint32_t rate = 0, avg_bytes = 0;
    // XMA2WAVEFORMATEX extension
    uint16_t num_streams = 0, block_count = 0;
    uint32_t channel_mask = 0, samples_encoded = 0, bytes_per_block = 0, play_begin = 0, play_length = 0,
             loop_begin = 0, loop_length = 0;
    uint8_t loop_count = 0, encoder_version = 0;
};

// fmt_be = big-endian WAVEFORMATEX + XMA2 extension (52 bytes) as stored in the XNB.
bool ParseXma2Format(const std::vector<uint8_t>& fmt_be, Xma2Info* info, std::string* err);
// Little-endian RIFF/WAVE (fmt 0x166 + data) that ffmpeg reads: byte-equal to decode.py xma2_riff.
bool Xma2Riff(const std::vector<uint8_t>& fmt_be, const std::vector<uint8_t>& data, std::vector<uint8_t>* riff,
              Xma2Info* info, std::string* err);
// The 34-byte little-endian XMA2 extension = what ffmpeg's wav demuxer passes to the decoder as extradata.
void Xma2Extradata(const Xma2Info& info, uint8_t out[34]);

// float -> s16 exactly as libswresample's FLT->S16 conversion (no dither): clip(lrintf(f * 32768)).
inline int16_t FloatToS16(float f) {
    long v = lrintf(f * 32768.0f);
    return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

// PCM s16le WAVE file (plain 44-byte header; ffmpeg's own .wav adds a LIST chunk, so compare samples, not bytes).
bool WriteWavS16(const std::string& path, int channels, int rate, const std::vector<int16_t>& pcm, std::string* err);

// Decode XMA2 packets (data = whole 2048-byte packets) to interleaved s16 at the source rate, all frames ffmpeg's
// decoder outputs (same as `ffmpeg -i x.xma x.wav`). False when built without MDD_HAVE_XMA.
bool XmaDecoderAvailable();
bool XmaDecodeS16(const Xma2Info& info, const std::vector<uint8_t>& data, std::vector<int16_t>* pcm, std::string* err);

}  // namespace x360conv
