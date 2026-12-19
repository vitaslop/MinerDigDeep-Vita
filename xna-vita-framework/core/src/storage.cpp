// FW: storage. See xna/storage.h.
#include <xna/storage.h>
// FW: BME2-SAVE-STACK: weak, so a game that links storage.o without pthread still links (see content_preload.h)
#include <pthread.h>
#pragma weak pthread_create
#pragma weak pthread_join
#pragma weak pthread_attr_init
#pragma weak pthread_attr_setstacksize
#pragma weak pthread_attr_destroy
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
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

static bool IsDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
static bool IsFile(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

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

static bool EndsWith(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
}

namespace storage_test {
// Host tests only (not in the public header): returning true at a step abandons the operation there, like a kill.
bool (*killAt)(int step) = nullptr;
}
static bool Killed(int step) { return storage_test::killAt && storage_test::killAt(step); }

// Guards every look at or change of a target / helper set (not the long tmp write), so a reader on another thread
// never "recovers" a swap that is still in progress.
static std::mutex g_swap;

// Finish or undo an interrupted swap. False only when <path> is missing, a .fw-bak exists and no rename worked. Hold g_swap.
static bool Recover(const std::string& path) {
    if (IsFile(path)) return true;
    const std::string bak = path + kBak;
    if (!IsFile(bak)) return true;
    const std::string tmp = path + kTmp;
    if (IsFile(tmp) && std::rename(tmp.c_str(), path.c_str()) == 0) { std::remove(bak.c_str()); return true; }
    return std::rename(bak.c_str(), path.c_str()) == 0;
}

static bool AtomicWrite(const std::string& path, const uint8_t* data, size_t n) {
    const std::string tmp = path + kTmp, bak = path + kBak;
    {
        std::lock_guard<std::mutex> lk(g_swap);
        if (!Recover(path)) return false;  // writing a new tmp now would break the invariant
    }
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    if (Killed(1)) { std::fclose(f); return false; }
    bool ok = n == 0 || std::fwrite(data, 1, n, f) == n;
    ok = (std::fflush(f) == 0) && ok;
#ifndef _WIN32
    ok = ok && fsync(fileno(f)) == 0;  // data on the card before the rename replaces the old file
#endif
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    if (Killed(2)) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    if (!IsFile(path)) {  // new file: one rename
        if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
        return true;
    }
    std::remove(bak.c_str());  // left by a kill after an earlier swap; <path> is newer
    if (Killed(3)) return false;
    if (std::rename(path.c_str(), bak.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    if (Killed(4)) return false;
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        // Put the old file back. If even that fails, keep both: Recover() sorts it out later.
        if (std::rename(bak.c_str(), path.c_str()) == 0) std::remove(tmp.c_str());
        return false;
    }
    if (Killed(5)) return false;
    std::remove(bak.c_str());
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
    return std::remove(path.c_str()) == 0;
}

static std::vector<std::string> ListFiles(const std::string& dir) {
    std::vector<std::string> out;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (IsFile(dir + "/" + n)) out.push_back(n);
    }
    closedir(d);
    return out;
}

// FW: optional background save writer (switch StorageDevice::SetAsyncWrites, default off = old synchronous behaviour).
// Every other storage call waits for queued writes first, so reads always see the newest data; failures are counted.
namespace {
struct AsyncJob { std::string path; std::vector<uint8_t> data; };
struct AsyncWriter {
    std::mutex m;
    std::condition_variable cv, idle;
    std::deque<AsyncJob> q;
    std::thread th;  // only used when the pthread calls are not linked
    pthread_t pth;
    bool pthOn = false, busy = false, quit = false;
    std::atomic<int> pending{0};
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
            const bool ok = AtomicWrite(j.path, j.data.data(), j.data.size());
            lk.lock();
            if (!ok) { lastFailed = j.path; failures++; }  // FW: FW-SAVE-FSYNC: path first, so a seen count has its path
            busy = false; pending--;
            if (q.empty()) idle.notify_all();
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
        pending++;
        cv.notify_one();
    }
    void wait() {
        if (pending.load() == 0) return;
        std::unique_lock<std::mutex> lk(m);
        idle.wait(lk, [&] { return q.empty() && !busy; });
    }
    ~AsyncWriter() {
        { std::lock_guard<std::mutex> lk(m); quit = true; }
        cv.notify_all();
        if (pthOn) pthread_join(pth, nullptr);
        if (th.joinable()) th.join();
    }
};
AsyncWriter& AW() { static AsyncWriter w; return w; }
}  // namespace

static bool CommitWrite(const std::string& path, const uint8_t* data, size_t n) {
    AsyncWriter& w = AW();
    if (!w.on.load()) return AtomicWrite(path, data, n);
    w.push(path, data, n);
    return true;
}
static void WaitWrites() { AW().wait(); }

static bool ReadFileAll(const std::string& path, std::vector<uint8_t>* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) setvbuf(f, nullptr, _IONBF, 0);
    if (!f) return false;
    out->clear();
    if (std::fseek(f, 0, SEEK_END) == 0) {  // FW: single fread when the size is known
        const long sz = std::ftell(f);
        if (sz > 0 && std::fseek(f, 0, SEEK_SET) == 0) {
            out->resize((size_t)sz);
            out->resize(std::fread(out->data(), 1, (size_t)sz, f));
            const bool good = !std::ferror(f);
            std::fclose(f);
            return good;
        }
        std::fseek(f, 0, SEEK_SET);
    }
    uint8_t buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
    bool ok = !std::ferror(f);
    std::fclose(f);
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
    if (!valid_ || !SafeName(file) || EndsWith(file, kTmp) || EndsWith(file, kBak)) return std::string();
    return root_ + "/" + dir_ + "/" + file;
}

