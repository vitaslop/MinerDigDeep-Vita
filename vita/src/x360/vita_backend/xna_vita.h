// Vita backend factory (xna_vita.cpp, compiled only for __vita__). The caller owns the returned backend.
#pragma once
#include <xna/backend.h>

namespace xna {
Backend* CreateVitaBackend(int screenW, int screenH);

// K19 start-up diagnostics: time spent inside the GL calls of the Vita backend (ms, CPU). main360 resets it per frame
// and prints it on slow frames; a single call over 5 ms is logged at once with its state (first use or not).
struct VitaGpuStats {
    double bindMs = 0, setupMs = 0, drawMs = 0, clearMs = 0, maxBatchMs = 0;
    unsigned batches = 0, slowBatches = 0, newCombos = 0;
    unsigned frame = 0;  // set by main360 (log lines carry it)
    // Run totals (never reset by main360): PNG decode and glTexImage2D time, for the load_ms line.
    double decodeMs = 0, texUploadMs = 0;
    unsigned texUploads = 0;
    void resetFrame() { bindMs = setupMs = drawMs = clearMs = maxBatchMs = 0; batches = slowBatches = newCombos = 0; }
};
VitaGpuStats& VitaStats();
void SetVitaLog(void (*log)(const char* fmt, ...));
// perf3: per-batch GL timing and first-use sets (slow_batch / new_combos lines) are off unless this is true.
void SetVitaGlTiming(bool on);
// perf4 (both default off): GL state shadowing in DrawBatch (switch_360_glcache) and a static quad index buffer (switch_360_ibo).
void SetVitaGlCache(bool on);
void SetVitaIbo(bool on);
// Alpha batches of fully opaque textures with full vertex alpha are drawn unblended (default on; switch_360_noopaque).
void SetVitaOpaque(bool on);
// Call after any GL use outside the backend (boot screen, red-screen clear, screenshot) so the shadow is re-sent.
void VitaInvalidateGlCache();
}
