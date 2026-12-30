// FW: FW-CORE-FTSUMMARY (origin: modules/tmf-transpiler/engine/vita/vita_gfx_util.h FtBins/FtSummary, own copy: core takes no tmf
// headers). Frame-time histogram of a whole session for clean proof runs: no I/O and no allocation per frame, unlike PerfRecorder
// it never forgets (its ring holds about 68 s). The Vita backend feeds it when dev_tuning key ftSummary (seconds) is above 0 and logs
// the "[ft] summary" line in the transpiled engine's format, so the same log tools read both.
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <xna/perf.h>   // ReleaseLine09

namespace xna {

// What the frame being timed belongs to: 0 play, 1 load, 2 menu or fade. A game that never calls it counts every frame as play.
inline std::atomic<int>& FrameSpanRef() { static std::atomic<int> s{0}; return s; }
inline void SetFrameSpan(int span) { FrameSpanRef().store(span == 1 || span == 2 ? span : 0, std::memory_order_relaxed); }
inline int FrameSpan() { return FrameSpanRef().load(std::memory_order_relaxed); }

// Bin i holds frames in ((i-1)*0.1, i*0.1] ms; the last bin everything over 100 ms.
struct FtBins {
    static constexpr int kBins = 1002;
    uint32_t bin[kBins] = {};
    uint32_t frames = 0, hitches = 0, over17 = 0;   // hitches: over 33.4 ms; over17: over 17 ms
    int32_t worstUs = 0;
    void add(int32_t us) {
        if (us < 0) us = 0;
        bin[us > 100000 ? kBins - 1 : (us + 99) / 100]++;
        frames++;
        if (us > 33400) hitches++;
        if (us > 17000) over17++;
        if (us > worstUs) worstUs = us;
    }
    // nearest rank, upper edge of the bin (never above the worst); 0 when empty
    int32_t percentile_us(double p) const {
        if (!frames) return 0;
        uint64_t k = (uint64_t)std::ceil(p / 100.0 * (double)frames), seen = 0;
        if (k < 1) k = 1;
        if (k > frames) k = frames;
        for (int i = 0; i < kBins - 1; i++) {
            seen += bin[i];
            if (seen >= k) return i * 100 < worstUs ? i * 100 : worstUs;
        }
        return worstUs;
    }
};

// First-release line on the play bins (numbers: ReleaseLine09): "PASS", "FAIL(no-frames)" or "FAIL(" failed parts "p99 worst hitch" ")"
inline void FtLine09(const FtBins& p, char* out, size_t n) {
    if (!p.frames) { snprintf(out, n, "FAIL(no-frames)"); return; }
    const bool a = p.percentile_us(99) > (int32_t)(ReleaseLine09::kP99Ms * 1000 + 0.5), b = p.worstUs > (int32_t)(ReleaseLine09::kWorstMs * 1000 + 0.5),
               c = p.hitches > ReleaseLine09::kMaxHitches;
    if (!a && !b && !c) { snprintf(out, n, "PASS"); return; }
    snprintf(out, n, "FAIL(%s%s%s%s%s)", a ? "p99" : "", a && (b || c) ? " " : "", b ? "worst" : "", b && c ? " " : "", c ? "hitch" : "");
}

// Span of a frame that wrote a test screenshot or belonged to the GPU cost map: its time is the test's own, so it is only counted.
constexpr int kFtTestFrame = 3;

struct FtSummary {
    FtBins total, part, play;                // since it was switched on / since the previous line / play frames only
    int64_t last = -1, partStart = -1;
    uint32_t vb2Total = 0, vb2Part = 0;      // frames shown 2+ display vblanks after the previous one
    uint32_t loadSpans = 0, menuFrames = 0;  // a load span is a run of load frames
    uint32_t testFrames = 0;                 // left out of every other number
    int64_t loadSpanUs = 0, loadSpanMaxUs = 0;
    int prevSpan = 0;

    void add(int64_t nowUs, uint32_t vblanks = 1, int span = 0) {   // one present; the first only starts the clock
        const int64_t prev = last;
        last = nowUs;
        if (prev < 0) { partStart = nowUs; return; }
        if (span == kFtTestFrame) { testFrames++; return; }
        const int64_t dt = nowUs - prev;
        const int32_t us = dt > 0x7fffffff ? 0x7fffffff : (int32_t)dt;
        total.add(us);
        part.add(us);
        if (span == 0) play.add(us);
        else if (span == 1) {
            if (prevSpan != 1) { loadSpans++; loadSpanUs = 0; }
            loadSpanUs += us;
            if (loadSpanUs > loadSpanMaxUs) loadSpanMaxUs = loadSpanUs;
        } else menuFrames++;
        prevSpan = span;
        if (vblanks >= 2) { vb2Total++; vb2Part++; }
    }
    bool due(int64_t nowUs, int64_t periodUs) const { return part.frames > 0 && nowUs - partStart >= periodUs; }

    // "[ft] summary ..." (totals, then the interval) and a new interval; false when nothing was counted since the last line.
    // Same fields as the transpiled engine; gc17 is always 0/0 (a native game has no collector).
    bool line(const char* label, bool atExit, char* out, size_t n) {
        if (!part.frames || !n) return false;
        snprintf(out, n, "[ft] summary%s frames %u p50 %.1f p99 %.1f worst %.1f hitches %u over17 %u | interval '%.40s' frames %u p99 %.1f worst %.1f hitches %u over17 %u",
                 atExit ? " exit" : "", (unsigned)total.frames, total.percentile_us(50) / 1000.0, total.percentile_us(99) / 1000.0, total.worstUs / 1000.0,
                 (unsigned)total.hitches, (unsigned)total.over17, label && *label ? label : "-", (unsigned)part.frames, part.percentile_us(99) / 1000.0,
                 part.worstUs / 1000.0, (unsigned)part.hitches, (unsigned)part.over17);
        size_t len = strlen(out);
        char v[48];
        FtLine09(play, v, sizeof v);
        snprintf(out + len, n - len, " | vb2 %u/%u gc17 0/0 | play frames %u p99 %.1f worst %.1f hitches %u load-spans %u max %.1f ms menu-frames %u line09=%s",
                 (unsigned)vb2Total, (unsigned)vb2Part, (unsigned)play.frames, play.percentile_us(99) / 1000.0, play.worstUs / 1000.0,
                 (unsigned)play.hitches, (unsigned)loadSpans, loadSpanMaxUs / 1000.0, (unsigned)menuFrames, v);
        len = strlen(out);
        if (testFrames) snprintf(out + len, n - len, " test-frames %u", (unsigned)testFrames);
        vb2Part = 0;
        part = FtBins();
        partStart = last;
        return true;
    }
};

}  // namespace xna
