// FW: perf. Quality ladder advisor: keep 60 fps, then spend every spare millisecond on visual fidelity (frame-rate standard).
// The game defines levels 0..max (0 = cheapest, max = best looking: resolution scale, effects, draw distance, texture quality, ...).
// Feed it PerfStats measured at the CURRENT level; it says Up / Hold / Down. Pure logic, host-testable, no platform calls.
#pragma once
#include <xna/perf.h>

namespace xna {

enum class QualityAdvice { Hold, Up, Down };

struct QualityAdvisor {
    int level = 0, maxLevel = 0;
    double downAboveMs = 18.5;   // 1% low above this (or any frame over 25 ms) = lost 60: step down at once
    double upBelowMs = 14.5;     // 1% low at or below this = >= 2 ms headroom: step up
    uint32_t minFramesUp = 600;  // frames measured at this level before stepping up (10 s at 60 fps)
    bool useWorkTime = false;    // true: Up is judged on the work-time 1% low (Update+Draw CPU ms) instead of the vsync-locked frame interval, so headroom shows at 60 fps
    uint32_t minFramesDown = 60;
    // After a Down, the level that failed is remembered: Up to it is not tried again (no oscillation) until Unlock().
    int ceiling = 1 << 30;
    bool settled() const { return level >= maxLevel || level + 1 >= ceiling; }  // no route left: max quality that holds 60
    // Call with stats for the frames since the last level change (Reset the recorder after applying advice).
    QualityAdvice Advise(const PerfStats& s);
    void Unlock() { ceiling = 1 << 30; }  // new scene / new content: allow climbing again
};

}  // namespace xna
