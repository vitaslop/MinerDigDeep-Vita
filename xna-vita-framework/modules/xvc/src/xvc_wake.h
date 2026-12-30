// FW: where the converter's worker threads sleep. pthread-embedded on the Vita can lose a condition variable notify (LOST-WAKE),
// which leaves a thread asleep for good, and quitting then never returns from the join. On the Vita: a counting kernel semaphore,
// and a sleeper returns at least every 50 ms to look at its condition again. Elsewhere: the condition variable, as before.
// Only workers sleep on a point and only the thread that owns the pool wakes it, so one semaphore per point is enough.
#ifndef XVC_WAKE_H
#define XVC_WAKE_H
#include <pthread.h>

#ifdef __vita__
#include <psp2/kernel/error.h>
#include <psp2/kernel/threadmgr.h>

typedef SceUID XvcWake;
#define XVC_WAKE_SLICE_US 50000
#define XVC_WAKE_MAX 8 /* tokens kept: at least one for each sleeper of a point */

static inline void xvc_wake_init(XvcWake* w) { *w = sceKernelCreateSema("xvc_wake", 0, 0, XVC_WAKE_MAX, NULL); }
static inline void xvc_wake_destroy(XvcWake* w) { if (*w >= 0) sceKernelDeleteSema(*w); }

/* lock held on entry and on return; may return with nothing to do: call it in a loop that tests the condition */
static inline void xvc_wake_wait(XvcWake* w, pthread_mutex_t* lock) {
    SceUInt us = XVC_WAKE_SLICE_US;
    pthread_mutex_unlock(lock);
    int r = *w >= 0 ? sceKernelWaitSema(*w, 1, &us) : -1;
    if (r < 0 && r != (int)SCE_KERNEL_ERROR_WAIT_TIMEOUT) sceKernelDelayThread(2000); /* no semaphore: short steps */
    pthread_mutex_lock(lock);
}

/* one token at a time: a count over the maximum makes the whole signal fail */
static inline void xvc_wake_give(XvcWake* w, int sleepers) {
    for (int i = 0; *w >= 0 && i < sleepers; i++) sceKernelSignalSema(*w, 1);
}
#else
typedef pthread_cond_t XvcWake;
static inline void xvc_wake_init(XvcWake* w) { pthread_cond_init(w, NULL); }
static inline void xvc_wake_destroy(XvcWake* w) { pthread_cond_destroy(w); }
static inline void xvc_wake_wait(XvcWake* w, pthread_mutex_t* lock) { pthread_cond_wait(w, lock); }
static inline void xvc_wake_give(XvcWake* w, int sleepers) {
    if (sleepers > 1) pthread_cond_broadcast(w);
    else pthread_cond_signal(w);
}
#endif
#endif
