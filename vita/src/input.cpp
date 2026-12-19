#include "input.h"
#include <stdio.h>
#include <string>
#include "safe_file.h"
// SCE_CTRL_* values are fixed by the Vita ABI; duplicated so this file builds on the host too.
enum { C_SELECT = 0x1, C_START = 0x8, C_UP = 0x10, C_RIGHT = 0x20, C_DOWN = 0x40, C_LEFT = 0x80,
       C_L = 0x100, C_R = 0x200, C_TRI = 0x1000, C_CIRCLE = 0x2000, C_CROSS = 0x4000, C_SQUARE = 0x8000 };

// L2l: action table. Defaults reproduce the original gamepad map (d-pad, Cross jump, Square dig and interact, Circle use,
// L swap, R toggle, Start pause, Select return to surface, Triangle inventory, right stick right/left next/previous item).
static const uint32_t kActBit[ACT_COUNT] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_CONFIRM, BTN_ACTION, BTN_CANCEL,
                                            BTN_L, BTN_R, BTN_START, BTN_SELECT, BTN_ALT,
                                            BTN_INTERACT, BTN_ITEM_NEXT, BTN_ITEM_PREV};
static const uint32_t kDefPad[ACT_COUNT] = {C_UP, C_DOWN, C_LEFT, C_RIGHT, C_CROSS, C_SQUARE, C_CIRCLE, C_L, C_R, C_START,
                                            C_SELECT, C_TRI, C_SQUARE, PAD_RS_RIGHT, PAD_RS_LEFT};
static const uint32_t kBindable[] = {C_UP, C_DOWN, C_LEFT, C_RIGHT, C_CROSS, C_CIRCLE, C_SQUARE, C_TRI, C_L, C_R, C_START,
                                     C_SELECT, PAD_RS_UP, PAD_RS_DOWN, PAD_RS_LEFT, PAD_RS_RIGHT, PAD_LS_UP, PAD_LS_DOWN,
                                     PAD_LS_LEFT, PAD_LS_RIGHT};
uint32_t bindings_action_bit(int a) { return a >= 0 && a < ACT_COUNT ? kActBit[a] : 0; }
void bindings_default(Bindings& b) { for (int i = 0; i < ACT_COUNT; i++) b.pad[i] = kDefPad[i]; }
Bindings& input_bindings() {
    static Bindings b; static bool init = false;
    if (!init) { bindings_default(b); init = true; }
    return b;
}
bool bindings_valid_button(uint32_t m) {
    for (size_t i = 0; i < sizeof kBindable / sizeof kBindable[0]; i++) if (m == kBindable[i]) return true;
    return false;
}
const char* bindings_button_name(uint32_t m) {
    switch (m) {
    case C_UP: return "D-pad Up"; case C_DOWN: return "D-pad Down"; case C_LEFT: return "D-pad Left";
    case C_RIGHT: return "D-pad Right"; case C_CROSS: return "Cross"; case C_CIRCLE: return "Circle";
    case C_SQUARE: return "Square"; case C_TRI: return "Triangle"; case C_L: return "L"; case C_R: return "R";
    case C_START: return "Start"; case C_SELECT: return "Select";
    case PAD_RS_UP: return "Right stick Up"; case PAD_RS_DOWN: return "Right stick Down";
    case PAD_RS_LEFT: return "Right stick Left"; case PAD_RS_RIGHT: return "Right stick Right";
    case PAD_LS_UP: return "Left stick Up"; case PAD_LS_DOWN: return "Left stick Down";
    case PAD_LS_LEFT: return "Left stick Left"; case PAD_LS_RIGHT: return "Left stick Right";
    default: return "?";
    }
}
bool bindings_save(const Bindings& b, const char* path) {
    std::string text;
    char line[32];
    for (int i = 0; i < ACT_COUNT; i++) {
        snprintf(line, sizeof line, "act%d=%x\n", i, (unsigned)b.pad[i]);
        text += line;
    }
    return safefile::replace(path, text);  // FW: the live file is never truncated in place
}
bool bindings_load(Bindings& b, const char* path) {
    bindings_default(b);
    std::string text;
    if (safefile::read(path, text) != safefile::OK) return false;
    bool haveInteract = false;
    for (size_t pos = 0, end = 0; pos < text.size(); pos = end) {
        end = text.find('\n', pos);
        end = end == std::string::npos ? text.size() : end + 1;
        const std::string line = text.substr(pos, end - pos);
        int i = -1; unsigned v = 0;
        if (sscanf(line.c_str(), "act%d=%x", &i, &v) == 2 && i >= 0 && i < ACT_COUNT && bindings_valid_button(v)) {
            b.pad[i] = v;
            if (i == ACT_INTERACT) haveInteract = true;
        }
    }
    if (!haveInteract) b.pad[ACT_INTERACT] = b.pad[ACT_DIG];   // H6: older files drove interact with the dig binding
    return true;
}

