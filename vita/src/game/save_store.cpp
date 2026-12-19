#include "save_store.h"
#include "../safe_file.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include <deque>
#include <map>
#include <chrono>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#else
#include <pthread.h>
#endif

namespace mdd {

// FW: L2h save timing: per-part microseconds of the last save_encode (serialise / compress), logged with the write.
static SaveTiming g_lastEncode;
static void (*g_logger)(const char*) = 0;
void save_store_set_logger(void (*fn)(const char*)) { g_logger = fn; }
SaveTiming save_last_encode_timing() { return g_lastEncode; }
static unsigned long long now_us() {
    return (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- codec ----
bool deflate_raw(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    z_stream z;
    memset(&z, 0, sizeof z);
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
    out.resize(deflateBound(&z, (uLong)size) + 16);
    z.next_in = (Bytef*)data;
    z.avail_in = (uInt)size;
    z.next_out = &out[0];
    z.avail_out = (uInt)out.size();
    int rc = deflate(&z, Z_FINISH);
    size_t produced = out.size() - z.avail_out;
    deflateEnd(&z);
    if (rc != Z_STREAM_END) return false;
    out.resize(produced);
    return true;
}

bool inflate_raw(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit2(&z, -15) != Z_OK) return false;
    out.clear();
    z.next_in = (Bytef*)data;
    z.avail_in = (uInt)size;
    uint8_t chunk[16384];
    int rc;
    do {
        z.next_out = chunk;
        z.avail_out = sizeof chunk;
        rc = inflate(&z, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) { inflateEnd(&z); return false; }
        out.insert(out.end(), chunk, chunk + (sizeof chunk - z.avail_out));
    } while (rc != Z_STREAM_END && (z.avail_in > 0 || z.avail_out == 0));
    inflateEnd(&z);
    // DeflateStream stops quietly at the end of the input; a truncated stream just yields what it decoded.
    return true;
}

bool save_encode(const SessionStorage& ss, std::vector<uint8_t>& content, std::vector<uint8_t>& summary) {
    const unsigned long long t0 = now_us();
    ByteWriter w;
    session_write(ss, w);
    const unsigned long long t1 = now_us();
    bool okc = deflate_raw(&w.buf[0], w.buf.size(), content);
    g_lastEncode.serialiseUs = (unsigned)(t1 - t0);
    g_lastEncode.compressUs = (unsigned)(now_us() - t1);
    g_lastEncode.rawBytes = (unsigned)w.buf.size();
    if (!okc || content.empty()) return false;
    SaveSummary s;
    summary_from_session(ss, &s);
    ByteWriter sw;
    summary_write(s, sw);
    summary.swap(sw.buf);
    return true;
}

bool save_encode_raw(const SessionStorage& ss, std::vector<uint8_t>& raw, std::vector<uint8_t>& summary) {
    const unsigned long long t0 = now_us();
    ByteWriter w;
    session_write(ss, w);
    g_lastEncode.serialiseUs = (unsigned)(now_us() - t0);
    g_lastEncode.compressUs = 0;
    g_lastEncode.rawBytes = (unsigned)w.buf.size();
    if (w.buf.empty()) return false;
    SaveSummary s;
    summary_from_session(ss, &s);
    ByteWriter sw;
    summary_write(s, sw);
    summary.swap(sw.buf);
    raw.swap(w.buf);
    return true;
}

bool SaveStore::WriteSaveRaw(uint32_t id, std::vector<uint8_t>& raw, const std::vector<uint8_t>& summary, bool knownGood) {
    std::vector<uint8_t> content;
    if (raw.empty() || !deflate_raw(&raw[0], raw.size(), content) || content.empty()) return false;
    return WriteSave(id, content, summary, knownGood);
}

bool save_decode(const std::vector<uint8_t>& content, SessionStorage& ss, std::string* err) {
    std::vector<uint8_t> raw;
    if (content.empty() || !inflate_raw(&content[0], content.size(), raw)) {
        if (err) *err = "inflate failed";
        return false;
    }
    if (raw.empty()) {
        if (err) *err = "Failed to read session data: no data";
        return false;
    }
    return session_read(ss, &raw[0], raw.size(), err);
}

// GAME: S2/S3 load into a copy, so the live session changes only when a save decodes completely; else try table e
SaveLoadResult save_load_session(SaveStore& store, uint32_t id, SessionStorage& live, std::string* err) {
    std::string why;
    for (int knownGood = 0; knownGood < 2; knownGood++) {
        std::vector<uint8_t> content;
        std::string e;
        SessionStorage tmp = live;   // old-version reads keep some previous values, so start from the live ones
        if (!store.ReadContent(id, knownGood != 0, content)) e = "no data";
        else if (save_decode(content, tmp, &e)) {
            if (tmp.worldTileData.size() == (size_t)WORLD_CELLS && tmp.worldTileDamage.size() == (size_t)WORLD_CELLS) {
                live = tmp;
                if (err) *err = why;
                return knownGood ? SAVE_LOAD_BACKUP : SAVE_LOAD_OK;
            }
            e = "wrong world size";
        }
        why += std::string(why.empty() ? "" : "; ") + (knownGood ? "backup: " : "main: ") + e;
    }
    if (err) *err = why;
    return SAVE_LOAD_FAILED;
}

bool save_next_id(const std::vector<SaveSlotInfo>& saves, uint32_t* id) {
    *id = saves.empty() ? 1u : saves.back().id + 1;
    return saves.size() <= 100;
}

// ---- folder backend ----
namespace {

bool read_exact(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    uint8_t buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    bool ok = !ferror(f);
    fclose(f);
    return ok;
}

// FW: power-loss tolerant replace where rename cannot overwrite: <path>.new exists only once complete and synced,
// so readers take it first; <path> is removed only while that newer copy exists.
bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    return read_exact(path + ".new", out) || read_exact(path, out);
}

bool file_present(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

bool promote_new(const std::string& path) {
    const std::string done = path + ".new";
    remove(path.c_str());
    return rename(done.c_str(), path.c_str()) == 0;
}

bool write_file(const std::string& path, const uint8_t* data, size_t size) {
    const std::string tmp = path + ".tmp", done = path + ".new";
    // finish an interrupted replace first: that .new is the current data and must not be overwritten
    if (file_present(done) && !promote_new(path)) return false;
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = (size == 0 || fwrite(data, 1, size, f) == size);
    ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp.c_str(), done.c_str()) != 0) { remove(tmp.c_str()); return false; }
    return promote_new(path);
}

bool write_text(const std::string& path, const std::string& s) {
    return write_file(path, (const uint8_t*)s.data(), s.size());
}

// "key\tvalue\n" lines (keys and values must not contain tabs or newlines).
// FW: *failed = the file is there but could not be read: the caller must not rewrite it from this (empty) map
std::map<std::string, std::string> read_kv(const std::string& path, bool* failed = 0) {
    std::map<std::string, std::string> kv;
    std::string s;
    const safefile::Status st = safefile::read(path, s);
    if (failed) *failed = st == safefile::FAILED;
    if (st == safefile::FAILED && g_logger) g_logger(("save store: cannot read " + path).c_str());
    if (st != safefile::OK) return kv;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) nl = s.size();
        std::string line = s.substr(pos, nl - pos);
        size_t tab = line.find('\t');
        if (tab != std::string::npos) kv[line.substr(0, tab)] = line.substr(tab + 1);
        pos = nl + 1;
    }
    return kv;
}

