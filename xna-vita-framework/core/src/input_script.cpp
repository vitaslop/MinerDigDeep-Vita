// FW: input. See xna/input_script.h.
#include <xna/input_script.h>
#include <cstdlib>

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
        size_t i = 0;
        while (i < controls.size()) {
            size_t j = controls.find('+', i);
            if (j == std::string::npos) j = controls.size();
            std::string tok = controls.substr(i, j - i);
            i = j + 1;
            std::string nm = tok;
            float v = 1.0f;
            size_t eq = tok.find('=');
            if (eq != std::string::npos) { nm = tok.substr(0, eq); v = (float)std::atof(tok.c_str() + eq + 1); }
            bool found = false;
            for (const Name& k : kNames) {
                if (nm != k.n) continue;
                if (k.axis != (eq != std::string::npos)) break;  // axes need =v, buttons must not have it
                Entry en;
                en.t0 = t0; en.t1 = t0 + dur; en.kind = k.k; en.v = v;
                out.push_back(en);
                found = true;
                break;
            }
            if (!found) return Fail(err, lineNo, "unknown or malformed control " + tok);
        }
    }
    entries_.swap(out);
    return true;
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
