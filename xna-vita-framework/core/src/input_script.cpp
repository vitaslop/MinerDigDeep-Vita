// FW: input. See xna/input_script.h.
#include <xna/input_script.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace xna {

namespace {
enum Kind { kA = 1, kB, kX, kY, kStart, kBack, kLB, kRB, kLS, kRS, kUp, kDown, kLeft, kRight, kLX, kLY, kRX, kRY, kLT, kRT };
struct Name { const char* n; Kind k; bool axis; };
const Name kNames[] = {{"A", kA, false}, {"B", kB, false}, {"X", kX, false}, {"Y", kY, false}, {"START", kStart, false},
                       {"BACK", kBack, false}, {"LB", kLB, false}, {"RB", kRB, false}, {"LS", kLS, false}, {"RS", kRS, false},
                       {"UP", kUp, false}, {"DOWN", kDown, false}, {"LEFT", kLeft, false}, {"RIGHT", kRight, false},
                       {"LX", kLX, true}, {"LY", kLY, true}, {"RX", kRX, true}, {"RY", kRY, true}, {"LT", kLT, true}, {"RT", kRT, true}};

bool Fail(std::string* err, int line, const std::string& what) {
    if (err) *err = "line " + std::to_string(line) + ": " + what;
    return false;
}
}  // namespace

bool InputScript::Load(const std::string& text, std::string* err) {
    std::vector<Entry> out;
    std::vector<Act> acts;
    size_t pos = 0;
    int lineNo = 0;
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos);
        pos = e + 1;
        lineNo++;
        size_t h = line.find('#');
        if (h != std::string::npos) line.resize(h);
        const char* p = line.c_str();
        while (*p == ' ' || *p == '\t' || *p == '\r') p++;
        if (!*p) continue;
        char* endp = nullptr;
        double t0 = std::strtod(p, &endp);
        if (endp == p || t0 < 0) return Fail(err, lineNo, "bad time");
        p = endp;
        while (*p == ' ' || *p == '\t') p++;
        {   // FW: FW-CORE-SCRIPT-CMDS: SHOT / LOG verbs take the rest of the line
            auto isVerb = [&](const char* v) {
                size_t n = std::strlen(v);
                if (strncasecmp(p, v, n) != 0) return false;
                return p[n] == 0 || p[n] == ' ' || p[n] == '\t' || p[n] == '\r';
            };
            if (isVerb("QUIT")) { Act a; a.t = t0; a.kind = 5; acts.push_back(a); continue; }
            if (isVerb("WAIT_PLAY")) {
                p += 9;
                while (*p == ' ' || *p == '\t') p++;
                Act a; a.t = t0; a.kind = 6; a.val = 60;
                if (*p && *p != '\r') {
                    const double d = std::strtod(p, &endp);
                    if (endp == p || !(d >= 0 && d <= 86400)) return Fail(err, lineNo, "bad WAIT_PLAY timeout");
                    a.val = (int)(d + 0.999);
                }
                acts.push_back(a);
                continue;
            }
            const bool shot = isVerb("SHOT"), lg = !shot && isVerb("LOG");
            if (shot || lg) {
                p += shot ? 4 : 3;
                while (*p == ' ' || *p == '\t') p++;
                std::string rest(p);
                while (!rest.empty() && (rest.back() == '\r' || rest.back() == ' ' || rest.back() == '\t')) rest.pop_back();
                Act a; a.t = t0; a.kind = shot ? 1 : 3;
                if (shot) {
                    for (char c : rest) { if (c == ' ' || c == '\t') break; if (std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.') a.arg += c; }
                    if (a.arg.empty()) a.arg = "shot_line" + std::to_string(lineNo);
                } else a.arg = rest;
                acts.push_back(a);
                continue;
            }
        }
        const char* ctl = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
        std::string controls(ctl, (size_t)(p - ctl));
        while (*p == ' ' || *p == '\t') p++;
        double dur = 0.2;
        if (*p && *p != '\r') {
            dur = std::strtod(p, &endp);
            if (endp == p || dur < 0) return Fail(err, lineNo, "bad duration");
        }
        if (controls.empty()) return Fail(err, lineNo, "no control");
        // FW: FW-DEVMENU-SCRIPT-B: both were accepted and silently did nothing
        if (dur == 0) return Fail(err, lineNo, "duration 0 is never pressed");
        if (controls.back() == '+') return Fail(err, lineNo, "empty control in " + controls);
        size_t i = 0;
        while (i < controls.size()) {
            size_t j = controls.find('+', i);
            if (j == std::string::npos) j = controls.size();
            std::string tok = controls.substr(i, j - i);
            i = j + 1;
            std::string nm = tok;
            float v = 1.0f;
            size_t eq = tok.find('=');
            bool badNum = false;
            if (eq != std::string::npos) {
                nm = tok.substr(0, eq);
                char* ve = nullptr;
                v = (float)std::strtod(tok.c_str() + eq + 1, &ve);
                badNum = ve == tok.c_str() + eq + 1 || *ve;
            }
            bool found = false;
            if (eq != std::string::npos && nm == "SET") {   // FW: FW-CORE-SCRIPT-CMDS: SET=key:value (or key=value)
                size_t c = tok.find_first_of(":=", eq + 1);
                if (c == std::string::npos || c == eq + 1) return Fail(err, lineNo, "bad SET " + tok);
                Act a; a.t = t0; a.kind = 2; a.arg = tok.substr(eq + 1, c - eq - 1); a.val = std::atoi(tok.c_str() + c + 1);
                acts.push_back(a);
                continue;
            }
            for (const Name& k : kNames) {
                if (nm != k.n) continue;
                if (k.axis != (eq != std::string::npos) || badNum) break;  // axes need =number, buttons must not have it
                Entry en;
                en.t0 = t0; en.t1 = t0 + dur; en.kind = k.k; en.v = v;
                out.push_back(en);
                found = true;
                break;
            }
            if (!found) return Fail(err, lineNo, "unknown or malformed control " + tok);
        }
    }
    std::stable_sort(acts.begin(), acts.end(), [](const Act& a, const Act& b) { return a.t < b.t; });
    entries_.swap(out);
    acts_.swap(acts);
    Restart();
    return true;
}

