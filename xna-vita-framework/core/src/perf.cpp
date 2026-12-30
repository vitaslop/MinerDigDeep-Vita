// FW: perf. See xna/perf.h.
#include <xna/perf.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace xna {

PerfRecorder::PerfRecorder(uint32_t capacity) : ring_(capacity ? capacity : 1, 0), work_(capacity ? capacity : 1, 0) {}

void PerfRecorder::AddWorkMicros(uint32_t us) {
    if (!enabled) return;
    work_[workHead_] = us;
    workHead_ = (workHead_ + 1) % (uint32_t)work_.size();
    if (workCount_ < work_.size()) workCount_++;
}

void PerfRecorder::Reset() {
    workHead_ = workCount_ = 0;
    head_ = count_ = 0; prev_ = frames_ = over16_ = over25_ = over33_ = 0; worstUs_ = 0; havePrev_ = false;
}

void PerfRecorder::Frame(uint64_t now) {
    if (!enabled) return;
    if (havePrev_ && now >= prev_) {
        uint64_t d = now - prev_;
        AddFrameMicros(d > 0xffffffffull ? 0xffffffffu : (uint32_t)d);
    }
    prev_ = now;
    havePrev_ = true;
}

void PerfRecorder::AddFrameMicros(uint32_t us) {
    if (!enabled) return;
    ring_[head_] = us;
    head_ = (head_ + 1) % (uint32_t)ring_.size();
    if (count_ < ring_.size()) count_++;
    frames_++;
    if (us > worstUs_) worstUs_ = us;
    if (us > 16700) over16_++;
    if (us > 25000) over25_++;
    if (us > 33300) over33_++;
}

PerfStats PerfRecorder::Stats() const {
    PerfStats s;
    s.frames = frames_; s.window = count_;
    s.worstMs = worstUs_ / 1000.0;
    s.over16_7 = over16_; s.over25 = over25_; s.over33_3 = over33_;
    if (workCount_) {  // work-time stats (headroom measure)
        std::vector<uint32_t> w(workCount_);
        double ws = 0;
        const uint32_t wc = (uint32_t)work_.size();
        for (uint32_t i = 0; i < workCount_; i++) { w[i] = work_[(workHead_ + wc - workCount_ + i) % wc]; ws += w[i]; }
        std::sort(w.begin(), w.end(), [](uint32_t a, uint32_t b) { return a > b; });
        const uint32_t wn = std::max<uint32_t>(1, workCount_ / 100);
        double wt = 0;
        for (uint32_t i = 0; i < wn; i++) wt += w[i];
        s.workWindow = workCount_; s.workAvgMs = ws / workCount_ / 1000.0; s.workOnePctLowMs = wt / wn / 1000.0;
    }
    if (!count_) return s;
    const uint32_t cap = (uint32_t)ring_.size();
    std::vector<uint32_t> v(count_), sorted;
    double sum = 0, jit = 0;
    for (uint32_t i = 0; i < count_; i++) {  // chronological order
        v[i] = ring_[(head_ + cap - count_ + i) % cap];
        sum += v[i];
        if (i) jit += std::fabs((double)v[i] - (double)v[i - 1]);
    }
    s.avgMs = sum / count_ / 1000.0;
    s.jitterMs = count_ > 1 ? jit / (count_ - 1) / 1000.0 : 0;
    sorted = v;
    std::sort(sorted.begin(), sorted.end(), [](uint32_t a, uint32_t b) { return a > b; });
    uint32_t n = std::max<uint32_t>(1, count_ / 100);
    double t = 0;
    for (uint32_t i = 0; i < n; i++) t += sorted[i];
    s.onePctLowMs = t / n / 1000.0;
    s.p99Ms = sorted[count_ / 100] / 1000.0;  // FW: descending order, so index n/100 is the 99th percentile
    return s;
}

