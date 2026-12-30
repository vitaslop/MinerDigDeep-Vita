// FW: input (origin: xna-vita-framework FW-PAD-LATCH, BME2 request). Button presses shorter than a tick, for both backends.
// The pad driver samples faster than a 30 fps (or late) tick reads it, so a quick tap can come and go unseen. PadLatch reads the
// samples since the last tick and shows such a tap as pressed for exactly one tick. No SCE includes: host test pad_latch.
// Every button changes at most once per tick, so XNA code comparing two GetStates sees each press and each release.
#pragma once
#include <cstdint>

namespace xk {

struct PadLatch {
    static constexpr int kMax = 64;                   // most samples sceCtrlPeekBufferPositive hands out
    static constexpr uint32_t kButtons = 0xFFFFu;     // real buttons; system bits above (intercepted, PS, volume) stay live

    uint64_t lastTs = 0;    // newest sample already used
    uint32_t raw = 0;       // its buttons
    uint32_t shown = 0;     // what the last tick was told
    uint32_t carry = 0;     // pressed again in the tick that had to show the release: shown on the next tick
    bool primed = false;

    void Reset() { *this = PadLatch(); }

    // One tick. h = n (>= 1) samples in either time order, cap = how many were asked for. Returns the buttons to show;
    // *newest = index of the latest sample (sticks come from there, untouched).
    template <class Sample>
    uint32_t Step(const Sample* h, int n, int cap, int* newest) {
        const bool newestFirst = h[0].timeStamp > h[n - 1].timeStamp;
        const int last = newestFirst ? 0 : n - 1;
        const uint32_t now = (uint32_t)h[last].buttons;
        *newest = last;

        int fresh = 0;
        if (primed)
            for (int i = 0; i < n; i++) fresh += h[i].timeStamp > lastTs;
        // First call, or everything since the last tick no longer fits (a load, a suspend): old presses are not replayed.
        const bool resync = !primed || (fresh == n && n >= cap);

        uint32_t out = now;
        if (resync) {
            carry = 0;
        } else {
            uint32_t p = raw, down = 0, up = ~raw;    // down: went down since the last tick; up: was seen released
            auto see = [&](uint32_t b) { down |= b & ~p; up |= ~b; p = b; };
            for (int i = 0; i < n; i++) {
                const Sample& s = h[newestFirst ? n - 1 - i : i];
                if (s.timeStamp > lastTs) see((uint32_t)s.buttons);
            }
            if (p != now) see(now);                   // clock stood still or went back: the newest sample still counts
            out = (~shown & (now | down | carry)) | (shown & ~up);
            carry = shown & down;
        }
        lastTs = h[last].timeStamp;
        raw = now;
        out = (out & kButtons) | (now & ~kButtons);
        shown = out & kButtons;
        carry &= kButtons;
        primed = true;
        return out;
    }
};

// Peek the history and take one tick. peek(Sample*, count) = sceCtrlPeekBufferPositive for one port. Returns its result;
// below 1 (failed read) nothing is held and *out is untouched.
template <class Sample, class Peek>
int PollLatched(PadLatch& latch, Sample* out, Peek peek) {
    Sample h[PadLatch::kMax] = {};
    int n = peek(h, PadLatch::kMax);
    if (n < 1) { latch.Reset(); return n < 0 ? n : -1; }
    if (n > PadLatch::kMax) n = PadLatch::kMax;
    int newest = 0;
    const uint32_t buttons = latch.Step(h, n, PadLatch::kMax, &newest);
    *out = h[newest];
    out->buttons = buttons;
    return n;
}

}  // namespace xk
