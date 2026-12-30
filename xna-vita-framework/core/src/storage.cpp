// FW: storage. See xna/storage.h.
#include <xna/storage.h>
#include <xna/backend.h>  // LogLine
#include <xna/loadtimer.h>  // FW: perf
#include "dirent_kind.h"
#include "wake.h"
// FW: BME2-SAVE-STACK: weak, so a game that links storage.o without pthread still links (see content_preload.h)
#include <pthread.h>
#pragma weak pthread_create
#pragma weak pthread_join
#pragma weak pthread_attr_init
#pragma weak pthread_attr_setstacksize
#pragma weak pthread_attr_destroy
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xna {

std::string StorageDevice::root_ = "saves";

static bool SafeName(const std::string& n) {
    if (n.empty() || n[0] == '/' || n[0] == '\\' || n.find(':') != std::string::npos) return false;
    size_t i = 0;
    while (i <= n.size()) {  // reject any ".." path component
        size_t j = n.find_first_of("/\\", i);
        if (j == std::string::npos) j = n.size();
        if (n.compare(i, j - i, "..") == 0) return false;
        i = j + 1;
    }
    return true;
}

// One spelling for one file: '\' as '/', no doubled or trailing separator, no "." part. Every path goes through this before
// it is looked up in a table below.
static std::string CleanPath(const std::string& n) {
    std::string out;
    for (size_t i = 0; i <= n.size();) {
        size_t j = n.find_first_of("/\\", i);
        if (j == std::string::npos) j = n.size();
        if (j > i && !(j == i + 1 && n[i] == '.')) {
            if (!out.empty()) out += '/';
            out.append(n, i, j - i);
        }
        i = j + 1;
    }
    return out;
}

static bool IsDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
static bool IsFile(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

static int64_t FileSize(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (int64_t)st.st_size : 0; }

static bool MakeDirs(const std::string& path) {
    if (path.empty() || IsDir(path)) return true;
    size_t cut = path.find_last_of('/');
    if (cut != std::string::npos && cut > 0 && !MakeDirs(path.substr(0, cut))) return false;
    return mkdir(path.c_str(), 0777) == 0 || IsDir(path);
}

// Crash-safe commit. The Vita cannot rename over a file, so: <f>.fw-tmp (complete, closed) -> <f> to <f>.fw-bak ->
// <f>.fw-tmp to <f> -> delete <f>.fw-bak. Invariant: "<f> missing and <f>.fw-bak present" implies any <f>.fw-tmp is complete.
static const char kTmp[] = ".fw-tmp";
static const char kBak[] = ".fw-bak";
static const char kOldTmp[] = ".tmp";  // pre-.fw- builds: never written or promoted now, only hidden and deleted with <f>
static const char kDel[] = ".fw-del";        // a held delete
static const char kUbak[] = ".fw-ubak";      // the .fw-bak of an unreadable <f>: becomes .fw-unread instead of being deleted
static const char kUnread[] = ".fw-unread";  // first unreadable <f>, kept for good

static bool EndsWith(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
}

static bool IsHelper(const std::string& n) {
    return EndsWith(n, kTmp) || EndsWith(n, kBak) || EndsWith(n, kOldTmp) || EndsWith(n, kDel) || EndsWith(n, kUbak) || EndsWith(n, kUnread);
}

namespace storage_test {
// Host tests only (not in the public header): returning true at a step abandons the operation there, like a kill.
bool (*killAt)(int step) = nullptr;
bool (*failRead)(const char* path) = nullptr;  // true = reading this file fails
bool (*failWrite)(const char* path) = nullptr; // true = writing this file's new data fails, with the errno it sets
#ifdef __vita__
bool foldCase = true;                          // the card ignores the case of names. Change it only right after Restart()
#else
bool foldCase = false;
#endif
int64_t clockAddMs = 0;                        // moves the held-delete clock on
void Restart();                                // forget everything a killed process would forget
}
static bool Killed(int step) { return storage_test::killAt && storage_test::killAt(step); }

// Guards every look at or change of a target / helper set (not the long tmp write), so a reader on another thread
// never "recovers" a swap that is still in progress.
static std::mutex g_swap;

static char Fold(char c) { return storage_test::foldCase && c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
struct PathLess {
    bool operator()(const std::string& a, const std::string& b) const {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                            [](char x, char y) { return (unsigned char)Fold(x) < (unsigned char)Fold(y); });
    }
};
static bool Under(const std::string& path, const std::string& prefix) {
    return path.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), path.begin(), [](char x, char y) { return Fold(x) == Fold(y); });
}
using PathSet = std::set<std::string, PathLess>;

