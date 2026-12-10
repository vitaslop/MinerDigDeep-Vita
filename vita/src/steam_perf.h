// FW: L2b per-window perf line for the Steam/PC path (plain C++, host-testable). Same field names as the 360 autoplay line
// (x360/autoplay.cpp AutoplayStats::line): fps fps_min slow batches quads draw_ms work_ms, plus heap.
// Per frame call frame(); when it returns true print line(). draw_ms = time around render_end_frame (+ glFinish when
// switch_steam_gltiming is on, else CPU submit only); work_ms = whole frame minus the swap wait.
#pragma once
#include <cstdio>
#include <string>
#include <stdint.h>

namespace steam_perf {

class Stats {
public:
    explicit Stats(unsigned long long windowUs = 10000000ULL, double slowMs = 20.0) : windowUs_(windowUs), slowMs_(slowMs) {}
    // nowUs: frame end time; frameMs: full frame time (previous swap to this one); batches/quads: this frame's draws.
    bool frame(unsigned long long nowUs, double frameMs, double drawMs, double workMs, unsigned batches, unsigned quads) {
        if (!t0_) { t0_ = winStart_ = secStart_ = nowUs; }
        frames_++; secFrames_++;
        if (frameMs > slowMs_) slow_++;
        drawSum_ += drawMs; if (drawMs > drawMax_) drawMax_ = drawMs;
        workSum_ += workMs; if (workMs > workMax_) workMax_ = workMs;
        bSum_ += batches; if (batches > bMax_) bMax_ = batches;
        qSum_ += quads; if (quads > qMax_) qMax_ = quads;
        if (nowUs - secStart_ >= 1000000ULL) {
            double fps = secFrames_ * 1e6 / (double)(nowUs - secStart_);
            if (fpsMin_ < 0 || fps < fpsMin_) fpsMin_ = fps;
            secFrames_ = 0; secStart_ = nowUs;
        }
        end_ = nowUs;
        return nowUs - winStart_ >= windowUs_;
    }
    // heapKB: free heap in KB (pass 0 if unknown); tail: extra text. Resets the window.
    std::string line(unsigned heapKB, const std::string& tail = "") {
        const double span = end_ > winStart_ ? (double)(end_ - winStart_) : 1.0;
        const double fps = frames_ * 1e6 / span, n = frames_ ? (double)frames_ : 1.0;
        char buf[400];
        std::snprintf(buf, sizeof buf,
                      "steam perf t=%.1f frames=%u fps=%.1f fps_min=%.1f slow=%u batches=%.0f batches_max=%u quads=%.0f "
                      "quads_max=%u draw_ms=%.2f draw_ms_max=%.2f work_ms=%.2f work_ms_max=%.2f heap_kb=%u",
                      (end_ - t0_) / 1e6, frames_, fps, fpsMin_ < 0 ? fps : fpsMin_, slow_, bSum_ / n, bMax_, qSum_ / n, qMax_,
                      drawSum_ / n, drawMax_, workSum_ / n, workMax_, heapKB);
        std::string s = buf;
        if (!tail.empty()) s += " " + tail;
        winStart_ = secStart_ = end_;
        frames_ = secFrames_ = slow_ = bMax_ = qMax_ = 0; fpsMin_ = -1.0;
        workSum_ = workMax_ = drawSum_ = drawMax_ = bSum_ = qSum_ = 0;
        return s;
    }
private:
    unsigned long long windowUs_, t0_ = 0, winStart_ = 0, secStart_ = 0, end_ = 0;
    double slowMs_, fpsMin_ = -1.0, drawSum_ = 0, drawMax_ = 0, workSum_ = 0, workMax_ = 0, bSum_ = 0, qSum_ = 0;
    unsigned frames_ = 0, secFrames_ = 0, slow_ = 0, bMax_ = 0, qMax_ = 0;
};

}  // namespace steam_perf
