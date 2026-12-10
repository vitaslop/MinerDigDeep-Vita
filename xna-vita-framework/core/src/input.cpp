// FW: input. Keyboard / Mouse over the Backend hooks.
#include <xna/input.h>

namespace xna {

KeyboardState Keyboard::GetState() {
    KeyboardState s;
    s.connected_ = GetBackend()->PollKeyboard(&s.raw_);
    if (!s.connected_) s.raw_ = KeyboardRaw();
    return s;
}

MouseState Mouse::GetState() {
    MouseRaw r;
    MouseState s;
    if (!GetBackend()->PollMouse(&r)) return s;
    s.X = r.x; s.Y = r.y; s.ScrollWheelValue = r.wheel;
    s.LeftButton = r.left ? ButtonState::Pressed : ButtonState::Released;
    s.MiddleButton = r.middle ? ButtonState::Pressed : ButtonState::Released;
    s.RightButton = r.right ? ButtonState::Pressed : ButtonState::Released;
    s.XButton1 = r.x1 ? ButtonState::Pressed : ButtonState::Released;
    s.XButton2 = r.x2 ? ButtonState::Pressed : ButtonState::Released;
    return s;
}

void Mouse::SetPosition(int x, int y) { GetBackend()->SetMousePosition(x, y); }

}  // namespace xna
