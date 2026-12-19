// Scripted pad for the Steam/PC game path (card L1b): same line grammar subset as x360/autoplay.h.
//   <frames> [left right up down a b x y l r start select touch=X,Y]   hold for <frames> (16 ms);  log <text>;  shot <name>;  quit
//   touch=X,Y = a finger on the front panel at screen pixel X,Y (960x544); a tap needs a later step without it.
//   repeat <n> ... end (nestable);  `#` starts a comment.  a=Cross(jump) b=Circle(use) x=Square(dig) y=Triangle
// Plain C++ (no Vita headers): host-testable.
#pragma once
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace steam_ap {

enum { B_LEFT = 1, B_RIGHT = 2, B_UP = 4, B_DOWN = 8, B_A = 16, B_B = 32, B_X = 64, B_Y = 128,
       B_L = 256, B_R = 512, B_START = 1024, B_SELECT = 2048 };  // L2b: shoulders, Start, Select

struct Frame {
    unsigned buttons = 0;
    bool scripted = false;  // false: script ended (use the real pad)
    bool quit = false;
    bool touch = false;     // L2t scripted front touch
    int tx = 0, ty = 0;
    std::vector<std::string> logs, shots;
    int giveRes = 0;        // `giveres N`: add N of every resource kind (long inventory list for scroll shots)
};

class Script {
public:
    bool parse(const std::string& text, std::string* err) {
        steps_.clear(); idx_ = 0; inStep_ = 0; ended_ = false; frames_ = 0;
        std::vector<Step> out; std::vector<size_t> stack;  // indexes of open `repeat`
        std::istringstream ss(text); std::string line; int ln = 0;
        while (std::getline(ss, line)) {
            ln++;
            size_t h = line.find('#'); if (h != std::string::npos) line.resize(h);
            std::istringstream ls(line); std::string w; if (!(ls >> w)) continue;
            Step s;
            if (w == "log" || w == "shot") {
                s.cmd = w; std::getline(ls, s.arg); size_t a = s.arg.find_first_not_of(" \t\r");
                s.arg = a == std::string::npos ? "" : s.arg.substr(a);
                while (!s.arg.empty() && (s.arg.back() == '\r' || s.arg.back() == ' ')) s.arg.pop_back();
                if (w == "shot") for (auto& c : s.arg) if (!isalnum((unsigned char)c) && c != '_' && c != '-') c = '_';
            } else if (w == "giveres") {
                s.cmd = w; s.frames = 1; if (!(ls >> s.frames) || s.frames < 1) s.frames = 1;
            } else if (w == "quit") { s.cmd = w;
            } else if (w == "repeat") {
                int n = 0; if (!(ls >> n) || n < 1) return fail(err, ln, "repeat needs n >= 1");
                s.cmd = w; s.frames = n; stack.push_back(out.size());
            } else if (w == "end") {
                if (stack.empty()) return fail(err, ln, "end without repeat");
                s.cmd = w; s.frames = (int)stack.back(); stack.pop_back();  // frames = index of the repeat
            } else if (isdigit((unsigned char)w[0])) {
                s.frames = atoi(w.c_str()); std::string b;
                while (ls >> b) {
                    if (b.compare(0, 6, "touch=") == 0) {
                        size_t c = b.find(',');
                        if (c == std::string::npos) return fail(err, ln, "touch needs X,Y");
                        s.touch = true; s.tx = atoi(b.c_str() + 6); s.ty = atoi(b.c_str() + c + 1); continue;
                    }
                    unsigned m = b == "left" ? B_LEFT : b == "right" ? B_RIGHT : b == "up" ? B_UP : b == "down" ? B_DOWN
                               : b == "a" ? B_A : b == "b" ? B_B : b == "x" ? B_X : b == "y" ? B_Y
                               : b == "l" ? B_L : b == "r" ? B_R : b == "start" ? B_START : b == "select" ? B_SELECT : 0;
                    if (!m) return fail(err, ln, "unknown button " + b);
                    s.buttons |= m;
                }
            } else return fail(err, ln, "unknown command " + w);
            out.push_back(s);
        }
        if (!stack.empty()) return fail(err, ln, "repeat without end");
        steps_ = out; counts_.assign(steps_.size(), 0);
        return true;
    }
    // Once per frame: runs commands due now, returns this frame's pad.
    Frame begin() {
        Frame f; if (ended_) return f;
        for (;;) {
            if (idx_ >= steps_.size()) { ended_ = true; return f; }
            Step& s = steps_[idx_];
            if (s.cmd == "log") { f.logs.push_back(s.arg); idx_++; }
            else if (s.cmd == "shot") { f.shots.push_back(s.arg); idx_++; }
            else if (s.cmd == "giveres") { f.giveRes = s.frames; idx_++; }
            else if (s.cmd == "quit") { f.quit = true; f.scripted = true; ended_ = true; return f; }
            else if (s.cmd == "repeat") { counts_[idx_] = s.frames; idx_++; }
            else if (s.cmd == "end") {
                size_t r = (size_t)s.frames;
                if (--counts_[r] > 0) idx_ = r + 1; else idx_++;
            } else {  // hold
                if (s.frames <= 0) { idx_++; continue; }
                f.buttons = s.buttons; f.touch = s.touch; f.tx = s.tx; f.ty = s.ty; f.scripted = true; frames_++;
                if (++inStep_ >= s.frames) {
                    inStep_ = 0; idx_++;
                    // FW: log/shot lines right after a hold belong to its last frame: the shot shows the held state,
                    // not what the next step's press does (menu shots showed the menu already closed).
                    for (; idx_ < steps_.size() && (steps_[idx_].cmd == "log" || steps_[idx_].cmd == "shot"); idx_++)
                        (steps_[idx_].cmd == "log" ? f.logs : f.shots).push_back(steps_[idx_].arg);
                }
                return f;
            }
        }
    }
    bool ended() const { return ended_; }
    int frames() const { return frames_; }

private:
    struct Step { int frames = 0; unsigned buttons = 0; std::string cmd, arg; bool touch = false; int tx = 0, ty = 0; };
    static bool fail(std::string* e, int ln, const std::string& m) {
        if (e) *e = "line " + std::to_string(ln) + ": " + m;
        return false;
    }
    std::vector<Step> steps_; std::vector<int> counts_;
    size_t idx_ = 0; int inStep_ = 0, frames_ = 0; bool ended_ = false;
};

}  // namespace steam_ap
