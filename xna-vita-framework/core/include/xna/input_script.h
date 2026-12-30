// FW: input. Scripted pad input for unattended tests: no per-game input code. Set `GamePad::Script` to an InputScript and
// player One's state is overlaid with the script (the real pad still passes through where the script says nothing).
// Text format, one entry per line ('#' starts a comment):  <seconds> <control>[+<control>...] [<duration seconds, default 0.2>]
//   controls: A B X Y START BACK LB RB LS RS UP DOWN LEFT RIGHT (pressed), LX=v LY=v RX=v RY=v (stick -1..1, y up), LT=v RT=v (0..1)
//   example:  12.5 A 0.3      3 LY=-1+RX=0.5 4
// FW: FW-CORE-SCRIPT-CMDS. Other verbs (same syntax as the transpiler's vita_script): `<seconds> SHOT [name]` (screenshot, Backend::ScriptShot),
//   `<seconds> LOG free text` (Backend::ScriptLog), `SET=key:value` (integer; alone or as a '+' item, Backend::ScriptSet). Each fires once when
//   the script clock passes its time; nothing is captured unless a script says SHOT.
//   `<seconds> QUIT` ends the game as if the app was closed (Backend::ScriptQuit). `<seconds> WAIT_PLAY [timeout seconds, default 60]` stops the
//   script clock there (pad released) until `PlayProbe` returns true or the time is up, so later times count from play, not from the load.
//   No PlayProbe = goes on at once. Load's format only; needs Clock() (GamePad::Script does it).
// FW: FW-CORE-SCRIPT-CMDS (frame format): LoadFrames reads the Miner Dig Deep autoplay format: `<frames> [a b x y lb rb back start up down left right]
//   [lx= ly= rx= ry= lt= rt=] [touch=X,Y]` holds that pad for <frames> frames (default 16 ms each; script time runs on), `repeat <n>` ... `end`,
//   `shot <name>`, `log <text>`; any other first word (give, use, newgame, kit, quit, scene...) is game logic: it goes to `CommandHook` when
//   Fire reaches it (no hook = ignored). `touch=X,Y` also goes to the hook as verb "touch", arg "X,Y". Load's seconds format is unchanged.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include <xna/backend.h>

namespace xna {

class InputScript {
public:
    bool Load(const std::string& text, std::string* err);   // false on a bad line (err names it); keeps the old script then
    void Apply(double seconds, PadState* p) const;           // overlay every entry active at `seconds` (end is exclusive)
    size_t Size() const { return entries_.size(); }
    void Fire(double seconds, Backend* b);                   // FW: run every SHOT/SET/LOG due at `seconds` once (Load restarts them)
    bool LoadFrames(const std::string& text, std::string* err, double secondsPerFrame = 0.016);   // FW: the frame format above
    std::function<void(const std::string& verb, const std::string& arg)> CommandHook;               // FW: game-logic verbs of LoadFrames
    size_t ActionCount() const { return acts_.size(); }
    std::function<bool()> PlayProbe;                         // FW: WAIT_PLAY: true once the game is in play
    double Clock(double seconds);                            // FW: seconds since the start -> script time (WAIT_PLAY time taken out)
    bool Waiting() const { return waiting_; }                // FW: held by a WAIT_PLAY at the last Clock(): do not Apply
    double EndSeconds() const;                               // when the last entry ends (0 if empty)
private:
    struct Entry { double t0 = 0, t1 = 0; int kind = 0; float v = 0; };
    std::vector<Entry> entries_;
    struct Act { double t = 0; int kind = 0; std::string arg, verb; int val = 0; };   // kind 1 shot, 2 set, 3 log, 4 game command, 5 quit, 6 wait
    std::vector<Act> acts_;   // sorted by t, file order kept for equal t
    size_t next_ = 0;
    size_t nextWait_ = 0;        // acts_ before this one hold no open WAIT_PLAY
    double held_ = 0, waitFrom_ = -1;
    bool waiting_ = false;
    void Restart() { next_ = nextWait_ = 0; held_ = 0; waitFrom_ = -1; waiting_ = false; }
};

}  // namespace xna