static float axis(int v) {
    float f = (v - 128) / 128.0f;
    const float dz = 0.15f;
    if (f > -dz && f < dz) return 0.0f;
    f = f > 0 ? (f - dz) / (1 - dz) : (f + dz) / (1 - dz);
    return f > 1 ? 1 : (f < -1 ? -1 : f);
}

// FW: stick pushed past half travel = a held "button" per direction (y down positive on the Vita)
static uint32_t stick_bits(float x, float y, uint32_t up, uint32_t down, uint32_t left, uint32_t right) {
    return (y < -0.5f ? up : 0) | (y > 0.5f ? down : 0) | (x < -0.5f ? left : 0) | (x > 0.5f ? right : 0);
}

void input_map(InputState& s, uint32_t b, int lx, int ly, int rx, int ry, bool touch, int tx, int ty) {
    b &= 0xffffu;   // hardware buttons only; the upper bits are the stick directions added below
    b |= stick_bits(axis(rx), axis(ry), PAD_RS_UP, PAD_RS_DOWN, PAD_RS_LEFT, PAD_RS_RIGHT);
    b |= stick_bits(axis(lx), axis(ly), PAD_LS_UP, PAD_LS_DOWN, PAD_LS_LEFT, PAD_LS_RIGHT);
    uint32_t d = 0;
    if (b & C_UP) d |= BTN_UP;
    if (b & C_DOWN) d |= BTN_DOWN;
    if (b & C_LEFT) d |= BTN_LEFT;
    if (b & C_RIGHT) d |= BTN_RIGHT;
    if (b & C_CROSS) d |= BTN_CONFIRM;
    if (b & C_CIRCLE) d |= BTN_CANCEL;
    if (b & C_SQUARE) d |= BTN_ACTION;
    if (b & C_TRI) d |= BTN_ALT;
    if (b & C_L) d |= BTN_L;
    if (b & C_R) d |= BTN_R;
    if (b & C_START) d |= BTN_START;
    if (b & C_SELECT) d |= BTN_SELECT;
    // L2l: gameplay buttons through the rebinding table (identical to d while the defaults are active)
    uint32_t g = 0;
    const Bindings& bd = input_bindings();
    for (int a = 0; a < ACT_COUNT; a++) if (b & bd.pad[a]) g |= kActBit[a];
    s.gpressed = g & ~s.gdown;
    s.gdown = g;
    s.rawPressed = b & ~s.raw;
    s.raw = b;
    s.pressed = d & ~s.down;
    s.down = d;
    s.lx = axis(lx); s.ly = axis(ly); s.rx = axis(rx); s.ry = axis(ry);
    s.touch = touch;
    s.tx = tx * 960.0f / 1920.0f;
    s.ty = ty * 544.0f / 1088.0f;
}

static char g_bindPath[256] = "";
void bindings_set_path(const char* p) { snprintf(g_bindPath, sizeof g_bindPath, "%s", p ? p : ""); }
bool bindings_persist() { return g_bindPath[0] && bindings_save(input_bindings(), g_bindPath); }
