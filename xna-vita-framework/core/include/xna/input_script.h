// FW: input. Scripted pad input for unattended tests: no per-game input code. Set `GamePad::Script` to an InputScript and
// player One's state is overlaid with the script (the real pad still passes through where the script says nothing).
// Text format, one entry per line ('#' starts a comment):  <seconds> <control>[+<control>...] [<duration seconds, default 0.2>]
//   controls: A B X Y START BACK LB RB LS RS UP DOWN LEFT RIGHT (pressed), LX=v LY=v RX=v RY=v (stick -1..1, y up), LT=v RT=v (0..1)
//   example:  12.5 A 0.3      3 LY=-1+RX=0.5 4
#pragma once
#include <string>
#include <vector>
#include <xna/backend.h>

namespace xna {

class InputScript {
public:
    bool Load(const std::string& text, std::string* err);   // false on a bad line (err names it); keeps the old script then
    void Apply(double seconds, PadState* p) const;           // overlay every entry active at `seconds` (end is exclusive)
    size_t Size() const { return entries_.size(); }
    double EndSeconds() const;                               // when the last entry ends (0 if empty)
private:
    struct Entry { double t0 = 0, t1 = 0; int kind = 0; float v = 0; };
    std::vector<Entry> entries_;
};

}  // namespace xna
