// FW: audio (origin: xna-vita-framework)
// Background-music overlay: plays the playlist of a BgmState file (PCM16 WAV, Ogg Vorbis, MP3; other files are skipped)
// as one stereo s16 stream and writes index/pos_ms back. Not thread safe: one thread owns it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "bgm_state.h"

namespace xna {

class BgmPlayer {
public:
    BgmPlayer();
    ~BgmPlayer();
    // Reads the state file and opens the saved track at the saved position. false = no file, disabled, or nothing playable.
    bool Load(const std::string& statePath, int outRate, unsigned shuffleSeed = 1);
    size_t Read(int16_t* stereo, size_t frames);  // crosses track ends itself; 0 = playlist finished
    // Rewrites the file with the current index and position, less `unheard` frames still buffered by the caller.
    bool Save(size_t unheard = 0);
    const BgmState& State() const { return st_; }
    float Gain() const { return (float)st_.volume / 100.0f; }

private:
    struct Track;
    bool OpenCurrent(uint64_t startFrame);
    bool Advance(bool failed);
    void BuildOrder();
    unsigned Random(unsigned n);
    BgmState st_;
    std::string path_;
    std::unique_ptr<Track> track_;
    std::vector<int> order_;
    size_t at_ = 0;
    uint64_t played_ = 0;  // frames delivered from the current track, including the start position
    int rate_ = 48000;
    unsigned rng_ = 1;
};

}  // namespace xna