// All guarded by g_swap; g_heldCount lets calls with nothing held skip the lock.
struct HeldDelete { int64_t at; bool pinned; };  // pinned: a replacement is open or queued, only its commit ends the hold
// (the containers live until the process ends: a static StorageStream may still commit in its destructor)
static std::map<std::string, HeldDelete, PathLess>& g_held = *new std::map<std::string, HeldDelete, PathLess>;
static std::atomic<int> g_heldCount{0};
static std::atomic<int64_t> g_nextDue{INT64_MAX};  // when the first hold without a coming replacement ends
static PathSet& g_goneDirs = *new PathSet;  // folders the game deleted, still there for the held files in them
static PathSet& g_unread = *new PathSet;    // files that exist but could not be read
static PathSet& g_scanned = *new PathSet;   // containers already checked for .fw-del / .fw-ubak of an earlier run
static std::atomic<bool> g_holdDeletes{true};
static const int64_t kHoldMs = 3000;

// After every change of g_held.
static void HeldChanged() {
    int64_t due = INT64_MAX;
    for (const auto& h : g_held) if (!h.second.pinned) due = std::min(due, h.second.at + kHoldMs);
    g_nextDue = due;
    g_heldCount = (int)g_held.size();
}

static int64_t NowMs() {
    return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() +
           storage_test::clockAddMs;
}

// Free bytes on the card, asked for at most every kFreeMs unless <fresh>; -1 = unknown. Guarded by g_swap.
static const int64_t kFreeMs = 5000, kFreeMargin = 1 << 20, kCluster = 128 << 10;
static int64_t g_free = -1, g_freeAt = 0;
static bool g_freeAsked = false;
static int64_t FreeCard(const std::string& path, bool fresh) {
    const int64_t now = NowMs();
    if (fresh || !g_freeAsked || now - g_freeAt >= kFreeMs) {
        g_free = GetBackend()->FreeBytes(path.c_str());
        g_freeAt = now;
        g_freeAsked = true;
    }
    return g_free;
}

// With the deleted <path> kept, does a new one of its size fit beside it? Unknown = yes. Hold g_swap.
static bool RoomToHold(const std::string& path) {
    const int64_t need = FileSize(path) + kFreeMargin;
    int64_t room = FreeCard(path, false);
    if (room >= 0 && room < need) room = FreeCard(path, true);  // it may be an old answer
    return room < 0 || room >= need;
}

// Did writing <n> bytes fail for want of space? ENOSPC says so; else only when <n> plus one card cluster is not free: another
// error (no file handle left) must not cost an old save. <room>: free bytes after the failure, -1 = unknown.
static bool CardFull(int64_t room, size_t n, int err) {
    return err == ENOSPC || (err != EIO && room >= 0 && room < (int64_t)n + kCluster);
}

void storage_test::Restart() {
    std::lock_guard<std::mutex> lk(g_swap);
    g_held.clear(); HeldChanged(); g_goneDirs.clear(); g_unread.clear(); g_scanned.clear(); g_freeAsked = false;
}

// Give the set-aside bytes of an unreadable <path> their final name. The first ones are kept, later ones are not. Hold g_swap.
static void KeepUnread(const std::string& path, const char* from) {
    const std::string src = path + from, keep = path + kUnread;
    if (IsFile(keep)) { std::remove(src.c_str()); return; }
    if (std::rename(src.c_str(), keep.c_str()) == 0) GetBackend()->LogLine(("storage: unreadable file kept: " + keep).c_str());
}

// Finish or undo an interrupted swap. False only when <path> is missing, a .fw-bak exists and no rename worked. Hold g_swap.
static bool Recover(const std::string& path) {
    if (IsFile(path)) return true;
    const bool unread = !g_unread.empty() && g_unread.count(path) && IsFile(path + kUbak);
    const std::string bak = path + (unread ? kUbak : kBak);
    if (!IsFile(bak)) return true;
    const std::string tmp = path + kTmp;
    if (IsFile(tmp) && std::rename(tmp.c_str(), path.c_str()) == 0) {
        if (unread) { KeepUnread(path, kUbak); g_unread.erase(path); }
        else std::remove(bak.c_str());
        return true;
    }
    return std::rename(bak.c_str(), path.c_str()) == 0;
}

// Drop the hidden copy of a held delete; an unreadable file's bytes are kept. False = still on the card. Hold g_swap.
static bool DropHeldFile(const std::string& path) {
    const std::string del = path + kDel;
    if (!g_unread.empty() && g_unread.count(path)) KeepUnread(path, kDel);
    else std::remove(del.c_str());
    return !IsFile(del);
}