bool write_kv(const std::string& path, const std::map<std::string, std::string>& kv) {
    std::string s;
    for (std::map<std::string, std::string>::const_iterator it = kv.begin(); it != kv.end(); ++it)
        s += it->first + "\t" + it->second + "\n";
    return write_text(path, s);
}

std::string itos(long long v) {
    char b[32];
    snprintf(b, sizeof b, "%lld", v);
    return b;
}

class FileSaveStore : public SaveStore {
public:
    explicit FileSaveStore(const std::string& dir) : dir_(dir) {}

    // index.txt: "<id>\t<deleted>" per save, the order of table c (by key).
    bool ListSaves(std::vector<SaveSlotInfo>& out) {
        out.clear();
        std::map<long long, int> idx = index();
        for (std::map<long long, int>::const_iterator it = idx.begin(); it != idx.end(); ++it) {
            if (it->second != 0) continue;
            if (out.size() > 100) break;
            SaveSlotInfo info;
            info.id = (uint32_t)it->first;
            std::vector<uint8_t> sum;
            if (read_file(path("c_", info.id, ".sum"), sum) && !sum.empty())
                info.hasSummary = summary_read(&sum[0], sum.size(), &info.summary);
            out.push_back(info);
        }
        return true;
    }
    bool ReadContent(uint32_t id, bool knownGood, std::vector<uint8_t>& content) {
        return read_file(path(knownGood ? "e_" : "c_", id, ".bin"), content);
    }
    bool WriteSave(uint32_t id, const std::vector<uint8_t>& content, const std::vector<uint8_t>& summary,
                   bool knownGood) {
        if (!write_file(path("c_", id, ".bin"), content.empty() ? 0 : &content[0], content.size())) return false;
        if (!write_file(path("c_", id, ".sum"), summary.empty() ? 0 : &summary[0], summary.size())) return false;
        bool failed = false;
        std::map<long long, int> idx = index(&failed);
        idx[id] = 0;
        if (!failed && !write_index(idx)) return false;
        if (knownGood && !write_file(path("e_", id, ".bin"), content.empty() ? 0 : &content[0], content.size()))
            return false;
        return !failed;
    }
    bool DeleteSave(uint32_t id) {
        bool failed = false;
        std::map<long long, int> idx = index(&failed);
        if (failed) return false;
        if (idx.find(id) == idx.end()) return true; // UPDATE of no row
        idx[id] = 1;
        return write_index(idx);
    }
    bool GetMiscInt(const char* key, int32_t* value) {
        std::map<std::string, std::string> kv = read_kv(dir_ + "/misc.txt");
        std::map<std::string, std::string>::const_iterator it = kv.find(key);
        if (it == kv.end()) return false;
        *value = (int32_t)strtol(it->second.c_str(), 0, 10);
        return true;
    }
    bool SetMiscInt(const char* key, int32_t value) {
        bool failed = false;
        std::map<std::string, std::string> kv = read_kv(dir_ + "/misc.txt", &failed);
        if (failed) return false;
        kv[key] = itos(value);
        return write_kv(dir_ + "/misc.txt", kv);
    }
    bool GetTutorialKeys(uint32_t id, std::vector<std::pair<std::string, int> >& keys) {
        keys.clear();
        std::map<std::string, std::string> kv = read_kv(path("d_", id, ".txt"));
        for (std::map<std::string, std::string>::const_iterator it = kv.begin(); it != kv.end(); ++it)
            if (it->first != "a") keys.push_back(std::make_pair(it->first, (int)strtol(it->second.c_str(), 0, 10)));
        return true;
    }
    bool SetTutorialKey(uint32_t id, const char* key) {
        bool failed = false;
        std::map<std::string, std::string> kv = read_kv(path("d_", id, ".txt"), &failed);
        if (failed) return false;
        kv[key] = "1";
        return write_kv(path("d_", id, ".txt"), kv);
    }
    bool GetResourcesSeen(uint32_t id, bool* present, uint64_t* mask) {
        std::map<std::string, std::string> kv = read_kv(path("d_", id, ".txt"));
        std::map<std::string, std::string>::const_iterator it = kv.find("a");
        *present = it != kv.end();
        *mask = *present ? (uint64_t)strtoll(it->second.c_str(), 0, 10) : 0;
        return true;
    }
    bool AddResourceSeen(uint32_t id, int resource) {
        bool failed = false;
        std::map<std::string, std::string> kv = read_kv(path("d_", id, ".txt"), &failed);
        if (failed) return false;
        std::map<std::string, std::string>::iterator it = kv.find("a");
        if (it == kv.end()) kv["a"] = "0";
        else it->second = itos(strtoll(it->second.c_str(), 0, 10) | (long long)(int32_t)(1u << resource));
        return write_kv(path("d_", id, ".txt"), kv);
    }
    bool GetInputBindings(std::vector<std::pair<std::string, std::string> >& out) {
        out.clear();
        std::map<std::string, std::string> kv = read_kv(dir_ + "/bindings.txt");
        for (std::map<std::string, std::string>::const_iterator it = kv.begin(); it != kv.end(); ++it)
            out.push_back(*it);
        return true;
    }
    bool SetInputBinding(const char* bindingId, const char* p) {
        bool failed = false;
        std::map<std::string, std::string> kv = read_kv(dir_ + "/bindings.txt", &failed);
        if (failed) return false;
        kv[bindingId] = p;
        return write_kv(dir_ + "/bindings.txt", kv);
    }
    bool ClearInputBindings() { return write_text(dir_ + "/bindings.txt", ""); }

private:
    std::string path(const char* prefix, uint32_t id, const char* ext) const {
        return dir_ + "/" + prefix + itos(id) + ext;
    }
    std::map<long long, int> index(bool* failed = 0) const {
        std::map<long long, int> idx;
        std::map<std::string, std::string> kv = read_kv(dir_ + "/index.txt", failed);
        for (std::map<std::string, std::string>::const_iterator it = kv.begin(); it != kv.end(); ++it)
            idx[strtoll(it->first.c_str(), 0, 10)] = (int)strtol(it->second.c_str(), 0, 10);
        if (idx.empty()) scan(idx);
        return idx;
    }
    // GAME: S1 index lost: list every save blob on disk (a deleted one may reappear; losing all of them is worse)
    void scan(std::map<long long, int>& idx) const {
        DIR* d = opendir(dir_.c_str());
        if (!d) return;
        while (struct dirent* e = readdir(d)) {
            const char* n = e->d_name;
            if ((n[0] != 'c' && n[0] != 'e') || n[1] != '_') continue;
            char* end = 0;
            const long long id = strtoll(n + 2, &end, 10);
            if (end == n + 2 || id <= 0) continue;
            if (strcmp(end, ".bin") == 0 || strcmp(end, ".bin.new") == 0) idx[id] = 0;
        }
        closedir(d);
    }
    bool write_index(const std::map<long long, int>& idx) {
        std::string s;
        for (std::map<long long, int>::const_iterator it = idx.begin(); it != idx.end(); ++it)
            s += itos(it->first) + "\t" + itos(it->second) + "\n";
        return write_text(dir_ + "/index.txt", s);
    }
    std::string dir_;
};

} // namespace

