// FW: perf (origin: xna-vita-framework LOAD-TIMER, user order O-217). The native engine's one load timer
// (shared/xna_kernels/xk_loadtimer.h). Always on: two log lines after each load. Nothing runs per draw.
#pragma once
#include <cstdint>
#include "../../../shared/xna_kernels/xk_loadtimer.h"

namespace xna {
namespace load {

// Game thread. Launch marks the calling thread as the game thread; the first call starts the launch load.
void Launch();
void Frame();                     // after Present; writes the lines through Backend::LogLine when a load has ended
void Skip(uint64_t maxMicros);    // time since the last timer call that must not count (suspend, stall, held frame)
// Any thread.
void Files(uint32_t n, uint64_t bytes);
void Textures(uint32_t n);
void Shader(bool cached);
void ResetForTest();              // a new process, as far as the timer knows

// Scope on the game thread = that step or asset; on another thread only its time, as helper time (outermost scope only).
class Scope {
protected:
    Scope() = default;
    bool begin();                 // true on the game thread
    void end(bool game);
    uint64_t start_ = 0;
    bool outer_ = false;
};

}  // namespace load

class LoadStep : load::Scope {
public:
    explicit LoadStep(xk::LoadTimer::Step s);
    ~LoadStep();
    LoadStep(const LoadStep&) = delete;
    LoadStep& operator=(const LoadStep&) = delete;
private:
    bool game_;
};

class LoadAsset : load::Scope {
public:
    explicit LoadAsset(const char* name);
    ~LoadAsset();
    LoadAsset(const LoadAsset&) = delete;
    LoadAsset& operator=(const LoadAsset&) = delete;
private:
    bool game_;
};

}  // namespace xna
