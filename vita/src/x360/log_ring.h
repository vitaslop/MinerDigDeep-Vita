// Byte ring for the non-blocking log (K21): the game thread appends lines, a background thread writes them to the card
// in large chunks. A device run showed each per-line fflush on ux0 taking 250-550 ms, stalling whichever frame part
// logged (audio_update's diagnostics line looked like a 500 ms audio cost). One producer at a time (caller's lock),
// one consumer. Lines that do not fit are dropped whole and counted, never blocking the producer.
#pragma once
#include <stddef.h>
#include <string.h>

namespace x360 {

template <unsigned CAP>  // power of two
struct LogRing {
    char buf[CAP];
    unsigned wr = 0, rd = 0;  // free-running byte counters
    unsigned dropped = 0;     // lines dropped because the ring was full

    bool push(const char* s, size_t n) {
        const unsigned r = __atomic_load_n(&rd, __ATOMIC_ACQUIRE);
        if (n > CAP - (wr - r)) { dropped++; return false; }
        for (size_t i = 0; i < n;) {  // at most two memcpy around the wrap
            const unsigned at = (wr + (unsigned)i) & (CAP - 1);
            size_t k = CAP - at;
            if (k > n - i) k = n - i;
            memcpy(buf + at, s + i, k);
            i += k;
        }
        __atomic_store_n(&wr, wr + (unsigned)n, __ATOMIC_RELEASE);
        return true;
    }
    // Consumer: copies up to max pending bytes into dst and frees them.
    size_t pop(char* dst, size_t max) {
        const unsigned w = __atomic_load_n(&wr, __ATOMIC_ACQUIRE);
        size_t n = w - rd;
        if (n > max) n = max;
        for (size_t i = 0; i < n;) {
            const unsigned at = (rd + (unsigned)i) & (CAP - 1);
            size_t k = CAP - at;
            if (k > n - i) k = n - i;
            memcpy(dst + i, buf + at, k);
            i += k;
        }
        __atomic_store_n(&rd, rd + (unsigned)n, __ATOMIC_RELEASE);
        return n;
    }
    unsigned pending() const { return __atomic_load_n(&wr, __ATOMIC_ACQUIRE) - __atomic_load_n(&rd, __ATOMIC_ACQUIRE); }
};

}  // namespace x360