// FW: L2h/P9 writer thread (mixed with game logic). Save writes and the small keyed writes (misc ints, tutorial keys,
// resources seen) go into one FIFO run by a short-lived writer thread, so the game thread never waits on the card.
// A newer save replaces a queued (not yet started) save of the same id; reads and deletes join the queue (Settle).
// One thread in the backend at a time, so the SQLite connection needs no locking. joinMode (switch_steam_savejoin)
// = the old L2h behaviour: WriteSave and every other call wait for the running write on the calling thread.
namespace {

struct SaveJob {
    enum Kind { SAVE, MISC, TUTKEY, RES } kind;
    uint32_t id = 0;
    std::string key;
    int32_t value = 0;                              // MISC value / RES resource
    std::vector<uint8_t> content, summary, raw;     // SAVE: raw non-empty = deflate on the writer
    bool knownGood = false;
    SaveTiming enc;
    unsigned copyUs = 0, merged = 0;                // merged = older queued saves of this id this one replaced
    std::vector<std::pair<uint32_t, int> > res;     // joinMode: AddResourceSeen batch applied after this save
    explicit SaveJob(Kind k) : kind(k) {}
};

// FW: minimal lock for the writer queue (LwMutex on the Vita, pthread on the host)
class SaveQueueLock {
public:
#ifdef __vita__
    SaveQueueLock() { sceKernelCreateLwMutex(&w_, "mdd_saveq", 0, 0, NULL); }
    ~SaveQueueLock() { sceKernelDeleteLwMutex(&w_); }
    void lock() { sceKernelLockLwMutex(&w_, 1, NULL); }
    void unlock() { sceKernelUnlockLwMutex(&w_, 1); }
private:
    SceKernelLwMutexWork w_;
#else
    SaveQueueLock() { pthread_mutex_init(&m_, NULL); }
    ~SaveQueueLock() { pthread_mutex_destroy(&m_); }
    void lock() { pthread_mutex_lock(&m_); }
    void unlock() { pthread_mutex_unlock(&m_); }
private:
    pthread_mutex_t m_;
#endif
};

class AsyncSaveStore : public SaveStore {
public:
    AsyncSaveStore(SaveStore* inner, bool joinMode, unsigned delayMs)
        : in_(inner), join_(joinMode), delayMs_(delayMs), running_(false), thrValid_(false) {}
    ~AsyncSaveStore() { Settle(); delete in_; }   // quit / version switch: every queued write lands first