// The game made <dir> again (or something in it): it and its parents exist for the game. Hold g_swap.
static void FolderBack(std::string dir) {
    while (!g_goneDirs.empty()) {
        g_goneDirs.erase(dir);
        const size_t cut = dir.find_last_of('/');
        if (cut == std::string::npos) return;
        dir.resize(cut);
    }
}

// Only files and folders the game cannot see in <dir>? Fills in their names. Hold g_swap.
static bool HiddenOnly(const std::string& dir, std::vector<std::string>* names, bool* held) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    bool only = true;
    *held = false;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        if (g_goneDirs.count(dir + "/" + n)) *held = true;
        else if (EndsWith(n, kDel) || EndsWith(n, kUnread)) {
            names->push_back(n);
            if (EndsWith(n, kDel) && g_held.count(dir + "/" + n.substr(0, n.size() - std::strlen(kDel)))) *held = true;
        } else only = false;
    }
    closedir(d);
    return only;
}

// Remove a folder the game sees as empty. With held deletes in it, it stays until they are final. Hold g_swap.
static bool RemoveFolder(const std::string& dir) {
    if (g_goneDirs.count(dir)) return false;  // deleted already
    std::vector<std::string> names;
    bool held = false;
    if (HiddenOnly(dir, &names, &held)) {
        if (held) { g_goneDirs.insert(dir); return true; }
        for (const std::string& n : names) std::remove((dir + "/" + n).c_str());
    }
    return std::remove(dir.c_str()) == 0;
}

// Folders whose last held file is gone go too, sub-folders first. Hold g_swap.
static void DropGoneDirs() {
    const std::vector<std::string> dirs(g_goneDirs.rbegin(), g_goneDirs.rend());
    for (const std::string& d : dirs) {
        const auto it = g_held.lower_bound(d + "/");
        if (it != g_held.end() && Under(it->first, d + "/")) continue;
        g_goneDirs.erase(d);
        RemoveFolder(d);
    }
}

// A new <path> is in place: its held delete is final and it is no longer the unreadable file. Hold g_swap.
static void NewFileInPlace(const std::string& path) {
    FolderBack(path);
    auto it = g_held.find(path);
    if (it != g_held.end()) {
        if (DropHeldFile(it->first)) g_held.erase(it);
        else it->second = HeldDelete{NowMs(), false};  // tried again later
        HeldChanged();
    }
    g_unread.erase(path);
}

// Make held deletes under <prefix> final: all of them, or only those older than kHoldMs. True when a file went.
static bool FinishDeletes(const std::string& prefix, bool all) {
    if (g_heldCount.load() == 0) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    const int64_t now = NowMs();
    bool any = false;
    for (auto it = g_held.begin(); it != g_held.end();) {
        const bool due = !it->second.pinned && (all || now - it->second.at >= kHoldMs) && Under(it->first, prefix);
        if (due && DropHeldFile(it->first)) { g_unread.erase(it->first); it = g_held.erase(it); any = true; continue; }
        if (due) it->second.at = now;
        ++it;
    }
    if (any) DropGoneDirs();
    HeldChanged();
    return any;
}

// A replacement of <path> is on its way: keep the old file until it is committed. Hold g_swap.
static void PinHeld(const std::string& path) {
    auto it = g_held.find(path);
    if (it != g_held.end()) { it->second.pinned = true; HeldChanged(); }
}

// The new <path> does not fit beside its own held old file, but would without it: give the old one up, as a delete did before
// holds. False = kept (another error, or it would not help). An unreadable old file goes too: moved aside it frees nothing.
static bool GiveUpOwnHold(const std::string& path, size_t n, int err) {
    std::lock_guard<std::mutex> lk(g_swap);
    const auto it = g_held.find(path);
    if (it == g_held.end()) return false;
    const std::string del = it->first + kDel;
    const int64_t room = FreeCard(path, true);
    if (!CardFull(room, n, err) || (room >= 0 && room + FileSize(del) < (int64_t)n)) return false;
    if (std::remove(del.c_str()) != 0) return false;
    g_unread.erase(path);
    g_held.erase(it);
    HeldChanged();
    GetBackend()->LogLine(("storage: card full, deleted file not kept: " + path).c_str());
    return true;
}

// Make the folder of a file about to be written.
static bool MakeParent(const std::string& path) {
    const size_t cut = path.find_last_of('/');
    if (cut == std::string::npos) return true;
    if (g_heldCount.load() != 0) { std::lock_guard<std::mutex> lk(g_swap); FolderBack(path.substr(0, cut)); }
    return MakeDirs(path.substr(0, cut));
}

