// FW: perf. Frame-time recorder + 60/40/30 fps verdict (frame-rate standard: 60 target, 40 only with evidence, 30 bare minimum).
// No platform calls: time comes from the caller (Backend::NowMicros), so it runs on NullBackend. No allocation after construction.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace xna {

struct PerfStats {
    uint64_t frames = 0;        // frames since Reset (all-time)
    uint32_t window = 0;        // frames in the ring (avg / 1% low / jitter come from these)
    double avgMs = 0, onePctLowMs = 0;  // onePctLowMs: mean of the slowest 1% of the window (>= 1 frame)
    double worstMs = 0;         // all-time worst frame
    double p99Ms = 0;           // FW: 99th percentile of the ring window (n < 100 frames: the window's worst)
    double jitterMs = 0;        // mean |dt[i] - dt[i-1]| over the window (pacing evenness; 0 = perfectly even)
    uint64_t over16_7 = 0, over25 = 0, over33_3 = 0;  // all-time counts of frames slower than 16.7 / 25 / 33.3 ms
    uint32_t workWindow = 0;    // samples of per-frame WORK time (Update+Draw CPU, before Present); 0 = not recorded
    double workAvgMs = 0, workOnePctLowMs = 0;  // work-time avg and mean of the slowest 1%: the headroom measure (frame interval is vsync-locked)
    double AvgFps() const { return avgMs > 0 ? 1000.0 / avgMs : 0; }
    double OnePctLowFps() const { return onePctLowMs > 0 ? 1000.0 / onePctLowMs : 0; }
};

class PerfRecorder {
public:
    explicit PerfRecorder(uint32_t capacity = 4096);
    bool enabled = false;  // flag: Frame()/AddFrameMicros() do nothing when false
    // Call once per presented frame with the current clock; the delta to the previous call is the frame time.
    // The first call after construction/Reset/Pause() only stores the time (no sample).
    void Frame(uint64_t nowMicros);
    void AddFrameMicros(uint32_t us);   // direct sample (tests, or a platform that measures itself)
    void AddWorkMicros(uint32_t us);    // per-frame work time (Game::Tick records it before Present); used by QualityAdvisor::useWorkTime
    void Pause() { havePrev_ = false; } // call across loads / pauses so the gap is not recorded as a frame
    void Reset();
    PerfStats Stats() const;
    // One line: "label: 1234 frames avg 16.7ms (59.9fps) 1%low 18.2ms (..fps) worst 33.4ms over16.7/25/33.3 12/3/1 jitter 0.40ms"
    std::string Summary(const char* label) const;
    // Appends (or overwrites) Summary() to a text file, e.g. "ux0:data/<game>/perf.txt". Returns false if it cannot write.
    bool WriteSummary(const char* path, const char* label, bool append = true) const;
private:
    std::vector<uint32_t> ring_;  // microseconds
    std::vector<uint32_t> work_; uint32_t workHead_ = 0, workCount_ = 0;
    uint32_t head_ = 0, count_ = 0;
    uint64_t prev_ = 0, frames_ = 0, over16_ = 0, over25_ = 0, over33_ = 0;
    uint32_t worstUs_ = 0;
    bool havePrev_ = false;
};

enum class PerfStatus { OK60, Justified40, Minimum30, Fail };
const char* PerfStatusName(PerfStatus s);  // "60-OK" "40-justified" "30-minimum" "FAIL"

// Maps WORST-CASE-scene stats to a status.
//   60-OK:         1% low <= 18.5 ms and no frame over 25 ms.
//   40-justified:  avg <= 26.5 ms and worst <= 34.5 ms, AND triedLevers covers every lever category (below).
//   30-minimum:    worst <= 34.5 ms (no dip below 30 fps), same lever requirement. Never a goal.
//   FAIL:          anything slower, or a 40/30 result without the lever evidence ("60 unachievable" is never reported unproven).
// triedLevers: one free-text line per tried lever, each naming a category and its measured result, e.g.
//   "culling: frustum+occlusion, -1.8 ms scene 3". Required categories (case-insensitive substring): culling, batching, lod,
//   resolution (or scaling), threading, shader, memory (or bandwidth). *why gets a one-line reason (may be null).
PerfStatus PerfVerdict(const PerfStats& worstScene, const std::vector<std::string>& triedLevers, std::string* why);

// FW: FW-FTSUM-VERDICT09: first-release line (user 12-21, _rules/FPS_FOCUS.md), separate from the bands above. Feed GAMEPLAY
// stats only (loads, menus, fades excluded). The transpiled engine has its own copy of these numbers (vita_gfx_util.h Line09).
struct ReleaseLine09 {
    static constexpr double kP99Ms = 17.5, kWorstMs = 33.4;
    static constexpr uint64_t kMaxHitches = 0;   // hitch: a gameplay frame over 33.4 ms; here over33_3 (stricter by 0.1 ms)
};
// true = PASS. *why (may be null): "PASS", "FAIL(no-frames)" or "FAIL(" + failed parts in order "p99 worst hitch" + ")".
// p99Ms is the ring window's; worstMs and over33_3 are all-time.
bool ReleaseVerdict09(const PerfStats& gameplay, std::string* why);

}  // namespace xna