    bool WriteSave(uint32_t id, const std::vector<uint8_t>& content, const std::vector<uint8_t>& summary,
                   bool knownGood) {
        if (join_) Drain();
        const unsigned long long t0 = now_us();
        SaveJob* j = new SaveJob(SaveJob::SAVE);
        j->id = id; j->content = content; j->summary = summary; j->knownGood = knownGood; j->enc = g_lastEncode;
        if (join_) j->res.swap(pendingRes_);
        j->copyUs = (unsigned)(now_us() - t0);
        return Push(j);
    }
    // L2q2: deflate on the writer thread; raw is moved (no copy). ok = queued.
    bool WriteSaveRaw(uint32_t id, std::vector<uint8_t>& raw, const std::vector<uint8_t>& summary, bool knownGood) {
        if (join_) Drain();
        const unsigned long long t0 = now_us();
        SaveJob* j = new SaveJob(SaveJob::SAVE);
        j->id = id; j->raw.swap(raw); j->summary = summary; j->knownGood = knownGood; j->enc = g_lastEncode;
        if (join_) j->res.swap(pendingRes_);
        j->copyUs = (unsigned)(now_us() - t0);
        return Push(j);
    }
    // Waits until every queued write is on the card (joinMode: also applies queued AddResourceSeen calls here).
    void Settle() {
        Drain();
        for (size_t i = 0; i < pendingRes_.size(); i++) in_->AddResourceSeen(pendingRes_[i].first, pendingRes_[i].second);
        pendingRes_.clear();
    }
    // Joins the writer thread; it ends only with an empty queue and only the caller (main) adds jobs.
    void Drain() {
        if (!thrValid_) return;
        const unsigned long long t0 = now_us();
        Join();
        const unsigned waitedUs = (unsigned)(now_us() - t0);
        if (waitedUs > 1000 && g_logger) {   // P9: any remaining main-thread wait on the card shows in the log
            char b[64];
            snprintf(b, sizeof b, "save: join waited %u ms", waitedUs / 1000);
            g_logger(b);
        }
    }

