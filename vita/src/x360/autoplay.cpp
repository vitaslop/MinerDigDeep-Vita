// Autoplay (card K20): see autoplay.h for the script format.
#include "x360/autoplay.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include "x360/dense_plan.h"
#include "x360/minor.h"

namespace x360 {

int itemByName(const std::string& n) {
    static const char* const kNames[] = {
        "None", "DrillSlow", "DrillMedium", "DrillFast", "DrillLaser", "FuelTankSmall", "FuelTankMedium",
        "FuelTankLarge", "FuelTankHuge", "LanternSmall", "LanternMedium", "LanternLarge", "LanternHuge",
        "JackHammerSlow", "JackHammerMedium", "JackHammerFast", "PickAxeSmall", "PickAxeMedium", "PickAxeLarge",
        "PickAxeHuge", "Ladder", "ElevatorMachineShort", "ElevatorMachineLong", "GrabHookShort", "GrabHookMedium",
        "GrabHookLarge", "GrabHookHuge", "OilRefill", "FuelRefill", "GemSmall", "GemEmerald", "GemRuby", "GemSaphire",
        "GemDiamond", "GemLarge", "CopperOre", "TinOre", "IronOre", "CobaltOre", "SilverOre", "TitaniumOre",
        "AuroraliteOre", "IncedioliteOre", "GoldSmall", "GoldLarge", "BagSmall", "BagMedium", "BagLarge", "BagHuge",
        "BagGigantic", "BagColossal", "Teleporter", "BluePrint_1_1", "BluePrint_1_2", "BluePrint_1_3",
        "BluePrint_1_4", "BluePrint_1_5", "BluePrint_2_1", "BluePrint_2_2", "BluePrint_2_3", "BluePrint_2_4",
        "BluePrint_2_5", "BluePrint_1", "BluePrint_2", "DrillGigantic", "DrillColossal", "FuelTankGigantic",
        "FuelTankColossal", "LanternGigantic", "LanternColossal", "PickAxeGigantic", "PickAxeColossal",
        "GrabHookGigantic", "GrabHookColossal", "HorrorliteOre", "MytholiteOre", "RoyaliteOre", "ToxiumOre",
        "DeathiumOre", "InfernaliteOre"};
    static_assert(sizeof kNames / sizeof kNames[0] == (size_t)Items::Count, "item names follow enum Items");
    for (int i = 0; i < (int)Items::Count; i++)
        if (n == kNames[i]) return i;
    return -1;
}

void giveTestKit(Player& p) {
    static const Items kit[] = {Items::DrillSlow, Items::Ladder, Items::Ladder, Items::Ladder, Items::Ladder, Items::Ladder,
                                Items::ElevatorMachineShort, Items::GrabHookShort, Items::Teleporter, Items::FuelRefill,
                                Items::LanternMedium, Items::BagMedium};
    for (Items i : kit) p.addItem(i);
    p.increaseMoney(5000);
}

int countOpenTiles(const World& w) {
    int n = 0;
    for (int y = earthTop + 1; y < w.height(); y++)
        for (int x = 0; x < w.width(); x++) n += !w.isTileFilled(x, y);
    return n;
}

static bool parsePad(std::istringstream& is, xna::PadState* s, std::string* bad) {
    std::string tok;
    while (is >> tok) {
        for (char& c : tok) c = (char)std::tolower((unsigned char)c);
        size_t eq = tok.find('=');
        if (eq != std::string::npos) {
            float v = (float)std::strtod(tok.c_str() + eq + 1, nullptr);
            std::string k = tok.substr(0, eq);
            if (k == "lx") s->LeftStick.X = v; else if (k == "ly") s->LeftStick.Y = v;
            else if (k == "rx") s->RightStick.X = v; else if (k == "ry") s->RightStick.Y = v;
            else if (k == "lt") s->LT = v; else if (k == "rt") s->RT = v;
            else { *bad = tok; return false; }
            continue;
        }
        if (tok == "a") s->A = true; else if (tok == "b") s->B = true; else if (tok == "x") s->X = true;
        else if (tok == "y") s->Y = true; else if (tok == "lb") s->LB = true; else if (tok == "rb") s->RB = true;
        else if (tok == "back") s->Back = true; else if (tok == "start") s->Start = true;
        else if (tok == "up") s->Up = true; else if (tok == "down") s->Down = true;
        else if (tok == "left") s->Left = true; else if (tok == "right") s->Right = true;
        else { *bad = tok; return false; }
    }
    return true;
}

bool Autoplay::parse(const std::string& text, std::string* err) {
    steps_.clear();
    std::vector<std::pair<size_t, int>> open;  // repeat: first step index, count
    std::istringstream in(text);
    int lineNo = 0;
    auto fail = [&](const std::string& m) {
        if (err) *err = "line " + std::to_string(lineNo) + ": " + m;
        return false;
    };
    for (std::string line; std::getline(in, line);) {
        lineNo++;
        size_t h = line.find('#');
        if (h != std::string::npos) line = line.substr(0, h);
        std::istringstream is(line);
        std::string tok;
        if (!(is >> tok)) continue;
        Step st;
        if (std::isdigit((unsigned char)tok[0])) {
            st.frames = std::atoi(tok.c_str());
            std::string bad;
            if (!parsePad(is, &st.pad, &bad)) return fail("unknown pad token " + bad);
            if (st.frames > 0) steps_.push_back(st);
            continue;
        }
        std::string arg;
        std::getline(is, arg);
        size_t a = arg.find_first_not_of(" \t");
        arg = a == std::string::npos ? "" : arg.substr(a);
        while (!arg.empty() && std::isspace((unsigned char)arg.back())) arg.pop_back();
        if (tok == "repeat") {
            int n = std::atoi(arg.c_str());
            if (n < 1) return fail("repeat needs a count");
            open.push_back({steps_.size(), n});
            continue;
        }
        if (tok == "end") {
            if (open.empty()) return fail("end without repeat");
            std::vector<Step> body(steps_.begin() + (long)open.back().first, steps_.end());
            for (int i = 1; i < open.back().second; i++) steps_.insert(steps_.end(), body.begin(), body.end());
            open.pop_back();
            continue;
        }
        if (tok == "give" || tok == "use" || tok == "invpick") {
            if (itemByName(arg) < 0) return fail("unknown item " + arg);
        } else if (tok == "autotut") {
            if (arg != "on" && arg != "off") return fail("autotut on|off");
        } else if (tok == "shot") {
            std::string n;
            for (char c : arg)
                if (std::isalnum((unsigned char)c) || c == '_' || c == '-') n += c;
            if (n.empty()) return fail("shot needs a name");
            arg = n.substr(0, 32);
        } else if (tok == "scene") {
            std::string n, e;
            bool ns = false;
            if (!dense_plan::parseScene(arg, &n, &ns, &e)) return fail(e);
            arg = n + (ns ? " noshot" : "");
        } else if (tok != "newgame" && tok != "kit" && tok != "log" && tok != "quit") {
            return fail("unknown command " + tok);
        }
        st.cmd = tok;
        st.arg = arg;
        steps_.push_back(st);
    }
    if (!open.empty()) return fail("repeat without end");
    idx_ = injectPos_ = 0;
    inject_.clear();
    inStep_ = scriptFrame_ = tutTaps_ = 0;
    autotut_ = true;
    tutRelease_ = ended_ = false;
    return true;
}

bool Autoplay::load(const std::string& path, std::string* err) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) {
        if (err) *err = "cannot open " + path;
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    return parse(ss.str(), err);
}

