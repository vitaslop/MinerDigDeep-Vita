// In-app autoplay for the 360 slice (card K20): a timed pad script (the golden360 pad-script format plus commands) is
// fed to the XNA GamePad instead of the real pad, so a device run needs no human. Plain C++: host-tested in x360_minor.
// Script lines (`#` starts a comment):
//   <frames> [a b x y lb rb back start up down left right] [lx= ly= rx= ry= lt= rt=]   hold that pad for <frames> (16 ms)
//   give <Items> / use <Items>   as the golden harness (add the item / make it the current item)
//   newgame                      new game straight into GameLoop (as switch_360_quick);  kit: the switch_360_kit items
//   invpick <Items>              in the open inventory (Y): Right presses to that item's slot, then A (the real menu)
//   autotut on|off               default on: while a tutorial page shows, the script pauses and Start is tapped
//   shot <name>                  capture this frame to shot_<name>.bmp;  log <text>: a vita.log line;  quit: end the app
//   repeat <n> ... end           the lines between, n times (nestable)
//   scene <name> [noshot]        (DP1, plan mode) ends the current scene and starts a new one (see dense_plan.h)
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <xna/backend.h>

namespace x360 {

class Minor;
class Player;
class World;

int itemByName(const std::string& name);  // Items value, -1 if unknown
void giveTestKit(Player& p);                // switch_360_kit / `kit`: ladders, drill, elevator, grab hook, teleporter...
int countOpenTiles(const World& w);         // non-solid tiles below the surface row (grows as the player digs)

struct AutoplayScene { std::string name; bool noshot = false; };

struct AutoplayFrame {
    xna::PadState pad;
    bool scripted = false;  // false: the script has ended (the caller uses the real pad)
    bool quit = false;
    std::vector<AutoplayScene> scenes;  // `scene` commands run before this frame (in order)
    bool sceneLast = false;             // this frame is the last pad frame of its scene (the next command is scene/quit/end)
    std::vector<std::string> shots;  // capture after this frame's Draw (sanitised names)
    std::vector<std::string> logs;
};

class Autoplay {
public:
    bool parse(const std::string& text, std::string* err);
    bool load(const std::string& path, std::string* err);
    // Call once per frame before Minor::Update: runs the commands due now and returns this frame's pad.
    AutoplayFrame begin(Minor& game);
    bool ended() const { return ended_; }
    int scriptFrames() const { return scriptFrame_; }  // script time played (tutorial taps excluded)
    int totalFrames() const;                           // pad frames in the script
    int tutorialTaps() const { return tutTaps_; }
    int sceneCount() const;                            // `scene` commands in the script (repeat expanded)

private:
    struct Step { int frames = 0; xna::PadState pad; std::string cmd, arg; };
    bool runCommand(const Step& s, Minor& game, AutoplayFrame& f);
    std::vector<Step> steps_;
    std::vector<xna::PadState> inject_;
    size_t idx_ = 0, injectPos_ = 0;
    int inStep_ = 0, scriptFrame_ = 0, tutTaps_ = 0;
    bool autotut_ = true, tutRelease_ = false, ended_ = false;
};

// Per-window (default 10 s) frame statistics for the `x360 autoplay t=..` lines.
class AutoplayStats {
public:
    explicit AutoplayStats(double windowSec = 10.0) : windowUs_((unsigned long long)(windowSec * 1e6)) {}
    void start(unsigned long long nowUs);
    // One finished frame (nowUs = wall clock after it). True when the window closed: then call line().
    bool addFrame(unsigned long long nowUs, double workMs, double drawMs, unsigned batches, unsigned quads);
    std::string line(const std::string& tail);  // builds the line and starts the next window
    unsigned windowBatchesMax() const { return batchesMax_; }

private:
    unsigned long long windowUs_, t0_ = 0, winStart_ = 0, secStart_ = 0, last_ = 0, end_ = 0;
    unsigned frames_ = 0, secFrames_ = 0, slow_ = 0, batchesMax_ = 0, quadsMax_ = 0;
    double fpsMin_ = -1.0, workSum_ = 0, workMax_ = 0, drawSum_ = 0, drawMax_ = 0, batchesSum_ = 0, quadsSum_ = 0;
};

}  // namespace x360
