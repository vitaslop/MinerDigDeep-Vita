// FW: perf (origin: xna-vita-framework LOAD-TIMER, user order O-217). Where the seconds of a load go, for both engines.
// A load = the launch, or a frame over 100 ms in which files were opened, up to the first steady second. For each one the
// caller gets two text lines: seconds per step (they add up to the wall time) and the slowest assets.
// No engine or SCE includes, no clock of its own (times are microseconds the engine passes in): host test loadtimer.
//
// The engine calls, on the game thread only: Launch once, Enter/Leave around a step, AssetBegin/AssetEnd around one asset,
// Frame once per frame. From any thread: Helper (time of a step done on another thread), Files, Textures, Shader.
// Nested steps count once: the innermost one gets the time. What no step claims is "game code".
#pragma once
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace xk {

class LoadTimer {
public:
    enum Step { kGame = 0, kBoot, kRead, kUnpack, kConvert, kTexture, kShader, kSound, kGC, kSteps };
    static constexpr int64_t kSlowFrame = 100000;    // a frame longer than this that opened files starts a load
    static constexpr int64_t kSteadyFrame = 34000;   // 30 frames in a row under this, no file opened: loaded
    static constexpr int kSteadyFrames = 30;
    static constexpr int kSlowGameFrames = 60;       // a game that never gets under 34 ms: this many up to 100 ms, no file opened
    static constexpr int kStreamingFrames = 600;     // a game that opens files all the time: this many under 34 ms
    static constexpr int64_t kShortest = 250000;     // shorter ones are hitches, not loads: no lines

    // the app started bootUs ago and its engine is ready now
    void Launch(int64_t now, int64_t bootUs) {
        if (started_) return;
        acc_ = Acc{}; Drain(); acc_.us[kBoot] = bootUs > 0 ? bootUs : 0;
        last_ = frameStart_ = now; begin_ = now - acc_.us[kBoot]; started_ = loading_ = launch_ = true; ResetRuns(now);
    }
    void Enter(Step s, int64_t now) { Flush(now); if (depth_ < kDepth) stack_[depth_] = s; depth_++; }
    void Leave(int64_t now) { Flush(now); if (depth_ > 0) depth_--; }

    void AssetBegin(const char* name, int64_t now) {
        if (assets_ < kAssets) { Asset& a = asset_[assets_]; a.start = now; a.inner = 0; Copy(a.name, name); }
        assets_++;
    }
    void AssetEnd(int64_t now) {
        if (assets_ <= 0 || --assets_ >= kAssets) return;
        Asset& a = asset_[assets_]; const int64_t all = now - a.start;
        if (assets_ > 0) asset_[assets_ - 1].inner += all;   // an asset's own time, without the ones it loads
        if (started_) acc_.Slow(a.name, all - a.inner);
    }

    void Helper(int64_t us) { if (us > 0) helper_.fetch_add((uint32_t)us, std::memory_order_relaxed); }
    void Files(uint32_t n, uint64_t bytes) { files_.fetch_add(n, std::memory_order_relaxed); kib_.fetch_add((uint32_t)((bytes + 512) / 1024), std::memory_order_relaxed); }
    void Textures(uint32_t n) { textures_.fetch_add(n, std::memory_order_relaxed); }
    void Shader(bool cached) { shaders_.fetch_add(1, std::memory_order_relaxed); if (!cached) compiled_.fetch_add(1, std::memory_order_relaxed); }

    // the end of a frame; true = a load has ended (its last slow frame was some frames ago) and both lines are filled
    bool Frame(int64_t now, char* line, size_t n, char* slowest, size_t m) {
        if (!started_) return false;
        Flush(now);
        const int64_t from = frameStart_, dt = now - from; frameStart_ = now;
        const uint32_t opened = Drain();
        if (!loading_) {
            if (dt <= kSlowFrame || !opened) { if (acc_.dirty) acc_ = Acc{}; else acc_.us[kGame] = 0; return false; }
            loading_ = true; begin_ = from; ResetRuns(now); return false;   // acc_ holds just this frame
        }
        Count(steady_, dt < kSteadyFrame && !opened, now);
        Count(slow_, dt <= kSlowFrame && !opened, now);
        Count(streaming_, dt < kSteadyFrame, now);
        const Run* end = steady_.n >= kSteadyFrames ? &steady_ : slow_.n >= kSlowGameFrames ? &slow_ : streaming_.n >= kStreamingFrames ? &streaming_ : nullptr;
        if (!end) return false;
        const bool say = launch_ || end->at - begin_ >= kShortest;
        if (say) Write(*end, line, n, slowest, m);
        loading_ = launch_ = false; acc_ = Acc{};
        return say;
    }
    bool Loading() const { return loading_; }

private:
    static constexpr int kDepth = 16, kAssets = 16, kNames = 5, kName = 64;
    static void Copy(char* to, const char* s) {      // the end of a long path says more than its start
        if (!s) s = "?";
        size_t n = strlen(s); if (n >= (size_t)kName) { s += n - (kName - 1); n = kName - 1; }
        memmove(to, s, n); to[n] = 0;
    }
    struct Acc {
        int64_t us[kSteps] = {}; int64_t helper = 0; uint64_t kib = 0; uint32_t files = 0, textures = 0, shaders = 0, compiled = 0; bool dirty = false;
        int64_t slowUs[kNames] = {}; char slow[kNames][kName] = {};
        void Slow(const char* name, int64_t t) {
            if (t <= 0) return;
            dirty = true;
            for (int i = 0; i < kNames; i++) if (slowUs[i] && !strcmp(slow[i], name)) {   // the same asset again: one entry
                t += slowUs[i]; for (; i + 1 < kNames; i++) Move(i, i + 1);
                slowUs[kNames - 1] = 0;
            }
            int at = kNames;
            for (; at > 0 && slowUs[at - 1] < t; at--) if (at < kNames) Move(at, at - 1);
            if (at < kNames) { slowUs[at] = t; Copy(slow[at], name); }
        }
        void Move(int to, int from) { slowUs[to] = slowUs[from]; memcpy(slow[to], slow[from], kName); }
    };
    struct Asset { int64_t start = 0, inner = 0; char name[kName] = {}; };
    struct Run { int n = 0; int64_t at = 0; Acc acc; };   // frames in a row, and everything up to the first of them

    void Flush(int64_t now) {
        if (!started_) return;                       // before Launch: all of it is the boot part
        const int64_t d = now - last_; last_ = now; if (d <= 0) return;
        const Step s = depth_ <= 0 ? kGame : stack_[(depth_ < kDepth ? depth_ : kDepth) - 1];
        acc_.us[s] += d; if (s != kGame) acc_.dirty = true;
    }
    uint32_t Drain() {
        auto take = [](std::atomic<uint32_t>& a) { return a.load(std::memory_order_relaxed) ? a.exchange(0, std::memory_order_relaxed) : 0u; };
        const uint32_t f = take(files_), k = take(kib_), h = take(helper_), t = take(textures_), s = take(shaders_), c = take(compiled_);
        acc_.files += f; acc_.kib += k; acc_.helper += h; acc_.textures += t; acc_.shaders += s; acc_.compiled += c;
        if (f || k || h || t || s || c) acc_.dirty = true;
        return f;
    }
    void Restart(Run& r, int64_t now) { r.n = 0; r.at = now; r.acc = acc_; }
    void ResetRuns(int64_t now) { Restart(steady_, now); Restart(slow_, now); Restart(streaming_, now); }
    void Count(Run& r, bool ok, int64_t now) { if (ok) r.n++; else Restart(r, now); }

    static void Add(char* out, size_t n, size_t& at, const char* fmt, ...) __attribute__((format(printf, 4, 5))) {
        if (at >= n) return;
        va_list v; va_start(v, fmt); const int w = vsnprintf(out + at, n - at, fmt, v); va_end(v);
        at += w > 0 ? (size_t)w : 0;
    }
    void Write(const Run& r, char* line, size_t n, char* slowest, size_t m) const {
        const Acc& a = r.acc; size_t at = 0; auto sec = [&](Step s) { return (double)a.us[s] / 1e6; };
        if (n) line[0] = 0;
        if (m) slowest[0] = 0;
        Add(line, n, at, "load: %s%.1f s =", launch_ ? "launch " : "", (double)(r.at - begin_) / 1e6);
        if (launch_) Add(line, n, at, " boot %.1f |", sec(kBoot));
        Add(line, n, at, " read %.1f (%u files, %.0f MB)", sec(kRead), a.files, (double)a.kib / 1024.0);
        Add(line, n, at, " | unpack %.1f | convert %.1f | textures %.1f (%u)", sec(kUnpack), sec(kConvert), sec(kTexture), a.textures);
        Add(line, n, at, " | shaders %.1f (%u, %u not cached)", sec(kShader), a.shaders, a.compiled);
        Add(line, n, at, " | sound %.1f | GC %.1f | game code %.1f", sec(kSound), sec(kGC), sec(kGame));
        if (a.helper >= 50000) Add(line, n, at, " (+ %.1f on helpers)", (double)a.helper / 1e6);
        at = 0;
        for (int i = 0; i < kNames && a.slowUs[i] >= 5000; i++)
            Add(slowest, m, at, "%s %s %.2f s", i ? "," : "load: slowest:", a.slow[i], (double)a.slowUs[i] / 1e6);
    }

    bool started_ = false, loading_ = false, launch_ = false;
    int depth_ = 0, assets_ = 0;
    Step stack_[kDepth] = {};
    Asset asset_[kAssets];
    int64_t last_ = 0, frameStart_ = 0, begin_ = 0;
    Acc acc_;
    Run steady_, slow_, streaming_;
    std::atomic<uint32_t> helper_{0}, files_{0}, kib_{0}, textures_{0}, shaders_{0}, compiled_{0};
};

}  // namespace xk
