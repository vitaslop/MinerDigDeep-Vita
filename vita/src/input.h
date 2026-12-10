// Logical input state: the game reads this, never raw Vita buttons.
#pragma once
#include <stdint.h>
enum {
    BTN_UP = 1 << 0, BTN_DOWN = 1 << 1, BTN_LEFT = 1 << 2, BTN_RIGHT = 1 << 3,
    BTN_CONFIRM = 1 << 4, BTN_CANCEL = 1 << 5, BTN_ACTION = 1 << 6, BTN_ALT = 1 << 7,
    BTN_L = 1 << 8, BTN_R = 1 << 9, BTN_START = 1 << 10, BTN_SELECT = 1 << 11,
    // H6: gameplay only (gdown/gpressed): actions of the original with their own binding
    BTN_INTERACT = 1 << 12, BTN_ITEM_NEXT = 1 << 13, BTN_ITEM_PREV = 1 << 14,
};
// FW: stick directions as extra bits of the raw button mask (above the 16 hardware buttons), so they can be bound
static const uint32_t PAD_RS_UP = 0x01000000u, PAD_RS_DOWN = 0x02000000u, PAD_RS_LEFT = 0x04000000u,
                      PAD_RS_RIGHT = 0x08000000u, PAD_LS_UP = 0x10000000u, PAD_LS_DOWN = 0x20000000u,
                      PAD_LS_LEFT = 0x40000000u, PAD_LS_RIGHT = 0x80000000u;
struct InputState {
    uint32_t down;      // buttons held this frame
    uint32_t pressed;   // buttons newly held this frame
    uint32_t gdown, gpressed;  // L2l: gameplay buttons after rebinding (BTN_* bits); menus keep down/pressed
    uint32_t raw, rawPressed;  // L2l: raw Vita SCE_CTRL_* + PAD_* stick bits held / newly held (press-to-bind)
    float lx, ly, rx, ry;  // sticks in -1..1, deadzone applied
    bool touch;         // finger down
    float tx, ty;       // touch position in 960x544 pixels
};
// Pure mapping from raw Vita values (SCE_CTRL_* mask, 0..255 sticks, touch 1920x1088 units); host-testable.
void input_map(InputState& s, uint32_t vitaButtons, int lx, int ly, int rx, int ry, bool touch, int touchX, int touchY);

// L2l (PC game only): rebinding. 15 gameplay actions, each one Vita button or stick direction. Defaults are the
// original gamepad map. Duplicates are allowed like the C# (both actions fire). Saved in the PC options file only.
enum { ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_JUMP, ACT_DIG, ACT_USE, ACT_SWAP_DIG, ACT_TOGGLE_ITEM, ACT_PAUSE,
       ACT_RETURN, ACT_INVENTORY,
       ACT_INTERACT, ACT_ITEM_NEXT, ACT_ITEM_PREV, ACT_COUNT };   // H6: appended so saved act<N> lines keep their meaning
struct Bindings { uint32_t pad[ACT_COUNT]; };
uint32_t bindings_action_bit(int act);              // the logical BTN_* bit the action drives
void bindings_default(Bindings& b);
Bindings& input_bindings();                         // the live table used by input_map
const char* bindings_button_name(uint32_t mask);    // "Cross", "L", ...; "?" if unknown
bool bindings_valid_button(uint32_t mask);          // exactly one of the 12 bindable buttons or 8 stick directions
bool bindings_save(const Bindings& b, const char* path);    // lines "act<N>=<hex>"
bool bindings_load(Bindings& b, const char* path);          // missing file / bad value keeps the default
void bindings_set_path(const char* path);           // where bindings_persist() writes (the PC options file)
bool bindings_persist();                            // save the live table to that path
