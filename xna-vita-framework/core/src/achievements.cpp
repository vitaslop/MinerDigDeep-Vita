// FW: achievements. See xna/achievements.h.
#include <xna/achievements.h>
#include <xna/achievements_port.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifndef XNA_ACH_STANDALONE
#include <xna/backend.h>
#endif
#include <xna/json_mini.h>
#include "wake.h"

namespace xna {

namespace {

bool ReadFile(const std::string& path, std::string* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}

bool Exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

// Save swap (as core storage): <f>.fw-tmp -> <f> to .fw-bak -> tmp to <f> -> drop bak. With <f> missing and a bak
// present the tmp is complete; a lone .fw-tmp may be partial. <f>.tmp is what older builds could leave behind.
bool ReadSaved(const std::string& path, std::string* out) {
    if (Exists(path)) return ReadFile(path, out);
    if (Exists(path + ".fw-bak")) return ReadFile(path + ".fw-tmp", out) || ReadFile(path + ".fw-bak", out);
    return ReadFile(path + ".tmp", out);
}

bool MakeDirs(const std::string& p) {
    struct stat st;
    if (p.empty() || (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode))) return true;
    const size_t cut = p.find_last_of('/');
    if (cut != std::string::npos && cut > 0 && !MakeDirs(p.substr(0, cut))) return false;
    return mkdir(p.c_str(), 0777) == 0 || (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode));
}

bool WriteAtomic(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".fw-tmp", bak = path + ".fw-bak";
    if (!Exists(path) && Exists(bak)) {  // finish a swap that was cut short before touching the tmp
        if (std::rename((Exists(tmp) ? tmp : bak).c_str(), path.c_str()) != 0) return false;
    }
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (std::fflush(f) == 0) && ok;
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(bak.c_str());  // newlib may refuse to rename over a file
    const bool had = Exists(path);
    if (had && std::rename(path.c_str(), bak.c_str()) != 0) return false;
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        if (had) std::rename(bak.c_str(), path.c_str());
        return false;
    }
    std::remove(bak.c_str());
    std::remove((path + ".tmp").c_str());  // stale once a complete file exists
    return true;
}

std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> v;
    size_t i = 0;
    for (;;) {
        const size_t j = s.find(sep, i);
        v.push_back(s.substr(i, j == std::string::npos ? std::string::npos : j - i));
        if (j == std::string::npos) return v;
        i = j + 1;
    }
}

struct TitleTotals { int score = 0, earned = 0, total = 0; };

struct Snapshot { std::string dir, achPath, ach, sumPath, sum, progPath, prog; };

struct Writer {
    std::mutex m;
    detail::WakePoint cv, idle;
    std::thread th;
    Snapshot next;  // only the newest state matters
    bool have = false, busy = false, quit = false;
    int failures = 0;

    static bool Write(const Snapshot& s) {
        bool ok = MakeDirs(s.dir);
        ok = ok && WriteAtomic(s.achPath, s.ach);
        ok = ok && WriteAtomic(s.sumPath, s.sum);
        return ok && (s.progPath.empty() || WriteAtomic(s.progPath, s.prog));
    }
    void Run() {
        std::unique_lock<std::mutex> lk(m);
        for (;;) {
            cv.wait(lk, [this] { return quit || have; });
            if (!have) return;
            Snapshot s = std::move(next);
            have = false;
            busy = true;
            lk.unlock();
            const bool ok = Write(s);
            lk.lock();
            busy = false;
            if (!ok) failures++;
            idle.notify_all();
        }
    }
    void Put(Snapshot s, bool async) {
        if (!async) {
            Wait();
            const bool ok = Write(s);
            std::lock_guard<std::mutex> lk(m);
            if (!ok) failures++;
            return;
        }
        {
            std::lock_guard<std::mutex> lk(m);
            next = std::move(s);
            have = true;
            if (!th.joinable()) th = std::thread([this] { Run(); });
            cv.notify_all();
        }
    }
    void Wait() {
        std::unique_lock<std::mutex> lk(m);
        idle.wait(lk, [this] { return !have && !busy; });
    }
    ~Writer() {
        {
            std::lock_guard<std::mutex> lk(m);
            quit = true;
            cv.notify_all();
        }
        if (th.joinable()) th.join();
    }
};

