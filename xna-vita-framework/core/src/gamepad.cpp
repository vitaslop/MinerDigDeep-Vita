// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/gamepad.cpp (copied; includes rewritten to <xna/...>).
#include <xna/gamepad.h>
#include <cmath>
#include <xna/input_script.h>

namespace xna {

uint32_t GamePad::MapFlags = 0;
float GamePad::DeadZone = 0.2395f;  // 7849 / 32767
InputScript* GamePad::Script = nullptr;
uint64_t GamePad::ScriptStartMicros = 0;

static bool g_captured = false;
void GamePad::SetCaptured(bool captured) { g_captured = captured; }
bool GamePad::IsCaptured() { return g_captured; }

GamePadState GamePad::GetState(PlayerIndex i) {
    GamePadState g = GetRawState(i);
    if (g_captured) {
        GamePadState idle;
        idle.s.connected = g.s.connected;
        return idle;
    }
    return g;
}

GamePadState GamePad::GetRawState(PlayerIndex i) {
    GamePadState g;
    g.s = GetBackend()->PollPad((int)i);
    if (Script && i == PlayerIndex::One) {
        uint64_t now = GetBackend()->NowMicros();
        if (ScriptStartMicros == 0) ScriptStartMicros = now ? now : 1;
        const double t = Script->Clock((double)(now - ScriptStartMicros) / 1e6);   // FW: FW-CORE-SCRIPT-CMDS (WAIT_PLAY)
        if (!Script->Waiting()) Script->Apply(t, &g.s);
        Script->Fire(t, GetBackend());   // FW: FW-CORE-SCRIPT-CMDS
    }
    g.Triggers.Left = g.s.LT;
    g.Triggers.Right = g.s.RT;
    return g;
}

void GamePad::SetVibration(PlayerIndex i, float left, float right) { GetBackend()->SetVibration((int)i, left, right); }

static float axis(int raw) {
    float v = ((float)raw - 128.0f) / 127.0f;
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    const float dz = GamePad::DeadZone;
    float a = std::fabs(v);
    if (a < dz) return 0.0f;
    a = (a - dz) / (1.0f - dz);
    return v < 0 ? -a : a;
}

PadState MapVitaPad(uint32_t b, int lx, int ly, int rx, int ry, bool resetCombo) {
    PadState p;
    p.connected = true;
    p.A = (b & VB_CROSS) != 0;
    p.B = (b & VB_CIRCLE) != 0;
    p.X = (b & VB_SQUARE) != 0;
    p.Y = (b & VB_TRIANGLE) != 0;
    p.Back = (b & VB_SELECT) != 0;
    p.Start = (b & VB_START) != 0;
    p.LB = (b & VB_LTRIGGER) != 0;
    p.RB = (b & VB_RTRIGGER) != 0;
    p.Up = (b & VB_UP) != 0;
    p.Down = (b & VB_DOWN) != 0;
    p.Left = (b & VB_LEFT) != 0;
    p.Right = (b & VB_RIGHT) != 0;
    p.LeftStick = Vector2(axis(lx), -axis(ly));
    p.RightStick = Vector2(axis(rx), -axis(ry));
    if (resetCombo && p.Back && p.LB && p.RB) {
        p.LT = 1.0f; p.RT = 1.0f;
        p.Back = p.LB = p.RB = false;
    }
    return p;
}

}  // namespace xna

namespace xna {
// FW: input. Rear-touch -> trigger option.
PadState MapVitaPadEx(uint32_t b, int lx, int ly, int rx, int ry, float rearL, float rearR, uint32_t flags) {
    PadState p = MapVitaPad(b, lx, ly, rx, ry, (flags & PADMAP_RESET_COMBO) != 0);
    if (flags & PADMAP_REAR_TOUCH_TRIGGERS) {
        float l = rearL < 0.0f ? 0.0f : (rearL > 1.0f ? 1.0f : rearL);
        float r = rearR < 0.0f ? 0.0f : (rearR > 1.0f ? 1.0f : rearR);
        if (l > p.LT) p.LT = l;
        if (r > p.RT) p.RT = r;
    }
    return p;
}
}  // namespace xna
