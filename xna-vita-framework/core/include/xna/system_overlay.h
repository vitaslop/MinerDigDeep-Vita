// FW: game loop. One optional system layer drawn over the game, as the 360 Guide and its notifications were.
// Game::Tick updates it before the game's Updates and draws it after the game's Draw; none set (default) = nothing changes.
#pragma once

namespace xna {

class SystemOverlay {
public:
    virtual ~SystemOverlay() {}
    virtual void Update(double seconds) = 0;  // real time since the previous Tick
    virtual void Draw() = 0;                  // on the back buffer, only in frames the game draws
    virtual bool Blocking() const = 0;        // true: Game::IsActive reads false
    virtual void Exiting() {}                  // Game::Run is ending: finish pending writes
};

void SetSystemOverlay(SystemOverlay* o);  // not owned; nullptr = none
SystemOverlay* GetSystemOverlay();

}  // namespace xna