struct State {
    bool ready = false;
    AchievementConfig cfg;
    std::string dir, error;
    std::vector<Achievement> defs;
    std::map<std::string, int64_t> earned;       // includes keys no longer defined, so a rollback loses nothing
    std::vector<std::string> order;              // earned keys oldest first: ranks awards made in the same second
    std::map<std::string, TitleTotals> others;   // other titles from summary.txt
    std::deque<Achievement> unlocked;
    std::map<std::string, int> progress;         // FW: ACH counters, <titleId>.progress
    bool progressDirty = false;
    int64_t progressSaved = 0;
    std::vector<std::pair<AsyncCallback, IAsyncResult> > callbacks;
    Writer writer;
};

State& S() {
    static State s;
    return s;
}

TitleTotals Own() {
    TitleTotals t;
    for (const Achievement& a : S().defs) {
        t.total++;
        if (S().earned.count(a.Key)) { t.earned++; t.score += a.GamerScore; }
    }
    return t;
}

void Save() {
    State& s = S();
    Snapshot n;
    n.dir = s.dir;
    n.achPath = s.dir + "/" + s.cfg.titleId + ".ach";
    n.sumPath = s.dir + "/summary.txt";
    for (const std::string& k : s.order) n.ach += k + "\t" + std::to_string((long long)s.earned[k]) + "\n";
    std::map<std::string, TitleTotals> all = s.others;
    all[s.cfg.titleId] = Own();
    for (const auto& t : all)
        n.sum += t.first + "\t" + std::to_string(t.second.score) + "\t" + std::to_string(t.second.earned) + "\t" + std::to_string(t.second.total) + "\n";
    if (!s.progress.empty() || s.progressDirty) {
        n.progPath = s.dir + "/" + s.cfg.titleId + ".progress";
        for (const auto& p : s.progress) n.prog += p.first + "\t" + std::to_string(p.second) + "\n";
        s.progressDirty = false;
    }
    s.writer.Put(std::move(n), s.cfg.asyncSave);
}

void Load() {
    State& s = S();
    std::string text;
    if (ReadSaved(s.dir + "/" + s.cfg.titleId + ".ach", &text))
        for (const std::string& line : Split(text, '\n')) {
            const std::vector<std::string> f = Split(line, '\t');
            if (f.size() < 2 || f[0].empty()) continue;
            if (!s.earned.count(f[0])) s.order.push_back(f[0]);
            s.earned[f[0]] = (int64_t)std::strtoll(f[1].c_str(), nullptr, 10);
        }
    if (ReadSaved(s.dir + "/" + s.cfg.titleId + ".progress", &text))
        for (const std::string& line : Split(text, '\n')) {
            const std::vector<std::string> f = Split(line, '\t');
            if (f.size() >= 2 && !f[0].empty()) s.progress[f[0]] = std::atoi(f[1].c_str());
        }
    if (ReadSaved(s.dir + "/summary.txt", &text))
        for (const std::string& line : Split(text, '\n')) {
            const std::vector<std::string> f = Split(line, '\t');
            if (f.size() < 4 || f[0].empty() || f[0] == s.cfg.titleId) continue;
            TitleTotals t;
            t.score = std::atoi(f[1].c_str());
            t.earned = std::atoi(f[2].c_str());
            t.total = std::atoi(f[3].c_str());
            s.others[f[0]] = t;
        }
}

bool SafeTitle(const std::string& n) {
    if (n.empty() || n.size() > 64 || n[0] == '.') return false;
    for (char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    return true;
}

bool Fail(const std::string& why) {
    S().error = why;
    return false;
}

const Achievement& Empty() {
    static const Achievement a;
    return a;
}

void Defer(const AsyncCallback& cb, const IAsyncResult& r) {
    if (cb) S().callbacks.push_back(std::make_pair(cb, r));
}

}  // namespace

std::string DefaultProfileDir() {
#ifndef XNA_ACH_STANDALONE
    return GetBackend()->ProfileDir();
#elif defined(__vita__)
    return "ux0:data/xnafw_profile";  // the Vita backend's ProfileDir()
#else
    return "profile";
#endif
}