    bool ListSaves(std::vector<SaveSlotInfo>& o) { Settle(); return in_->ListSaves(o); }
    bool ReadContent(uint32_t id, bool kg, std::vector<uint8_t>& c) { Settle(); return in_->ReadContent(id, kg, c); }
    bool DeleteSave(uint32_t id) { Settle(); return in_->DeleteSave(id); }
    bool GetMiscInt(const char* k, int32_t* v) { Settle(); return in_->GetMiscInt(k, v); }
    // P9: options sliders call this per tick; queued (a later value of the same key replaces a queued one)
    bool SetMiscInt(const char* k, int32_t v) {
        if (join_) { Settle(); return in_->SetMiscInt(k, v); }
        SaveJob* j = new SaveJob(SaveJob::MISC);
        j->key = k; j->value = v;
        return Push(j);
    }
    bool GetTutorialKeys(uint32_t id, std::vector<std::pair<std::string, int> >& k) { Settle(); return in_->GetTutorialKeys(id, k); }
    // P9: first-time tutorial events during play; queued (state is cached in g_tut, nothing reads it back in play)
    bool SetTutorialKey(uint32_t id, const char* k) {
        if (join_) { Settle(); return in_->SetTutorialKey(id, k); }
        SaveJob* j = new SaveJob(SaveJob::TUTKEY);
        j->id = id; j->key = k;
        return Push(j);
    }
    bool GetResourcesSeen(uint32_t id, bool* p, uint64_t* m) { Settle(); return in_->GetResourcesSeen(id, p, m); }
    // L2q2 (joinMode): held here, applied after the next save write or by Settle(). P9: queued in order like the rest
    // (never merged: the first call of an id inserts 0, so count and order matter).
    bool AddResourceSeen(uint32_t id, int r) {
        if (join_) { pendingRes_.push_back(std::make_pair(id, r)); return true; }
        SaveJob* j = new SaveJob(SaveJob::RES);
        j->id = id; j->value = r;
        return Push(j);
    }
    bool GetInputBindings(std::vector<std::pair<std::string, std::string> >& o) { Settle(); return in_->GetInputBindings(o); }
    bool SetInputBinding(const char* b, const char* p) { Settle(); return in_->SetInputBinding(b, p); }
    bool ClearInputBindings() { Settle(); return in_->ClearInputBindings(); }

private:
    // Main thread: queue a job (merging it with a queued one where the end state is the same) and make sure a writer runs.
    bool Push(SaveJob* j) {
        lock_.lock();
        if (!join_) Merge(j);
        q_.push_back(j);
        const bool start = !running_;
        if (start) running_ = true;
        lock_.unlock();
        if (!start) return true;
        if (thrValid_) Join();          // the previous writer has emptied the queue and is returning
        if (Start()) return true;
        return RunQueue(false);         // no thread: write here, as before
    }
    // Under the lock; only jobs not yet started are in q_. The removed job's place is taken by j at the end, so
    // everything queued before j still lands before it (a save is never written older-after-newer).
    void Merge(SaveJob* j) {
        for (std::deque<SaveJob*>::iterator it = q_.begin(); it != q_.end(); ++it) {
            SaveJob* o = *it;
            if (o->kind != j->kind) continue;
            bool same = false;
            if (j->kind == SaveJob::SAVE)
                same = o->id == j->id && (j->knownGood || !o->knownGood);   // never drop an older e_ (known-good) copy
            else if (j->kind == SaveJob::MISC)
                same = o->key == j->key;
            else if (j->kind == SaveJob::TUTKEY)
                same = o->id == j->id && o->key == j->key;
            if (!same) continue;
            j->merged += o->merged + 1;
            q_.erase(it);
            delete o;
            return;   // at most one queued job per key (merged on every push)
        }
    }
    // Writer thread (or main when no thread could start). Ends only with the queue empty.
    bool RunQueue(bool async) {
        bool ok = true;
        for (;;) {
            lock_.lock();
            if (q_.empty()) { running_ = false; lock_.unlock(); return ok; }
            SaveJob* j = q_.front();
            q_.pop_front();
            lock_.unlock();
            ok = Exec(*j, async);
            delete j;
        }
    }
    bool Exec(SaveJob& j, bool async) {
        bool ok = false;
        switch (j.kind) {
        case SaveJob::SAVE: ok = ExecSave(j, async); break;
        case SaveJob::MISC: ok = in_->SetMiscInt(j.key.c_str(), j.value); break;
        case SaveJob::TUTKEY: ok = in_->SetTutorialKey(j.id, j.key.c_str()); break;
        case SaveJob::RES: ok = in_->AddResourceSeen(j.id, j.value); break;
        }
        if (!ok && j.kind != SaveJob::SAVE && g_logger) {
            char b[160];
            snprintf(b, sizeof b, "save: queued %s %u %.60s FAILED", j.kind == SaveJob::MISC ? "misc" :
                     j.kind == SaveJob::TUTKEY ? "tutorial" : "resource", (unsigned)j.id, j.key.c_str());
            g_logger(b);
        }
        return ok;
    }
    bool ExecSave(SaveJob& j, bool async) {
        if (delayMs_) {   // P9 test switch switch_steam_savedelay: a slow card, to show any main-thread wait
#ifdef __vita__
            sceKernelDelayThread(delayMs_ * 1000);
#else
            usleep(delayMs_ * 1000);
#endif
        }
        bool ok;
        if (!j.raw.empty()) {
            const unsigned long long tc = now_us();
            bool okc = deflate_raw(&j.raw[0], j.raw.size(), j.content);
            j.enc.compressUs = (unsigned)(now_us() - tc);
            if (!okc || j.content.empty()) { ApplyRes(j); return false; }
            std::vector<uint8_t>().swap(j.raw);
        }
        const unsigned long long t0 = now_us();
        ok = in_->WriteSave(j.id, j.content, j.summary, j.knownGood);
        const unsigned writeUs = (unsigned)(now_us() - t0);
        ApplyRes(j);
        if (g_logger) {
            char b[240];
            int n = snprintf(b, sizeof b, "savetime id=%u serialise=%uus compress=%uus copy=%uus write=%uus raw=%u bytes=%u %s %s",
                             (unsigned)j.id, j.enc.serialiseUs, j.enc.compressUs, j.copyUs, writeUs, j.enc.rawBytes,
                             (unsigned)j.content.size(), async ? "async" : "sync", ok ? "ok" : "FAILED");
            if (j.merged && n > 0 && n < (int)sizeof b) snprintf(b + n, sizeof b - n, " merged=%u", j.merged);
            g_logger(b);
        }
        return ok;
    }
    void ApplyRes(SaveJob& j) {
        for (size_t i = 0; i < j.res.size(); i++) in_->AddResourceSeen(j.res[i].first, j.res[i].second);
        j.res.clear();
    }
    void Join() {
#ifdef __vita__
        sceKernelWaitThreadEnd(thr_, NULL, NULL);
        sceKernelDeleteThread(thr_);
#else
        pthread_join(thr_, NULL);
#endif
        thrValid_ = false;
    }
    bool Start() {
#ifdef __vita__
        thr_ = sceKernelCreateThread("mdd_save", &Entry, 184, 0x10000, 0, 0, NULL);
        if (thr_ >= 0) {
            AsyncSaveStore* self = this;
            thrValid_ = true;
            if (sceKernelStartThread(thr_, sizeof self, &self) >= 0) return true;
            thrValid_ = false;
            sceKernelDeleteThread(thr_);
        }
#else
        thrValid_ = true;
        if (pthread_create(&thr_, NULL, &Entry, this) == 0) return true;
        thrValid_ = false;
#endif
        return false;
    }
#ifdef __vita__
    static int Entry(SceSize, void* arg) { (*(AsyncSaveStore**)arg)->RunQueue(true); return 0; }
    SceUID thr_;
#else
    static void* Entry(void* arg) { ((AsyncSaveStore*)arg)->RunQueue(true); return 0; }
    pthread_t thr_;
#endif
    SaveStore* in_;
    const bool join_;
    const unsigned delayMs_;
    SaveQueueLock lock_;
    std::deque<SaveJob*> q_;    // under lock_: jobs not started yet
    bool running_;              // under lock_: a writer owns the queue (set by Push, cleared by the writer on empty)
    bool thrValid_;             // main only: thr_ must be joined
    std::vector<std::pair<uint32_t, int> > pendingRes_;   // joinMode only (main thread)
};

} // namespace

