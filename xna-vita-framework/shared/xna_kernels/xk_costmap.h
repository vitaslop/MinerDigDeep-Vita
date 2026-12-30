// FW: perf (origin: xna-vita-framework GPU-COST-MAP, user order O-214). One-run GPU cost map, for both engines.
// While it runs the game is held (no Update, same frame drawn again). It first learns the frame's passes, shaders, textures
// and draw groups, then leaves out one of them at a time and measures; an unchanged frame is measured before, between and
// after. The result is a text table: how many ms each item can win at most. No engine or SCE includes: host test costmap.
// The engine calls, on the thread that draws: BeginFrame, Pass at each render-target change, Draw per draw (does what it
// answers), EndFrame with the frame's times. Holding() may be read from any thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace xk {

struct CostDraw {
    const char* shader = "";     // readable name; the text is copied
    uint64_t texture = 0;        // the texture on slot 0, 0 = none
    int texW = 0, texH = 0;
    int64_t prims = 0;
    bool blend = false;
    bool noClip = false;         // may be sent with a program without clip(): same picture
    int minAlpha = -1;           // lowest alpha of the slot 0 texture, -1 = not known
};

class CostMap {
public:
    // What the engine does with a draw. Dot = scissor of 1x1 px: vertices and draw calls stay, pixels go.
    enum Act { kDraw = 0, kSkip = 1, kDot = 2, kNoBlend = 3, kNoClip = 4 };   // NoClip: only draws with noClip
    static constexpr int kSettle = 3, kMeasure = 12;      // frames per step: thrown away / measured (median)
    static constexpr int kLearn = 3;                      // frames looked at before the first step
    static constexpr int kBaseEvery = 8;                  // an unchanged frame again after this many steps
    static constexpr int kMaxPasses = 12, kMaxShaders = 16, kMaxTextures = 16;

    // Asks for a run; it starts with the next BeginFrame. False while one is running.
    bool Start() {
        if (Holding()) return false;
        *this = CostMap();
        hold_.store(true, std::memory_order_release);
        return true;
    }
    void Abort() { hold_.store(false, std::memory_order_release); }
    bool Holding() const { return hold_.load(std::memory_order_acquire); }   // the game loop: draw, but do not update
    bool Finished() const { return finished_; }                             // the table is ready (until the next Start)

    void BeginFrame() { live_ = Holding(); pass_ = -1; draw_ = 0; hash_ = kSeed; }

    void Pass(int w, int h, bool backBuffer) {
        if (!Holding() || !live_) return;   // live_: a frame that was already half drawn at Start is not looked at
        ++pass_;
        if (frame_ + 1 != kLearn || step_ >= 0) return;
        char t[64];
        std::snprintf(t, sizeof t, "%d: %s %dx%d", pass_ + 1, backBuffer ? "screen" : "target", w, h);
        passName_.resize((size_t)pass_ + 1);
        passName_[(size_t)pass_] = t;
    }

    Act Draw(const CostDraw& d) {
        if (!Holding() || !live_) return kDraw;
        if (pass_ < 0) Pass(0, 0, true);
        const int n = draw_++;
        hash_ = Mix(Mix(Mix(hash_, (uint64_t)pass_), d.texture), (uint64_t)d.prims);
        if (step_ < 0) {
            if (frame_ + 1 == kLearn) Learn(d, n);
            return kDraw;
        }
        const Item& s = steps_[(size_t)step_];
        return Match(s, d) ? s.act : kDraw;
    }

    // waitMs = time the CPU waited for the GPU at the frame's end (glFinish), frameMs = draw start to that point, before the
    // swap. Returns true when this frame was the last one: read Table().
    bool EndFrame(double waitMs, double frameMs) {
        if (!Holding() || !live_) return false;
        if (step_ < 0) {
            if (frame_ > 0 && hash_ != learnHash_) steady_ = false;
            learnHash_ = hash_;
            if (++frame_ < kLearn) return false;
            Plan();
            step_ = 0; frame_ = 0;
            return false;
        }
        if (hash_ != learnHash_) steady_ = false;
        if (frame_++ >= kSettle) { wait_.push_back(waitMs); total_.push_back(frameMs); }
        if (frame_ < kSettle + kMeasure) return false;
        steps_[(size_t)step_].wait = Median(wait_);
        steps_[(size_t)step_].total = Median(total_);
        wait_.clear(); total_.clear(); frame_ = 0;
        if (++step_ < (int)steps_.size()) return false;
        Write();
        finished_ = true;
        hold_.store(false, std::memory_order_release);
        return true;
    }

    const std::string& Table() const { return table_; }
    int Steps() const { return (int)steps_.size(); }
    int Step() const { return step_; }

