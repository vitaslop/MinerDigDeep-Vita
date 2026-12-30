// FW: threads (private). Wait point for worker threads, in place of std::condition_variable: pthread-embedded on the Vita can lose a
// notify (Baby Maker Extreme 2: 2 of 16 starts slept for good in LoadTexture). Native semaphore there, no pthread symbol needed.
// A sleeper looks at its condition again at least every 50 ms, so a lost wake-up costs time but never hangs. Each sleeper has a
// semaphore of its own: with a shared one the notifying thread, going to sleep next, could take the token meant for another.
#pragma once
#include <mutex>
#ifdef __vita__
#include <psp2/kernel/error.h>
#include <psp2/kernel/threadmgr.h>
#else
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <thread>
#endif

namespace xna {
namespace detail {

#ifdef __vita__
class WakeSema {
    SceUID id_ = -1;
public:
    WakeSema() {}
    ~WakeSema() { if (id_ >= 0) sceKernelDeleteSema(id_); }  // does not wait for sleepers: they wake with an error
    void open() { if (id_ < 0) id_ = sceKernelCreateSema("xna_wake", 0, 0, 1, nullptr); }
    bool take(unsigned us) {
        if (id_ >= 0) {
            SceUInt left = us;
            const int r = sceKernelWaitSema(id_, 1, &left);
            if (r >= 0) return true;
            if (r == (int)SCE_KERNEL_ERROR_WAIT_TIMEOUT) return false;
        }
        nap();  // no semaphore: look again in short steps
        return false;
    }
    static void nap() { sceKernelDelayThread(2000); }
    void poll() { if (id_ >= 0) sceKernelPollSema(id_, 1); }
    void give() { if (id_ >= 0) sceKernelSignalSema(id_, 1); }
};
#else
// Host tests only: dropNotifies = every notify_all is lost; noSema = the semaphore could not be made.
struct WakeTest { std::atomic<bool> dropNotifies{false}, noSema{false}; };
inline WakeTest& GetWakeTest() { static WakeTest t; return t; }

class WakeSema {
    std::mutex m_;
    std::condition_variable cv_;
    int n_ = 0;
public:
    static void nap() { std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    void open() {}
    bool take(unsigned us) {
        if (GetWakeTest().noSema) { nap(); return false; }
        std::unique_lock<std::mutex> l(m_);
        if (!cv_.wait_for(l, std::chrono::microseconds(us), [this] { return n_ > 0; })) return false;
        n_--;
        return true;
    }
    void poll() { std::lock_guard<std::mutex> l(m_); if (n_ > 0) n_--; }
    void give() {
        if (GetWakeTest().noSema) return;
        std::lock_guard<std::mutex> l(m_);
        n_++;
        cv_.notify_all();
    }
    int count() { std::lock_guard<std::mutex> l(m_); return n_; }
};
#endif

class WakePoint {
    struct Slot { WakeSema sema; bool used = false, asleep = false; };  // the flags are guarded by the caller's mutex
    static const int kSlots = 8;  // more sleepers than this at once look again every 2 ms
    Slot slots_[kSlots];

    Slot* claim() {
        for (Slot& s : slots_)
            if (!s.used) { s.sema.open(); s.used = s.asleep = true; return &s; }
        return nullptr;
    }
public:
    static const unsigned kSliceUs = 50 * 1000;
    WakePoint() {}
    WakePoint(const WakePoint&) = delete;
    WakePoint& operator=(const WakePoint&) = delete;

    template <class Pred> void wait(std::unique_lock<std::mutex>& l, Pred pred) {
        while (!pred()) {
            Slot* s = claim();
            l.unlock();
            bool woken = false;
            if (s) woken = s->sema.take(kSliceUs);
            else WakeSema::nap();
            l.lock();
            if (!s) continue;
            if (!woken && !s->asleep) s->sema.poll();  // the notify came just after the time-out: leave no token behind
            s->used = s->asleep = false;
        }
    }
    // The caller holds the mutex it waits with.
    void notify_all() {
#ifndef __vita__
        if (GetWakeTest().dropNotifies) return;
#endif
        for (Slot& s : slots_)
            if (s.asleep) { s.asleep = false; s.sema.give(); }
    }
#ifndef __vita__
    int leftover() {  // host tests: 0 when no thread is in wait()
        int n = 0;
        for (Slot& s : slots_) n += (s.used ? 1 : 0) + s.sema.count();
        return n;
    }
#endif
};

}  // namespace detail
}  // namespace xna