std::string CollectionAchievementsDir(const std::string& root) {
    // same rules as the collection's loader: <root>/profile_active.txt, complete ("end 3"), dir=<root>/profiles/p<digits>
    FILE* f = std::fopen((root + "/profile_active.txt").c_str(), "rb");
    if (!f) return std::string();
    char b[512];
    const size_t n = std::fread(b, 1, sizeof b, f);
    std::fclose(f);
    const std::string text(b, n);
    const size_t at = text.find("\ndir=");
    if (at == std::string::npos || text.find("\nend 3") == std::string::npos) return std::string();
    const size_t from = at + 5, to = text.find_first_of("\r\n", from);
    const std::string dir = text.substr(from, to == std::string::npos ? to : to - from);
    const std::string want = root + "/profiles/p";
    if (dir.size() <= want.size() || dir.compare(0, want.size(), want) != 0) return std::string();
    if (dir.find_first_not_of("0123456789", want.size()) != std::string::npos) return std::string();
    return dir + "/achievements";
}

std::vector<uint8_t> Achievement::GetPicture() const {
    std::string d;
    if (IconPath.empty() || !ReadFile(IconPath, &d)) return std::vector<uint8_t>();
    return std::vector<uint8_t>(d.begin(), d.end());
}

const Achievement& AchievementCollection::operator[](int i) const { return i >= 0 && i < Count() ? items[(size_t)i] : Empty(); }

const Achievement* AchievementCollection::Find(const std::string& key) const {
    for (const Achievement& a : items)
        if (a.Key == key) return &a;
    return nullptr;
}

const Achievement& AchievementCollection::operator[](const std::string& key) const {
    const Achievement* a = Find(key);
    return a ? *a : Empty();
}

bool Achievements::Initialize(const AchievementConfig& c, const std::vector<Achievement>& definitions) {
    Shutdown();
    State& s = S();
    s.error.clear();
    if (!SafeTitle(c.titleId)) return Fail("bad titleId: " + c.titleId);
    std::map<std::string, int> seen;
    for (const Achievement& a : definitions) {
        if (a.Key.empty() || a.Key.find_first_of("\t\r\n") != std::string::npos) return Fail("bad achievement key");
        if (seen[a.Key]++) return Fail("duplicate achievement key: " + a.Key);
        if (a.GamerScore < 0) return Fail("negative gamerScore: " + a.Key);
    }
    s.cfg = c;
    s.dir = c.profileDir.empty() ? DefaultProfileDir() : c.profileDir;
    s.defs = definitions;
    for (Achievement& a : s.defs) { a.IsEarned = false; a.EarnedDateTime = 0; a.EarnedOnline = false; }
    Load();
    s.ready = true;
    return true;
}

bool Achievements::InitializeFromJson(const AchievementConfig& c, const std::string& text) {
    json::Value v;
    if (!json::Parse(text, &v)) return Fail("achievement list is not valid JSON");
    const json::Value* list = v.get("achievements");
    if (!list || list->t != json::Value::Arr) return Fail("achievement list needs an \"achievements\" array");
    std::vector<Achievement> defs;
    for (const json::Value& e : list->a) {
        Achievement a;
        if (const json::Value* x = e.get("key")) a.Key = x->str();
        if (const json::Value* x = e.get("name")) a.Name = x->str();
        if (const json::Value* x = e.get("description")) a.Description = x->str();
        if (const json::Value* x = e.get("howToEarn")) a.HowToEarn = x->str();
        if (const json::Value* x = e.get("gamerScore")) a.GamerScore = (int)x->num();
        if (const json::Value* x = e.get("target")) a.Target = (int)x->num();
        if (const json::Value* x = e.get("displayBeforeEarned")) a.DisplayBeforeEarned = x->t == json::Value::Bool ? x->b : x->num(1) != 0;
        if (const json::Value* x = e.get("icon")) a.IconPath = x->str();
        if (a.Name.empty()) a.Name = a.Key;
        if (a.HowToEarn.empty()) a.HowToEarn = a.Description;
        if (a.Description.empty()) a.Description = a.HowToEarn;
        defs.push_back(a);
    }
    return Initialize(c, defs);
}

bool Achievements::InitializeFromFile(const AchievementConfig& c, const std::string& path) {
    std::string text;
    if (!ReadFile(path, &text)) return Fail("cannot read " + path);
    if (!InitializeFromJson(c, text)) return false;
    const size_t cut = path.find_last_of('/');
    if (cut != std::string::npos)
        for (Achievement& a : S().defs)
            if (!a.IconPath.empty() && a.IconPath[0] != '/' && a.IconPath.find(':') == std::string::npos)
                a.IconPath = path.substr(0, cut + 1) + a.IconPath;
    return true;
}

