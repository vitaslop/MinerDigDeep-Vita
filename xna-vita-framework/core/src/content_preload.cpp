// FW: content (BME2-TEXTURE-PRELOAD). The worker thread behind ContentManager::PreloadTexture. In its own file so that
// pthread is only linked into games that call it.
#include <xna/content.h>
#include <pthread.h>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <vector>
#include "content_preload.h"

namespace xna {
namespace {

struct Worker : detail::TexturePreloader {
    struct Job {
        std::string dxt, file;  // full paths, may be empty
        detail::Prepared data;
        bool started = false, done = false, wanted = false;  // wanted: polled, so it may start over budget
    };
    Backend* be;
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> queue;
    std::map<std::string, std::unique_ptr<Job> > jobs;
    bool quit = false;
    // FW: BME2-PRELOAD-BUDGET: decoded bytes of finished, not yet taken jobs; workers start nothing new at or over budget (0 = no limit).
    size_t held = 0, budget;
    std::vector<pthread_t> th;

    static void* entry(void* p) { static_cast<Worker*>(p)->run(); return nullptr; }
    static size_t bytes(const Job& j) { return j.data.blocks.size() + j.data.px.size(); }

    Worker(Backend* b, int n, size_t maxBytes) : be(b), budget(maxBytes) {
        // FW: BME2-PRELOAD-STACK: std::thread gets 32 KB on the Vita
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 256 * 1024);
        for (int i = 0; i < n; i++) {
            pthread_t t;
            if (pthread_create(&t, &a, &entry, this) == 0) th.push_back(t);
        }
        pthread_attr_destroy(&a);
    }
    ~Worker() override {
        { std::lock_guard<std::mutex> l(m); quit = true; }
        cv.notify_all();
        for (size_t i = 0; i < th.size(); i++) pthread_join(th[i], nullptr);
    }
    void add(const std::string& key, const std::string& dxt, const std::string& file) {
        std::lock_guard<std::mutex> l(m);
        if (jobs.count(key)) return;
        std::unique_ptr<Job> j(new Job);
        j->dxt = dxt; j->file = file;
        jobs[key] = std::move(j);
        queue.push_back(key);
        cv.notify_all();
    }
    void unqueue(const std::string& key) {
        for (std::deque<std::string>::iterator q = queue.begin(); q != queue.end(); ++q)
            if (*q == key) { queue.erase(q); break; }
    }
    bool ready(const std::string& key) override {
        std::lock_guard<std::mutex> l(m);
        std::map<std::string, std::unique_ptr<Job> >::iterator it = jobs.find(key);
        if (it == jobs.end()) return false;
        Job* j = it->second.get();
        if (th.empty()) return true;  // no worker could be created: LoadTexture does the work itself
        if (!j->started && !j->wanted) {  // someone is waiting for it: never leave it blocked by the budget
            j->wanted = true;
            unqueue(key);
            queue.push_front(key);
            cv.notify_all();
        }
        return j->done;
    }
    size_t pendingBytes() override {
        std::lock_guard<std::mutex> l(m);
        return held;
    }
    bool take(const std::string& key, detail::Prepared* out) override {
        std::unique_lock<std::mutex> l(m);
        std::map<std::string, std::unique_ptr<Job> >::iterator it = jobs.find(key);
        if (it == jobs.end()) return false;
        Job* j = it->second.get();
        if (!j->started) {
            unqueue(key);
            jobs.erase(it);
            cv.notify_all();
            return false;
        }
        cv.wait(l, [j] { return j->done; });  // a started job always finishes: the budget only holds back starts
        held -= bytes(*j);
        *out = std::move(j->data);
        jobs.erase(key);
        cv.notify_all();
        return true;
    }
    void run() {
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            cv.wait(l, [this] { return quit || (!queue.empty() && (!budget || held < budget || jobs[queue.front()]->wanted)); });
            if (quit) return;
            Job* j = jobs[queue.front()].get();  // a started job is only erased by take() after done
            queue.pop_front();
            j->started = true;
            l.unlock();
            if (!j->dxt.empty()) detail::ReadDxt(j->dxt, &j->data);
            if (j->data.blocks.empty() && !j->file.empty()) detail::DecodeFile(be, j->file, &j->data);
            l.lock();
            j->done = true;
            held += bytes(*j);
            cv.notify_all();
        }
    }
};

}  // namespace

void ContentManager::PreloadTexture(const std::string& path) {
    const std::string key = Normalize(path);
    if (textures_.count(key)) return;
    std::map<std::string, Entry>::const_iterator it = entries_.find(key);
    if (it == entries_.end() || it->second.kind != "texture") return;  // LoadTexture reports it
    const Entry& e = it->second;
    if (!preload_) preload_.reset(new Worker(GetBackend(), preloadThreads_, preloadBudget_));
    static_cast<Worker*>(preload_.get())->add(key, e.dxt.empty() ? std::string() : root_ + e.dxt,
                                              e.file.empty() ? std::string() : root_ + e.file);
}

bool ContentManager::TextureReady(const std::string& path) {
    const std::string key = Normalize(path);
    return textures_.count(key) != 0 || (preload_ && preload_->ready(key));
}

size_t ContentManager::PreloadedBytes() const { return preload_ ? preload_->pendingBytes() : 0; }

}  // namespace xna
