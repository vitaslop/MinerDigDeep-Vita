// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/gamepad.h (copied; includes rewritten to <xna/...>).
// GamePad / GamePadState as the 360 game reads them, plus the pure Vita -> XNA mapping (host-testable).
#pragma once
#include <cstdint>
#include <xna/backend.h>

namespace xna {

enum class PlayerIndex { One = 0, Two, Three, Four };

// FW: input. XNA GamePadState.Triggers (Left / Right 0..1), mirrored from PadState.LT / RT.
struct GamePadTriggers { float Left = 0, Right = 0; };

struct GamePadState {
    GamePadTriggers Triggers;
    PadState s;
    bool IsConnected() const { return s.connected; }
    bool A() const { return s.A; }
    bool B() const { return s.B; }
    bool X() const { return s.X; }
    bool Y() const { return s.Y; }
    bool Back() const { return s.Back; }
    bool Start() const { return s.Start; }
    bool LeftShoulder() const { return s.LB; }
    bool RightShoulder() const { return s.RB; }
    bool DPadUp() const { return s.Up; }
    bool DPadDown() const { return s.Down; }
    bool DPadLeft() const { return s.Left; }
    bool DPadRight() const { return s.Right; }
    Vector2 LeftThumbstick() const { return s.LeftStick; }
    Vector2 RightThumbstick() const { return s.RightStick; }
    float LeftTrigger() const { return s.LT; }
    float RightTrigger() const { return s.RT; }
};

// FW: input. Option flags for the Vita -> XNA mapping.
enum PadMapFlags : uint32_t {
    PADMAP_RESET_COMBO = 1,          // SELECT+L+R = both triggers (MDD default, on by default in MapVitaPad)
    PADMAP_REAR_TOUCH_TRIGGERS = 2   // rear touch pad: left half = LT, right half = RT (analog 0..1)
};

class GamePad {
public:
    static GamePadState GetState(PlayerIndex i = PlayerIndex::One);
    // FW: achievements. While captured (a system overlay owns the pad) GetState reads idle; GetRawState still sees it.
    static GamePadState GetRawState(PlayerIndex i = PlayerIndex::One);
    static void SetCaptured(bool captured);
    static bool IsCaptured();
    // left = low-frequency (large) motor, right = high-frequency (small), 0..1 (Vita: PS TV DualShock only).
    static void SetVibration(PlayerIndex i, float left, float right);
    // Flags the platform backend applies when it maps its pad (PADMAP_*); default off (the original mapping).
    static uint32_t MapFlags;
    static float DeadZone;  // FW: devtune. Stick dead zone (0..1 of full travel); default 0.2395 = the original
    // FW: input. When set, player One reads the real pad overlaid with this script, clocked from the first GetState call (default null = off).
    static class InputScript* Script;
    static uint64_t ScriptStartMicros;
};

// SCE_CTRL_* values (vita-headers ctrl.h), duplicated so the mapping builds on the host.
enum VitaButton : uint32_t {
    VB_SELECT = 0x1, VB_START = 0x8, VB_UP = 0x10, VB_RIGHT = 0x20, VB_DOWN = 0x40, VB_LEFT = 0x80, VB_LTRIGGER = 0x100,
    VB_RTRIGGER = 0x200, VB_TRIANGLE = 0x1000, VB_CIRCLE = 0x2000, VB_CROSS = 0x4000, VB_SQUARE = 0x8000
};

// Cross=A, Circle=B, Square=X, Triangle=Y, L/R = LB/RB, SELECT = Back, START = Start, sticks 0..255 (128 centre) with the XNA
// independent-axes dead zone (0.2395), y up. SELECT+L+R held together = both triggers (the game's "stuck: reset player" menu);
// while it is held, Back/LB/RB are suppressed so nothing else fires.
// FW: FW-PASS-N17. This native route always maps the handheld L / R to LB / RB. The TMF engine route chooses per game with cfg key
// ctrlMap (engine/vita vita_input_map.cpp): 1 default = L / R are LT / RT, 3 = shoulders (LB / RB), 0 = Total Miner map, 2 = BME layout.
PadState MapVitaPad(uint32_t buttons, int lx, int ly, int rx, int ry, bool resetCombo = true);
// Same plus the rear touch pad: rearL / rearR = 0..1 pressure of the left / right half. With PADMAP_REAR_TOUCH_TRIGGERS in flags
// they raise LT / RT (max with the existing value). Without the rear flag this equals MapVitaPad (reset combo only when PADMAP_RESET_COMBO is in flags).
PadState MapVitaPadEx(uint32_t buttons, int lx, int ly, int rx, int ry, float rearL, float rearR, uint32_t flags);

// FW: N1. A failed sceCtrlPeekBufferPositive leaves zeros, which the map reads as all four axes at -1: use centred sticks, no buttons.
inline void PadReadFailed(uint32_t* buttons, uint8_t* lx, uint8_t* ly, uint8_t* rx, uint8_t* ry) {
    *buttons = 0; *lx = *ly = *rx = *ry = 128;
}

}  // namespace xna