int Autoplay::totalFrames() const {
    int n = 0;
    for (const Step& s : steps_) n += s.frames;
    return n;
}

int Autoplay::sceneCount() const {
    int n = 0;
    for (const Step& s : steps_) n += s.cmd == "scene";
    return n;
}

// Returns false when the command ends this frame's command run (quit, or an inventory pick to play first).
bool Autoplay::runCommand(const Step& s, Minor& game, AutoplayFrame& f) {
    Player* p = game.player.get();
    char buf[160];
    if (s.cmd == "log") {
        f.logs.push_back(s.arg);
    } else if (s.cmd == "quit") {
        f.quit = true;
        return false;
    } else if (s.cmd == "shot") {
        f.shots.push_back(s.arg);
    } else if (s.cmd == "scene") {
        AutoplayScene sc;
        std::string e;
        dense_plan::parseScene(s.arg, &sc.name, &sc.noshot, &e);  // validated by parse()
        f.scenes.push_back(sc);
    } else if (s.cmd == "autotut") {
        autotut_ = s.arg == "on";
    } else if (s.cmd == "newgame") {
        game.newGame();
        game.forceState(GameState::GameLoop);
        f.logs.push_back("new game");
    } else if (s.cmd == "kit") {
        if (p) giveTestKit(*p);
        f.logs.push_back(p ? "kit given" : "kit: no player");
    } else if (!p) {
        f.logs.push_back(s.cmd + " " + s.arg + ": no player");
    } else if (s.cmd == "give") {
        p->addItem((Items)itemByName(s.arg));
    } else if (s.cmd == "use") {
        p->setCurrentItem(p->getItem((Items)itemByName(s.arg)));
    } else if (s.cmd == "invpick") {
        int slot = p->getItem((Items)itemByName(s.arg));
        std::snprintf(buf, sizeof buf, "invpick %s slot=%d state=%s", s.arg.c_str(), slot,
                      gameStateName(game.getGameState()));
        f.logs.push_back(buf);
        if (slot < 0) return true;
        xna::PadState none, right, a;
        right.Right = true;
        a.A = true;
        auto add = [this](const xna::PadState& ps, int n) { for (int i = 0; i < n; i++) inject_.push_back(ps); };
        for (int i = 0; i < slot; i++) { add(right, 3); add(none, 3); }
        add(a, 3);
        add(none, 3);
        return false;
    }
    return true;
}

