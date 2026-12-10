// FW: all-scenes speed plan (card DP1, spec vita/tests/dense_plan/SPEC.md): plan.txt detection, the `scene` command's
// argument, per-scene frame statistics and the log.txt line formats. Pure C++ (no Vita headers): host-tested in
// vita/tests/dense_plan. main360.cpp wires it in; autoplay.cpp parses `scene <name> [noshot]` with parseScene.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace x360 {
namespace dense_plan {

// True when the first line of the file starts with `plan` (a UTF-8 BOM is ignored). Anything else = normal boot.
inline bool isPlanText(const std::string& text) {
    size_t i = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    return text.compare(i, 4, "plan") == 0;
}

// The script after the first line. The first line is kept as an empty one so autoplay error line numbers match the file.
inline std::string planBody(const std::string& text) {
    size_t nl = text.find('\n');
    return nl == std::string::npos ? std::string("\n") : "\n" + text.substr(nl + 1);
}

// `scene <name> [noshot]`: name keeps alnum, `_` and `-` (others dropped, as `shot`), at most 32 characters.
inline bool parseScene(const std::string& arg, std::string* name, bool* noshot, std::string* err) {
    std::istringstream is(arg);
    std::string a, b, c;
    is >> a >> b >> c;
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (a.empty()) return fail("scene needs a name");
    if (!c.empty() || (!b.empty() && b != "noshot")) return fail("scene <name> [noshot]");
    std::string n;
    for (char ch : a)
        if (std::isalnum((unsigned char)ch) || ch == '_' || ch == '-') n += ch;
    if (n.empty()) return fail("scene needs a name");
    if (name) *name = n.substr(0, 32);
    if (noshot) *noshot = !b.empty();
    return true;
}

// Per-scene frame statistics. Time excluded by the caller (a screenshot capture) is not part of a frame's interval.
class SceneStats {
public:
    void begin(uint64_t nowUs) { *this = SceneStats(); last_ = nowUs; }
    // One finished frame: nowUs = wall clock after it, excludeUs = capture time inside it.
    void addFrame(uint64_t nowUs, double workMs, double drawMs, uint64_t excludeUs = 0) {
        uint64_t dt = nowUs > last_ ? nowUs - last_ : 0;
        dt = dt > excludeUs ? dt - excludeUs : 0;
        last_ = nowUs;
        frames_++;
        spanUs_ += dt;
        if (dt > 20000) slow_++;  // longer than 20 ms = a missed vblank
        workSum_ += workMs;
        if (workMs > workMax_) workMax_ = workMs;
        if (drawMs > drawMax_) drawMax_ = drawMs;
        secUs_ += dt;
        secFrames_++;
        if (secUs_ >= 1000000) {
            const double fps = secFrames_ * 1e6 / (double)secUs_;
            if (fpsMin_ < 0 || fps < fpsMin_) fpsMin_ = fps;
            secUs_ = 0;
            secFrames_ = 0;
        }
    }
    unsigned frames() const { return frames_; }
    double fps() const { return spanUs_ ? frames_ * 1e6 / (double)spanUs_ : 0.0; }
    double fpsMin() const { return fpsMin_ < 0 ? fps() : fpsMin_; }  // no full second yet: the scene's average
    unsigned slow() const { return slow_; }

    std::string line(int n, const std::string& name) const {
        char buf[320];
        std::snprintf(buf, sizeof buf,
                      "STEP %d %s frames=%u fps=%.1f fps_min=%.1f slow=%u work_ms=%.2f work_ms_max=%.2f draw_ms_max=%.2f", n,
                      name.c_str(), frames_, fps(), fpsMin(), slow_, frames_ ? workSum_ / frames_ : 0.0, workMax_, drawMax_);
        return buf;
    }

private:
    uint64_t last_ = 0, spanUs_ = 0, secUs_ = 0;
    unsigned frames_ = 0, slow_ = 0, secFrames_ = 0;
    double fpsMin_ = -1.0, workSum_ = 0, workMax_ = 0, drawMax_ = 0;
};

inline std::string bootLine(const std::string& what) { return "BOOT " + what; }
inline std::string planLine(int scenes) { return "PLAN scenes=" + std::to_string(scenes); }
inline std::string stepBeginLine(int n, const std::string& name, bool noshot) {
    return "STEP-BEGIN " + std::to_string(n) + " " + name + (noshot ? " noshot" : "");
}
inline std::string planEndLine() { return "PLAN-END"; }
// Screenshot of scene n's last frame, relative to the log folder (LOG_PATH).
inline std::string shotRelPath(int n) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "shots/step%03d.bmp", n);
    return buf;
}

// Host-test helper: checks one script line against what autoplay.cpp accepts (command words, pad tokens, scene args).
inline bool checkScriptLine(const std::string& raw, std::string* err) {
    std::string line = raw.substr(0, raw.find('#'));
    std::istringstream is(line);
    std::string tok;
    if (!(is >> tok)) return true;
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    if (std::isdigit((unsigned char)tok[0])) {
        static const char* const kBtn[] = {"a", "b", "x", "y", "lb", "rb", "back", "start", "up", "down", "left", "right"};
        static const char* const kAxis[] = {"lx", "ly", "rx", "ry", "lt", "rt"};
        while (is >> tok) {
            for (char& c : tok) c = (char)std::tolower((unsigned char)c);
            size_t eq = tok.find('=');
            bool ok = false;
            if (eq != std::string::npos) {
                for (const char* k : kAxis) ok = ok || tok.substr(0, eq) == k;
            } else {
                for (const char* k : kBtn) ok = ok || tok == k;
            }
            if (!ok) return fail("unknown pad token " + tok);
        }
        return true;
    }
    std::string arg;
    std::getline(is, arg);
    size_t a = arg.find_first_not_of(" \t");
    arg = a == std::string::npos ? "" : arg.substr(a);
    while (!arg.empty() && std::isspace((unsigned char)arg.back())) arg.pop_back();
    if (tok == "repeat") return std::atoi(arg.c_str()) >= 1 ? true : fail("repeat needs a count");
    if (tok == "end" || tok == "newgame" || tok == "kit" || tok == "log" || tok == "quit") return true;
    if (tok == "give" || tok == "use" || tok == "invpick") return arg.empty() ? fail("item name missing") : true;
    if (tok == "autotut") return arg == "on" || arg == "off" ? true : fail("autotut on|off");
    if (tok == "shot") return arg.empty() ? fail("shot needs a name") : true;
    if (tok == "scene") return parseScene(arg, nullptr, nullptr, err);
    return fail("unknown command " + tok);
}

// Host-test helper: every line plus repeat/end balance. Returns the number of `scene` lines via *scenes.
inline bool checkScript(const std::string& text, std::string* err, int* scenes = nullptr) {
    std::istringstream in(text);
    int lineNo = 0, depth = 0, sc = 0;
    for (std::string line; std::getline(in, line);) {
        lineNo++;
        std::string e;
        if (!checkScriptLine(line, &e)) {
            if (err) *err = "line " + std::to_string(lineNo) + ": " + e;
            return false;
        }
        std::istringstream is(line.substr(0, line.find('#')));
        std::string w;
        is >> w;
        if (w == "repeat") depth++;
        if (w == "end" && --depth < 0) { if (err) *err = "line " + std::to_string(lineNo) + ": end without repeat"; return false; }
        if (w == "scene") sc++;
    }
    if (depth != 0) { if (err) *err = "repeat without end"; return false; }
    if (scenes) *scenes = sc;
    return true;
}

}  // namespace dense_plan
}  // namespace x360
