// FW: game loop. XNA Game / GameTime / GameComponent / DrawableGameComponent / GameServiceContainer.
// Fixed-step Update as XNA 4 Game.Tick (1/60 s = 166667 ticks, catch-up capped at 500 ms, as MDD frame_step.h), driven only
// through Backend (NowMicros / WaitMicros / PumpEvents / Present) so it runs headless on NullBackend.
#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <xna/backend.h>
#include <xna/perf.h>
#include <xna/pacing.h>

namespace xna {

struct TimeSpan {
    int64_t Ticks = 0;  // 100 ns
    TimeSpan() {}
    explicit TimeSpan(int64_t t) : Ticks(t) {}
    static TimeSpan FromMilliseconds(double ms) { return TimeSpan((int64_t)(ms * 10000.0)); }
    static TimeSpan FromSeconds(double s) { return TimeSpan((int64_t)(s * 10000000.0)); }
    double TotalMilliseconds() const { return (double)Ticks / 10000.0; }
    double TotalSeconds() const { return (double)Ticks / 10000000.0; }
    int Milliseconds() const { return (int)((Ticks / 10000) % 1000); }  // C# TimeSpan.Milliseconds (component, truncating)
    TimeSpan operator+(const TimeSpan& o) const { return TimeSpan(Ticks + o.Ticks); }
    TimeSpan operator-(const TimeSpan& o) const { return TimeSpan(Ticks - o.Ticks); }
    bool operator==(const TimeSpan& o) const { return Ticks == o.Ticks; }
    bool operator<(const TimeSpan& o) const { return Ticks < o.Ticks; }
};

struct GameTime {
    TimeSpan TotalGameTime, ElapsedGameTime;
    bool IsRunningSlowly = false;
};

// Pure fixed-step accumulator (same arithmetic as MDD frame_step.h).
struct FixedStep {
    int64_t target = 166667;  // TargetElapsedTime ticks
    static const int64_t kMaxElapsedTicks = 5000000;
    int64_t accumulated = 0;
    int updateFrameLag = 0;
    bool isRunningSlowly = false;
    uint64_t totalSteps = 0;
    // Returns the number of Updates to run now (0 = early: wait WaitMicros()).
    int Tick(uint64_t elapsedMicros);
    uint64_t WaitMicros() const;
    void Reset() { accumulated = 0; updateFrameLag = 0; isRunningSlowly = false; }  // FW: drop the time debt after a suspend
};

class Game;

class GameComponent {
public:
    explicit GameComponent(Game* g) : game_(g) {}
    virtual ~GameComponent() {}
    virtual void Initialize() {}
    virtual void Update(const GameTime&) {}
    virtual class DrawableGameComponent* AsDrawable() { return nullptr; }  // no RTTI: drawables override
    bool Enabled = true;
    int UpdateOrder = 0;
    Game* GetGame() const { return game_; }
protected:
    Game* game_;
};

class DrawableGameComponent : public GameComponent {
public:
    explicit DrawableGameComponent(Game* g) : GameComponent(g) {}
    virtual void LoadContent() {}
    virtual void UnloadContent() {}
    virtual void Draw(const GameTime&) {}
    DrawableGameComponent* AsDrawable() override { return this; }
    bool Visible = true;
    int DrawOrder = 0;
};

// Key = address of a per-type tag (no RTTI needed).
template <class T> struct ServiceKey { static const void* Id() { static const char tag = 0; return &tag; } };

class GameServiceContainer {
public:
    template <class T> void AddService(T* p) { Set(ServiceKey<T>::Id(), p); }
    template <class T> T* GetService() const { return static_cast<T*>(Find(ServiceKey<T>::Id())); }
    template <class T> void RemoveService() { Set(ServiceKey<T>::Id(), nullptr); }
private:
    struct Entry { const void* key; void* p; };
    void Set(const void* k, void* p);
    void* Find(const void* k) const;
    std::vector<Entry> v_;
};

class Game {
public:
    Game() {}
    virtual ~Game() {}
    // Run: Initialize (components, LoadContent), loop until Exit() or the backend stops pumping, UnloadContent.
    void Run();
    // One iteration of the loop with real time `elapsedMicros` since the previous Tick (what Run does per frame, minus waiting
    // and presenting). Returns the number of Updates run. For tests / hosts that own the loop. Calls Initialize first if needed.
    int Tick(uint64_t elapsedMicros);
    void Exit() { exiting_ = true; }
    bool IsExiting() const { return exiting_; }

