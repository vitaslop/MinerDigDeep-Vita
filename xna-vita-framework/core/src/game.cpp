// FW: game loop. Game / FixedStep / GameServiceContainer; also Backend::NowMicros default.
#include <xna/game.h>
#include <xna/system_overlay.h>
#include <xna/devmenu.h>
#include <xna/costmap.h>   // FW: perf
#include <xna/loadtimer.h> // FW: perf
#include <xna/storage.h>  // FW: N2
#include <xna/texture.h>  // FW: tex-upload-budget
#include "../../shared/xna_kernels/xk_fixedstep.h"   // FW: MERGE_XNA step 7: the step arithmetic, shared with the transpiler's engine
#include <algorithm>
#include <chrono>

namespace xna {

static SystemOverlay* g_overlay = nullptr;  // FW: achievements (system overlay)
void SetSystemOverlay(SystemOverlay* o) { g_overlay = o; }
SystemOverlay* GetSystemOverlay() { return g_overlay; }

uint64_t Backend::NowMicros() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static_assert(FixedStep::kMaxElapsedTicks == xk::kStepMaxElapsed, "one clamp for both engines");
int FixedStep::Tick(uint64_t elapsedMicros) {
    int32_t lag = updateFrameLag;
    const int steps = xk::step_tick((int64_t)elapsedMicros * 10, target, accumulated, lag, isRunningSlowly);
    updateFrameLag = lag; totalSteps += (uint64_t)steps;
    return steps;
}

uint64_t FixedStep::WaitMicros() const {
    return (uint64_t)((xk::step_wait(accumulated, target) + 9) / 10);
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
    load::Launch();   // FW: perf. before Initialize, so LoadContent is part of the launch load
    Initialize();
    BeginRun();
}

void Game::Update(const GameTime& t) {
    std::vector<GameComponent*> order;
    order.swap(updScratch_);  // FW: N7. take the warm buffer (a nested call finds it empty and allocates)
    order.assign(Components.begin(), Components.end());
    const auto byOrder = [](GameComponent* a, GameComponent* b) { return a->UpdateOrder < b->UpdateOrder; };
    if (!std::is_sorted(order.begin(), order.end(), byOrder)) std::stable_sort(order.begin(), order.end(), byOrder);
    for (size_t i = 0; i < order.size(); i++) if (order[i]->Enabled) order[i]->Update(t);
    order.swap(updScratch_);
}

void Game::Draw(const GameTime& t) {
    std::vector<DrawableGameComponent*> order;
    order.swap(drawScratch_);  // FW: N7
    order.clear();
    for (size_t i = 0; i < Components.size(); i++)
        if (DrawableGameComponent* d = Components[i]->AsDrawable()) order.push_back(d);
    const auto byOrder = [](DrawableGameComponent* a, DrawableGameComponent* b) { return a->DrawOrder < b->DrawOrder; };
    if (!std::is_sorted(order.begin(), order.end(), byOrder)) std::stable_sort(order.begin(), order.end(), byOrder);
    for (size_t i = 0; i < order.size(); i++) if (order[i]->Visible) order[i]->Draw(t);
    order.swap(drawScratch_);
}

int Game::TimeScalePct = 100;  // FW: devtune
void Game::EndDraw() { GetBackend()->Present(); }

int Game::Tick(uint64_t elapsedMicros) {
    EnsureInitialized();
    {   // FW: FW-FRAMEPAIR: a test capture between two frames must not turn into catch-up updates
        const uint64_t taken = GetBackend()->TakeStallMicros(), stall = taken + stallCarry_;
        stallCarry_ = 0;
        if (PerfSkipStalls && taken > 0) Perf.Pause();  // FW: K041. stalled between frames: that gap is not a frame
        if (stall > 0) elapsedMicros = elapsedMicros > stall + 16667 ? elapsedMicros - stall : 16667;
        if (stall > 0) load::Skip(stall);   // FW: perf. a capture stall is not load time
    }
    // FW: suspend-resume. A backend losing focus, or a gap longer than SuspendGapMicros, is a suspend: tell the game, drop the debt.
    {
        const bool seen = GetBackend()->HasFocus();
        bool gap = SuspendGapMicros > 0 && elapsedMicros > SuspendGapMicros, slept = false;
        if (DetectSuspend) {  // FW: suspend. the app's clock stood still while the wall clock ran on (a slow frame moves both, so it never counts)
            const uint64_t n = GetBackend()->NowMicros(), w = GetBackend()->WallMicros();
            if (wallLast_ != 0 && w > wallLast_ && n >= nowLast_ && w - wallLast_ > (n - nowLast_) + 500000) gap = slept = true;
            nowLast_ = n; wallLast_ = w ? w : 1;
        }
        // FW: suspend. running again after a suspend is the resume, whatever the focus flag says: "not focused" is not believed until it has been true once
        if (seen) focusStale_ = false;
        else if (slept) focusStale_ = true;
        const bool focus = seen || (DetectSuspend && focusStale_);
        // FW: perf. suspended time is not load time. A bare elapsed gap is not skipped: it may be a long load.
        if (!focus || focusLost_ || slept) load::Skip(UINT64_MAX);
        if (!focus && !focusLost_) { StorageDevice::FlushPending(); focusLost_ = true; IsActive = false; OnDeactivated(); }
        if (focus && (focusLost_ || gap)) {
            if (gap && !focusLost_) OnDeactivated();
            focusLost_ = false; IsActive = true; OnActivated();
            step_.Reset(); elapsedMicros = (uint64_t)(((TargetElapsedTime.Ticks > 0 ? TargetElapsedTime.Ticks : 166667) + 9) / 10);
        }
    }
    // FW: perf (GPU cost map). Held: the same frame is drawn again with no Update and no Perf sample.
    if (CostMapRunning()) {
        costMapHeld_ = true;
        step_.Reset();
        Perf.Pause();
        load::Skip(UINT64_MAX);   // FW: perf. held frames are not a load
        if (Texture2D::UploadBudgetMs() > 0) Texture2D::PumpUploads();
        if (!exiting_ && BeginDraw()) {
            time_.ElapsedGameTime = TimeSpan(0);
            Draw(time_);
            draws_++;
            if (g_overlay) { FlushDraws(); g_overlay->Draw(); FlushDraws(); }
            if (DevMenuEnabled() && DevMenuIsOpen()) { FlushDraws(); DevMenuDraw(); }
            EndDraw();
        }
        StorageDevice::HeldDeletesTick();
        return 0;
    }
    if (costMapHeld_) {   // the first tick afterwards is one ordinary step: the held time is not caught up
        costMapHeld_ = false;
        load::Skip(UINT64_MAX);
        step_.Reset(); elapsedMicros = (uint64_t)(((TargetElapsedTime.Ticks > 0 ? TargetElapsedTime.Ticks : 166667) + 9) / 10);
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
    if (Texture2D::UploadBudgetMs() > 0) Texture2D::PumpUploads();  // FW: tex-upload-budget
    if (DevMenuEnabled()) DevMenuUpdate();  // FW: devmenu. Before the game's Update so a captured pad reads idle from the chord frame on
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
        GetBackend()->InputTick();  // FW: FW-PAD-LATCH
        Update(time_);
        updates_++;
    }
    if (steps > 0 && !exiting_ && BeginDraw()) {
        if (DrawElapsedIsSum && IsFixedTimeStep) time_.ElapsedGameTime = TimeSpan(step_.target * steps);
        Draw(time_);
        draws_++;
        if (g_overlay) { FlushDraws(); g_overlay->Draw(); FlushDraws(); }
        if (DevMenuEnabled() && DevMenuIsOpen()) { FlushDraws(); DevMenuDraw(); }  // FW: devmenu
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
        load::Frame();   // FW: perf
    }
    StorageDevice::HeldDeletesTick();  // FW: O198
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
        if (TimeScalePct != 100) elapsed = elapsed * (uint64_t)TimeScalePct / 100;  // FW: devtune
        int n = Tick(elapsed);
        if (n == 0 && IsFixedTimeStep && !CostMapRunning()) b->WaitMicros(step_.WaitMicros());
    }
    AbortCostMap();   // FW: perf. a game that exits mid-map leaves nothing held
    for (size_t i = 0; i < Components.size(); i++)
        if (DrawableGameComponent* d = Components[i]->AsDrawable()) d->UnloadContent();
    if (contentLoaded_) UnloadContent();
    EndRun();
    if (g_overlay) g_overlay->Exiting();
    StorageDevice::FlushPending();  // FW: O198. a normal exit makes the game's last deletes final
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