bool StorageContainer::FileExists(const std::string& f) const {
    WaitWrites();
    std::string p = Path(f);
    if (p.empty()) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    Recover(p);
    return IsFile(p);
}
bool StorageContainer::DirectoryExists(const std::string& d) const { WaitWrites(); std::string p = Path(d); return !p.empty() && IsDir(p); }
bool StorageContainer::CreateDirectory(const std::string& d) { std::string p = Path(d); return !p.empty() && MakeDirs(p); }
bool StorageContainer::DeleteFile(const std::string& f) {
    WaitWrites();
    std::string p = Path(f);
    if (p.empty()) return false;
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
    std::vector<std::string> out;
    if (!valid_) return out;
    // A folder part ("Maps\000001\header*", "Maps/") lists that folder; results keep it as a prefix, with '/'.
    std::string pat = pattern, prefix, dir = root_ + "/" + dir_;
    for (char& c : pat) if (c == '\\') c = '/';
    const size_t cut = pat.find_last_of('/');
    if (cut != std::string::npos) {
        const std::string folder = pat.substr(0, cut);
        if (!SafeName(folder)) return out;
        dir += "/" + folder;
        prefix = pat.substr(0, cut + 1);
        pat.erase(0, cut + 1);
        if (pat.empty()) pat = "*";
    }
    const bool all = pat == "*" || pat == "*.*";
    std::lock_guard<std::mutex> lk(g_swap);
    for (const std::string& n : ListFiles(dir))  // recover first: renaming during readdir is unspecified
        if (EndsWith(n, kBak)) Recover(dir + "/" + n.substr(0, n.size() - std::strlen(kBak)));
    for (const std::string& n : ListFiles(dir)) {
        if (EndsWith(n, kTmp) || EndsWith(n, kBak) || EndsWith(n, kOldTmp)) continue;  // helper files
        if (all || Wildcard(pat.c_str(), n.c_str())) out.push_back(prefix + n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

StorageStream* StorageContainer::OpenFile(const std::string& file, FileMode mode) {
    WaitWrites();
    std::string p = Path(file);
    if (p.empty()) return nullptr;
    size_t cut = p.find_last_of('/');
    if (cut != std::string::npos && !MakeDirs(p.substr(0, cut))) return nullptr;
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
        if (!ReadFileAll(p, &s->data_)) { delete s; return nullptr; }
        if (mode == FileMode::Append) s->pos_ = (int64_t)s->data_.size();
    } else {
        s->dirty_ = true;  // Create / Truncate / new file: commit an empty file even if nothing is written
    }
    return s;
}

bool StorageContainer::WriteAllBytes(const std::string& f, const void* data, int64_t n) {
    std::string p = Path(f);
    if (p.empty() || n < 0) return false;
    size_t cut = p.find_last_of('/');
    if (cut != std::string::npos && !MakeDirs(p.substr(0, cut))) return false;
    return CommitWrite(p, (const uint8_t*)data, (size_t)n);
}

bool StorageContainer::ReadAllBytes(const std::string& f, std::vector<uint8_t>* out) const {
    WaitWrites();
    std::string p = Path(f);
    if (p.empty()) return false;
    std::lock_guard<std::mutex> lk(g_swap);
    Recover(p);
    return ReadFileAll(p, out);
}

void StorageDevice::SetRoot(const std::string& dir) {
    root_ = dir;
    while (root_.size() > 1 && (root_.back() == '/' || root_.back() == '\\')) root_.pop_back();
}
const std::string& StorageDevice::Root() { return root_; }
bool StorageDevice::IsConnected() { return MakeDirs(root_); }

StorageContainer StorageDevice::OpenContainer(const std::string& name) {
    StorageContainer c;
    if (!SafeName(name) || name.find_first_of("/\\") != std::string::npos) return c;
    c.root_ = root_;
    c.dir_ = name;
    c.valid_ = MakeDirs(root_ + "/" + name);
    return c;
}

void StorageDevice::SetAsyncWrites(bool on) { if (!on) WaitWrites(); AW().on = on; }
bool StorageDevice::AsyncWrites() { return AW().on.load(); }
void StorageDevice::FlushPending() { WaitWrites(); }
int StorageDevice::AsyncFailures() { return AW().failures.load(); }
std::string StorageDevice::AsyncLastFailedPath() {  // FW: FW-SAVE-FSYNC
    AsyncWriter& w = AW();
    std::lock_guard<std::mutex> lk(w.m);
    return w.lastFailed;
}

bool StorageDevice::DeleteContainer(const std::string& name) {
    WaitWrites();
    StorageContainer c = OpenContainer(name);
    if (!c.valid_) return false;
    const std::string dir = root_ + "/" + name;
    {
        std::lock_guard<std::mutex> lk(g_swap);
        const std::vector<std::string> files = ListFiles(dir);
        for (int pass = 0; pass < 2; pass++)  // helpers first, as in RemoveWithHelpers
            for (const std::string& n : files)
                if ((EndsWith(n, kTmp) || EndsWith(n, kBak) || EndsWith(n, kOldTmp)) == (pass == 0)) std::remove((dir + "/" + n).c_str());
    }
    return rmdir(dir.c_str()) == 0;
}

}  // namespace xna