// Remember a file that is there but could not be read; a later good read clears it. Hold g_swap.
static void NoteRead(const std::string& path, bool ok) {
    if (ok) { if (!g_unread.empty()) g_unread.erase(path); }
    else if (IsFile(path)) g_unread.insert(path);
}

// Write the complete new data beside the file. *killed: a test stopped it half way. *err: errno of the first failure.
static bool WriteTmp(const std::string& path, const uint8_t* data, size_t n, bool* killed, int* err) {
    const std::string tmp = path + kTmp;
    bool ok = true;
    const auto step = [&](bool good) { if (!good && ok) { ok = false; *err = errno; } };
    errno = 0;
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { *err = errno; return false; }
    if (Killed(1)) { std::fclose(f); *killed = true; return false; }
    step(n == 0 || std::fwrite(data, 1, n, f) == n);
    step(std::fflush(f) == 0);
#ifndef _WIN32
    if (ok) step(fsync(fileno(f)) == 0);  // data on the card before the rename replaces the old file
#endif
    step(std::fclose(f) == 0);
    if (storage_test::failWrite) { errno = 0; step(!storage_test::failWrite(path.c_str())); }
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

static bool AtomicWrite(const std::string& path, const uint8_t* data, size_t n) {
    const std::string tmp = path + kTmp, bak = path + kBak;
    {
        std::lock_guard<std::mutex> lk(g_swap);
        if (!Recover(path)) return false;  // writing a new tmp now would break the invariant
    }
    bool killed = false;
    int err = 0;
    bool ok = WriteTmp(path, data, n, &killed, &err);
    if (!ok && !killed && g_heldCount.load() != 0) {
        // Full card (or not known): other held deletes make room first, this file's own old data only as the last resort.
        int64_t room;
        { std::lock_guard<std::mutex> lk(g_swap); room = FreeCard(path, true); }
        if ((room < 0 || CardFull(room, n, err)) && FinishDeletes("", true)) ok = WriteTmp(path, data, n, &killed, &err);
        if (!ok && !killed && GiveUpOwnHold(path, n, err)) ok = WriteTmp(path, data, n, &killed, &err);
    }
    if (!ok) return false;
    if (Killed(2)) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    if (!IsFile(path)) {  // new file: one rename
        if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
        if (Killed(6)) return false;
        NewFileInPlace(path);
        return true;
    }
    // An unreadable old file moves aside under its own name, so that a kill in the swap does not lose it either.
    const bool unread = !g_unread.empty() && g_unread.count(path);
    if (unread && IsFile(path + kUbak)) KeepUnread(path, kUbak);
    const bool keep = unread && !IsFile(path + kUnread);
    const std::string aside = keep ? path + kUbak : bak;
    std::remove(bak.c_str());  // left by a kill after an earlier swap; <path> is newer
    if (Killed(3)) return false;
    if (std::rename(path.c_str(), aside.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    if (Killed(4)) return false;
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        // Put the old file back. If even that fails, keep both: Recover() sorts it out later.
        if (std::rename(aside.c_str(), path.c_str()) == 0) std::remove(tmp.c_str());
        return false;
    }
    if (Killed(5)) return false;
    if (keep) KeepUnread(path, kUbak);
    else std::remove(bak.c_str());
    NewFileInPlace(path);
    return true;
}

// Delete <path> and its leftovers, helpers first so that no kill point brings an old version back. Hold g_swap.
static bool RemoveWithHelpers(const std::string& path) {
    Recover(path);
    const std::string tmp = path + kTmp, bak = path + kBak, old = path + kOldTmp;
    if (IsFile(old)) std::remove(old.c_str());
    if (IsFile(tmp)) std::remove(tmp.c_str());
    if (Killed(11)) return false;
    if (IsFile(bak) && std::remove(bak.c_str()) != 0) return false;
    if (Killed(12)) return false;
    if (!IsFile(path)) {  // already gone, or a folder
        auto it = g_held.find(path);
        if (it != g_held.end()) { it->second = HeldDelete{NowMs(), false}; HeldChanged(); }  // deleted again: no longer waits for a replacement
        return IsDir(path) ? RemoveFolder(path) : std::remove(path.c_str()) == 0;
    }
    const std::string del = path + kDel;
    if (IsFile(del) && std::remove(del.c_str()) != 0) return false;  // an older version must not come back
    if (g_holdDeletes.load() && RoomToHold(path) && std::rename(path.c_str(), del.c_str()) == 0) {
        g_held[path] = HeldDelete{NowMs(), false};
        HeldChanged();
        return !Killed(13);
    }
    g_unread.erase(path);
    return std::remove(path.c_str()) == 0;
}

static std::vector<std::string> ListFiles(const std::string& dir) {
    std::vector<std::string> out;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        const EntryKind k = EntryKindOf(*e);  // FW: FW-PASS-N6: stat only when the entry does not say
        if (k == EntryKind::File || (k == EntryKind::Unknown && IsFile(dir + "/" + n))) out.push_back(n);
    }
    closedir(d);
    return out;
}

// First open of a container in this run: undo deletes that a kill cut short, drop those whose new file is there. Hold g_swap.
static bool RecoverHelpers(const std::string& dir, int depth) {
    std::vector<std::string> subs, ubaks, dels;
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        const EntryKind k = EntryKindOf(*e);
        if (k == EntryKind::Dir || (k == EntryKind::Unknown && IsDir(dir + "/" + n))) subs.push_back(dir + "/" + n);
        else if (EndsWith(n, kUbak)) ubaks.push_back(dir + "/" + n.substr(0, n.size() - std::strlen(kUbak)));
        else if (EndsWith(n, kDel)) dels.push_back(dir + "/" + n.substr(0, n.size() - std::strlen(kDel)));
    }
    closedir(d);
    bool ok = true;
    for (const std::string& p : ubaks) {
        g_unread.insert(p);
        ok = Recover(p) && ok;
        if (IsFile(p) && IsFile(p + kUbak)) { KeepUnread(p, kUbak); g_unread.erase(p); }
    }
    for (const std::string& p : dels) {
        if (g_held.count(p)) continue;  // deleted in this run
        const std::string del = p + kDel;
        if (!Recover(p)) { ok = false; continue; }
        if (IsFile(p)) { std::remove(del.c_str()); continue; }
        if (std::rename(del.c_str(), p.c_str()) == 0) GetBackend()->LogLine(("storage: unfinished delete undone: " + p).c_str());
        else ok = false;
    }
    if (depth < 16) for (const std::string& s : subs) ok = RecoverHelpers(s, depth + 1) && ok;
    return ok;
}