void Achievements::Shutdown() {
    State& s = S();
    if (s.ready && s.progressDirty) Save();
    s.writer.Wait();
    s.ready = false;
    s.progress.clear();
    s.progressDirty = false;
    s.cfg = AchievementConfig();
    s.dir.clear();
    s.defs.clear();
    s.earned.clear();
    s.order.clear();
    s.others.clear();
    s.unlocked.clear();
    s.callbacks.clear();
}

bool Achievements::IsInitialized() { return S().ready; }
const std::string& Achievements::LastError() { return S().error; }
const AchievementConfig& Achievements::Config() { return S().cfg; }

AchievementCollection Achievements::List() {
    AchievementCollection c;
    std::vector<Achievement> got, open, secret;
    for (auto k = S().order.rbegin(); k != S().order.rend(); ++k)  // newest award first
        for (Achievement a : S().defs)
            if (a.Key == *k) { a.IsEarned = true; a.EarnedDateTime = S().earned[*k]; got.push_back(a); }
    for (const Achievement& a : S().defs)
        if (!S().earned.count(a.Key)) (a.DisplayBeforeEarned ? open : secret).push_back(a);
    std::stable_sort(got.begin(), got.end(), [](const Achievement& a, const Achievement& b) { return a.EarnedDateTime > b.EarnedDateTime; });
    c.items = std::move(got);
    c.items.insert(c.items.end(), open.begin(), open.end());
    c.items.insert(c.items.end(), secret.begin(), secret.end());
    return c;
}

bool Achievements::Award(const std::string& key) {
    State& s = S();
    if (!s.ready) return Fail("achievements not initialized");
    for (const Achievement& d : s.defs) {
        if (d.Key != key) continue;
        if (s.earned.count(key)) return true;
        const int64_t now = s.cfg.clock ? s.cfg.clock() : (int64_t)std::time(nullptr);
        s.earned[key] = now;
        s.order.push_back(key);
        if (s.cfg.popups) {
            Achievement a = d;
            a.IsEarned = true;
            a.EarnedDateTime = now;
            s.unlocked.push_back(a);
        }
        Save();
        if (s.cfg.log) s.cfg.log(("achievements: unlocked " + key).c_str());
        return true;
    }
    return Fail("unknown achievement key: " + key);
}

void Achievements::ResetEarned() {
    if (!S().ready) return;
    S().earned.clear();
    S().order.clear();
    S().unlocked.clear();
    if (!S().progress.empty()) S().progressDirty = true;
    S().progress.clear();
    Save();
}

bool Achievements::IsUnlocked(const std::string& key) { return S().ready && S().earned.count(key) != 0; }
bool Achievements::Unlock(const std::string& key) { return S().ready && !IsUnlocked(key) && Award(key); }

int Achievements::Progress(const std::string& key) {
    const auto it = S().progress.find(key);
    return it == S().progress.end() ? 0 : it->second;
}

bool Achievements::SetProgress(const std::string& key, int value) {
    State& s = S();
    if (!s.ready || s.earned.count(key)) return false;
    for (const Achievement& d : s.defs) {
        if (d.Key != key) continue;
        if (value <= Progress(key)) return false;
        s.progress[key] = value;
        s.progressDirty = true;
        return d.Target > 0 && value >= d.Target && Award(key);
    }
    return false;
}

bool Achievements::AddProgress(const std::string& key, int amount) {
    const int64_t v = (int64_t)Progress(key) + (amount > 0 ? amount : 0);
    return SetProgress(key, v > 0x7fffffff ? 0x7fffffff : (int)v);
}