// FW: FW-CORE-SCRIPT-CMDS: the Miner Dig Deep frame format (see the header)
bool InputScript::LoadFrames(const std::string& text, std::string* err, double spf) {
    struct Step { int kind; double t; int n; std::string verb, arg; };   // kind 0 pad hold, 1 command
    std::vector<Step> steps;
    std::vector<std::pair<size_t, int>> open;
    size_t pos = 0;
    int lineNo = 0;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos);
        pos = e + 1;
        lineNo++;
        size_t h = line.find('#');
        if (h != std::string::npos) line.resize(h);
        std::vector<std::string> tok;
        for (size_t i = 0; i < line.size();) {
            while (i < line.size() && std::isspace((unsigned char)line[i])) i++;
            size_t j = i;
            while (j < line.size() && !std::isspace((unsigned char)line[j])) j++;
            if (j > i) tok.push_back(line.substr(i, j - i));
            i = j;
        }
        if (tok.empty()) continue;
        if (std::isdigit((unsigned char)tok[0][0])) {
            Step st{0, 0, std::atoi(tok[0].c_str()), "", ""};
            for (size_t i = 1; i < tok.size(); i++) {
                std::string u = tok[i];
                for (char& c : u) c = (char)std::toupper((unsigned char)c);
                if (u.compare(0, 6, "TOUCH=") == 0) { steps.push_back(Step{1, 0, 0, "touch", tok[i].substr(6)}); continue; }
                if (!st.arg.empty()) st.arg += '+';
                st.arg += u;
            }
            if (st.n > 0) {   // validate the pad tokens through the seconds parser
                if (st.arg.empty()) st.arg = "";
                if (!st.arg.empty()) { InputScript probe; if (!probe.Load("0 " + st.arg + "\n", err)) return Fail(err, lineNo, "bad pad token in " + st.arg); }
                steps.push_back(st);
            }
            continue;
        }
        std::string verb = tok[0], arg;
        for (size_t i = 1; i < tok.size(); i++) arg += (i > 1 ? " " : "") + tok[i];
        if (verb == "repeat") {
            int n = std::atoi(arg.c_str());
            if (n < 1) return Fail(err, lineNo, "repeat needs a count");
            open.push_back({steps.size(), n});
        } else if (verb == "end") {
            if (open.empty()) return Fail(err, lineNo, "end without repeat");
            std::vector<Step> body(steps.begin() + (long)open.back().first, steps.end());
            for (int i = 1; i < open.back().second; i++) steps.insert(steps.end(), body.begin(), body.end());
            open.pop_back();
        } else {
            steps.push_back(Step{1, 0, 0, verb, arg});
        }
    }
    if (!open.empty()) return Fail(err, lineNo, "repeat without end");
    std::vector<Entry> out;
    std::vector<Act> acts;
    double t = 0;
    for (const Step& st : steps) {
        if (st.kind == 0) {
            std::string one;
            for (size_t i = 0; i <= st.arg.size(); i++) {
                if (i < st.arg.size() && st.arg[i] != '+') { one += st.arg[i]; continue; }
                if (one.empty()) continue;
                std::string nm = one; float v = 1.0f;
                size_t eq = one.find('=');
                if (eq != std::string::npos) { nm = one.substr(0, eq); v = (float)std::atof(one.c_str() + eq + 1); }
                for (const Name& k : kNames)
                    if (nm == k.n) { Entry en; en.t0 = t; en.t1 = t + st.n * spf; en.kind = k.k; en.v = v; out.push_back(en); break; }
                one.clear();
            }
            t += st.n * spf;
        } else if (st.verb == "shot" || st.verb == "log") {
            Act a; a.t = t; a.kind = st.verb == "shot" ? 1 : 3;
            if (a.kind == 3) a.arg = st.arg;
            else { for (char c : st.arg) { if (c == ' ') break; if (std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.') a.arg += c; }
                   if (a.arg.empty()) a.arg = "shot_t" + std::to_string((long)(t * 1000)); }
            acts.push_back(a);
        } else {
            Act a; a.t = t; a.kind = 4; a.verb = st.verb; a.arg = st.arg;
            acts.push_back(a);
        }
    }
    entries_.swap(out);
    acts_.swap(acts);
    Restart();
    return true;
}

// FW: FW-CORE-SCRIPT-CMDS
double InputScript::Clock(double s) {
    waiting_ = false;
    for (; nextWait_ < acts_.size(); nextWait_++) {
        Act& w = acts_[nextWait_];
        if (w.kind != 6) continue;
        if (s - held_ < w.t) break;
        if (waitFrom_ < 0) waitFrom_ = s;
        const bool ready = !PlayProbe || PlayProbe();
        if (!ready && s - waitFrom_ < w.val) { waiting_ = true; return w.t; }
        w.arg = ready ? "WAIT_PLAY ok" : "WAIT_PLAY timed out";
        held_ += s - waitFrom_;   // a late frame keeps its lateness, as without a wait
        waitFrom_ = -1;
    }
    return s - held_;
}

void InputScript::Fire(double s, Backend* b) {
    while (next_ < acts_.size() && acts_[next_].t <= s) {
        if (acts_[next_].kind == 6 && next_ >= nextWait_) break;   // what follows an open wait stays behind it
        const Act& a = acts_[next_++];
        if (a.kind == 1) b->ScriptShot(a.arg.c_str());
        else if (a.kind == 2) b->ScriptSet(a.arg.c_str(), a.val);
        else if (a.kind == 4) { if (CommandHook) CommandHook(a.verb, a.arg); }
        else if (a.kind == 5) b->ScriptQuit();
        else b->ScriptLog(a.arg.c_str());
    }
}

double InputScript::EndSeconds() const {
    double m = 0;
    for (const Entry& e : entries_) if (e.t1 > m) m = e.t1;
    return m;
}

void InputScript::Apply(double s, PadState* p) const {
    for (const Entry& e : entries_) {
        if (s < e.t0 || s >= e.t1) continue;
        switch (e.kind) {
        case kA: p->A = true; break;
        case kB: p->B = true; break;
        case kX: p->X = true; break;
        case kY: p->Y = true; break;
        case kStart: p->Start = true; break;
        case kBack: p->Back = true; break;
        case kLB: p->LB = true; break;
        case kRB: p->RB = true; break;
        case kLS: p->LS = true; break;
        case kRS: p->RS = true; break;
        case kUp: p->Up = true; break;
        case kDown: p->Down = true; break;
        case kLeft: p->Left = true; break;
        case kRight: p->Right = true; break;
        case kLX: p->LeftStick.X = e.v; break;
        case kLY: p->LeftStick.Y = e.v; break;
        case kRX: p->RightStick.X = e.v; break;
        case kRY: p->RightStick.Y = e.v; break;
        case kLT: p->LT = e.v; break;
        case kRT: p->RT = e.v; break;
        }
    }
}

}  // namespace xna
