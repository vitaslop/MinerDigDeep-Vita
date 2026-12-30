// FW: input. The SELECT+L+R chord (both triggers) hides its own buttons while all three are held, so a staggered press or
// release looked like a fresh SELECT/L/R tap. From the chord until all three are up they must count as not pressed.
#pragma once
struct PadChordLatch {
    bool on = false;
    // True = ignore SELECT, L and R this frame, and forget earlier presses of them.
    bool update(bool bothTriggers, bool back, bool lb, bool rb) {
        if (bothTriggers) on = true;
        else if (!back && !lb && !rb) on = false;
        return on;
    }
};