void Achievements::WriteDashboardFiles() {
    State& s = S();
    if (!s.ready) return;
    const auto esc = [](const std::string& in) {
        std::string o = "\"";
        for (char c : in) {
            if (c == '"' || c == '\\') o += '\\';
            o += (unsigned char)c < 32 ? ' ' : c;
        }
        return o + "\"";
    };
    std::string list = "{\"achievements\": [";
    for (size_t i = 0; i < s.defs.size(); i++) {
        const Achievement& a = s.defs[i];
        list += std::string(i ? "," : "") + "\n {\"key\": " + esc(a.Key) + ", \"name\": " + esc(a.Name) + ", \"description\": " + esc(a.Description) +
                ", \"howToEarn\": " + esc(a.HowToEarn) + ", \"gamerScore\": " + std::to_string(a.GamerScore) +
                ", \"displayBeforeEarned\": " + (a.DisplayBeforeEarned ? "true" : "false");
        if (a.IconPath.find(':') != std::string::npos) list += ", \"icon\": " + esc(a.IconPath);
        list += "}";
    }
    list += "\n]}\n";
    std::string name = s.cfg.titleName, titles, old;
    for (char& c : name)
        if ((unsigned char)c < 32) c = ' ';
    const std::string mine = s.cfg.titleId + "\t" + name;
    bool found = false;
    if (ReadSaved(s.dir + "/titles.txt", &old))
        for (const std::string& line : Split(old, '\n')) {
            if (line.empty()) continue;
            if (line.compare(0, s.cfg.titleId.size() + 1, s.cfg.titleId + "\t") == 0) found = true;  // kept as it is
            titles += line + "\n";
        }
    if (!MakeDirs(s.dir + "/lists")) return;
    std::string have;
    const std::string listPath = s.dir + "/lists/" + s.cfg.titleId + ".json";
    if (!ReadFile(listPath, &have) || have != list) WriteAtomic(listPath, list);
    if (!found && !name.empty()) WriteAtomic(s.dir + "/titles.txt", titles + mine + "\n");
}

GamerProfile Achievements::Profile() {
    GamerProfile p;
    if (!S().ready) return p;
    const TitleTotals own = Own();
    p.GamerScore = own.score;
    p.TotalAchievements = own.earned;
    p.TitlesPlayed = 1;
    for (const auto& t : S().others) {
        p.GamerScore += t.second.score;
        p.TotalAchievements += t.second.earned;
        p.TitlesPlayed++;
    }
    return p;
}

void Achievements::Flush() {
    if (S().ready && S().progressDirty) Save();
    S().writer.Wait();
}

int Achievements::SaveFailures() {
    std::lock_guard<std::mutex> lk(S().writer.m);
    return S().writer.failures;
}

void Achievements::Update() {
    if (S().ready && S().progressDirty) {  // counters go to disk at most every 5 s between unlocks
        const int64_t now = S().cfg.clock ? S().cfg.clock() : (int64_t)std::time(nullptr);
        if (now - S().progressSaved >= 5) {
            S().progressSaved = now;
            Save();
        }
    }
    std::vector<std::pair<AsyncCallback, IAsyncResult> > run;
    run.swap(S().callbacks);  // a callback may start another call
    for (auto& c : run) c.first(c.second);
}

bool Achievements::PopUnlocked(Achievement* out) {
    if (S().unlocked.empty()) return false;
    *out = S().unlocked.front();
    S().unlocked.pop_front();
    return true;
}

bool SignedInGamer::AwardAchievement(const std::string& key) { return Achievements::Award(key); }

IAsyncResult SignedInGamer::BeginAwardAchievement(const std::string& key, AsyncCallback callback, void* state) {
    IAsyncResult r = std::make_shared<AsyncResult>();
    r->AsyncState = state;
    r->Succeeded = Achievements::Award(key);
    Defer(callback, r);
    return r;
}

bool SignedInGamer::EndAwardAchievement(const IAsyncResult& r) { return r && r->Succeeded; }
AchievementCollection SignedInGamer::GetAchievements() const { return Achievements::List(); }

IAsyncResult SignedInGamer::BeginGetAchievements(AsyncCallback callback, void* state) {
    IAsyncResult r = std::make_shared<AsyncResult>();
    r->AsyncState = state;
    r->Succeeded = Achievements::IsInitialized();
    Defer(callback, r);
    return r;
}

AchievementCollection SignedInGamer::EndGetAchievements(const IAsyncResult&) const { return Achievements::List(); }
GamerProfile SignedInGamer::GetProfile() const { return Achievements::Profile(); }

SignedInGamer* Gamer::SignedInGamers(PlayerIndex i) {
    static SignedInGamer g;
    return i == PlayerIndex::One ? &g : nullptr;
}

}  // namespace xna

// FW: GUIDE-ACH-JUMP. Key of the achievement the pop-up is announcing (NULL = none): the Guide chord opens that entry.
static char g_popupKey[48];
extern "C" void xna_ach_popup_key_set(const char* key) { std::snprintf(g_popupKey, sizeof g_popupKey, "%s", key ? key : ""); }
extern "C" const char* xna_ach_popup_key(void) { return g_popupKey[0] ? g_popupKey : nullptr; }
