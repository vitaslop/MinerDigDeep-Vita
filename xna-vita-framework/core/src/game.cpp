// FW: game loop. Game / FixedStep / GameServiceContainer; also Backend::NowMicros default.
#include <xna/game.h>
#include <xna/system_overlay.h>
#include <algorithm>
#include <chrono>

namespace xna {

static SystemOverlay* g_overlay = nullptr;  // FW: achievements (system overlay)
void SetSystemOverlay(SystemOverlay* o) { g_overlay = o; }
SystemOverlay* GetSystemOverlay() { return g_overlay; }

uint64_t Backend::NowMicros() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int FixedStep::Tick(uint64_t elapsedMicros) {
    accumulated += (int64_t)elapsedMicros * 10;
    if (accumulated < target) return 0;
    if (accumulated > kMaxElapsedTicks) accumulated = kMaxElapsedTicks;
    int steps = 0;
    while (accumulated >= target) { accumulated -= target; steps++; }
    updateFrameLag += steps - 1;
    if (isRunningSlowly) {
        if (updateFrameLag == 0) isRunningSlowly = false;
    } else if (updateFrameLag >= 5) {
        isRunningSlowly = true;
    }
    if (steps == 1 && updateFrameLag > 0) updateFrameLag--;
    totalSteps += (uint64_t)steps;
    return steps;
}

uint64_t FixedStep::WaitMicros() const {
    int64_t t = target - accumulated;
    return t <= 0 ? 0 : (uint64_t)((t + 9) / 10);
}

void GameServiceContainer::Set(const void* k, void* p) {
    for (size_t i = 0; i < v_.size(); i++)
        if (v_[i].key == k) {
            if (p) v_[i].p = p; else v_.erase(v_.begin() + (long)i);
            return;
        }
    if (p) { Entry e = {k, p}; v_.push_back(e); }
}

void* GameServiceContainer::Find(const void* k) const {
    for (size_t i = 0; i < v_.size(); i++) if (v_[i].key == k) return v_[i].p;
    return nullptr;
}

void Game::AddComponent(GameComponent* c) {
    if (!c) return;
    Components.push_back(c);
    if (initialized_) {
        c->Initialize();
        if (DrawableGameComponent* d = c->AsDrawable()) d->LoadContent();
    }
}

void Game::RemoveComponent(GameComponent* c) {
    Components.erase(std::remove(Components.begin(), Components.end(), c), Components.end());
}

void Game::Initialize() {
    for (size_t i = 0; i < Components.size(); i++) Components[i]->Initialize();
    LoadContent();
    contentLoaded_ = true;
    for (size_t i = 0; i < Components.size(); i++)
        if (DrawableGameComponent* d = Components[i]->AsDrawable()) d->LoadContent();
}

void Game::EnsureInitialized() {
    if (initialized_) return;
    initialized_ = true;
    Initialize();
    BeginRun();
}

void Game::Update(const GameTime& t) {
    std::vector<GameComponent*> order(Components);
    std::stable_sort(order.begin(), order.end(), [](GameComponent* a, GameComponent* b) { return a->UpdateOrder < b->UpdateOrder; });
    for (size_t i = 0; i < order.size(); i++) if (order[i]->Enabled) order[i]->Update(t);
}

void Game::Draw(const GameTime& t) {
    std::vector<DrawableGameComponent*> order;
    for (size_t i = 0; i < Components.size(); i++)
        if (DrawableGameComponent* d = Components[i]->AsDrawable()) order.push_back(d);
    std::stable_sort(order.begin(), order.end(), [](DrawableGameComponent* a, DrawableGameComponent* b) { return a->DrawOrder < b->DrawOrder; });
    for (size_t i = 0; i < order.size(); i++) if (order[i]->Visible) order[i]->Draw(t);
}

void Game::EndDraw() { GetBackend()->Present(); }

int Game::Tick(uint64_t elapsedMicros) {
    EnsureInitialized();
    {   // FW: FW-FRAMEPAIR: a test capture between two frames must not turn into catch-up updates
        const uint64_t taken = GetBackend()->TakeStallMicros(), stall = taken + stallCarry_;
        stallCarry_ = 0;
        if (PerfSkipStalls && taken > 0) Perf.Pause();  // FW: K041. stalled between frames: that gap is not a frame
        if (stall > 0) elapsedMicros = elapsedMicros > stall + 16667 ? elapsedMicros - stall : 16667;
    }
    // FW: suspend-resume. A backend losing focus, or a gap longer than SuspendGapMicros, is a suspend: tell the game, drop the debt.
    {
        const bool focus = GetBackend()->HasFocus();
        const bool gap = SuspendGapMicros > 0 && elapsedMicros > SuspendGapMicros;
        if (!focus && !focusLost_) { focusLost_ = true; IsActive = false; OnDeactivated(); }
        if (focus && (focusLost_ || gap)) {
            if (gap && !focusLost_) OnDeactivated();
            focusLost_ = false; IsActive = true; OnActivated();
            step_.Reset(); elapsedMicros = (uint64_t)(((TargetElapsedTime.Ticks > 0 ? TargetElapsedTime.Ticks : 166667) + 9) / 10);
        }
    }
    if (DeterministicStep && IsFixedTimeStep) { step_.Reset(); elapsedMicros = (uint64_t)(((TargetElapsedTime.Ticks > 0 ? TargetElapsedTime.Ticks : 166667) + 9) / 10); }  // FW: FW-FIXED-STEP-SCRIPT
    int steps;
    if (IsFixedTimeStep) {
        step_.target = TargetElapsedTime.Ticks > 0 ? TargetElapsedTime.Ticks : 166667;
        steps = step_.Tick(elapsedMicros);
        time_.ElapsedGameTime = TimeSpan(step_.target);
        time_.IsRunningSlowly = step_.isRunningSlowly;
    } else {
        int64_t t = (int64_t)elapsedMicros * 10;
        if (t > FixedStep::kMaxElapsedTicks) t = FixedStep::kMaxElapsedTicks;
        time_.ElapsedGameTime = TimeSpan(t);
        time_.IsRunningSlowly = false;
        steps = 1;
    }
    if (MaxUpdatesPerTick > 0 && steps > MaxUpdatesPerTick) { steps = MaxUpdatesPerTick; step_.Reset(); }  // FW: drop the rest of the debt
    const uint64_t workStart = Perf.enabled ? GetBackend()->NowMicros() : 0;
    // FW: achievements. The overlay runs first so the game's Update already sees captured input and IsActive.
    if (g_overlay) g_overlay->Update((double)elapsedMicros * 1e-6);
    const bool blocking = g_overlay && g_overlay->Blocking();
    if (blocking != overlayBlocking_) {
        if (blocking) { activeBeforeOverlay_ = IsActive; IsActive = false; }
        else IsActive = activeBeforeOverlay_;
        overlayBlocking_ = blocking;
    }
    for (int i = 0; i < steps && !exiting_; i++) {
        time_.TotalGameTime = time_.TotalGameTime + time_.ElapsedGameTime;
        Update(time_);
        updates_++;
    }
    if (steps > 0 && !exiting_ && BeginDraw()) {
        if (DrawElapsedIsSum && IsFixedTimeStep) time_.ElapsedGameTime = TimeSpan(step_.target * steps);
        Draw(time_);
        draws_++;
        if (g_overlay) { FlushDraws(); g_overlay->Draw(); FlushDraws(); }
        if (Perf.enabled) { const uint64_t n = GetBackend()->NowMicros(); Perf.AddWorkMicros(n >= workStart ? (uint32_t)(n - workStart) : 0); }
        EndDraw();
        bool stalled = false;
        if (PerfSkipStalls && Perf.enabled) {  // FW: K041. stalled inside this frame: no sample; the next Tick still takes it off elapsed
            const uint64_t s = GetBackend()->TakeStallMicros();
            if (s > 0) { stallCarry_ += s; stalled = true; Perf.Pause(); }
        }
        if (Perf.enabled) Perf.Frame(GetBackend()->NowMicros());
        if (!stalled && PacingEnabled && Perf.enabled &&(Perf.Stats().frames % Pacing.minWindowFrames) == 0) {
            const int prev = Pacing.interval, next = Pacing.Advise(Perf.Stats());
            if (next != prev) { GetBackend()->SetPresentInterval(next); Perf.Reset(); }
        }
    }
    return steps;
}

void Game::Run() {
    Backend* b = GetBackend();
    EnsureInitialized();
    uint64_t last = b->NowMicros();
    while (!exiting_ && b->PumpEvents()) {
        uint64_t now = b->NowMicros();
        uint64_t elapsed = now >= last ? now - last : 0;
        last = now;
        int n = Tick(elapsed);
        if (n == 0 && IsFixedTimeStep) b->WaitMicros(step_.WaitMicros());
    }
    for (size_t i = 0; i < Components.size(); i++)
        if (DrawableGameComponent* d = Components[i]->AsDrawable()) d->UnloadContent();
    if (contentLoaded_) UnloadContent();
    EndRun();
    if (g_overlay) g_overlay->Exiting();
    if (Perf.enabled && PerfLogSink) {  // FW: perf exit line into the device log
        std::string lab = PerfSceneLabel();
        std::string l = std::string(PerfCleanRun ? "[run] clean=1 " : "") + Perf.Summary(lab.empty() ? "exit" : lab.c_str());
        PerfLogSink(l.c_str());
    }
    if (Perf.enabled && !PerfFile.empty()) {
        std::string lab = PerfSceneLabel();
        Perf.WriteSummary(PerfFile.c_str(), lab.empty() ? "exit" : lab.c_str());
    }
    initialized_ = false;
    contentLoaded_ = false;
}

}  // namespace xna