// FW: optional background save writer (switch StorageDevice::SetAsyncWrites, default off = old synchronous behaviour).
// Every other storage call waits for queued writes first, so reads always see the newest data; failures are counted.
namespace {
struct AsyncJob { std::string path; std::vector<uint8_t> data; };  // empty path: finish the held deletes that are due
std::atomic<bool> g_finishQueued{false};
struct AsyncWriter {
    std::mutex m;
    detail::WakePoint cv, idle;
    std::deque<AsyncJob> q;
    std::thread th;  // only used when the pthread calls are not linked
    pthread_t pth;
    bool pthOn = false, busy = false, quit = false;
    std::atomic<int> pending{0};
    uint64_t pushed = 0, done = 0;  // jobs ever queued / finished, in queue order; guarded by m
    std::atomic<int> failures{0};
    std::string lastFailed;  // FW: FW-SAVE-FSYNC: guarded by m
    std::atomic<bool> on{false};
    void run() {
        std::unique_lock<std::mutex> lk(m);
        for (;;) {
            cv.wait(lk, [&] { return quit || !q.empty(); });
            if (q.empty()) return;
            AsyncJob j = std::move(q.front()); q.pop_front(); busy = true;
            lk.unlock();
            bool ok = true;
            if (j.path.empty()) { FinishDeletes("", false); g_finishQueued = false; }
            else ok = AtomicWrite(j.path, j.data.data(), j.data.size());
            lk.lock();
            if (!ok) { lastFailed = j.path; failures++; }  // FW: FW-SAVE-FSYNC: path first, so a seen count has its path
            busy = false; pending--; done++;
            idle.notify_all();
        }
    }
    static void* entry(void* p) { static_cast<AsyncWriter*>(p)->run(); return nullptr; }
    void start() {  // 256 KB stack; std::thread gets 32 KB on the Vita
        if (pthread_create && pthread_join && pthread_attr_init && pthread_attr_setstacksize && pthread_attr_destroy) {
            pthread_attr_t a;
            pthread_attr_init(&a);
            pthread_attr_setstacksize(&a, 256 * 1024);
            pthOn = pthread_create(&pth, &a, &entry, this) == 0;
            pthread_attr_destroy(&a);
        }
        if (!pthOn) th = std::thread([this] { run(); });
    }
    void push(const std::string& path, const uint8_t* d, size_t n) {
        std::lock_guard<std::mutex> lk(m);
        if (!pthOn && !th.joinable()) start();
        q.push_back(AsyncJob{path, std::vector<uint8_t>(d, d + n)});
        pending++; pushed++;
        cv.notify_all();
    }
    bool finishDeletes() {  // false: no thread is running
        std::lock_guard<std::mutex> lk(m);
        if (!pthOn && !th.joinable()) return false;
        g_finishQueued = true;
        q.push_back(AsyncJob{});
        pending++; pushed++;
        cv.notify_all();
        return true;
    }
    // Until the saves queued before this call are on the card. Not "until the queue is empty": a thread that keeps saving would
    // hold every reader up for ever.
    void wait() {
        if (pending.load() == 0) return;
        std::unique_lock<std::mutex> lk(m);
        const uint64_t mine = pushed;
        idle.wait(lk, [&] { return done >= mine; });
    }
    void waitEmpty() {
        std::unique_lock<std::mutex> lk(m);
        idle.wait(lk, [&] { return q.empty() && !busy; });
    }
    ~AsyncWriter() {
        { std::lock_guard<std::mutex> lk(m); quit = true; cv.notify_all(); }
        if (pthOn) pthread_join(pth, nullptr);
        if (th.joinable()) th.join();
    }
};
AsyncWriter& AW() { static AsyncWriter w; return w; }
}  // namespace