std::string PerfRecorder::Summary(const char* label) const {
    PerfStats s = Stats();
    char b[360];
    std::snprintf(b, sizeof b, "%s: %llu frames avg %.1fms (%.1ffps) 1%%low %.1fms (%.1ffps) p99 %.1fms worst %.1fms over16.7/25/33.3 %llu/%llu/%llu jitter %.2fms",
                  label ? label : "perf", (unsigned long long)s.frames, s.avgMs, s.AvgFps(), s.onePctLowMs, s.OnePctLowFps(), s.p99Ms, s.worstMs,
                  (unsigned long long)s.over16_7, (unsigned long long)s.over25, (unsigned long long)s.over33_3, s.jitterMs);
    return b;
}

bool PerfRecorder::WriteSummary(const char* path, const char* label, bool append) const {
    if (!path || !*path) return false;
    FILE* f = std::fopen(path, append ? "ab" : "wb");
    if (!f) return false;
    std::string l = Summary(label) + "\n";
    bool ok = std::fwrite(l.data(), 1, l.size(), f) == l.size();
    std::fclose(f);
    return ok;
}

const char* PerfStatusName(PerfStatus s) {
    switch (s) {
        case PerfStatus::OK60: return "60-OK";
        case PerfStatus::Justified40: return "40-justified";
        case PerfStatus::Minimum30: return "30-minimum";
        default: return "FAIL";
    }
}

static bool Has(const std::vector<std::string>& lines, const char* w1, const char* w2 = nullptr) {
    for (size_t i = 0; i < lines.size(); i++) {
        std::string l = lines[i];
        for (size_t k = 0; k < l.size(); k++) l[k] = (char)std::tolower((unsigned char)l[k]);
        if (l.size() >= 8 && (l.find(w1) != std::string::npos || (w2 && l.find(w2) != std::string::npos))) return true;
    }
    return false;
}

PerfStatus PerfVerdict(const PerfStats& s, const std::vector<std::string>& lv, std::string* why) {
    auto W = [&](const char* m) { if (why) *why = m; };
    if (s.window == 0) { W("no frames recorded"); return PerfStatus::Fail; }
    if (s.onePctLowMs <= 18.5 && s.over25 == 0) { W("60 fps held"); return PerfStatus::OK60; }
    const char* miss = !Has(lv, "culling") ? "culling" : !Has(lv, "batching") ? "batching" : !Has(lv, "lod") ? "lod"
        : !Has(lv, "resolution", "scaling") ? "resolution/scaling" : !Has(lv, "threading") ? "threading"
        : !Has(lv, "shader") ? "shader" : !Has(lv, "memory", "bandwidth") ? "memory/bandwidth" : nullptr;
    if (miss) {
        if (why) *why = std::string("below 60 and no tried-lever evidence for: ") + miss + " (60 not proven unachievable)";
        return PerfStatus::Fail;
    }
    if (s.worstMs > 34.5) { W("dips below 30 fps: not even the minimum"); return PerfStatus::Fail; }
    if (s.avgMs <= 26.5) { W("40 fps, every lever tried"); return PerfStatus::Justified40; }
    W("30 fps stable: bare minimum, not a goal");
    return PerfStatus::Minimum30;
}

// FW: FW-FTSUM-VERDICT09 (see perf.h)
bool ReleaseVerdict09(const PerfStats& s, std::string* why) {
    if (s.window == 0) { if (why) *why = "FAIL(no-frames)"; return false; }
    std::string f;
    if (s.p99Ms > ReleaseLine09::kP99Ms) f += "p99";
    if (s.worstMs > ReleaseLine09::kWorstMs) f += f.empty() ? "worst" : " worst";
    if (s.over33_3 > ReleaseLine09::kMaxHitches) f += f.empty() ? "hitch" : " hitch";
    if (why) *why = f.empty() ? std::string("PASS") : "FAIL(" + f + ")";
    return f.empty();
}

}  // namespace xna
