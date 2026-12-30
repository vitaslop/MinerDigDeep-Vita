// FW: perf (origin: xna-vita-framework LOAD-TIMER, user order O-217). See xna/loadtimer.h.
#include <xna/loadtimer.h>
#include <xna/backend.h>
#include <new>

namespace xna {
namespace load {
namespace {

xk::LoadTimer g_timer;
thread_local bool t_game = false;
thread_local int t_offDepth = 0;
// Game thread only. The timer's clock is the backend's minus everything Skip removed, so it never runs backwards.
uint64_t g_last = 0, g_skew = 0;

int64_t Now() {
    g_last = GetBackend()->NowMicros();
    return (int64_t)(g_last - g_skew);
}

}  // namespace

void Launch() {
    t_game = true;
    const int64_t now = Now();
    g_timer.Launch(now, (int64_t)GetBackend()->ProcessMicros());
}

void Frame() {
    if (!t_game) return;
    char line[512], slowest[512];
    if (!g_timer.Frame(Now(), line, sizeof line, slowest, sizeof slowest)) return;
    GetBackend()->LogLine(line);
    if (slowest[0]) GetBackend()->LogLine(slowest);
}

void Skip(uint64_t maxMicros) {
    if (!t_game) return;
    const uint64_t raw = GetBackend()->NowMicros();
    if (raw > g_last) g_skew += raw - g_last < maxMicros ? raw - g_last : maxMicros;
    g_last = raw;
}

void Files(uint32_t n, uint64_t bytes) { g_timer.Files(n, bytes); }
void Textures(uint32_t n) { g_timer.Textures(n); }
void Shader(bool cached) { g_timer.Shader(cached); }

void ResetForTest() {
    g_timer.~LoadTimer();
    new (&g_timer) xk::LoadTimer();
    t_game = false;
    g_last = g_skew = 0;
}

bool Scope::begin() {
    if (t_game) return true;
    outer_ = t_offDepth++ == 0;
    if (outer_) start_ = GetBackend()->NowMicros();
    return false;
}

void Scope::end(bool game) {
    if (game) return;
    t_offDepth--;
    if (outer_) g_timer.Helper((int64_t)(GetBackend()->NowMicros() - start_));
}

}  // namespace load

LoadStep::LoadStep(xk::LoadTimer::Step s) : game_(begin()) {
    if (game_) load::g_timer.Enter(s, load::Now());
}

LoadStep::~LoadStep() {
    if (game_) load::g_timer.Leave(load::Now());
    end(game_);
}

LoadAsset::LoadAsset(const char* name) : game_(begin()) {
    if (game_) load::g_timer.AssetBegin(name, load::Now());
}

LoadAsset::~LoadAsset() {
    if (game_) load::g_timer.AssetEnd(load::Now());
    end(game_);
}

}  // namespace xna
