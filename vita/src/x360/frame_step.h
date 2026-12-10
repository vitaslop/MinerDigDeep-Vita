// XNA Game.Tick fixed-step accumulator (IsFixedTimeStep = true, TargetElapsedTime = 166667 ticks, max elapsed 500 ms),
// as XNA 4 / MonoGame run it: a frame that took longer than 1/60 s gets catch-up Updates, so game speed does not drop
// with fps. Each Update still gets ElapsedGameTime.Milliseconds = 16 (the caller's Update(16) is unchanged).
#pragma once
#include <stdint.h>

namespace x360 {

struct FixedStep {
    static const int64_t kTargetTicks = 166667;     // TimeSpan ticks (100 ns) of 1/60 s, XNA's default target
    static const int64_t kMaxElapsedTicks = 5000000;  // 500 ms: XNA's maxElapsedTime (at most 29 catch-up steps)
    int64_t accumulated = 0;
    int updateFrameLag = 0;
    bool isRunningSlowly = false;
    uint64_t totalSteps = 0;

    // Adds the real time since the previous tick (microseconds). Returns how many Updates to run now (0 = the frame
    // came early: the caller waits waitMicros() and calls again with that time, as XNA sleeps and retries).
    int tick(uint64_t elapsedMicros) {
        accumulated += (int64_t)elapsedMicros * 10;
        if (accumulated < kTargetTicks) return 0;
        if (accumulated > kMaxElapsedTicks) accumulated = kMaxElapsedTicks;
        int steps = 0;
        while (accumulated >= kTargetTicks) {
            accumulated -= kTargetTicks;
            steps++;
        }
        updateFrameLag += steps - 1;
        if (isRunningSlowly) {
            if (updateFrameLag == 0) isRunningSlowly = false;
        } else if (updateFrameLag >= 5) {
            isRunningSlowly = true;
        }
        if (steps == 1 && updateFrameLag > 0) updateFrameLag--;
        totalSteps += (uint64_t)steps;
        return steps;
    }
    // Microseconds still missing to the next step (rounded up), for the "too early" case.
    uint64_t waitMicros() const {
        int64_t t = kTargetTicks - accumulated;
        return t <= 0 ? 0 : (uint64_t)((t + 9) / 10);
    }
};

}  // namespace x360