static bool CommitWrite(const std::string& path, const uint8_t* data, size_t n) {
    if (g_heldCount.load() != 0) {
        { std::lock_guard<std::mutex> lk(g_swap); PinHeld(path); }  // first, so that its own 3 s cannot end before the commit
        FinishDeletes("", false);
    }
    AsyncWriter& w = AW();
    if (!w.on.load()) return AtomicWrite(path, data, n);
    w.push(path, data, n);
    return true;
}
static void WaitWrites() { AW().wait(); }

static bool ReadFileAll(const std::string& path, std::vector<uint8_t>* out) {
    if (storage_test::failRead && storage_test::failRead(path.c_str())) return false;
    LoadStep step(xk::LoadTimer::kRead);  // FW: perf
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) setvbuf(f, nullptr, _IONBF, 0);
    if (!f) return false;
    out->clear();
    if (std::fseek(f, 0, SEEK_END) == 0) {  // FW: single fread when the size is known
        const long sz = std::ftell(f);
        if (sz > 0 && std::fseek(f, 0, SEEK_SET) == 0) {
            out->resize((size_t)sz);
            const size_t got = std::fread(out->data(), 1, (size_t)sz, f);
            out->resize(got);
            const bool good = !std::ferror(f) && got == (size_t)sz;  // FW: short read = failure (N4)
            if (!good) out->clear();
            std::fclose(f);
            load::Files(1, got);
            return good;
        }
        std::fseek(f, 0, SEEK_SET);
    }
    uint8_t buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
    bool ok = !std::ferror(f);
    std::fclose(f);
    load::Files(1, out->size());
    return ok;
}

int64_t StorageStream::Read(void* dst, int64_t n) {
    if (!open_ || n <= 0 || pos_ >= (int64_t)data_.size()) return 0;
    if (pos_ + n > (int64_t)data_.size()) n = (int64_t)data_.size() - pos_;
    std::memcpy(dst, data_.data() + pos_, (size_t)n);
    pos_ += n;
    return n;
}

bool StorageStream::Write(const void* src, int64_t n) {
    if (!open_ || !writable_ || n < 0) return false;
    if (pos_ + n > (int64_t)data_.size()) data_.resize((size_t)(pos_ + n), 0);
    if (n) std::memcpy(data_.data() + pos_, src, (size_t)n);
    pos_ += n;
    dirty_ = true;
    return true;
}

bool StorageStream::Flush() {
    if (!open_ || !writable_ || !dirty_) return true;
    if (!CommitWrite(path_, data_.data(), data_.size())) return false;
    dirty_ = false;
    return true;
}

bool StorageStream::Close() {
    if (!open_) return true;
    bool ok = Flush();
    open_ = false;
    return ok;
}

std::string StorageContainer::Path(const std::string& file) const {
    if (!valid_ || !SafeName(file)) return std::string();
    const std::string rel = CleanPath(file);
    if (IsHelper(rel) && !EndsWith(rel, kOldTmp)) return std::string();
    return root_ + "/" + dir_ + "/" + (rel.empty() ? "." : rel);
}

void StorageContainer::Dispose() {
    if (valid_) FinishDeletes(root_ + "/" + dir_ + "/", true);
    valid_ = false;
}

