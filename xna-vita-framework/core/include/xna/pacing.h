// FW: perf (origin: ref_misc_vita_repos.md #1). Opt-in vblank-multiple pacing governor: 1 = 60 fps, 2 = 30 fps (3 = 20, last resort).
// Pure logic, host-testable: feed it PerfStats measured at the CURRENT interval (Reset the recorder after a change). A perfectly even
// 30 beats an uneven 45, so when 60 is lost for `downWindows` windows in a row it steps the interval up; after `retryFrames` frames
// at a slower interval it tries one step faster again (content may have got lighter). A failed retry doubles the wait (max 8x).
// Default off in games: nothing changes until a game calls Advise() and applies the result to its swap interval.
#pragma once
#include <xna/perf.h>

namespace xna {

struct PacingGovernor {
    int interval = 1, maxInterval = 2;   // vblanks per frame
    double lostAboveMs = 18.5;           // 1% low (normalised to the 60 fps grid, see below) above this = 60 lost
    uint32_t minWindowFrames = 120;      // ignore windows shorter than this
    int downWindows = 2;                 // consecutive lost windows before stepping up the interval
    uint32_t retryFrames = 1800;         // frames at a slow interval before a retry (30 s at 30 fps)
    // State.
    int lostRun = 0;
    uint32_t sinceChange = 0;
    uint32_t retryWait = 0;              // current wait; grows when a retry fails
    bool retrying = false;

    // Returns the interval to use next (== interval when unchanged). Stats are for the frames since the last change.
    // Frame times are divided by `interval` to compare with the 60 fps budget (a locked 30 fps window at interval 2 shows 33.3 ms).
    int Advise(const PerfStats& s) {
        if (retryWait == 0) retryWait = retryFrames;
        if (s.window < minWindowFrames) return interval;
        sinceChange += s.window;
        double lowMs = s.onePctLowMs / (double)interval;
        bool lost = lowMs > lostAboveMs;
        if (lost) {
            if (retrying) { retrying = false; retryWait = retryWait * 2 > retryFrames * 8 ? retryFrames * 8 : retryWait * 2; }
            if (++lostRun >= downWindows && interval < maxInterval) { Change(interval + 1); return interval; }
            return interval;
        }
        lostRun = 0;
        retrying = false;
        if (interval > 1 && sinceChange >= retryWait) { Change(interval - 1); retrying = true; }
        return interval;
    }
    void Change(int to) { interval = to; lostRun = 0; sinceChange = 0; }
    // New scene / content: allow a fast retry again.
    void Unlock() { retryWait = retryFrames; }
};

}  // namespace xna