    bool IsFixedTimeStep = true;
    TimeSpan TargetElapsedTime = TimeSpan(166667);
    bool IsActive = true;
    // FW: suspend-resume (card SUSPEND-STEP). Backend focus or an elapsed gap above SuspendGapMicros (0 = off, old behaviour) is a
    // suspend: Deactivated/Activated hooks run, IsActive follows focus, and the gap is dropped (one target step, no catch-up burst).
    uint64_t SuspendGapMicros = 0;
    // FW: suspend. true: the hooks also run when the app was suspended for more than 0.5 s (PS button, sleep), seen as the wall clock running
    // on while the app's clock stood still; slow frames and loads never count. false = old behaviour (only the two tests above).
    // A backend still saying "not focused" after such a resume is ignored until it reports focus once, so Activated always follows.
    bool DetectSuspend = true;
    bool DeterministicStep = false;  // FW: FW-FIXED-STEP-SCRIPT. true: every Tick runs exactly one Update/Draw of TargetElapsedTime whatever the real time (scripted, repeatable runs)
    static int TimeScalePct;    // FW: devtune. Game::Run scales the real elapsed time by this percent (100 = old); playtest anim speed
    int MaxUpdatesPerTick = 0;  // FW: 0 = unlimited (old); >0 caps the Updates run per Tick (the rest of the debt is dropped)
    virtual void OnActivated() {}
    virtual void OnDeactivated() {}
    GameServiceContainer Services;
    std::vector<GameComponent*> Components;  // not owned; Initialize() runs for each at startup (or on Add if running)
    void AddComponent(GameComponent* c);
    void RemoveComponent(GameComponent* c);
    const GameTime& CurrentGameTime() const { return time_; }
    uint64_t UpdateCount() const { return updates_; }
    uint64_t DrawCount() const { return draws_; }
    // FW: perf. Frame-time recorder, fed once per presented frame by Tick. Off by default (Perf.enabled = true or EnablePerf).
    // Run() writes a summary line to PerfFile on exit when set; call Perf.WriteSummary per scene.
    PerfRecorder Perf;
    std::string PerfFile;  // e.g. "ux0:data/<game>/perf.txt"
    // FW: perf. Scene name written with the exit summary (override in the game; no RTTI needed). Empty = "exit".
    virtual std::string PerfSceneLabel() const { return std::string(); }
    // FW: timing. XNA 4 passes Draw the SUM of the steps run since the last draw (a slow frame = 2 steps -> Draw sees 2x);
    // false (default) keeps the old behaviour (Draw sees one TargetElapsedTime). Fixed-step games with draw-side timers want true.
    bool DrawElapsedIsSum = false;
    // FW: perf. Optional sink (default null = old behaviour): Run() calls it at exit with "[run] clean=1 <Summary>" (clean=1 only when
    // PerfCleanRun is true, i.e. the game ran with no debug logging) so a device log carries p99/worst. Needs EnablePerf. Vita: set to xna::vita::Log.
    void (*PerfLogSink)(const char* line) = nullptr;
    bool PerfCleanRun = false;
    void EnablePerf(const char* file) { Perf.enabled = true; PerfFile = file ? file : ""; }
    // FW: K041. true: a frame interval holding a Backend::TakeStallMicros stall is not recorded by Perf (default false = old).
    bool PerfSkipStalls = false;
    // FW: pacing. Opt-in: EnablePacing() turns Perf on and lets Pacing (PacingGovernor) step the present interval 1 <-> 2 from the measured 1% low (default off = unchanged).
    PacingGovernor Pacing;
    bool PacingEnabled = false;
    void EnablePacing(int maxInterval = 2) { Perf.enabled = true; PacingEnabled = true; Pacing.maxInterval = maxInterval; }

protected:
    virtual void Initialize();  // base initialises components, then LoadContent
    virtual void LoadContent() {}
    virtual void UnloadContent() {}
    virtual void BeginRun() {}
    virtual void EndRun() {}
    virtual void Update(const GameTime& t);  // base updates enabled components by UpdateOrder
    virtual bool BeginDraw() { return true; }
    virtual void Draw(const GameTime& t);    // base draws visible drawable components by DrawOrder
    virtual void EndDraw();                  // base: Backend::Present

private:
    void EnsureInitialized();
private:
    FixedStep step_;
    GameTime time_;
    bool initialized_ = false, exiting_ = false, contentLoaded_ = false;
    uint64_t updates_ = 0, draws_ = 0;
    uint64_t stallCarry_ = 0;  // FW: K041. stall taken after a frame, still to come off the next elapsed time
    bool focusLost_ = false;  // FW: suspend-resume
    bool costMapHeld_ = false;  // FW: perf. the last Tick was held by the GPU cost map
    bool focusStale_ = false;  // FW: suspend. HasFocus() was false at a resume and has not been true since: ignored
    uint64_t wallLast_ = 0, nowLast_ = 0;   // FW: suspend. WallMicros and NowMicros at the previous Tick (wallLast_ 0 = none yet)
    std::vector<GameComponent*> updScratch_;  // FW: N7. reused per-frame copies (no heap traffic once warm)
    std::vector<DrawableGameComponent*> drawScratch_;
    bool overlayBlocking_ = false, activeBeforeOverlay_ = true;  // FW: achievements (system overlay)
};

}  // namespace xna