bool StorageContainer::FileExists(const std::string& f) const {
    WaitWrites();
    FinishDeletes("", false);
    std::string p = Path(f);
    if (p.empty()) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    Recover(p);
    return IsFile(p);
}
bool StorageContainer::DirectoryExists(const std::string& d) const {
    WaitWrites();
    FinishDeletes("", false);
    std::string p = Path(d);
    if (p.empty()) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    return !g_goneDirs.count(p) && IsDir(p);
}
bool StorageContainer::CreateDirectory(const std::string& d) {
    std::string p = Path(d);
    if (p.empty()) return false;
    if (g_heldCount.load() != 0) { std::lock_guard<std::mutex> lk(g_swap); FolderBack(p); }
    return MakeDirs(p);
}
bool StorageContainer::DeleteFile(const std::string& f) {
    WaitWrites();
    FinishDeletes("", false);
    std::string p = Path(f);
    if (p.empty() || CleanPath(f).empty()) return false;  // "." is the container itself
    std::lock_guard<std::mutex> lk(g_swap);
    return RemoveWithHelpers(p);
}

// '*' = any run of characters, '?' = exactly one.
static bool Wildcard(const char* p, const char* s) {
    const char* star = nullptr;
    const char* resume = nullptr;
    while (*s) {
        if (*p == '*') { star = p++; resume = s; }
        else if (*p == '?' || *p == *s) { ++p; ++s; }
        else if (star) { p = star + 1; s = ++resume; }
        else return false;
    }
    while (*p == '*') ++p;
    return !*p;
}

