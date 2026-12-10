// SCE user thread priorities (K22). Absolute values run 64 (highest) .. 191 (lowest); 0x10000000 | n means "the
// default (160) + (n - 0x100)". K21's log thread used 0x10000120 = 192: out of range, sceKernelCreateThread failed and
// the log silently stayed synchronous (device run 16:29: "log: sync"), so every log line was an fflush on the game
// thread again (audio=560 ms frames after a screenshot). Every priority the 360 slice uses is checked at compile time.
#pragma once

namespace x360 {

const int kPrioUserHighest = 64, kPrioUserLowest = 191, kPrioUserDefault = 160;

constexpr int prioAbsolute(int p) { return (p & 0x10000000) ? kPrioUserDefault + ((p & 0x0FFFFFFF) - 0x100) : p; }
constexpr bool prioValid(int p) { return prioAbsolute(p) >= kPrioUserHighest && prioAbsolute(p) <= kPrioUserLowest; }

// Background writers (log ring, screenshots): below the game (default) and audio threads, still in range.
constexpr int kPrioLogThread = 0x10000118;   // 184
constexpr int kPrioShotThread = 0x10000118;  // 184
static_assert(prioValid(kPrioLogThread), "log thread priority out of the user range");
static_assert(prioValid(kPrioShotThread), "screenshot thread priority out of the user range");
static_assert(!prioValid(0x10000120), "0x10000120 (K21's value) must be rejected");

}  // namespace x360