static bool tutorialShowing(Minor& game) {
    const MenuBase* m = game.menu();
    return game.getGameState() == GameState::TutorialScreen && m && std::strcmp(m->name(), "tutorial") == 0;
}

AutoplayFrame Autoplay::begin(Minor& game) {
    AutoplayFrame f;
    if (ended_) return f;
    f.scripted = true;
    // Start is acted on when released (Minor's edge detection): one frame down, one up.
    if (tutRelease_) {
        tutRelease_ = false;
        return f;
    }
    if (autotut_ && tutorialShowing(game)) {
        f.pad.Start = true;
        tutRelease_ = true;
        tutTaps_++;
        return f;
    }
    for (;;) {
        if (injectPos_ < inject_.size()) {
            f.pad = inject_[injectPos_++];
            if (injectPos_ == inject_.size()) { inject_.clear(); injectPos_ = 0; }
            scriptFrame_++;
            return f;
        }
        if (idx_ >= steps_.size()) {
            ended_ = true;
            f.scripted = false;
            char buf[96];
            std::snprintf(buf, sizeof buf, "script done after %d frames (%d tutorial taps)", scriptFrame_, tutTaps_);
            f.logs.push_back(buf);
            return f;
        }
        const Step& s = steps_[idx_];
        if (!s.cmd.empty()) {
            idx_++;
            if (!runCommand(s, game, f)) {
                if (f.quit) return f;
                continue;  // injected pad frames play first
            }
            continue;
        }
        if (inStep_ >= s.frames) {
            idx_++;
            inStep_ = 0;
            continue;
        }
        f.pad = s.pad;
        inStep_++;
        scriptFrame_++;
        if (inStep_ >= s.frames) {  // DP1: is this the scene's last pad frame? (look past log/shot/autotut commands)
            size_t j = idx_ + 1;
            while (j < steps_.size() && (steps_[j].cmd == "log" || steps_[j].cmd == "shot" || steps_[j].cmd == "autotut")) j++;
            f.sceneLast = j >= steps_.size() || steps_[j].cmd == "scene" || steps_[j].cmd == "quit";
        }
        return f;
    }
}

void AutoplayStats::start(unsigned long long nowUs) {
    t0_ = winStart_ = secStart_ = last_ = end_ = nowUs;
}

bool AutoplayStats::addFrame(unsigned long long nowUs, double workMs, double drawMs, unsigned batches, unsigned quads) {
    if (nowUs - last_ > 20000) slow_++;  // longer than 20 ms = a missed vblank
    last_ = nowUs;
    frames_++;
    secFrames_++;
    workSum_ += workMs;
    if (workMs > workMax_) workMax_ = workMs;
    drawSum_ += drawMs;
    if (drawMs > drawMax_) drawMax_ = drawMs;
    batchesSum_ += batches;
    if (batches > batchesMax_) batchesMax_ = batches;
    quadsSum_ += quads;
    if (quads > quadsMax_) quadsMax_ = quads;
    if (nowUs - secStart_ >= 1000000) {
        double fps = secFrames_ * 1e6 / (double)(nowUs - secStart_);
        if (fpsMin_ < 0 || fps < fpsMin_) fpsMin_ = fps;
        secFrames_ = 0;
        secStart_ = nowUs;
    }
    end_ = nowUs;
    return nowUs - winStart_ >= windowUs_;
}

std::string AutoplayStats::line(const std::string& tail) {
    const double span = end_ > winStart_ ? (double)(end_ - winStart_) : 1.0;
    const double fps = frames_ * 1e6 / span;
    const double n = frames_ ? (double)frames_ : 1.0;
    char buf[400];
    std::snprintf(buf, sizeof buf,
                  "x360 autoplay t=%.1f frames=%u fps=%.1f fps_min=%.1f slow=%u batches=%.0f batches_max=%u quads=%.0f "
                  "quads_max=%u draw_ms=%.2f draw_ms_max=%.2f work_ms=%.2f work_ms_max=%.2f",
                  (end_ - t0_) / 1e6, frames_, fps, fpsMin_ < 0 ? fps : fpsMin_, slow_, batchesSum_ / n, batchesMax_,
                  quadsSum_ / n, quadsMax_, drawSum_ / n, drawMax_, workSum_ / n, workMax_);
    std::string s = buf;
    if (!tail.empty()) s += " " + tail;
    winStart_ = secStart_ = end_;
    frames_ = secFrames_ = slow_ = batchesMax_ = quadsMax_ = 0;
    fpsMin_ = -1.0;
    workSum_ = workMax_ = drawSum_ = drawMax_ = batchesSum_ = quadsSum_ = 0;
    return s;
}

}  // namespace x360