std::vector<std::string> StorageContainer::GetFileNames(const std::string& pattern) const {
    WaitWrites();
    FinishDeletes("", false);
    std::vector<std::string> out;
    if (!valid_) return out;
    // A folder part ("Maps\000001\header*", "Maps/") lists that folder; results keep it as a prefix, with '/'.
    std::string pat = pattern, prefix, dir = root_ + "/" + dir_;
    for (char& c : pat) if (c == '\\') c = '/';
    const size_t cut = pat.find_last_of('/');
    if (cut != std::string::npos) {
        const std::string folder = pat.substr(0, cut);
        if (!SafeName(folder)) return out;
        const std::string rel = CleanPath(folder);
        if (!rel.empty()) dir += "/" + rel;
        prefix = pat.substr(0, cut + 1);
        pat.erase(0, cut + 1);
        if (pat.empty()) pat = "*";
    }
    const bool all = pat == "*" || pat == "*.*";
    std::lock_guard<std::mutex> lk(g_swap);
    std::vector<std::string> names = ListFiles(dir);
    bool recovered = false;
    for (const std::string& n : names)  // recover first: renaming during readdir is unspecified
        if (EndsWith(n, kBak) || EndsWith(n, kUbak)) { Recover(dir + "/" + n.substr(0, n.rfind(".fw-"))); recovered = true; }
    if (recovered) names = ListFiles(dir);  // FW: N6. list once unless a recovery changed the folder
    for (const std::string& n : names) {
        if (IsHelper(n)) continue;
        if (all || Wildcard(pat.c_str(), n.c_str())) out.push_back(prefix + n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

StorageStream* StorageContainer::OpenFile(const std::string& file, FileMode mode) {
    WaitWrites();
    std::string p = Path(file);
    if (p.empty()) return nullptr;
    if (!MakeParent(p)) return nullptr;
    if (g_heldCount.load() != 0) {
        if (mode != FileMode::Open && mode != FileMode::Truncate) {  // the stream commits on Close: until then the old file stays
            std::lock_guard<std::mutex> lk(g_swap);
            PinHeld(p);
        }
        FinishDeletes("", false);
    }
    std::lock_guard<std::mutex> lk(g_swap);
    if (!Recover(p)) return nullptr;  // old data exists but cannot be restored: do not pretend the file is new
    bool exists = IsFile(p);
    if (mode == FileMode::CreateNew && exists) return nullptr;
    if ((mode == FileMode::Open || mode == FileMode::Truncate) && !exists) return nullptr;
    StorageStream* s = new StorageStream();
    s->path_ = p;
    s->open_ = true;
    s->writable_ = true;  // XNA containers are read/write; reading a file opened with any mode is allowed
    if (exists && (mode == FileMode::Open || mode == FileMode::OpenOrCreate || mode == FileMode::Append)) {
        const bool ok = ReadFileAll(p, &s->data_);
        NoteRead(p, ok);
        if (!ok) { delete s; return nullptr; }
        if (mode == FileMode::Append) s->pos_ = (int64_t)s->data_.size();
    } else {
        s->dirty_ = true;  // Create / Truncate / new file: commit an empty file even if nothing is written
    }
    return s;
}

bool StorageContainer::WriteAllBytes(const std::string& f, const void* data, int64_t n) {
    std::string p = Path(f);
    if (p.empty() || n < 0) return false;
    if (!MakeParent(p)) return false;
    return CommitWrite(p, (const uint8_t*)data, (size_t)n);
}

bool StorageContainer::ReadAllBytes(const std::string& f, std::vector<uint8_t>* out) const {
    WaitWrites();
    FinishDeletes("", false);
    std::string p = Path(f);
    if (p.empty()) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    Recover(p);
    const bool ok = ReadFileAll(p, out);
    NoteRead(p, ok);
    return ok;
}

void StorageDevice::SetRoot(const std::string& dir) {
    const bool abs = !dir.empty() && (dir[0] == '/' || dir[0] == '\\');
    root_ = (abs ? "/" : "") + CleanPath(dir);
    if (root_.empty() && !dir.empty()) root_ = ".";
}
const std::string& StorageDevice::Root() { return root_; }
bool StorageDevice::IsConnected() { return MakeDirs(root_); }

StorageContainer StorageDevice::OpenContainer(const std::string& name) {
    StorageContainer c;
    if (!SafeName(name) || name.find_first_of("/\\") != std::string::npos) return c;
    c.root_ = root_;
    c.dir_ = name;
    const std::string dir = root_ + "/" + name;
    c.valid_ = MakeDirs(dir);
    FinishDeletes("", false);
    std::lock_guard<std::mutex> lk(g_swap);
    if (c.valid_ && !g_scanned.count(dir) && RecoverHelpers(dir, 0)) g_scanned.insert(dir);
    return c;
}

void StorageDevice::SetAsyncWrites(bool on) { if (!on) AW().waitEmpty(); AW().on = on; }
bool StorageDevice::AsyncWrites() { return AW().on.load(); }
void StorageDevice::FlushPending() { WaitWrites(); FinishDeletes("", true); }
void StorageDevice::SetHoldDeletes(bool on) { g_holdDeletes = on; if (!on) FinishDeletes("", true); }
bool StorageDevice::HoldDeletes() { return g_holdDeletes.load(); }
void StorageDevice::HeldDeletesTick() {
    if (g_heldCount.load(std::memory_order_relaxed) == 0) return;
    if (g_finishQueued.load() || NowMs() < g_nextDue.load()) return;  // no lock: the writer thread may hold it for a card access
    if (!AW().finishDeletes()) FinishDeletes("", false);
}
int StorageDevice::AsyncFailures() { return AW().failures.load(); }
std::string StorageDevice::AsyncLastFailedPath() {  // FW: FW-SAVE-FSYNC
    AsyncWriter& w = AW();
    std::lock_guard<std::mutex> lk(w.m);
    return w.lastFailed;
}

// FW: N5: delete a folder with its sub-folders (depth capped); false when anything is left behind. Hold g_swap.
static bool RemoveTree(const std::string& dir, int depth) {
    bool ok = true;
    if (depth < 8) {
        std::vector<std::string> subs;
        if (DIR* d = opendir(dir.c_str())) {
            while (dirent* e = readdir(d)) {
                const std::string n = e->d_name;
                if (n == "." || n == "..") continue;
                const EntryKind k = EntryKindOf(*e);
                if (k == EntryKind::Dir || (k == EntryKind::Unknown && IsDir(dir + "/" + n))) subs.push_back(n);
            }
            closedir(d);
        }
        for (const std::string& n : subs) ok = RemoveTree(dir + "/" + n, depth + 1) && ok;
    }
    const std::vector<std::string> files = ListFiles(dir);
    for (int pass = 0; pass < 2; pass++)  // helpers first, as in RemoveWithHelpers
        for (const std::string& n : files)
            if (IsHelper(n) == (pass == 0)) ok = std::remove((dir + "/" + n).c_str()) == 0 && ok;
    return rmdir(dir.c_str()) == 0 && ok;
}

bool StorageDevice::DeleteContainer(const std::string& name) {
    WaitWrites();
    StorageContainer c = OpenContainer(name);
    if (!c.valid_) return false;
    const std::string dir = root_ + "/" + name;
    std::lock_guard<std::mutex> lk(g_swap);
    const bool ok = RemoveTree(dir, 0);
    const std::string prefix = dir + "/";
    for (auto it = g_held.begin(); it != g_held.end();)
        it = Under(it->first, prefix) && !IsFile(it->first + kDel) ? g_held.erase(it) : std::next(it);
    for (auto it = g_unread.begin(); it != g_unread.end();)
        it = Under(*it, prefix) && !IsFile(*it) ? g_unread.erase(it) : std::next(it);
    for (auto it = g_goneDirs.begin(); it != g_goneDirs.end();)
        it = Under(*it, prefix) && !IsDir(*it) ? g_goneDirs.erase(it) : std::next(it);
    HeldChanged();
    return ok;
}

}  // namespace xna