    CostMap() = default;
    CostMap(const CostMap&) = delete;

private:
    enum Kind { kBase, kAll, kPass, kShader, kTexture, kSize, kBlended, kClipFree };
    struct Item {
        Kind kind = kBase;
        Act act = kDraw;
        uint64_t key = 0;             // pass number, shader hash, texture handle or size class
        std::string name, same;       // same = other items made of exactly these draws
        int draws = 0;
        int64_t prims = 0;
        uint64_t set = kSeed;         // hash of its draw numbers
        double wait = 0, total = 0;
    };
    static constexpr uint64_t kSeed = 1469598103934665603ull;

    CostMap& operator=(CostMap&& o) {   // only Start's reset
        steps_.clear(); found_.clear(); passName_.clear(); wait_.clear(); total_.clear(); table_.clear();
        step_ = o.step_; frame_ = o.frame_; pass_ = o.pass_; draw_ = o.draw_; hash_ = o.hash_; learnHash_ = o.learnHash_;
        live_ = o.live_; steady_ = o.steady_; finished_ = o.finished_; draws_ = o.draws_; prims_ = o.prims_; left_ = o.left_;
        noClipDraws_ = o.noClipDraws_; noClipPrims_ = o.noClipPrims_;
        return *this;
    }

    static uint64_t Mix(uint64_t h, uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); return h * 1099511628211ull; }
    static uint64_t Text(const char* s) { uint64_t h = kSeed; for (; s && *s; ++s) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h; }
    static uint64_t SizeClass(int64_t prims) { return prims <= 32 ? 0u : prims <= 256 ? 1u : prims <= 2048 ? 2u : 3u; }
    static double Median(std::vector<double> v) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        const size_t n = v.size();
        return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) * 0.5;
    }

    bool Match(const Item& s, const CostDraw& d) const {
        switch (s.kind) {
            case kBase: return false;
            case kAll: return true;
            case kPass: return (uint64_t)pass_ == s.key;
            case kShader: return Text(d.shader) == s.key;
            case kTexture: return d.texture == s.key;
            case kSize: return SizeClass(d.prims) == s.key;
            case kBlended: return d.blend;
            case kClipFree: return d.noClip;
        }
        return false;
    }

    void Count(Kind k, uint64_t key, const CostDraw& d, int n, const char* name) {
        Item* it = nullptr;
        for (Item& f : found_) if (f.kind == k && f.key == key) { it = &f; break; }
        if (!it) { found_.emplace_back(); it = &found_.back(); it->kind = k; it->key = key; it->act = kSkip; it->name = name; }
        it->draws++; it->prims += d.prims; it->set = Mix(it->set, (uint64_t)n);
    }

    void Learn(const CostDraw& d, int n) {
        static const char* const size[] = {"draws of up to 32 triangles", "draws of 33 to 256", "draws of 257 to 2048", "draws above 2048"};
        char t[96];
        draws_++; prims_ += d.prims;
        Count(kPass, (uint64_t)pass_, d, n, (size_t)pass_ < passName_.size() ? passName_[(size_t)pass_].c_str() : "?");
        Count(kShader, Text(d.shader), d, n, d.shader && *d.shader ? d.shader : "(no name)");
        if (d.noClip) { noClipDraws_++; noClipPrims_ += d.prims; }   // not in found_: a whole-frame step, never a twin
        if (d.texture) {
            const int len = std::snprintf(t, sizeof t, "#%llu %dx%d", (unsigned long long)d.texture, d.texW, d.texH);
            if (d.minAlpha >= 0) std::snprintf(t + len, sizeof t - (size_t)len, ", alpha from %d", d.minAlpha);
            Count(kTexture, d.texture, d, n, t);
        }
        Count(kSize, SizeClass(d.prims), d, n, size[SizeClass(d.prims)]);
        if (d.blend) Count(kBlended, 0, d, n, "blended draws");
    }

    // The steps: the whole frame, then the largest of each kind. An item made of the same draws as an earlier one is not
    // measured twice, only named there.
    void Plan() {
        std::vector<Item> want;
        Item all;
        all.kind = kAll; all.draws = draws_; all.prims = prims_;
        for (int i = 0; i < draws_; ++i) all.set = Mix(all.set, (uint64_t)i);   // so an item holding every draw is its twin
        all.act = kSkip; all.name = "no draws at all"; want.push_back(all);
        all.act = kDot; all.name = "all draws, 1 pixel each"; want.push_back(all);
        for (const Item& f : found_) if (f.kind == kBlended) { all = f; all.act = kNoBlend; all.name = "blending off, still drawn"; want.push_back(all); }
        if (noClipDraws_ > 0) {
            Item c;
            c.kind = kClipFree; c.act = kNoClip; c.draws = noClipDraws_; c.prims = noClipPrims_;
            c.name = "clip() off where no texel is cut, still drawn"; want.push_back(c);
        }
        std::stable_sort(found_.begin(), found_.end(), [](const Item& a, const Item& b) { return a.kind != b.kind ? a.kind < b.kind : a.draws > b.draws; });
        int n[kClipFree + 1] = {};
        left_ = 0;
        for (const Item& f : found_) {
            const int most = f.kind == kPass ? kMaxPasses : f.kind == kShader ? kMaxShaders : f.kind == kTexture ? kMaxTextures : 99;
            Item* twin = nullptr;
            for (Item& w : want) if (w.act == kSkip && w.set == f.set && w.draws == f.draws) { twin = &w; break; }
            if (twin) { twin->same += (twin->same.empty() ? "" : ", ") + std::string(KindName(f.kind)) + " " + f.name; continue; }
            if (n[f.kind]++ >= most) { left_++; continue; }
            want.push_back(f);
        }
        steps_.clear();
        for (size_t i = 0; i < want.size(); ++i) {
            if (i % kBaseEvery == 0) AddBase();
            steps_.push_back(want[i]);
        }
        AddBase();
    }
    void AddBase() { steps_.emplace_back(); steps_.back().name = "unchanged frame"; steps_.back().draws = draws_; steps_.back().prims = prims_; }

    static const char* KindName(Kind k) {
        static const char* const n[] = {"base", "frame", "pass", "shader", "texture", "size", "blend", "clip"};
        return n[k];
    }

    // Each item is compared with the unchanged frames before and after it, by position between them, so slow drift cancels.
    void Write() {
        double lo = 1e9, hi = 0;
        std::vector<std::pair<double, std::string>> rows;
        char t[400];
        size_t before = 0;
        for (size_t i = 0; i < steps_.size(); ++i) {
            const Item& s = steps_[i];
            if (s.kind == kBase) { before = i; lo = std::min(lo, s.total); hi = std::max(hi, s.total); continue; }
            size_t after = i;
            while (steps_[after].kind != kBase) ++after;
            const double at = (double)(i - before) / (double)(after - before);
            const double bt = steps_[before].total + (steps_[after].total - steps_[before].total) * at;
            const double bw = steps_[before].wait + (steps_[after].wait - steps_[before].wait) * at;
            std::snprintf(t, sizeof t, "\t%d\t%lld\t%.2f\t%.2f\t%.2f\t%.2f\t", s.draws, (long long)s.prims, bt - s.total, bw - s.wait, s.total, s.wait);
            // names are of any length (a twin list): joined as strings, so a row is never cut
            rows.emplace_back(bt - s.total, std::string(KindName(s.kind)) + "\t" + s.name + t + s.same + "\n");
        }
        std::stable_sort(rows.begin(), rows.end(), [](const std::pair<double, std::string>& a, const std::pair<double, std::string>& b) { return a.first > b.first; });
        const Item& b0 = steps_.front(); const Item& b1 = steps_.back();
        std::snprintf(t, sizeof t, "# GPU cost map: %d draws, %lld triangles, %d steps of %d frames, median\n", draws_, (long long)prims_, (int)steps_.size(), kMeasure);
        table_ = t;
        std::snprintf(t, sizeof t, "# unchanged frame: first %.2f ms (GPU wait %.2f), last %.2f ms (GPU wait %.2f), spread %.2f ms: a smaller win than that is noise\n",
                      b0.total, b0.wait, b1.total, b1.wait, hi - lo);
        table_ += t;
        table_ += steady_ ? "# held frame: the same draws in every frame\n" : "# WARNING: the held frame did not repeat exactly (the game changes its draws without Update): read small wins with care\n";
        if (left_ > 0) { std::snprintf(t, sizeof t, "# %d smaller passes, shaders or textures not measured\n", left_); table_ += t; }
        table_ += "# wins do not add up: one draw is in a pass, a shader, a texture and a size group\n";
        table_ += "kind\titem\tdraws\ttriangles\twin_ms\twin_gpu_wait_ms\tframe_ms\tgpu_wait_ms\tsame_draws_as\n";
        for (const auto& r : rows) table_ += r.second;
    }

    std::atomic<bool> hold_{false};
    std::vector<Item> steps_, found_;
    std::vector<std::string> passName_;
    std::vector<double> wait_, total_;
    std::string table_;
    int step_ = -1, frame_ = 0, pass_ = -1, draw_ = 0, draws_ = 0, left_ = 0, noClipDraws_ = 0;
    int64_t prims_ = 0, noClipPrims_ = 0;
    uint64_t hash_ = kSeed, learnHash_ = 0;
    bool steady_ = true, finished_ = false, live_ = false;
};

}  // namespace xk
