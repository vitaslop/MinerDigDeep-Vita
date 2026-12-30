// FW: shared kernels (origin: core/src/game.cpp FixedStep = Miner Dig Deep frame_step.h, and modules/tmf-transpiler/engine/xna/xna_game.cpp
// Game::Tick; docs/MERGE_XNA.md step 7). The integer arithmetic of XNA's fixed time step, in 100 ns ticks, once for both engines.
// Each engine keeps its own loop around it: core counts the Updates up front (Tick), the transpiler's runs them one by one (exit request,
// step cap, UPDATE-EVERY) and takes only the clamp, the wait and the IsRunningSlowly rule.
// Header only, no allocation, no XNA types.
#pragma once
#include <cstdint>

namespace xk {

const int64_t kStepMaxElapsed = 5000000;   // 500 ms: more time than this in the accumulator is dropped

inline int64_t step_clamp(int64_t accumulated) { return accumulated > kStepMaxElapsed ? kStepMaxElapsed : accumulated; }

// Ticks still missing before the next Update is due; 0 = due now.
inline int64_t step_wait(int64_t accumulated, int64_t target) { return accumulated < target ? target - accumulated : 0; }

// IsRunningSlowly after a frame of `steps` Updates: on when 5 late steps have piled up, off when all of them are worked off (one per
// frame of exactly one Update). `late` = steps beyond the first in this frame.
inline void step_slow(int32_t steps, int32_t late, int32_t& lag, bool& slow) {
    lag += late;
    if (slow) { if (lag == 0) slow = false; }
    else if (lag >= 5) slow = true;
    if (steps == 1 && lag > 0) lag--;
}

// Whole frame at once: adds the elapsed time, returns the Updates to run now (0 = early, nothing else changes).
inline int32_t step_tick(int64_t elapsed, int64_t target, int64_t& accumulated, int32_t& lag, bool& slow) {
    accumulated += elapsed;
    if (step_wait(accumulated, target) > 0) return 0;
    accumulated = step_clamp(accumulated);
    int32_t steps = 0;
    while (accumulated >= target) { accumulated -= target; steps++; }
    step_slow(steps, steps - 1, lag, slow);
    return steps;
}

}  // namespace xk
