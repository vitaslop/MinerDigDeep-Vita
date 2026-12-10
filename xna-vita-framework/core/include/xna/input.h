// FW: input. XNA Keyboard / Mouse state types. Stubs over Backend::PollKeyboard / PollMouse (the Vita has neither: no device
// = all keys up, mouse at 0,0 released). Key values are XNA's Keys enum values.
#pragma once
#include <cstdint>
#include <vector>
#include <xna/backend.h>

namespace xna {

enum class Keys : int {
    None = 0, Back = 8, Tab = 9, Enter = 13, Pause = 19, CapsLock = 20, Escape = 27, Space = 32, PageUp = 33, PageDown = 34,
    End = 35, Home = 36, Left = 37, Up = 38, Right = 39, Down = 40, Insert = 45, Delete = 46,
    D0 = 48, D1, D2, D3, D4, D5, D6, D7, D8, D9,
    A = 65, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    NumPad0 = 96, NumPad1, NumPad2, NumPad3, NumPad4, NumPad5, NumPad6, NumPad7, NumPad8, NumPad9,
    Multiply = 106, Add = 107, Subtract = 109, Decimal = 110, Divide = 111,
    F1 = 112, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    LeftShift = 160, RightShift = 161, LeftControl = 162, RightControl = 163, LeftAlt = 164, RightAlt = 165
};

enum class ButtonState { Released = 0, Pressed = 1 };

class KeyboardState {
public:
    bool IsKeyDown(Keys k) const { int i = (int)k; return i > 0 && i < 256 && raw_.down[i] != 0; }
    bool IsKeyUp(Keys k) const { return !IsKeyDown(k); }
    std::vector<Keys> GetPressedKeys() const {
        std::vector<Keys> v;
        for (int i = 1; i < 256; i++) if (raw_.down[i]) v.push_back((Keys)i);
        return v;
    }
    bool IsConnected() const { return connected_; }
private:
    friend class Keyboard;
    KeyboardRaw raw_;
    bool connected_ = false;
};

class Keyboard {
public:
    static KeyboardState GetState();
};

struct MouseState {
    int X = 0, Y = 0, ScrollWheelValue = 0;
    ButtonState LeftButton = ButtonState::Released, MiddleButton = ButtonState::Released, RightButton = ButtonState::Released,
                XButton1 = ButtonState::Released, XButton2 = ButtonState::Released;
};

class Mouse {
public:
    static MouseState GetState();
    static void SetPosition(int x, int y);
};

}  // namespace xna