SaveStore* save_store_wrap_async(SaveStore* inner, bool joinMode, unsigned delayMs) {
    return inner ? new AsyncSaveStore(inner, joinMode, delayMs) : 0;
}

SaveStore* save_store_open_files(const char* dir) {
    struct stat st;
    if (stat(dir, &st) != 0) {
#ifdef _WIN32
        if (mkdir(dir) != 0) return 0;
#else
        if (mkdir(dir, 0777) != 0) return 0;
#endif
    }
    return new FileSaveStore(dir);
}

SaveStore* save_store_open_sync(const char* dir, bool preferSqlite, std::string* log) {
    std::string base = dir;
    if (!base.empty() && base[base.size() - 1] != '/') base += '/';
#ifdef MDD_HAVE_SQLITE
    if (preferSqlite) {
        std::string err;
        SaveStore* s = save_store_open_sqlite((base + "data").c_str(), &err);
        if (s) { if (log) *log = "sqlite"; return s; }
        if (log) *log = "sqlite failed (" + err + "), ";
    } else if (log) log->clear();
#else
    (void)preferSqlite;
    if (log) log->clear();
#endif
    SaveStore* s = save_store_open_files((base + "saves/").c_str());
    if (log) *log += s ? "folder" : "none";
    return s;
}

// L2h entry point: `switch_steam_syncsave` inside `dir` restores the synchronous write. P9 test switches:
// `switch_steam_savejoin` = the L2h join (main waits for the running write), `switch_steam_savedelay` = +2 s per save write.
SaveStore* save_store_open(const char* dir, bool preferSqlite, std::string* log) {
    SaveStore* s = save_store_open_sync(dir, preferSqlite, log);
    if (!s) return 0;
    std::string base = dir;
    if (!base.empty() && base[base.size() - 1] != '/') base += '/';
    struct stat st;
    if (stat((base + "switch_steam_syncsave").c_str(), &st) == 0) { if (log) *log += " syncsave"; return s; }
    const bool join = stat((base + "switch_steam_savejoin").c_str(), &st) == 0;
    const unsigned delayMs = stat((base + "switch_steam_savedelay").c_str(), &st) == 0 ? 2000u : 0u;
    if (log) *log += join ? " asyncwrite savejoin" : " asyncwrite queue";
    if (log && delayMs) *log += " savedelay";
    return save_store_wrap_async(s, join, delayMs);
}

} // namespace mdd
