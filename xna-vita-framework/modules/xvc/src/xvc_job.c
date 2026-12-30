// FW: conversion job loop: source order, dispatch by reader name, rules, progress, cancel (origin: tools/xna_convert/convert_main.c)
// Needs only xvc_source, report, xnb and lzx; every decoder is reached through the job's kinds.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* fopencookie */
#endif
#include <dirent.h>
#if defined(__vita__) || defined(__GLIBC__)
#include <malloc.h>
#endif
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#endif
#include "report.h"
#include "xc_io.h"
#include "xnb.h"
#include "xvc.h"
#ifdef XVC_LIBDEFLATE
#include "xvc_kind.h" // FW: FW-XVC-LIBDEFLATE: XVC_LIBDEFLATE_EXTRA
#endif
#include "xvc_layout.h"
#include "xvc_manifest.h"
#include "xvc_source.h"
#include "xvc_wake.h" // FW: LOST-WAKE
#include "xvc_xact_ogg.h"
#include "xvc_xact_tune.h"

#define PATH_CAP 1024
#define TMP_EXT ".xvctmp"
#define MAX_OUT 4
#define TICK (256u << 10)
#define RESERVE ((uint64_t)4 << 20) /* left free for the lists and the manifest */
#define MAX_WORKERS 3
#define SLOTS (MAX_WORKERS * 2)
#define IN_FLIGHT ((uint64_t)32 << 20) /* bound on the files queued or converting when mem_cap is 0 */
#define WORKER_STACK (512u << 10)
#define SIDE_STACK (1024u << 10) /* FW: xvc xact side slot: the xWMA/XMA decode needs more than a texture */

typedef struct Slot Slot;

typedef struct {
    XvcPackEntry e; /* name is owned; a worker's offset and crc32 are unset */
    void* data;     /* a worker's copy of the payload, NULL once in the pack */
} PkItem;

// FW: xvc xact side slot: report lines a side-slot file collects instead of calling rep_add (the report list is not locked)
typedef struct {
    int cat, wave;
    char *path, *why;
} XvcNote;

struct XvcCtx {
    char final[PATH_CAP];   // FW: xvc xact side slot: xvc_out_final's result, per context (was a shared static)
    XvcNote* notes;         // FW: xvc xact side slot: a side-slot file's report lines, replayed at its commit
    int nnotes, capnotes;
    Slot* worker;           /* set in a worker's private copy */
    const uint64_t* hashed; /* the current file's head hash, when already taken */
    const XvcJob* job;
    const XvcHooks* hooks;
    XvcSource* src;
    char root[PATH_CAP], out[PATH_CAP];
    size_t nroot;
    FILE *log, *songs;
    int count[XVC_N_COUNT];
    int full, cancelled, nomem, nospace, required_failed, optional_failed, optional;
    XvcProgress p;
    uint64_t base, item_read, since_tick;
    /* current file */
    char in[PATH_CAP], mirror[PATH_CAP];
    uint64_t size;
    char tmp[MAX_OUT][PATH_CAP];
    int ntmp;
    /* what the manifest records for the current file */
    XvcManifest man;
    FILE* manf;
    char done[MAX_OUT][PATH_CAP], song[PATH_CAP];
    int ndone, bad, kept;
    const char* kind;
    uint32_t version;
    const XvcRepaint* repaint; /* XvcJob.repaint entry of the file being dispatched */
    const char* rel;
    /* XvcJob.pack: entries in pack order; [mark, npk) belong to the current file. A worker holds its own list */
    FILE* pf;
    PkItem* pk;
    size_t npk, cappk, mark;
    uint64_t pend, pmark;
    int pack_err; /* errno of a refused or failed add */
    // FW: FW-XVC-TMF-SPEED per-file overhead: head hash taken by copy_in, free-space cache
    uint64_t head_val;
    int have_head;
    uint64_t room_c, room_charged;
    int room_ok, room_n;
};

static XvcCtx* g_job; /* the running job, for the converter's hooks */

/* ---- worker pool state (XvcJob.threads > 1) ----
 * The caller thread does all source reads, callbacks, report, log and manifest writes, and commits files in source
 * order; a worker only turns one XNB held in memory into temporary files. Anything but plain success on a worker is
 * discarded and redone on the caller thread, so lists and errors come out as in a one-thread run. */
enum { S_FREE, S_QUEUED, S_RUNNING, S_DONE };
struct Slot {
    XvcCtx x;
    const XvcEntry* e;
    uint32_t index;
    uint8_t* data;
    char reader[160];
    uint64_t hash, cost, need;
    int state, redo;
    int big; // FW: texspeed big lane: held outside the in-flight budget
    int lane; // FW: XVC-SONG-LANES: a song on a lane thread (committed in submit order, beside the ring)
    int copy; // FW: FW-XVC-TMF-COPY: a plain copy in the ring (caller read the source, the worker writes the output)
};
#define MAX_LANES 4
typedef struct {
    pthread_mutex_t lock;
    XvcWake wake;
    Slot side;          // FW: xvc xact side slot: one XACT file at a time, outside the ring, on its own thread
    pthread_t sth;
    XvcWake side_wake;
    int has_side, side_used; /* side_used: the side slot holds a file not yet committed; the caller thread's flag */
    pthread_t th[MAX_WORKERS];
    Slot* on[MAX_WORKERS]; /* each worker's current slot, touched by that worker only */
    int nth, quit;
    Slot slot[SLOTS];      /* ring of n from head, oldest first */
    int head, n;
    uint64_t cost, need;
    int big; // FW: texspeed big lane: big-lane slots in the ring (at most 1)
    // FW: XVC-SONG-LANES: .wma songs from the start on their own threads; ring of ln from lhead, oldest first
    Slot lane[MAX_LANES];
    pthread_t lth[MAX_LANES];
    Slot* lon[MAX_LANES];
    XvcWake lane_wake;
    int nlth, lhead, ln;
} Pool;
static Pool* g_pool;
// FW: FW-XVC-EZMUZE-5MIN: how much of the side slot's bank is converted (0..65536), so the bar moves inside a bank of minutes
static uint32_t g_side_part;
static uint64_t g_big; // FW: texspeed big lane (XvcJob.big_mb / env XVC_BIG_MB), bytes; 0 = off
static int g_sched; // FW: xvc scheduler v2 (XvcJob.sched / env XVC_SCHED): right-sized heap costs, biggest XACT bank first, textures largest first
static int g_cpar; // FW: FW-XVC-TMF-COPY (XvcJob.copy_par / env XVC_COPY_PAR): plain copies run on the pool workers
#define COPY_PAR_MAX ((uint64_t)8 << 20) /* larger plain copies stay on the caller thread */
static int g_stop; /* cancel, as the workers see it */
static int g_wrong_exe; // FW: FW-XVC-EXEHASH: a copied .exe matched no expected hash (set on any thread, read at the end)
static int has_ext(const char* name, const char* ext);
static int g_hpar; // FW: FW-XVC-PARALLEL XvcJob.hash_par / env XVC_HASH_PAR: outputs hashed by the worker that wrote them

static Slot* self_slot(void) {
    if (!g_pool) return NULL;
    pthread_t me = pthread_self();
    if (g_pool->has_side && pthread_equal(g_pool->sth, me)) return &g_pool->side; // FW: xvc xact side slot
    for (int i = 0; i < g_pool->nth; i++)
        if (pthread_equal(g_pool->th[i], me)) return g_pool->on[i];
    for (int i = 0; i < g_pool->nlth; i++) // FW: XVC-SONG-LANES
        if (pthread_equal(g_pool->lth[i], me)) return g_pool->lon[i];
    return NULL;
}
/* 1 = c belongs to a worker: the caller thread must do this file again */
static void pack_rollback(XvcCtx* c);
// FW: xvc pool stats: 0 tex on worker, 1 tex on caller, 2 serial_only redos, 3 submit Q_SERIAL, 4 max running, 5 max queued, 6 drains,
// 7 budget blocks, 8 running now, 9 side-slot files, 10 side-slot busy us, 11 copies run ahead of pending .xnb files
static uint32_t g_ps[12];
static int g_pool_nth;
static void ps_add(int i) { __atomic_fetch_add(&g_ps[i], 1, __ATOMIC_RELAXED); }
static void ps_max(int i, uint32_t v) {
    uint32_t o = __atomic_load_n(&g_ps[i], __ATOMIC_RELAXED);
    while (v > o && !__atomic_compare_exchange_n(&g_ps[i], &o, v, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
}
static int serial_only(XvcCtx* c) {
    if (c->worker) { c->worker->redo = 1; ps_add(2); }
    return c->worker != NULL;
}
int xvc_serial_only(XvcCtx* c) { return serial_only(c); }

static void poll_cancel(XvcCtx* c) {
    if (!c->cancelled && c->hooks && c->hooks->cancelled && c->hooks->cancelled(c->hooks->user)) {
        c->cancelled = 1;
        __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
    }
}
/* sampled where the decoders hold the most: while reading and as each output is opened */
static uint64_t g_peak;
static void sample_heap(void) {
    uint64_t now = 0;
#if defined(__vita__)
    now = (uint64_t)(unsigned)mallinfo().arena; /* only grows: the high-water mark */
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
    struct mallinfo2 m = mallinfo2();
    now = (uint64_t)m.uordblks + m.hblkhd;
#endif
    if (now > g_peak) g_peak = now;
}
// FW: FW-PASS-D15: mallinfo walks the heap, so it is sampled at commit points (and the progress tick, and the end), not on every read and
// every output open. Vita: the arena only grows, so the last sample is the exact peak. XVC_HEAP_SAMPLE=all brings the old sampling back (A/B).
static int g_hs_all = -1;
static void sample_heap_often(void) {
    if (g_hs_all < 0) { const char* e = getenv("XVC_HEAP_SAMPLE"); g_hs_all = e && !strcmp(e, "all"); }
    if (g_hs_all) sample_heap();
}
static void report_progress(XvcCtx* c) {
    sample_heap();
    c->p.peak_heap = g_peak;
    uint64_t now = c->base + (c->item_read < c->size ? c->item_read : c->size);
    if (g_pool && g_pool->side_used) now += g_pool->side.e->size * __atomic_load_n(&g_side_part, __ATOMIC_RELAXED) >> 16;
    if (now > c->p.done_bytes) c->p.done_bytes = now;
    // FW: FW-XVC-PROGRESS-LOG: env XVC_PROGRESS_LOG=1 writes "progress N%" to the job log at each new 5% step (default off: convert.txt unchanged)
    if (c->log && c->p.total_bytes) {
        static int on = -1;
        static int last = -1;
        if (on < 0) { const char* e = getenv("XVC_PROGRESS_LOG"); on = e && *e && *e != '0'; }
        if (on) {
            int pct = (int)(c->p.done_bytes * 100 / c->p.total_bytes) / 5 * 5;
            int prev = __atomic_load_n(&last, __ATOMIC_RELAXED);
            if (pct > prev && __atomic_compare_exchange_n(&last, &prev, pct, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
                fprintf(c->log, "progress %d%% (%llu/%llu bytes)\n", pct, (unsigned long long)c->p.done_bytes, (unsigned long long)c->p.total_bytes);
        }
    }
    if (c->hooks && c->hooks->progress) c->hooks->progress(c->hooks->user, &c->p);
}

/* ---- input streams over the source ---- */
typedef struct {
    XvcFile* f;
    uint64_t pos;
} In;

static long in_read(In* s, char* buf, size_t n) {
    XvcCtx* c = g_job;
    size_t got = 0;
    sample_heap_often();
    if (c->since_tick >= TICK) {
        c->since_tick = 0;
        poll_cancel(c);
        report_progress(c);
    }
    if (c->cancelled) { errno = EINTR; return -1; }
    if (n > TICK) n = TICK;
    if (xvc_file_read_at(s->f, s->pos, buf, n, &got) != XVC_SRC_OK && !got) { errno = EIO; return -1; }
    s->pos += got;
    c->item_read += got;
    c->since_tick += got;
    return (long)got;
}
static int in_seek_to(In* s, int64_t off, int whence, uint64_t* at) {
    int64_t p = whence == SEEK_SET ? off : whence == SEEK_CUR ? (int64_t)s->pos + off : (int64_t)xvc_file_size(s->f) + off;
    if (p < 0) return -1;
    *at = s->pos = (uint64_t)p;
    return 0;
}
static int in_close(void* u) {
    xvc_file_close(((In*)u)->f);
    free(u);
    return 0;
}
#ifdef __GLIBC__
static ssize_t ck_read(void* u, char* b, size_t n) { return in_read((In*)u, b, n); }
static int ck_seek(void* u, off64_t* off, int whence) {
    uint64_t at;
    if (in_seek_to((In*)u, *off, whence, &at)) return -1;
    *off = (off64_t)at;
    return 0;
}
#else /* newlib */
static _ssize_t ck_read(void* u, char* b, size_t n) { return (_ssize_t)in_read((In*)u, b, n); }
static int ck_seek(void* u, off_t* off, int whence) {
    uint64_t at;
    if (in_seek_to((In*)u, *off, whence, &at)) return -1;
    *off = (off_t)at;
    return 0;
}
#endif

/* paths under the source root come from the source; anything else (outputs read back) from the disk */
static FILE* open_hook(const char* path) {
    XvcCtx* c = g_job;
    Slot* w = self_slot();
    if (w && !strcmp(path, w->x.in)) return fmemopen(w->data, (size_t)w->x.size, "rb");
    if (strncmp(path, c->root, c->nroot) || path[c->nroot] != '/') return fopen(path, "rb");
    if (w) { w->redo = 1; errno = EIO; return NULL; } /* the source belongs to the caller thread */
    int64_t i = xvc_source_find(c->src, path + c->nroot + 1);
    if (i < 0) { errno = ENOENT; return NULL; }
    In* s = (In*)calloc(1, sizeof *s);
    if (!s) return NULL;
    if (!(s->f = xvc_file_open(c->src, (uint32_t)i, NULL, 0))) { free(s); errno = EIO; return NULL; }
    cookie_io_functions_t io = { ck_read, NULL, ck_seek, in_close };
    FILE* f = fopencookie(s, "rb", io);
    if (!f) in_close(s);
    return f;
}
static int cancel_hook(void) {
    if (self_slot()) return __atomic_load_n(&g_stop, __ATOMIC_RELAXED);
    poll_cancel(g_job);
    return g_job->cancelled;
}

/* ---- outputs ---- */
// FW: FW-XVC-TMF-SPEED: the last folder chain parents() made, per thread; g_pgen bumps when the job removes a folder or starts
static unsigned g_pgen;
static __thread unsigned t_pgen;
static __thread char t_pdir[PATH_CAP];
static void parents(const char* file) {
    char b[PATH_CAP];
    struct stat sb;
    snprintf(b, sizeof b, "%s", file);
    char* last = strrchr(b, '/');
    const unsigned gen = __atomic_load_n(&g_pgen, __ATOMIC_RELAXED);
    const size_t dl = last ? (size_t)(last - b) : 0;
    if (last && t_pgen == gen && t_pdir[0] && strlen(t_pdir) == dl && !memcmp(t_pdir, b, dl)) return;
    for (char* p = b + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            if (p[-1] != ':' && stat(b, &sb) != 0) mkdir(b, 0777); /* a failure shows up when the file is opened */
            *p = '/';
        }
    if (last && dl > 0) {
        *last = 0;
        if (stat(b, &sb) == 0 && S_ISDIR(sb.st_mode)) { snprintf(t_pdir, sizeof t_pdir, "%s", b); t_pgen = gen; }
    }
}
static void with_ext(char* out, size_t cap, const char* path, const char* ext) {
    snprintf(out, cap, "%s", path);
    if (!ext) return;
    char *dot = strrchr(out, '.'), *slash = strrchr(out, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    size_t n = strlen(out);
    snprintf(out + n, cap - n, "%s", ext);
}

// FW: FW-XVC-STRIP-PREFIX: where a source path lands below out_dir. XvcJob.content_root: what follows its first "Content/"
// folder (ASCII case ignored; pack360's content_rel rule), as the PC route converts the package's Content folder; else unchanged.
static const char* out_rel(const XvcJob* job, const char* rel) {
    if (!job->content_root) return rel;
    for (const char* p = rel; *p;) {
        if (!strncasecmp(p, "content/", 8) && p[8]) return p + 8;
        const char* s = strchr(p, '/');
        if (!s) break;
        p = s + 1;
    }
    return rel;
}

const char* xvc_out_rel(const XvcCtx* c) { return c->mirror + strlen(c->out) + 1; } // FW: FW-XVC-STRIP-PREFIX
const char* xvc_in(const XvcCtx* c) { return c->in; }
uint64_t xvc_in_size(const XvcCtx* c) { return c->size; }
int xvc_keep_mips(const XvcCtx* c) { return c->job->keep_mips; }
const XvcJob* xvc_job_of(const XvcCtx* c) { return c->job; } // FW: FW-XVC-MDD-ADOPT
const XvcRepaint* xvc_repaint(const XvcCtx* c) { return c->repaint; }
const XvcTexOpt* xvc_texopt(const XvcCtx* c) { return c->job->tex; } // FW: xvc texture options
const char* xvc_rel(const XvcCtx* c) { return c->rel; }
FILE* xvc_open(XvcCtx* c) { return open_hook(c->in); }
void xvc_count(XvcCtx* c, int k, int n) { c->count[k] += n; }

const char* xvc_out_final(XvcCtx* c, const char* ext) {
    with_ext(c->final, sizeof c->final, c->mirror, ext); // FW: xvc xact side slot: per context
    return c->final;
}
const char* xvc_out(XvcCtx* c, const char* ext) {
    char* t = c->tmp[c->ntmp < MAX_OUT ? c->ntmp : MAX_OUT - 1];
    if (c->ntmp >= MAX_OUT) return NULL;
    with_ext(t, PATH_CAP, c->mirror, ext);
    size_t n = strlen(t);
    if (n + sizeof TMP_EXT > PATH_CAP) return NULL;
    memcpy(t + n, TMP_EXT, sizeof TMP_EXT);
    parents(t);
    c->ntmp++;
    return t;
}
void xvc_discard(XvcCtx* c) {
    for (int i = 0; i < c->ntmp; i++) remove(c->tmp[i]);
    c->ntmp = 0;
    pack_rollback(c);
}

/* ---- the pack (XvcJob.pack) ---- */
/* drops the current file's entries; their bytes are overwritten by what comes next or cut off before finish */
static void pack_rollback(XvcCtx* c) {
    while (c->npk > c->mark) {
        PkItem* it = &c->pk[--c->npk];
        free((char*)it->e.name);
        free(it->data);
    }
    c->pend = c->pmark;
    c->pack_err = 0;
}
static void pack_mark(XvcCtx* c) {
    c->mark = c->npk;
    c->pmark = c->pend;
    c->pack_err = 0;
}
static uint64_t pack_aligned(const XvcCtx* c, uint64_t at) {
    uint64_t a = c->job->pack->align ? c->job->pack->align : 1;
    return (at + a - 1) / a * a;
}
static int write_zeros(FILE* f, uint64_t n) {
    static const char z[512];
    while (n) {
        size_t k = n < sizeof z ? (size_t)n : sizeof z;
        if (fwrite(z, 1, k, f) != k) return -1;
        n -= k;
    }
    return 0;
}
static PkItem* pack_push(XvcCtx* c, const char* name) {
    if (c->npk == c->cappk) {
        size_t cap = c->cappk ? c->cappk * 2 : 64;
        PkItem* p = (PkItem*)realloc(c->pk, cap * sizeof *p);
        if (!p) return NULL;
        c->pk = p;
        c->cappk = cap;
    }
    PkItem* it = &c->pk[c->npk];
    memset(it, 0, sizeof *it);
    if (!(it->e.name = strdup(name))) return NULL;
    c->npk++;
    return it;
}
static int pack_named(const XvcCtx* c, const char* name) {
    for (size_t i = 0; i < c->npk; i++)
        if (!strcmp(c->pk[i].e.name, name)) return 1;
    return 0;
}

int xvc_pack_add(XvcCtx* c, const char* name, const uint32_t info[4], const void* data, size_t n) {
    int bad_name = !name || !*name;
    for (const char* s = name; !bad_name && *s; s++) bad_name = (unsigned char)*s < 32;
    if (!c->job->pack || bad_name || (uint64_t)n > 0x7FFFFFFFu - c->pend || pack_named(c, name)) {
        c->pack_err = EINVAL;
        if (c->worker) c->worker->redo = 1;
        return -1;
    }
    PkItem* it = pack_push(c, name);
    if (!it) goto nomem;
    it->e.size = (uint32_t)n;
    if (info) memcpy(it->e.info, info, sizeof it->e.info);
    if (c->worker) {
        if (!(it->data = malloc(n ? n : 1))) goto nomem;
        if (n) memcpy(it->data, data, n);
        return 0;
    }
    it->e.offset = pack_aligned(c, c->pend);
    it->e.crc32 = xvc_crc32(0, data, n);
    errno = 0;
    if (fseek(c->pf, (long)c->pend, SEEK_SET) || write_zeros(c->pf, it->e.offset - c->pend) || (n && fwrite(data, 1, n, c->pf) != n)) {
        c->pack_err = errno ? errno : EIO;
        clearerr(c->pf);
        return -1;
    }
    c->pend = it->e.offset + n;
    return 0;
nomem:
    c->pack_err = ENOMEM;
    if (c->worker) c->worker->redo = 1;
    return -1;
}

/* 1 = the record's entries are in the pack exactly where this run would write them; they are then taken over */
static int pack_reuse(XvcCtx* c, const XvcRec* r) {
    static char buf[1 << 16];
    pack_mark(c);
    for (int i = 0; i < r->nlines; i++) {
        const char* l = r->lines[i];
        if (l[0] != 'P') continue;
        if (!c->job->pack) return 0;
        char* p = (char*)l + 1;
        uint64_t off = strtoull(p, &p, 10);
        XvcPackEntry e;
        e.size = (uint32_t)strtoul(p, &p, 10);
        e.crc32 = (uint32_t)strtoul(p, &p, 16);
        for (int k = 0; k < 4; k++) e.info[k] = (uint32_t)strtoul(p, &p, 16);
        if (*p != '\t' || off != pack_aligned(c, c->pend) || pack_named(c, p + 1) || fseek(c->pf, (long)off, SEEK_SET)) goto no;
        uint32_t crc = 0, left = e.size;
        while (left) {
            size_t k = left < sizeof buf ? left : sizeof buf;
            if (fread(buf, 1, k, c->pf) != k) goto no;
            crc = xvc_crc32(crc, buf, k);
            left -= (uint32_t)k;
        }
        if (crc != e.crc32) goto no;
        PkItem* it = pack_push(c, p + 1);
        if (!it) goto no;
        e.name = it->e.name;
        e.offset = off;
        it->e = e;
        c->pend = off + e.size;
    }
    return 1;
no:
    clearerr(c->pf);
    pack_rollback(c);
    return 0;
}

static void pack_free(XvcCtx* c) {
    c->mark = 0;
    c->pmark = 0;
    pack_rollback(c);
    free(c->pk);
    c->pk = NULL;
    c->cappk = 0;
    if (c->pf) fclose(c->pf);
    c->pf = NULL;
}

/* opens or continues the pack; its header stays zero until finish */
static int pack_open(XvcCtx* c) {
    const XvcPack* k = c->job->pack;
    char p[2 * PATH_CAP];
    snprintf(p, sizeof p, "%s/%s", c->out, k->file);
    c->pf = fopen(p, "r+b");
    if (!c->pf && errno == ENOENT) c->pf = fopen(p, "w+b");
    if (!c->pf) return -1;
    c->pend = k->header;
    return write_zeros(c->pf, k->header) || xvc_manifest_sync(c->pf) ? -1 : 0;
}

static int cut_file(FILE* f, const char* path, uint64_t size) {
    if (fflush(f)) return -1;
#ifdef __vita__
    SceIoStat st;
    memset(&st, 0, sizeof st);
    st.st_size = (SceOff)size;
    return sceIoChstat(path, &st, SCE_CST_SIZE) < 0 ? -1 : 0;
#else
    (void)path;
    return ftruncate(fileno(f), (off_t)size);
#endif
}

/* cuts the pack to its payloads, has the port index it and records the whole file in the manifest; 0 = ok */
static int pack_finish(XvcCtx* c) {
    const XvcPack* k = c->job->pack;
    char p[2 * PATH_CAP];
    snprintf(p, sizeof p, "%s/%s", c->out, k->file);
    XvcPackEntry* e = (XvcPackEntry*)malloc((c->npk ? c->npk : 1) * sizeof *e);
    if (!e) return -1;
    for (size_t i = 0; i < c->npk; i++) e[i] = c->pk[i].e;
    errno = 0;
    int bad = cut_file(c->pf, p, c->pend) || fseek(c->pf, (long)c->pend, SEEK_SET) || k->finish(k->user, c->pf, e, c->npk, c->pend) ||
              xvc_manifest_sync(c->pf);
    free(e);
    if (fclose(c->pf)) bad = 1;
    c->pf = NULL;
    uint64_t size, hash;
    if (!bad && !xvc_hash_file(p, &size, &hash) &&
        fprintf(c->manf, "K\t%llu\t%llx\t%s\n", (unsigned long long)size, (unsigned long long)hash, k->file) > 0 && !xvc_manifest_sync(c->manf))
        return 0;
    if (errno == ENOSPC) c->nospace = 1;
    return -1;
}

static void note_failure(XvcCtx* c, const char* what, int code, const char* why) {
    c->count[XVC_N_FAILED]++;
    c->bad = 1;
    if (c->optional) c->optional_failed = 1; else c->required_failed = 1;
    fprintf(c->log, "FAILED %s %d %s\n", what, code, c->in);
    if (c->hooks && c->hooks->file_error) c->hooks->file_error(c->hooks->user, c->in, code, why && *why ? why : what); /* FW: the why text, so the device log says what failed */
}
void xvc_fail(XvcCtx* c, const char* what, int code, const char* why) {
    if (serial_only(c)) return;
    if (c->cancelled) return; /* the reads were cut off on purpose */
    if (errno == ENOSPC) c->nospace = 1;
    note_failure(c, what, code, why);
    rep_add(REP_FAILED, c->in, -1, "%s", why);
}

// FW: xvc xact side slot: report lines of the XACT kind. On the side thread they are buffered (rep_add is not thread-safe) and
// replayed in order by the caller at the file's commit; elsewhere they go straight to the report.
XvcCtx* xvc_note_ctx(void);
XvcCtx* xvc_note_ctx(void) {
    Slot* w = self_slot();
    return w ? &w->x : g_job;
}
void xvc_rep(XvcCtx* c, RepCat cat, const char* path, int wave, const char* fmt, ...);
void xvc_rep(XvcCtx* c, RepCat cat, const char* path, int wave, const char* fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (!c || !c->worker) { rep_add(cat, path, wave, "%s", b); return; }
    if (c->nnotes == c->capnotes) {
        int cap = c->capnotes ? c->capnotes * 2 : 16;
        XvcNote* n = (XvcNote*)realloc(c->notes, (size_t)cap * sizeof *n);
        if (!n) { c->worker->redo = 1; return; } /* the caller redoes the file and reports it */
        c->notes = n;
        c->capnotes = cap;
    }
    XvcNote* n = &c->notes[c->nnotes];
    n->cat = (int)cat;
    n->wave = wave;
    n->path = strdup(path);
    n->why = strdup(b);
    if (!n->path || !n->why) { free(n->path); free(n->why); c->worker->redo = 1; return; }
    c->nnotes++;
}
int xvc_rep_has(XvcCtx* c, const char* path);
int xvc_rep_has(XvcCtx* c, const char* path) {
    if (!c || !c->worker) return rep_has(path);
    for (int i = 0; i < c->nnotes; i++)
        if (!strcmp(c->notes[i].path, path)) return 1;
    return 0;
}
static void notes_free(XvcCtx* c) {
    for (int i = 0; i < c->nnotes; i++) { free(c->notes[i].path); free(c->notes[i].why); }
    free(c->notes);
    c->notes = NULL;
    c->nnotes = c->capnotes = 0;
}

/* commits the temporary outputs; the Vita does not rename over an existing file */
static void commit(XvcCtx* c) {
    for (int i = 0; i < c->ntmp; i++) {
        char dst[PATH_CAP];
        struct stat sb;
        snprintf(dst, sizeof dst, "%.*s", (int)(strlen(c->tmp[i]) - strlen(TMP_EXT)), c->tmp[i]);
        // FW: FW-XVC-TMF-SPEED: rename first (one call when dst is free); stat and remove only when it fails
        int rf = rename(c->tmp[i], dst);
        if (rf) {
            if (stat(c->tmp[i], &sb)) continue; /* never written */
            remove(dst);
            rf = rename(c->tmp[i], dst);
        }
        if (rf) {
            remove(c->tmp[i]);
            xvc_fail(c, "rename", -1, "cannot rename the output");
        } else {
            snprintf(c->done[c->ndone++], PATH_CAP, "%s", dst);
        }
    }
    c->ntmp = 0;
}

/* also xc_openfail_hook, for the decoders' own outputs */
static void open_failed(const char* path, int e) {
    Slot* w = self_slot();
    if (w) { w->redo = 1; return; }
    if (g_job) {
        g_job->bad = 1;
        if (e == ENOSPC) g_job->nospace = 1;
    }
    if (g_job && g_job->log) fprintf(g_job->log, "OPEN FAILED errno %d %s\n", e, path);
    else fprintf(stderr, "xvc: open failed, errno %d: %s\n", e, path);
}

FILE* xvc_fopen_out(const char* path, const char* mode) {
    if (!self_slot()) sample_heap_often();
    FILE* f = fopen(path, mode);
    if (!f) {
        int e = errno;
        open_failed(path, e);
        errno = e;
    }
    return f;
}

// FW: FW-XVC-PARALLEL hash cache (XvcJob.hash_par / env XVC_HASH_PAR): record() read every output back and FNV-hashed it on the caller
// thread (xvc_hash_file). With the option, the worker that wrote a file (or the copy loop) hashes it and record_output takes the
// result from this cache: same manifest lines. record_output re-checks the size and falls back to reading the file.
typedef struct { char* path; uint64_t size, hash; } HEnt;
static HEnt* g_hc;
static size_t g_hcn, g_hccap;
static pthread_mutex_t g_hlock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_hash_us[3]; // 0 caller read-back hashing, 1 hashing off the read-back path, 2 cache hits
static uint32_t now_us(void);
static void hc_put(const char* path, uint64_t size, uint64_t hash) {
    char* d = strdup(path);
    if (!d) return;
    pthread_mutex_lock(&g_hlock);
    for (size_t i = 0; i < g_hcn && d; i++)
        if (!strcmp(g_hc[i].path, path)) { free(g_hc[i].path); g_hc[i] = (HEnt){d, size, hash}; d = NULL; }
    if (d) {
        if (g_hcn == g_hccap) {
            HEnt* n = (HEnt*)realloc(g_hc, (g_hccap ? g_hccap * 2 : 64) * sizeof *n);
            if (!n) { free(d); pthread_mutex_unlock(&g_hlock); return; }
            g_hc = n;
            g_hccap = g_hccap ? g_hccap * 2 : 64;
        }
        g_hc[g_hcn++] = (HEnt){d, size, hash};
    }
    pthread_mutex_unlock(&g_hlock);
}
static int hc_take(const char* path, uint64_t* size, uint64_t* hash) {
    int hit = 0;
    pthread_mutex_lock(&g_hlock);
    for (size_t i = 0; i < g_hcn && !hit; i++)
        if (!strcmp(g_hc[i].path, path)) {
            *size = g_hc[i].size;
            *hash = g_hc[i].hash;
            free(g_hc[i].path);
            g_hc[i] = g_hc[--g_hcn];
            hit = 1;
        }
    pthread_mutex_unlock(&g_hlock);
    return hit;
}
static int hc_has(const char* path) {
    int hit = 0;
    pthread_mutex_lock(&g_hlock);
    for (size_t i = 0; i < g_hcn && !hit; i++) hit = !strcmp(g_hc[i].path, path);
    pthread_mutex_unlock(&g_hlock);
    return hit;
}
// FW: FW-XVC-EZMUZE-5MIN: the XACT exporter's hooks (any thread)
static void on_wave_out(const char* path, uint64_t size, uint64_t hash) { hc_put(path, size, hash); }
static void on_wave_walk(int done, int waves) {
    if (g_pool && g_pool->has_side && pthread_equal(g_pool->sth, pthread_self()) && waves > 0)
        __atomic_store_n(&g_side_part, (uint32_t)((uint64_t)done * 65536u / (uint32_t)waves), __ATOMIC_RELAXED);
}
static void hc_clear(void) {
    pthread_mutex_lock(&g_hlock);
    for (size_t i = 0; i < g_hcn; i++) free(g_hc[i].path);
    g_hcn = 0;
    pthread_mutex_unlock(&g_hlock);
}
/* a worker hashes the finished temp files of its task under their final names (xvc_hash_file's buffer is static: own buffer here) */
static int hash_file_own(const char* path, uint64_t* size, uint64_t* hash) {
    char* buf = (char*)malloc(1 << 16);
    FILE* f = buf ? fopen(path, "rb") : NULL;
    if (!f) { free(buf); return -1; }
    setvbuf(f, NULL, _IOFBF, 1 << 16);
    uint64_t h = xvc_hash(0, buf, 0), total = 0;
    size_t n;
    while ((n = fread(buf, 1, 1 << 16, f)) > 0) {
        h = xvc_hash(h, buf, n);
        total += n;
    }
    int bad = ferror(f);
    fclose(f);
    free(buf);
    *size = total;
    *hash = h;
    return bad ? -1 : 0;
}
static void hash_tmps(const XvcCtx* x) {
    if (!g_hpar) return;
    const uint32_t t0 = now_us();
    for (int i = 0; i < x->ntmp; i++) {
        char dst[PATH_CAP];
        uint64_t size, hash;
        snprintf(dst, sizeof dst, "%.*s", (int)(strlen(x->tmp[i]) - strlen(TMP_EXT)), x->tmp[i]);
        if (!hash_file_own(x->tmp[i], &size, &hash)) hc_put(dst, size, hash);
    }
    __atomic_fetch_add(&g_hash_us[1], now_us() - t0, __ATOMIC_RELAXED);
}

static int copy_in(XvcCtx* c) {
    const char* t = xvc_out(c, NULL);
    if (!t) return -1;
    FILE *i = xvc_open(c), *o = i ? xvc_fopen_out(t, "wb") : NULL;
    int rc = i && o ? 0 : -1;
    // FW: xvc serial overlap: per-call buffer (workers and the caller thread copy at the same time)
    char* buf = rc ? NULL : (char*)malloc(1 << 16);
    size_t n;
    uint64_t hh = xvc_hash(0, "", 0), total = 0; // FW: FW-XVC-PARALLEL hash while copying
    // FW: FW-XVC-EXEHASH: hash the whole .exe while it is copied (only with expected hashes set)
    const int chk_exe = c->job->n_exe_hash > 0 && c->job->exe_hash && has_ext(c->in, ".exe");
    uint64_t hx = hh;
    uint64_t hd = hh, hgot = 0; // FW: FW-XVC-TMF-SPEED head hash of the source, so record() need not reopen the package
    c->have_head = 0;
    if (!rc && !buf) rc = -1;
    const uint32_t t0 = now_us();
    uint32_t hus = 0;
    while (!rc && (n = fread(buf, 1, 1 << 16, i)) > 0) {
        if (fwrite(buf, 1, n, o) != n) rc = -1;
        if (chk_exe) hx = xvc_hash(hx, buf, n);
        if (hgot < XVC_HEAD_BYTES) {
            size_t k = XVC_HEAD_BYTES - hgot < n ? (size_t)(XVC_HEAD_BYTES - hgot) : n;
            hd = xvc_hash(hd, buf, k);
            hgot += k;
        }
        if (g_hpar && !rc) {
            const uint32_t h0 = now_us();
            hh = xvc_hash(hh, buf, n);
            total += n;
            hus += now_us() - h0;
        }
    }
    (void)t0;
    free(buf);
    if (i && ferror(i)) rc = -1;
    if (i) fclose(i);
    if (o && fclose(o)) rc = -1;
    if (!rc && chk_exe) {
        int hit = 0;
        for (int k = 0; k < c->job->n_exe_hash; k++) hit |= c->job->exe_hash[k] == hx;
        if (!hit) { rc = -1; __atomic_store_n(&g_wrong_exe, 1, __ATOMIC_RELAXED); }
    }
    if (!rc && !c->worker) { c->head_val = hd; c->have_head = 1; }
    if (rc) xvc_discard(c);
    else if (g_hpar) {
        char dst[PATH_CAP];
        snprintf(dst, sizeof dst, "%.*s", (int)(strlen(t) - strlen(TMP_EXT)), t);
        hc_put(dst, total, hh);
        __atomic_fetch_add(&g_hash_us[1], hus, __ATOMIC_RELAXED);
    }
    return rc;
}

static size_t file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }

/* an LZX XNB rewritten uncompressed; -1 = not one, -2 = the output could not be written (errno kept): the caller must not
 * fall back to a copy, which is smaller and may fit, and would record a different file as done */
static int unpack_xnb(XvcCtx* c) {
    FILE *f = xvc_open(c), *o = NULL;
    uint8_t h[14];
    LzxStream* z = NULL;
    int rc = -1, wfail = 0, err = 0;
    if (f && fread(h, 1, 14, f) == 14 && !memcmp(h, "XNB", 3) && (h[5] & 0xC0) == 0x80) {
        uint32_t dsz = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24), total = dsz + 10, left = dsz;
        const char* t = dsz < (64u << 20) ? xvc_out(c, NULL) : NULL;
        if (t && (z = lzx_open(file_rd, f, dsz)) && !(o = xvc_fopen_out(t, "wb"))) wfail = 1, err = errno;
        if (o) {
            h[5] &= 0x7F;
            for (int i = 0; i < 4; i++) h[6 + i] = (uint8_t)(total >> (8 * i));
            rc = fwrite(h, 1, 10, o) == 10 ? 0 : -1;
            if (rc) wfail = 1, err = errno;
            static uint8_t buf[1 << 16];
            while (!rc && left) {
                size_t n = left < sizeof buf ? left : sizeof buf;
                if (lzx_read(z, buf, n) != n) rc = -1;
                else if (fwrite(buf, 1, n, o) != n) rc = -1, wfail = 1, err = errno;
                left -= (uint32_t)n;
            }
        }
    }
    if (z) lzx_close(z);
    if (o && fclose(o) && !wfail) rc = -1, wfail = 1, err = errno;
    if (o && rc) xvc_discard(c);
    if (f) fclose(f);
    if (!wfail) return rc;
    errno = err;
    return -2;
}

/* reader name of the primary object ("" = unreadable header), its description, and the unpacked size */
static uint32_t g_hdr_reads; // FW: FW-PASS-D16: XNB headers actually opened (shown in the job summary; the host test wants one per XNB)
// flags (may be NULL): h[5] when the 14 header bytes were read, else 0
static void probe_xnb_at(const char* path, uint64_t size, char* reader, size_t rcap, char* kind, size_t kcap, uint64_t* unpacked, uint8_t* flags) {
    __atomic_fetch_add(&g_hdr_reads, 1, __ATOMIC_RELAXED);
    FILE* f = open_hook(path);
    uint8_t h[14];
    size_t got = f ? fread(h, 1, 14, f) : 0;
    reader[0] = 0;
    *unpacked = size;
    if (flags) *flags = 0;
    if (got < 6 || memcmp(h, "XNB", 3)) { snprintf(kind, kcap, "not a readable XNB"); if (f) fclose(f); return; }
    if (flags && got == 14) *flags = h[5];
    if (got == 14 && (h[5] & 0xC0)) *unpacked = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24);
    rewind(f);
    XnbStream s;
    int rc = xnb_stream_open(&s, file_rd, f);
    if (rc != XNB_OK) snprintf(kind, kcap, "XNB v%d platform '%c', type unknown (%s)", h[4], h[3], xnb_strerror(rc));
    else {
        const char* n = s.primary_id >= 1 && s.primary_id <= s.nrn ? s.rn[s.primary_id - 1] : NULL;
        if (!n) snprintf(kind, kcap, "XNB v%d platform '%c', %s", h[4], h[3], s.primary_id ? "type id outside the reader list" : "null object");
        else {
            snprintf(reader, rcap, "%s", n);
            const char* pre = "Microsoft.Xna.Framework.Content.";
            if (!strncmp(n, pre, strlen(pre))) n += strlen(pre);
            int len = (int)strcspn(n, ",");
            snprintf(kind, kcap, "XNB v%d platform '%c', reader %.*s%s", h[4], h[3], len, n, strstr(n, "[[") && n[len] ? "]]" : "");
        }
        xnb_stream_close(&s);
    }
    fclose(f);
}

static void probe_xnb(XvcCtx* c, char* reader, size_t rcap, char* kind, size_t kcap, uint64_t* unpacked) {
    probe_xnb_at(c->in, c->size, reader, rcap, kind, kcap, unpacked, NULL);
}

// FW: FW-PASS-D16: one header read per XNB. The scheduler sort, the pool submit and the serial item all asked for the reader name and the
// unpacked size of the same file; the answers are kept per path (reader, size, flag byte) for the length of the job. Caller thread only.
// XVC_HDR_CACHE=0 restores the repeated reads (test A/B). The failure report still probes itself (it needs the description text).
typedef struct { char* path; uint64_t unpacked; uint8_t flags; char reader[160]; } HdrEnt;
static HdrEnt* g_xh;
static uint32_t g_xh_n, g_xh_cap;
static int g_xh_off = -1;

static uint32_t xh_hash(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}
static HdrEnt* xh_find(const char* path) {
    if (!g_xh_cap) return NULL;
    for (uint32_t i = xh_hash(path) & (g_xh_cap - 1);; i = (i + 1) & (g_xh_cap - 1)) {
        if (!g_xh[i].path) return NULL;
        if (!strcmp(g_xh[i].path, path)) return &g_xh[i];
    }
}
static void xh_put(const char* path, const char* reader, uint64_t unpacked, uint8_t flags) {
    if ((g_xh_n + 1) * 2 > g_xh_cap) { /* grow: rehash */
        uint32_t nc = g_xh_cap ? g_xh_cap * 2 : 256;
        HdrEnt* nt = (HdrEnt*)calloc(nc, sizeof *nt);
        if (!nt) return; /* no cache is not an error */
        for (uint32_t k = 0; k < g_xh_cap; k++)
            if (g_xh[k].path) {
                uint32_t i = xh_hash(g_xh[k].path) & (nc - 1);
                while (nt[i].path) i = (i + 1) & (nc - 1);
                nt[i] = g_xh[k];
            }
        free(g_xh); g_xh = nt; g_xh_cap = nc;
    }
    char* p = strdup(path);
    if (!p) return;
    uint32_t i = xh_hash(path) & (g_xh_cap - 1);
    while (g_xh[i].path) i = (i + 1) & (g_xh_cap - 1);
    g_xh[i].path = p; g_xh[i].unpacked = unpacked; g_xh[i].flags = flags;
    snprintf(g_xh[i].reader, sizeof g_xh[i].reader, "%s", reader);
    g_xh_n++;
}
static void xh_free(void) {
    for (uint32_t k = 0; k < g_xh_cap; k++) free(g_xh[k].path);
    free(g_xh); g_xh = NULL; g_xh_n = g_xh_cap = 0;
}
/* reader name ("" = unreadable) and unpacked size of the XNB at path (size = its file size), from the cache after the first ask */
static void probe_hdr(XvcCtx* c, const char* path, uint64_t size, char* reader, size_t rcap, uint64_t* unpacked, uint8_t* flags) {
    if (g_xh_off < 0) { const char* e = getenv("XVC_HDR_CACHE"); g_xh_off = e && *e == '0'; }
    int use = !g_xh_off && !c->worker;
    HdrEnt* h = use ? xh_find(path) : NULL;
    uint8_t fl = 0;
    if (h) {
        snprintf(reader, rcap, "%s", h->reader);
        *unpacked = h->unpacked;
        if (flags) *flags = h->flags;
        return;
    }
    char kind[256];
    probe_xnb_at(path, size, reader, rcap, kind, sizeof kind, unpacked, &fl);
    if (flags) *flags = fl;
    if (use && !c->cancelled) xh_put(path, reader, *unpacked, fl);
}

void xvc_keep_xnb(XvcCtx* c) {
    if (serial_only(c)) return;
    int u = unpack_xnb(c);
    if (u == -2) xvc_fail(c, "write", -1, "write failed");
    else if (u && copy_in(c) && !c->cancelled) xvc_fail(c, "copy", -1, "copy failed");
}

void xvc_fail_xnb(XvcCtx* c, const char* what, int code, const char* why) {
    char reader[160], kind[256];
    uint64_t sz;
    if (serial_only(c) || c->cancelled) return;
    if (code == XNB_ERR_NOMEM) c->nomem = 1;
    xvc_discard(c);
    probe_xnb(c, reader, sizeof reader, kind, sizeof kind, &sz);
    note_failure(c, what, code, why);
    if (c->job->pack) { /* no content tree: the original simply stays */
        rep_add(REP_FAILED, c->in, -1, "%s converter: %s (error %d); %s; not in the pack", what, why, code, kind);
        return;
    }
    int unpacked = !unpack_xnb(c), copied = unpacked || !copy_in(c);
    rep_add(REP_FAILED, c->in, -1, "%s converter: %s (error %d); %s; %s", what, why, code, kind,
            unpacked ? "XNB written uncompressed (readable by the game's own type reader)" : copied ? "XNB copied unchanged" : "copy failed too");
}

static int has_ext(const char* name, const char* ext) {
    size_t n = strlen(name), e = strlen(ext);
    return n > e && !strcasecmp(name + n - e, ext);
}

static int glob_match(const char* g, const char* s) {
    const char *star = NULL, *back = NULL;
    while (*s) {
        if (*g == '*') { star = ++g; back = s; }
        else if (*g == '?' || (*g && !strncasecmp(g, s, 1))) { g++; s++; }
        else if (star) { g = star; s = ++back; }
        else return 0;
    }
    while (*g == '*') g++;
    return !*g;
}

/* The output of texture and xact also depends on option policy. The low byte (XVC_VER_KIND_MASK) stays the kind's version, which is
 * all xvc_record_current compares; a resume compares the whole value, so a changed policy redoes the item. */
static const XvcRepaint* repaint_for(const XvcJob* job, const char* rel) {
    for (const XvcRepaint* r = job->repaint; r && r->glob; r++)
        if (glob_match(r->glob, rel)) return r->paint ? r : NULL;
    return NULL;
}

// FW: FW-XACT-BANK-OGG: the smallest WAV (bytes) that becomes .ogg, 0 = none
static uint64_t xact_ogg_min(const XvcJob* job) {
    return job->xact_ogg <= 0 ? 0 : job->xact_ogg == 1 ? (uint64_t)XVC_XACT_STREAM_BYTES : (uint64_t)job->xact_ogg << 10;
}

static uint32_t policy_version_job(const XvcJob* job, const char* kind, uint32_t v, const char* rel) {
    uint64_t keep = job->audio_keep_bytes;
    if (!strcmp(kind, "texture")) { /* upper bits: mip policy, then the paint's version */
        const XvcRepaint* r = repaint_for(job, rel);
        uint32_t paint = r ? (((uint32_t)xvc_hash(0, &r->version, sizeof r->version) & 0x3FFFFF) | 1) << 9 : 0;
        uint32_t out = (v & XVC_VER_KIND_MASK) | (job->keep_mips ? 0x100u : 0) | paint;
        const XvcTexOpt* t = job->tex; // FW: xvc texture options: a changed mode or override file redoes the texture
        if (t && (t->dxt || t->override_dir || t->dxt_mips)) {
            uint32_t mix[2] = { (uint32_t)t->dxt | (t->dxt_mips ? 0x200u : 0), 0 };
            char p[1100];
            struct stat st;
            if (t->override_dir && snprintf(p, sizeof p, "%s/%s", t->override_dir, rel) < (int)sizeof p) {
                char *dot = strrchr(p, '.'), *sl = strrchr(p, '/');
                if (dot && dot > sl) *dot = 0;
                size_t base = strlen(p);
                static const char* const ext[3] = { ".xtex", ".dxt", ".dxl" };
                for (int i = 0; i < 3; i++) {
                    snprintf(p + base, sizeof p - base, "%s", ext[i]);
                    if (!stat(p, &st)) { mix[1] = (uint32_t)st.st_size ^ (uint32_t)st.st_mtime ^ (uint32_t)(i + 1) << 28; break; }
                }
            }
            out ^= (((uint32_t)xvc_hash(0, mix, sizeof mix) & 0x7FFFFF) | 1) << 9;
        }
        return out;
    }
    // FW: ZG-VB-GETDATA: kept tangents (and model_keep_tag) are option bits of the models; off = the bare kind version, so a copy made
    // with them is redone
    if (!strcmp(kind, "model"))
        return (v & XVC_VER_KIND_MASK) | (job->model_tangents ? 0x100u : 0) | (job->model_keep_tag ? 0x200u : 0);
    if (strcmp(kind, "xact")) return v;
    if (job->xact_max_pcm_mb > 0) keep ^= (uint64_t)job->xact_max_pcm_mb << 44; // FW: FW-XACT-BANK-OGG: above any real keep size
#ifdef XVC_OGG_ENC // FW: FW-XACT-BANK-OGG: only with the encoder: banks a build without it wrote as WAV are redone by one that has it
    if (job->xact_ogg > 0) {
        const uint64_t mix[2] = { keep, xact_ogg_min(job) };
        keep = xvc_hash(0, mix, sizeof mix) | 1;
    }
#endif
    if (!keep) return v & XVC_VER_KIND_MASK; /* v may be a recorded version: a policy switched off must redo the bank too */
    return (v & XVC_VER_KIND_MASK) | ((((uint32_t)xvc_hash(0, &keep, sizeof keep) & 0xFFFFFF) | 1) << 8);
}

static uint32_t policy_version(const XvcCtx* c, const char* kind, uint32_t v, const char* rel) {
    return policy_version_job(c->job, kind, v, rel);
}

// FW: xvc option check of a finished copy: 1 = every converted record already carries the option bits this job would write (no manifest
// = 1), 0 = a job would redo items. The same function and the same record path as the resume compare, so a job's redo makes it 1.
int xvc_policy_current(const XvcJob* job) {
    XvcManifest m;
    if (!job || !job->out_dir || xvc_manifest_load(&m, job->out_dir)) return 1;
    int same = 1;
    for (size_t i = 0; same && i < m.n; i++) {
        const XvcRec* r = &m.recs[i];
        if (!strcmp(r->kind, "copy") || !strcmp(r->kind, "keep") || !strcmp(r->kind, "skip") || !strcmp(r->kind, "left") ||
            !strcmp(r->kind, "optfail"))
            continue; /* these carry the kinds signature, not option bits */
        same = r->ver == policy_version_job(job, r->kind, r->ver, r->rel);
    }
    xvc_manifest_free(&m);
    return same;
}

// FW: FW-XVC-XACT-WIRE-LATE: a finished copy made before the job asked for xact_wire gets <out_dir>/xact.txt from its own output tree
// (the source is not read, so it works after the originals are deleted). Not an option bit of xvc_policy_current: that would redo
// items every boot. The file is written also with no banks (empty), so the next call finds it and does nothing.
int xvc_xact_wire_missing(const char* out_dir, int xact_wire, char* err, size_t errn) {
    if (!out_dir || !xact_wire || xvc_state(out_dir, NULL) < XVC_STATE_COMPLETE) return 0; /* NONE: not converted by xvc */
    char p[PATH_CAP + 16]; /* room for the whole name: -Werror=format-truncation (run_fxlib.sh) */
    snprintf(p, sizeof p, "%.1023s/xact.txt", out_dir);
    FILE* f = fopen(p, "rb");
    if (f) { fclose(f); return 0; }
    XvcLayout l;
    memset(&l, 0, sizeof l);
    l.xact_wire = xact_wire;
    return xvc_layout_run(&l, out_dir, NULL, err, errn) ? -1 : 1;
}

// FW: xvc per-kind timing: task time (summed over worker threads) in microseconds, 0 tex, 1 xact, 2 other kinds, 3 copy
static uint32_t g_task_us[4];
static uint32_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000000u + (uint32_t)ts.tv_nsec / 1000u);
}
static uint32_t g_ph[3]; // FW: xvc phase timing (us)
static void task_add(int slot, uint32_t t0) { __atomic_fetch_add(&g_task_us[slot], now_us() - t0, __ATOMIC_RELAXED); }

/* offers the file to the kinds in order; 1 = one took it */
static int dispatch(XvcCtx* c, const char* reader, const char* rel) {
    for (const XvcKind* const* k = c->job->kinds; *k; k++) {
        if (!(*k)->match(reader, rel)) continue;
        // FW: xvc xact side slot: the side thread runs the XACT kind though it is not marked parallel (its reports are buffered)
        // FW: XVC-SONG-LANES: a lane thread runs the song kinds (their reports are buffered, their songs.txt line written at commit)
        if (c->worker && !(*k)->parallel && !(g_pool && c->worker == &g_pool->side && !strcmp((*k)->name, "xact")) &&
            !(c->worker->lane && !strncmp((*k)->name, "song", 4))) { serial_only(c); return 1; }
        errno = 0;
        c->kind = (*k)->name;
        c->version = policy_version(c, (*k)->name, (*k)->version, rel);
        c->rel = rel;
        c->repaint = repaint_for(c->job, rel);
        const uint32_t tk = now_us(); // FW: xvc per-kind timing
        if (!strcmp((*k)->name, "texture")) ps_add(c->worker ? 0 : 1); // FW: xvc pool stats
        const int kr =(*k)->convert(c);
        task_add(!strcmp((*k)->name, "texture") ? 0 : !strcmp((*k)->name, "xact") ? 1 : 2, tk);
        if (kr == XVC_DONE) return 1;
        xvc_discard(c);
    }
    return 0;
}

/* before record(): the file's entries are on disk, or the file has failed */
static void pack_settle(XvcCtx* c) {
    if (!c->job->pack || c->cancelled) return;
    if (c->npk > c->mark && !c->pack_err) {
        errno = 0;
        if (xvc_manifest_sync(c->pf)) c->pack_err = errno ? errno : EIO;
    }
    if (c->pack_err && !c->bad) {
        errno = c->pack_err;
        xvc_fail(c, "pack", -1, c->pack_err == EINVAL ? "bad or repeated pack entry name" : "cannot add to the pack");
    }
}

static void passed_through(XvcCtx* c, const char* how) {
    c->kind = how;
    c->version = xvc_kinds_signature(c->job->kinds);
}

/* a pack job has no content tree to copy into; the record has no output, so the original is never deleted */
static void left_out(XvcCtx* c) {
    passed_through(c, "left");
    rep_add(REP_LEFTOUT, c->in, -1, "no converter takes it: not in the pack");
}

static void copy_other(XvcCtx* c, const char* rel) {
    passed_through(c, "copy");
    const uint32_t tk = now_us(); // FW: xvc per-kind timing
    const int cfail = copy_in(c);
    task_add(3, tk);
    if (cfail) {
        if (!c->cancelled) xvc_fail(c, "copy", -1, "copy failed");
        return;
    }
    const char *name = strrchr(rel, '/'), *dot;
    name = name ? name + 1 : rel;
    dot = strrchr(name, '.');
    c->count[XVC_N_COPIED]++;
    rep_add(REP_COPIED, c->in, -1, "%s%s", dot ? "file type " : "file without extension", dot ? dot : "");
}

// FW: FW-XVC-TMF-COPY: a plain copy on a worker (the caller held the source in memory); 0 = failed, the caller redoes it serially
static int copy_worker(XvcCtx* c, const char* rel) {
    passed_through(c, "copy");
    const uint32_t tk = now_us();
    const int cfail = copy_in(c);
    task_add(3, tk);
    if (cfail) return 0;
    const char *name = strrchr(rel, '/'), *dot;
    name = name ? name + 1 : rel;
    dot = strrchr(name, '.');
    c->count[XVC_N_COPIED]++;
    xvc_rep(c, REP_COPIED, c->in, -1, "%s%s", dot ? "file type " : "file without extension", dot ? dot : "");
    return 1;
}

static int rule_for(XvcCtx* c, const char* rel) {
    c->optional = 0;
    for (const XvcRule* r = c->job->rules; r && r->glob; r++)
        if (glob_match(r->glob, rel)) { c->optional = r->optional; return r->action; }
    return XVC_RULE_DEFAULT;
}

/* by the first kind that claims the file; none: it is streamed to the output */
// FW: xvc (origin: new) a file over mem_cap/2 is NOMEM before it is read, whatever its unpacked size claims
static int over_cap(const XvcCtx* c, const char* reader, const char* rel, uint64_t unpacked, uint64_t fsize) {
    const XvcKind* const* k = c->job->kinds;
    while (*k && !(*k)->match(reader, rel)) k++;
    if (!c->job->mem_cap || !*k || (*k)->held < 0) return 0;
    if (fsize > c->job->mem_cap / 2) return 1;
    return unpacked * ((*k)->held ? (*k)->held : 2) > c->job->mem_cap;
}

static void item(XvcCtx* c, const char* rel, int action) {
    if (action == XVC_RULE_SKIP) { passed_through(c, "skip"); return; }
    if (action == XVC_RULE_COPY) { copy_other(c, rel); return; }
    if (has_ext(rel, ".xnb")) {
        char reader[160], kind[256];
        uint64_t unpacked;
        if (action == XVC_RULE_KEEP_XNB) { passed_through(c, "keep"); xvc_keep_xnb(c); c->count[XVC_N_KEPT]++; return; }
        probe_hdr(c, c->in, c->size, reader, sizeof reader, &unpacked, NULL); // FW: FW-PASS-D16 (the description text is read only where it is shown)
        if (c->cancelled) return;
        if (over_cap(c, reader, rel, unpacked, c->size)) {
            c->nomem = 1;
            xvc_fail_xnb(c, "memory", XNB_ERR_NOMEM, "needs more memory than allowed");
            return;
        }
        if (dispatch(c, reader, rel)) return;
        if (c->job->pack) { left_out(c); return; }
        /* a type no kind takes: the game's own type reader loads the XNB */
        passed_through(c, "keep");
        int u = unpack_xnb(c), un = !u;
        if (u == -2) { xvc_fail(c, "write", -1, "write failed"); return; }
        if (!un && copy_in(c)) { if (!c->cancelled) xvc_fail(c, "copy", -1, "copy failed"); return; }
        c->count[XVC_N_KEPT]++;
        c->kept = 1;
        fprintf(c->log, "KEPT %s\n", c->in);
        probe_xnb(c, reader, sizeof reader, kind, sizeof kind, &unpacked); // FW: FW-PASS-D16: the description, only for this rare report line
        rep_add(REP_KEPT, c->in, -1, "unsupported type: %s%s", kind, un ? "; written uncompressed" : "");
        return;
    }
    if (dispatch(c, NULL, rel)) return;
    if (has_ext(rel, ".dll") || (has_ext(rel, ".exe") && !c->job->copy_exe)) { // FW: FW-XVC-COPYEXE
        passed_through(c, "skip");
        rep_add(REP_LEFTOUT, c->in, -1, ".NET assembly or program (compiled into the port)");
    } else if (c->job->pack) left_out(c);
    else copy_other(c, rel);
}

/* ---- resume ---- */
static int head_hash(XvcCtx* c, uint32_t i, uint64_t* hash) {
    static char buf[XVC_HEAD_BYTES];
    XvcFile* f = xvc_file_open(c->src, i, NULL, 0);
    size_t got = 0;
    int ok = f && xvc_file_read_at(f, 0, buf, sizeof buf, &got) == XVC_SRC_OK;
    if (f) xvc_file_close(f);
    *hash = xvc_hash(0, buf, got);
    return ok;
}

/* puts back into the counts and lists what converting this file added to them */
static void replay(XvcCtx* c, const XvcRec* r) {
    if (r->kept) fprintf(c->log, "KEPT %s\n", c->in);
    for (int i = 0; i < r->nlines; i++) {
        char* l = r->lines[i];
        if (l[0] == 'N') {
            char* p = l + 1;
            for (int k = 0; k < XVC_N_COUNT; k++) c->count[k] += (int)strtol(p, &p, 10);
        } else if (l[0] == 'S') {
            fprintf(c->songs, "%s/%s\n", c->out, l + 2);
        } else if (l[0] == 'R') {
            char* p = l + 1;
            int cat = (int)strtol(p, &p, 10), wave = (int)strtol(p, &p, 10);
            char *path = *p ? p + 1 : p, *why = strchr(path, '\t'), full[PATH_CAP];
            if (!why || cat < 0 || cat >= REP_CATS) continue;
            *why = 0; /* split for rep_add, restored below (a record is replayed once per run) */
            int whole = *path == '/' || strchr(path, ':') != NULL;
            if (snprintf(full, sizeof full, "%s", whole ? "" : c->root) >= (int)sizeof full) full[0] = 0;
            size_t used = strlen(full);
            snprintf(full + used, sizeof full - used, "%s%.700s", whole ? "" : "/", path);
            *why = '\t';
            rep_add((RepCat)cat, full, wave, "%s", why + 1);
        }
    }
}

/* Drops what an earlier run left for this file: the XACT exporter keeps files that exist, and a failed XNB leaves a copy
 * of the XNB that a good run must not have beside its output. */
static void clear_stale(XvcCtx* c, const char* rel) {
    char p[PATH_CAP + 300];
    if (has_ext(rel, ".xnb")) remove(c->mirror);
    else if (has_ext(rel, ".xsb") || has_ext(rel, ".xgs")) {
        static const char* const tail[] = { "", ".json", ".tmp", ".json.tmp" };
        for (int i = 0; i < 4; i++) {
            snprintf(p, sizeof p, "%s%s", c->mirror, tail[i]);
            remove(p);
        }
    } else if (has_ext(rel, ".xwb")) {
        snprintf(p, sizeof p, "%s.waves", c->mirror);
        DIR* d = opendir(p);
        struct dirent* e;
        while (d && (e = readdir(d))) {
            const char* n = e->d_name;
            if ((*n >= '0' && *n <= '9') || !strncmp(n, "bank.", 5)) {
                snprintf(p, sizeof p, "%s.waves/%s", c->mirror, n);
                remove(p);
            }
        }
        if (d) closedir(d);
    }
}

/* a folder of files only, as fxlib writes it */
static void drop_flat_dir(const char* dir) {
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* e;
    char p[PATH_CAP + 300];
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        remove(p);
    }
    closedir(d);
    rmdir(dir);
    __atomic_fetch_add(&g_pgen, 1, __ATOMIC_RELAXED);
}

/* temporary files of a run that was killed */
static void sweep(char* dir, size_t cap, int depth) {
    DIR* d = opendir(dir);
    if (!d) return;
    size_t n = strlen(dir);
    struct dirent* e;
    while ((e = readdir(d))) {
        struct stat sb;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (snprintf(dir + n, cap - n, "/%s", e->d_name) < (int)(cap - n) && !stat(dir, &sb)) {
            if (S_ISDIR(sb.st_mode)) { if (depth < 24) sweep(dir, cap, depth + 1); }
            else if (has_ext(e->d_name, TMP_EXT)) remove(dir);
        }
        dir[n] = 0;
    }
    closedir(d);
}

static int record_output(XvcCtx* c, const char* path) {
    uint64_t size, hash;
    struct stat sb;
    // FW: FW-XVC-PARALLEL hash cache hit: same size on disk = the hash taken when the file was written
    if (g_hpar && hc_take(path, &size, &hash) && !stat(path, &sb) && (uint64_t)sb.st_size == size) __atomic_fetch_add(&g_hash_us[2], 1, __ATOMIC_RELAXED);
    else {
        const uint32_t t0 = now_us();
        const int bad = xvc_hash_file(path, &size, &hash);
        __atomic_fetch_add(&g_hash_us[0], now_us() - t0, __ATOMIC_RELAXED);
        if (bad) return 0;
    }
    fprintf(c->manf, "O\t%llu\t%llx\t%s\n", (unsigned long long)size, (unsigned long long)hash, path + strlen(c->out) + 1);
    return 1;
}

/* the XACT exporter names its own outputs; 0 = one cannot be read back */
static int record_xact(XvcCtx* c, const char* rel) {
    char p[PATH_CAP + 300];
    struct stat sb;
    int ok = 1;
    if (has_ext(rel, ".xsb") || has_ext(rel, ".xgs")) {
        ok = record_output(c, c->mirror);
        snprintf(p, sizeof p, "%s.json", c->mirror);
        if (!stat(p, &sb)) ok &= record_output(c, p);
    } else if (has_ext(rel, ".xwb")) {
        snprintf(p, sizeof p, "%s.waves", c->mirror);
        DIR* d = opendir(p);
        struct dirent* e;
        while (d && (e = readdir(d))) {
            snprintf(p, sizeof p, "%s.waves/%s", c->mirror, e->d_name);
            if (!has_ext(e->d_name, ".tmp") && !has_ext(e->d_name, ".ima") && !stat(p, &sb) && !S_ISDIR(sb.st_mode)) ok &= record_output(c, p);
        }
        if (d) closedir(d);
    }
    return ok;
}

// FW: FW-XVC-PARALLEL the side thread hashes the outputs record_xact will list (same names)
static void hash_xact_outputs(const XvcCtx* x, const char* rel) {
    if (!g_hpar) return;
    const uint32_t t0 = now_us();
    char p[PATH_CAP + 300];
    struct stat sb;
    uint64_t size, hash;
    if (has_ext(rel, ".xsb") || has_ext(rel, ".xgs")) {
        if (!hash_file_own(x->mirror, &size, &hash)) hc_put(x->mirror, size, hash);
        snprintf(p, sizeof p, "%s.json", x->mirror);
        if (!stat(p, &sb) && !hash_file_own(p, &size, &hash)) hc_put(p, size, hash);
    } else if (has_ext(rel, ".xwb")) {
        snprintf(p, sizeof p, "%s.waves", x->mirror);
        DIR* d = opendir(p);
        struct dirent* e;
        while (d && (e = readdir(d))) {
            snprintf(p, sizeof p, "%s.waves/%s", x->mirror, e->d_name);
            if (!hc_has(p) && !has_ext(e->d_name, ".tmp") && !has_ext(e->d_name, ".ima") && !stat(p, &sb) && !S_ISDIR(sb.st_mode) &&
                !hash_file_own(p, &size, &hash))
                hc_put(p, size, hash);
        }
        if (d) closedir(d);
    }
    __atomic_fetch_add(&g_hash_us[1], now_us() - t0, __ATOMIC_RELAXED);
}

/* appends the finished file's record; only after its outputs have their real names */
static void record(XvcCtx* c, uint32_t i, const char* rel, int action, const int* before, size_t reps) {
    RepCat cat;
    int wave, lost = 0;
    const char *path, *why;
    for (size_t k = reps; k < rep_size(); k++) {
        rep_get(k, &cat, &wave, &path, &why);
        if (cat == REP_FAILED) c->bad = 1;
    }
    /* a failed file is done again next run; an optional one is still noted, so that the run counts as complete */
    if (c->bad) {
        pack_rollback(c);
        if (!c->optional) return;
        c->kind = "optfail";
        c->version = 0;
        c->kept = 0;
    }
    uint64_t hash;
    for (const char* s = rel; *s; s++)
        if ((unsigned char)*s < 32) return;
    if (!c->kind) return;
    if (c->hashed) hash = *c->hashed;
    else if (c->have_head) hash = c->head_val;
    else if (!head_hash(c, i, &hash)) return;
    fprintf(c->manf, "I\t%llu\t%llx\t%u\t%d\t%d\t%d\t%s\t%s\n", (unsigned long long)c->size, (unsigned long long)hash,
            (unsigned)c->version, action, c->optional, c->kept, c->kind, rel);
    if (!c->bad) {
        fputc('N', c->manf);
        for (int k = 0; k < XVC_N_COUNT; k++) fprintf(c->manf, " %d", c->count[k] - before[k]);
        fputc('\n', c->manf);
        for (int k = 0; k < c->ndone; k++) lost |= !record_output(c, c->done[k]);
        /* in a pack job only the built-in exporter writes files of its own naming */
        if (c->job->pack ? !strcmp(c->kind, "xact") : strcmp(c->kind, "copy") && strcmp(c->kind, "keep") && strcmp(c->kind, "skip"))
            lost |= !record_xact(c, rel);
        for (size_t k = c->mark; k < c->npk; k++) {
            const XvcPackEntry* p = &c->pk[k].e;
            fprintf(c->manf, "P\t%llu\t%u\t%x\t%x\t%x\t%x\t%x\t%s\n", (unsigned long long)p->offset, (unsigned)p->size, (unsigned)p->crc32,
                    (unsigned)p->info[0], (unsigned)p->info[1], (unsigned)p->info[2], (unsigned)p->info[3], p->name);
        }
        if (*c->song) fprintf(c->manf, "S\t%s\n", c->song);
        for (size_t k = reps; k < rep_size(); k++) {
            rep_get(k, &cat, &wave, &path, &why);
            fprintf(c->manf, "R\t%d\t%d\t%s\t%s\n", (int)cat, wave, path, why);
        }
    }
    if (!lost) fputs(".\n", c->manf);
    else {
        /* the record above does not count without its "."; this one replaces any older one: redone next run, never deleted */
        static const char why[] = "output cannot be read back";
        rep_add(REP_NOOUTPUT, c->in, -1, "%s", why);
        fprintf(c->manf, "I\t%llu\t%llx\t0\t%d\t%d\t0\toptfail\t%s\nR\t%d\t-1\t%s\t%s\n.\n", (unsigned long long)c->size,
                (unsigned long long)hash, action, c->optional, rel, (int)REP_NOOUTPUT, rel, why);
    }
    errno = 0;
    if (xvc_manifest_sync_lazy(c->manf)) {
        if (errno == ENOSPC) c->nospace = 1;
        note_failure(c, "manifest", -1, NULL);
        rep_add(REP_FAILED, c->in, -1, "cannot write the resume manifest");
    }
}

static int unsafe(const char* p);

/* Outputs of the old record that a redo did not write again, and that the runtime would still take before the new one: the
 * .wav/.ogg of a song redone by the other song kind, the .xmdl/.xtag of a model that now keeps its XNB or lost its tag.
 * After commit, before record; nothing is removed when anything of this file failed. */
static void drop_old_output(XvcCtx* c, const char* rel, size_t reps) {
    const XvcRec* r = xvc_manifest_find(&c->man, rel);
    if (c->bad || !c->ndone || !c->kind || !r) return;
    const int model = !strcmp(r->kind, "model") && !strcmp(c->kind, "model");
    const int song = strcmp(r->kind, c->kind) && !strncmp(r->kind, "song", 4) && !strncmp(c->kind, "song", 4);
    if (!model && !song) return;
    for (size_t k = reps; k < rep_size(); k++) { /* record() sets c->bad from these only later */
        RepCat cat;
        int wave;
        const char *at, *why;
        rep_get(k, &cat, &wave, &at, &why);
        if (cat == REP_FAILED) return;
    }
    for (int i = 0; i < r->nlines; i++) {
        const char* l = r->lines[i];
        if (l[0] != 'O') continue;
        const char* path = strrchr(l, '\t');
        /* a source file of that name owns the output now */
        if (!path || unsafe(path + 1) || xvc_manifest_find(&c->man, path + 1)) continue;
        if (model && !has_ext(path + 1, ".xmdl") && !has_ext(path + 1, ".xtag")) continue;
        char full[PATH_CAP + 300];
        snprintf(full, sizeof full, "%s/%s", c->out, path + 1);
        int k = 0;
        while (k < c->ndone && strcmp(c->done[k], full)) k++;
        if (k == c->ndone) remove(full);
    }
}

/* Converts one source file, or takes it from the manifest. 0 = not enough free space to start it. */
static int resume_item(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    const char* rel = e->path;
    int action = rule_for(c, rel);
    const XvcRec* r = xvc_manifest_find(&c->man, rel);
    uint64_t hash;
    if (r && r->size == c->size && r->action == action && r->optional == c->optional && strcmp(r->kind, "optfail") &&
        xvc_record_current(r, c->job->kinds) && r->ver == policy_version(c, r->kind, r->ver, rel) &&
 (c->job->pack || strcmp(r->kind, "left")) && head_hash(c, i, &hash) && hash == r->hash && xvc_record_outputs_ok(r, c->out) &&
        pack_reuse(c, r)) {
        replay(c, r);
        return 1;
    }
    /* sizes before conversion, so an estimate: a shortfall past it still ends in a failed write and a rerun */
    uint64_t need = action == XVC_RULE_SKIP ? 0 : c->size;
    if (action == XVC_RULE_DEFAULT && (has_ext(rel, ".xnb") || has_ext(rel, ".wma") || has_ext(rel, ".xwb"))) need *= 4;
    const XvcHooks* h = c->hooks;
    // FW: FW-XVC-TMF-SPEED: query once per 16 files; a cached value is trusted only with 64 MB to spare after the files charged
    // since the query (each at its estimate), else the real query runs: a low-space stop triggers on a fresh value.
    uint64_t room;
    if (!(h && h->free_bytes) && c->room_ok && c->room_n < 16 && c->room_c > c->room_charged + need + RESERVE + (64ull << 20)) {
        room = c->room_c - c->room_charged;
        c->room_n++;
    } else {
        room = h && h->free_bytes ? h->free_bytes(h->user, c->out) : xvc_free_space(c->out);
        c->room_c = room, c->room_ok = 1, c->room_n = 0, c->room_charged = 0;
    }
    if (room < need + RESERVE) return 0;
    c->room_charged += need;
    clear_stale(c, rel);
    c->have_head = 0;
    int before[XVC_N_COUNT];
    memcpy(before, c->count, sizeof before);
    size_t reps = rep_size();
    c->bad = c->kept = c->ndone = 0;
    c->kind = NULL;
    c->song[0] = 0;
    pack_mark(c);
    item(c, rel, action);
    if (c->cancelled) { xvc_discard(c); return 1; }
    commit(c);
    pack_settle(c);
    drop_old_output(c, rel, reps);
    record(c, i, rel, action, before, reps);
    return 1;
}

/* One file on the caller thread. 0 = stop: cancelled, or not enough free space. */
static int serial_item(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    sample_heap(); // FW: FW-PASS-D15: a commit point (one per item on the caller)
    c->size = e->size;
    c->item_read = 0;
    c->p.file = e->path;
    report_progress(c);
    if (snprintf(c->in, sizeof c->in, "%s/%s", c->root, e->path) >= (int)sizeof c->in ||
        snprintf(c->mirror, sizeof c->mirror, "%s/%s", c->out, out_rel(c->job, e->path)) >= (int)sizeof c->mirror - 32 || unsafe(e->path)) {
        c->optional = 0;
        note_failure(c, "path", -1, NULL);
        rep_add(REP_FAILED, c->in, -1, "path too long or outside the content folder");
    } else if (!resume_item(c, i, e)) {
        c->full = c->nospace = 1;
        return 0;
    }
    if (c->cancelled) return 0;
    c->base += e->size;
    c->item_read = 0;
    c->size = 0;
    c->p.done_files++;
    return 1;
}

/* ---- workers ---- */
static void* work(void* arg) {
    Pool* p = g_pool;
    int me = (int)(intptr_t)arg;
#ifdef __vita__
    // FW: xvc worker affinity: spread workers over user cores 1,2,0 (pthread default may leave them all on one core)
    { static const int cores[3] = {0x20000, 0x40000, 0x10000}; sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), cores[me % 3]); }
#endif
    pthread_mutex_lock(&p->lock);
    for (;;) {
        Slot* s = NULL;
        for (int i = 0; i < p->n && !s; i++)
            if (p->slot[(p->head + i) % SLOTS].state == S_QUEUED) s = &p->slot[(p->head + i) % SLOTS];
        if (!s) {
            if (p->quit) break;
            xvc_wake_wait(&p->wake, &p->lock);
            continue;
        }
        s->state = S_RUNNING;
        pthread_mutex_unlock(&p->lock);
        p->on[me] = s;
        ps_max(4, __atomic_add_fetch(&g_ps[8], 1, __ATOMIC_RELAXED)); // FW: xvc pool stats
        if (__atomic_load_n(&g_stop, __ATOMIC_RELAXED)) s->redo = 1;
        else if (s->copy) { if (!copy_worker(&s->x, s->e->path)) s->redo = 1; } // FW: FW-XVC-TMF-COPY
        else if (!dispatch(&s->x, s->reader, s->e->path)) s->redo = 1;
        else hash_tmps(&s->x); // FW: FW-XVC-PARALLEL
        __atomic_sub_fetch(&g_ps[8], 1, __ATOMIC_RELAXED);
        p->on[me] = NULL;
        free(s->data);
        s->data = NULL;
        pthread_mutex_lock(&p->lock);
        s->state = S_DONE;
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

// FW: xvc xact side slot: serves one XACT file at a time (never two exporters at once), outside the ring
static void* side_work(void* arg) {
    Pool* p = g_pool;
    Slot* s = &p->side;
    (void)arg;
#ifdef __vita__
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), 0x10000); /* core 0: the texture workers keep cores 1 and 2 */
#endif
    pthread_mutex_lock(&p->lock);
    for (;;) {
        if (s->state != S_QUEUED) {
            if (p->quit) break;
            xvc_wake_wait(&p->side_wake, &p->lock);
            continue;
        }
        s->state = S_RUNNING;
        pthread_mutex_unlock(&p->lock);
        const uint32_t t0 = now_us();
        if (__atomic_load_n(&g_stop, __ATOMIC_RELAXED) || getenv("XVC_SIDE_REDO") || !dispatch(&s->x, NULL, s->e->path)) s->redo = 1; /* the env switch is a test hook */
        if (!s->redo) { ps_add(9); hash_tmps(&s->x); hash_xact_outputs(&s->x, s->e->path); } // FW: FW-XVC-PARALLEL
        __atomic_fetch_add(&g_ps[10], now_us() - t0, __ATOMIC_RELAXED);
        free(s->data);
        s->data = NULL;
        pthread_mutex_lock(&p->lock);
        s->state = S_DONE;
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

// FW: XVC-SONG-LANES: one song at a time per lane thread, oldest queued first
static uint32_t g_lane_st[2]; /* songs done on a lane, lane busy us (summed over lanes) */
static void* lane_work(void* arg) {
    Pool* p = g_pool;
    int me = (int)(intptr_t)arg;
#ifdef __vita__
    { static const int cores[3] = {0x10000, 0x40000, 0x20000}; sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), cores[me % 3]); }
#endif
    pthread_mutex_lock(&p->lock);
    for (;;) {
        Slot* s = NULL;
        for (int i = 0; i < p->ln && !s; i++)
            if (p->lane[(p->lhead + i) % MAX_LANES].state == S_QUEUED) s = &p->lane[(p->lhead + i) % MAX_LANES];
        if (!s) {
            if (p->quit) break;
            xvc_wake_wait(&p->lane_wake, &p->lock);
            continue;
        }
        s->state = S_RUNNING;
        pthread_mutex_unlock(&p->lock);
        p->lon[me] = s;
        const uint32_t t0 = now_us();
        if (__atomic_load_n(&g_stop, __ATOMIC_RELAXED) || getenv("XVC_LANE_REDO") || !dispatch(&s->x, NULL, s->e->path)) s->redo = 1; /* env: test hook */
        else if (!s->redo) { hash_tmps(&s->x); __atomic_fetch_add(&g_lane_st[0], 1, __ATOMIC_RELAXED); }
        __atomic_fetch_add(&g_lane_st[1], now_us() - t0, __ATOMIC_RELAXED);
        p->lon[me] = NULL;
        free(s->data);
        s->data = NULL;
        pthread_mutex_lock(&p->lock);
        s->state = S_DONE;
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

#ifdef __vita__
// FW: xvc xact parallel decode: spread the wave decode threads over user cores
static void xact_thread_init(int idx) {
    static const int cores[3] = {0x20000, 0x40000, 0x10000};
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), cores[idx % 3]);
}
#endif
// FW: xvc xact parallel decode: XVC_XACT_TRACE=1 prints per-wave codec and decode ms and a bank total
// FW: FW-XVC-EZMUZE-5MIN: a value other than "1" is a file path: the lines are appended there (the Vita log drops stderr)
static void xact_trace(const char* line) {
    const char* t = getenv("XVC_XACT_TRACE");
    FILE* f = t && strcmp(t, "1") ? fopen(t, "ab") : NULL;
    if (f) { fprintf(f, "%s\n", line); fclose(f); return; }
    fprintf(stderr, "[xact] %s\n", line);
}

static void pool_start(const XvcJob* job) {
    int threads = job->threads;
    Pool* p = threads > 1 ? (Pool*)calloc(1, sizeof *p) : NULL;
    if (!p) return; /* one thread */
    pthread_mutex_init(&p->lock, NULL);
    xvc_wake_init(&p->wake);
    xvc_wake_init(&p->side_wake);
    xvc_wake_init(&p->lane_wake);
    g_stop = 0;
    g_pool = p;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, WORKER_STACK);
    for (int i = 0; i < threads && i < MAX_WORKERS; i++) {
        if (pthread_create(&p->th[i], &a, work, (void*)(intptr_t)i)) break;
        p->nth++;
    }
    if (p->nth && job->overlap >= 2 && !job->pack) { // FW: xvc xact side slot
        pthread_attr_setstacksize(&a, SIDE_STACK);
        p->has_side = !pthread_create(&p->sth, &a, side_work, NULL);
    }
    // FW: XVC-SONG-LANES (XvcJob.song_lanes / env XVC_SONG_LANES): only with the overlap loop, which feeds and commits them
    int lanes = job->song_lanes > 0 ? job->song_lanes : getenv("XVC_SONG_LANES") ? atoi(getenv("XVC_SONG_LANES")) : 0;
    if (p->nth && job->overlap && !job->pack && lanes > 0) {
        pthread_attr_setstacksize(&a, SIDE_STACK);
        for (int i = 0; i < lanes && i < MAX_LANES; i++) {
            if (pthread_create(&p->lth[i], &a, lane_work, (void*)(intptr_t)i)) break;
            p->nlth++;
        }
    }
    // FW: FW-XVC-SONG-STREAM: always say how many song lanes ran (0 = songs convert on the normal workers), to the job log when set
    if (lanes > 0 && g_job && g_job->log) fprintf(g_job->log, "song lanes: requested %d started %d (overlap %d)\n", lanes, p->nlth, job->overlap);
    pthread_attr_destroy(&a);
    g_pool_nth = p->nth; // FW: xvc pool stats
}

/* waits, still serving the caller's callbacks; all = every queued file, else the oldest. 0 = cancelled */
static int pool_wait(XvcCtx* c, int all) {
    Pool* p = g_pool;
    for (unsigned t = 0;; t++) {
        int busy = 0;
        pthread_mutex_lock(&p->lock);
        for (int i = 0; i < (all ? p->n : p->n > 0); i++) busy |= p->slot[(p->head + i) % SLOTS].state != S_DONE;
        pthread_mutex_unlock(&p->lock);
        if (!busy) return 1;
        if (t % 16 == 15) {
            poll_cancel(c);
            report_progress(c);
        }
        if (c->cancelled) return 0;
        usleep(2000);
    }
}

static void pool_release(Slot* s) {
    Pool* p = g_pool;
    pthread_mutex_lock(&p->lock);
    s->state = S_FREE;
    p->cost -= s->cost;
    p->need -= s->need;
    p->big -= s->big; // FW: texspeed big lane
    s->big = 0;
    p->head = (p->head + 1) % SLOTS;
    p->n--;
    pthread_mutex_unlock(&p->lock);
}

// FW: xvc xact side slot: the commit body of commit_head, shared with the side slot (not the release)
static void commit_slot(XvcCtx* c, Slot* s) {
    const XvcEntry* e = s->e;
    int before[XVC_N_COUNT];
    memcpy(before, c->count, sizeof before);
    for (int k = 0; k < XVC_N_COUNT; k++) c->count[k] += s->x.count[k];
    memcpy(c->in, s->x.in, sizeof c->in);
    memcpy(c->mirror, s->x.mirror, sizeof c->mirror);
    memcpy(c->tmp, s->x.tmp, sizeof c->tmp);
    c->ntmp = s->x.ntmp;
    c->kind = s->x.kind;
    c->version = s->x.version;
    c->optional = s->x.optional;
    const int side = s == &g_pool->side || s->lane; /* ring files keep the old behaviour exactly */
    c->bad = side ? s->x.bad : 0; /* an XACT file with failed waves sets it (xvc_note_optional) */
    if (side) {
        c->optional_failed |= s->x.optional_failed;
        c->required_failed |= s->x.required_failed;
    }
    c->kept = c->ndone = 0;
    c->song[0] = 0;
    if (s->lane && s->x.song[0]) { // FW: XVC-SONG-LANES: the songs.txt line xvc_song_line left to the commit
        fprintf(c->songs, "%s/%s\n", c->out, s->x.song);
        memcpy(c->song, s->x.song, sizeof c->song);
    }
    c->size = e->size;
    c->item_read = 0;
    c->p.file = e->path;
    size_t reps = rep_size();
    for (int k = 0; k < s->x.nnotes; k++) /* a side-slot file's report lines, in the order it made them */
        rep_add((RepCat)s->x.notes[k].cat, s->x.notes[k].path, s->x.notes[k].wave, "%s", s->x.notes[k].why);
    notes_free(&s->x);
    c->hashed = &s->hash;
    pack_mark(c);
    for (size_t k = 0; k < s->x.npk; k++) {
        PkItem* it = &s->x.pk[k];
        xvc_pack_add(c, it->e.name, it->e.info, it->data, it->e.size);
        if (c->pack_err) break;
    }
    s->x.ntmp = 0; /* its files are c's now */
    pack_free(&s->x);
    commit(c);
    pack_settle(c);
    drop_old_output(c, e->path, reps);
    record(c, s->index, e->path, XVC_RULE_DEFAULT, before, reps);
    c->hashed = NULL;
    c->base += e->size;
    c->size = 0;
    c->p.done_files++;
}

/* finishes the oldest queued file as resume_item would. 0 = stop */
static int commit_head(XvcCtx* c) {
    sample_heap(); // FW: FW-PASS-D15: a commit point
    if (!pool_wait(c, 0)) return 0;
    Slot* s = &g_pool->slot[g_pool->head];
    const XvcEntry* e = s->e;
    if (s->redo) {
        uint32_t i = s->index;
        if (!pool_wait(c, 1)) return 0; /* the redo gets the memory to itself */
        xvc_discard(&s->x);
        pack_free(&s->x);
        notes_free(&s->x);
        pool_release(s);
        return serial_item(c, i, e);
    }
    commit_slot(c, s);
    pool_release(s);
    report_progress(c);
    return 1;
}

static int side_commit(XvcCtx* c, int wait);
static int pool_drain(XvcCtx* c) {
    ps_add(6); // FW: xvc pool stats
    if (!side_commit(c, 1)) return 0; // FW: xvc xact side slot
    while (g_pool && g_pool->n)
        if (!commit_head(c)) return 0;
    return 1;
}

/* two files whose outputs could share a name never convert at once */
static int clashes(const char* a, const char* b) {
    const char *da = strrchr(a, '.'), *db = strrchr(b, '.');
    size_t na = da ? (size_t)(da - a) : strlen(a), nb = db ? (size_t)(db - b) : strlen(b);
    return na == nb && !strncasecmp(a, b, na);
}

/* FW: xvc serial overlap. 1 = a serial file's output could share a name or folder with a queued file's (same stem, or the
 * stem of one is a folder prefix of the other): then the queue is committed first, as before. */
static int mirrors_meet(const char* m, const char* q) {
    const char* dm = strrchr(m, '.');
    size_t nm = dm && dm > strrchr(m, '/') ? (size_t)(dm - m) : strlen(m);
    const char* dq = strrchr(q, '.');
    size_t nq = dq && dq > strrchr(q, '/') ? (size_t)(dq - q) : strlen(q);
    size_t k = nm < nq ? nm : nq;
    if (!strncasecmp(m, q, k) && (nm == nq || (nm < nq ? q[nm] : m[nq]) == '/' || (nm < nq ? q[nm] : m[nq]) == '.')) return 1;
    return clashes(m, q);
}
// FW: xvc xact side slot: 1 = the output path m could meet the side file's (the side file is in use: side_used is the caller's flag)
static int serial_meets_side(const Pool* p, const char* m) { return p->side_used && mirrors_meet(m, p->side.x.mirror); }
static int serial_meets_queue(XvcCtx* c, const XvcEntry* e) {
    Pool* p = g_pool;
    char m[PATH_CAP + 32];
    if (!p) return 0;
    if (snprintf(m, sizeof m, "%s/%s", c->out, out_rel(c->job, e->path)) >= (int)sizeof m) return 1;
    for (int j = 0; j < p->n; j++)
        if (mirrors_meet(m, p->slot[(p->head + j) % SLOTS].x.mirror)) return 1;
    return serial_meets_side(p, m);
}

enum { Q_STOP, Q_SERIAL, Q_QUEUED };
/* Hands a new XNB to the workers if a thread-safe kind takes it and it fits the bounds. */
static int pool_submit2(XvcCtx* c, uint32_t i, const XvcEntry* e);
static int pool_submit(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    int q = pool_submit2(c, i, e);
    if (q == Q_SERIAL) ps_add(3); // FW: xvc pool stats
    return q;
}
static int pool_submit2(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    Pool* p = g_pool;
    const char* rel = e->path;
    uint64_t budget = c->job->mem_cap ? c->job->mem_cap : IN_FLIGHT;
    if (!p->nth || rule_for(c, rel) != XVC_RULE_DEFAULT || !has_ext(rel, ".xnb") || !e->size || e->size >= budget ||
        unsafe(rel) || xvc_manifest_find(&c->man, rel))
        return Q_SERIAL;
    if (p->n == SLOTS && !commit_head(c)) return Q_STOP;
    Slot* s = &p->slot[(p->head + p->n) % SLOTS]; /* stays the free tail while older files are committed */
    int optional = (rule_for(c, rel), c->optional);
    s->x = *c;
    s->x.worker = s;
    s->x.optional = optional;
    s->x.ntmp = 0;
    s->x.pf = NULL;
    s->x.pk = NULL;
    s->x.npk = s->x.cappk = s->x.mark = 0;
    s->x.pack_err = 0;
    memset(s->x.count, 0, sizeof s->x.count);
    s->x.size = e->size;
    s->copy = 0; // FW: FW-XVC-TMF-COPY
    if (snprintf(s->x.in, sizeof s->x.in, "%s/%s", c->root, rel) >= (int)sizeof s->x.in ||
        snprintf(s->x.mirror, sizeof s->x.mirror, "%s/%s", c->out, out_rel(c->job, rel)) >= (int)sizeof s->x.mirror - 32)
        return Q_SERIAL;
    uint64_t unpacked;
    s->x.worker = NULL; /* this probe reads the source, on this thread */
    c->size = e->size;
    c->item_read = 0;
    probe_hdr(&s->x, s->x.in, s->x.size, s->reader, sizeof s->reader, &unpacked, NULL); // FW: FW-PASS-D16
    s->x.worker = s;
    c->size = 0;
    if (c->cancelled) return Q_STOP;
    const XvcKind* const* k = c->job->kinds;
    while (*k && !(*k)->match(s->reader, rel)) k++;
    uint64_t cost = e->size + 2 * unpacked, need = e->size * 4;
    if (g_sched) cost = e->size + unpacked + ((uint64_t)512 << 10); /* pixels once + LZX window + deflate state (measured peak) */
    // FW: texspeed big lane: one over-budget item at a time goes to a worker on its own allowance (pixels once, as g_sched measures)
    int big = cost > budget && g_big && e->size + unpacked + ((uint64_t)512 << 10) <= g_big;
#ifdef XVC_LIBDEFLATE
    cost += XVC_LIBDEFLATE_EXTRA(unpacked); // FW: FW-XVC-LIBDEFLATE: the whole-buffer pack's extra memory
    big = cost > budget && g_big && e->size + unpacked + ((uint64_t)512 << 10) + XVC_LIBDEFLATE_EXTRA(unpacked) <= g_big;
#endif
    if (!*k || !(*k)->parallel || (cost > budget && !big) || over_cap(c, s->reader, rel, unpacked, e->size)) return Q_SERIAL;
    if (big) cost = 0;
    for (;;) {
        int wait = p->n && (big ? p->big > 0 : p->cost + cost > budget);
        if (wait) ps_add(7); // FW: xvc pool stats
        for (int j = 0; j < p->n; j++) wait |= clashes(p->slot[(p->head + j) % SLOTS].x.mirror, s->x.mirror);
        // FW: xvc xact side slot: a texture whose output could share the busy side file's name waits for it
        if (serial_meets_side(p, s->x.mirror)) {
            if (!side_commit(c, 1)) return Q_STOP;
            continue;
        }
        if (!wait) break;
        if (!commit_head(c)) return Q_STOP;
    }
    const XvcHooks* h = c->hooks;
    uint64_t room = h && h->free_bytes ? h->free_bytes(h->user, c->out) : xvc_free_space(c->out);
    if (room < need + p->need + RESERVE) return Q_SERIAL;
    if (!(s->data = (uint8_t*)malloc((size_t)e->size))) return Q_SERIAL;
    c->size = e->size;
    c->item_read = 0;
    c->p.file = rel;
    FILE* f = open_hook(s->x.in);
    size_t got = f ? fread(s->data, 1, (size_t)e->size, f) : 0;
    if (f) fclose(f);
    c->size = 0;
    c->item_read = 0;
    if (got != e->size || c->cancelled) {
        free(s->data);
        s->data = NULL;
        return c->cancelled ? Q_STOP : Q_SERIAL; /* the one-thread path reports the read error */
    }
    s->hash = xvc_hash(0, s->data, got < XVC_HEAD_BYTES ? got : XVC_HEAD_BYTES);
    s->e = e;
    s->index = i;
    s->cost = cost;
    s->need = need;
    s->redo = 0;
    clear_stale(&s->x, rel);
    pthread_mutex_lock(&p->lock);
    s->state = S_QUEUED;
    p->n++;
    ps_max(5, (uint32_t)p->n); // FW: xvc pool stats
    p->cost += cost;
    p->need += need;
    s->big = big; // FW: texspeed big lane
    p->big += big;
    xvc_wake_give(&p->wake, 1);
    pthread_mutex_unlock(&p->lock);
    /* record what is finished, so a killed run keeps it */
    while (p->n) {
        pthread_mutex_lock(&p->lock);
        int done = p->slot[p->head].state == S_DONE;
        pthread_mutex_unlock(&p->lock);
        if (!done) break;
        if (!commit_head(c)) return Q_STOP;
    }
    return Q_QUEUED;
}

// FW: xvc xact side slot. 1 = the first kind that takes this file with no reader is the XACT kind, and the side slot may serve it
// FW: FW-XVC-TMF-COPY: 1 = a plain copy the workers may write: no kind takes it, default rule, not in the manifest (resume replays those)
static int copy_eligible(XvcCtx* c, const XvcEntry* e) {
    const Pool* p = g_pool;
    const char* rel = e->path;
    if (!g_cpar || !p || !p->nth || c->job->pack || !e->size || e->size > COPY_PAR_MAX || unsafe(rel)) return 0;
    if (has_ext(rel, ".xnb") || has_ext(rel, ".dll") || has_ext(rel, ".exe")) return 0;
    if (rule_for(c, rel) != XVC_RULE_DEFAULT || xvc_manifest_find(&c->man, rel)) return 0;
    for (const XvcKind* const* k = c->job->kinds; *k; k++)
        if ((*k)->match(NULL, rel)) return 0;
    return 1;
}

/* Reads the file here (the source belongs to the caller thread) and gives the write to a worker. Q_SERIAL = not taken. */
static int copy_submit(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    Pool* p = g_pool;
    const char* rel = e->path;
    uint64_t budget = c->job->mem_cap ? c->job->mem_cap : IN_FLIGHT;
    if (p->n == SLOTS && !commit_head(c)) return Q_STOP;
    Slot* s = &p->slot[(p->head + p->n) % SLOTS];
    s->x = *c;
    s->x.worker = s;
    s->x.optional = 0;
    s->x.ntmp = 0;
    s->x.pf = NULL;
    s->x.pk = NULL;
    s->x.npk = s->x.cappk = s->x.mark = 0;
    s->x.pack_err = 0;
    memset(s->x.count, 0, sizeof s->x.count);
    s->x.size = e->size;
    if (snprintf(s->x.in, sizeof s->x.in, "%s/%s", c->root, rel) >= (int)sizeof s->x.in ||
        snprintf(s->x.mirror, sizeof s->x.mirror, "%s/%s", c->out, out_rel(c->job, rel)) >= (int)sizeof s->x.mirror - 32)
        return Q_SERIAL;
    const uint64_t cost = e->size + ((uint64_t)64 << 10), need = e->size;
    for (;;) {
        int wait = p->n && p->cost + cost > budget;
        for (int j = 0; j < p->n; j++) wait |= mirrors_meet(s->x.mirror, p->slot[(p->head + j) % SLOTS].x.mirror);
        if (serial_meets_side(p, s->x.mirror)) {
            if (!side_commit(c, 1)) return Q_STOP;
            continue;
        }
        if (!wait) break;
        if (!commit_head(c)) return Q_STOP;
    }
    const XvcHooks* h = c->hooks;
    uint64_t room;
    if (!(h && h->free_bytes) && c->room_ok && c->room_n < 16 && c->room_c > c->room_charged + need + p->need + RESERVE + (64ull << 20)) {
        room = c->room_c - c->room_charged;
        c->room_n++;
    } else {
        room = h && h->free_bytes ? h->free_bytes(h->user, c->out) : xvc_free_space(c->out);
        c->room_c = room, c->room_ok = 1, c->room_n = 0, c->room_charged = 0;
    }
    if (room < need + p->need + RESERVE) return Q_SERIAL;
    if (!(s->data = (uint8_t*)malloc((size_t)e->size))) return Q_SERIAL;
    c->size = e->size;
    c->item_read = 0;
    c->p.file = rel;
    FILE* f = open_hook(s->x.in);
    size_t got = f ? fread(s->data, 1, (size_t)e->size, f) : 0;
    if (f) fclose(f);
    c->size = 0;
    c->item_read = 0;
    if (got != e->size || c->cancelled) {
        free(s->data);
        s->data = NULL;
        return c->cancelled ? Q_STOP : Q_SERIAL; /* the one-thread path reports the read error */
    }
    c->room_charged += need;
    s->hash = xvc_hash(0, s->data, got < XVC_HEAD_BYTES ? got : XVC_HEAD_BYTES);
    s->e = e;
    s->index = i;
    s->cost = cost;
    s->need = need;
    s->redo = 0;
    s->copy = 1;
    s->reader[0] = 0;
    clear_stale(&s->x, rel);
    pthread_mutex_lock(&p->lock);
    s->state = S_QUEUED;
    p->n++;
    ps_max(5, (uint32_t)p->n);
    p->cost += cost;
    p->need += need;
    s->big = 0;
    xvc_wake_give(&p->wake, 1);
    pthread_mutex_unlock(&p->lock);
    while (p->n) { /* record what is finished, so a killed run keeps it */
        pthread_mutex_lock(&p->lock);
        int done = p->slot[p->head].state == S_DONE;
        pthread_mutex_unlock(&p->lock);
        if (!done) break;
        if (!commit_head(c)) return Q_STOP;
    }
    return Q_QUEUED;
}

static int side_eligible(XvcCtx* c, const XvcEntry* e) {
    const Pool* p = g_pool;
    const char* rel = e->path;
    if (!p || !p->has_side || !(has_ext(rel, ".xwb") || has_ext(rel, ".xsb") || has_ext(rel, ".xgs"))) return 0;
    if (!e->size || unsafe(rel) || rule_for(c, rel) != XVC_RULE_DEFAULT || xvc_manifest_find(&c->man, rel)) return 0;
    const XvcKind* const* k = c->job->kinds;
    while (*k && !(*k)->match(NULL, rel)) k++;
    return *k && !strcmp((*k)->name, "xact");
}

/* Hands an XACT file to the side slot (free: the caller checked). Q_SERIAL = not taken, run it on this thread as before. */
static int side_submit(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    Pool* p = g_pool;
    Slot* s = &p->side;
    const char* rel = e->path;
    uint64_t budget = c->job->mem_cap ? c->job->mem_cap : IN_FLIGHT;
    /* the whole file is held, plus an estimate of one wave's decoded PCM */
    uint64_t wave = e->size * 4 < ((uint64_t)16 << 20) ? e->size * 4 : ((uint64_t)16 << 20);
    if (g_sched) wave = (uint64_t)1 << 20; /* waves are streamed to the WAV in 64 KB chunks: one payload + decoder */
    uint64_t cost = e->size + wave, need = has_ext(rel, ".xwb") ? e->size * 4 : e->size;
    if (cost > budget) return Q_SERIAL;
    while (serial_meets_queue(c, e) || (p->n && p->cost + cost > budget))
        if (!commit_head(c)) return Q_STOP;
    const XvcHooks* h = c->hooks;
    uint64_t room = h && h->free_bytes ? h->free_bytes(h->user, c->out) : xvc_free_space(c->out);
    if (room < need + p->need + RESERVE) return Q_SERIAL;
    int optional = (rule_for(c, rel), c->optional);
    s->x = *c;
    s->x.worker = s;
    s->x.optional = optional;
    s->x.ntmp = 0;
    s->x.pf = NULL;
    s->x.pk = NULL;
    s->x.npk = s->x.cappk = s->x.mark = 0;
    s->x.pack_err = 0;
    s->x.notes = NULL;
    s->x.nnotes = s->x.capnotes = 0;
    s->x.bad = s->x.kept = s->x.ndone = 0;
    s->x.optional_failed = s->x.required_failed = 0;
    s->x.kind = NULL;
    memset(s->x.count, 0, sizeof s->x.count);
    s->x.size = e->size;
    if (snprintf(s->x.in, sizeof s->x.in, "%s/%s", c->root, rel) >= (int)sizeof s->x.in ||
        snprintf(s->x.mirror, sizeof s->x.mirror, "%s/%s", c->out, out_rel(c->job, rel)) >= (int)sizeof s->x.mirror - 32)
        return Q_SERIAL;
    if (!(s->data = (uint8_t*)malloc((size_t)e->size))) return Q_SERIAL;
    c->size = e->size;
    c->item_read = 0;
    c->p.file = rel;
    s->x.worker = NULL; /* this read is on the caller thread: open_hook serves it from the source */
    FILE* f = open_hook(s->x.in);
    s->x.worker = s;
    size_t got = f ? fread(s->data, 1, (size_t)e->size, f) : 0;
    if (f) fclose(f);
    c->size = 0;
    c->item_read = 0;
    if (got != e->size || c->cancelled) {
        free(s->data);
        s->data = NULL;
        return c->cancelled ? Q_STOP : Q_SERIAL; /* the one-thread path reports the read error */
    }
    s->hash = xvc_hash(0, s->data, got < XVC_HEAD_BYTES ? got : XVC_HEAD_BYTES);
    s->e = e;
    s->index = i;
    s->cost = cost;
    s->need = need;
    s->redo = 0;
    clear_stale(&s->x, rel);
    __atomic_store_n(&g_side_part, 0, __ATOMIC_RELAXED);
    p->side_used = 1;
    pthread_mutex_lock(&p->lock);
    s->state = S_QUEUED;
    p->cost += cost;
    p->need += need;
    xvc_wake_give(&p->side_wake, 1);
    pthread_mutex_unlock(&p->lock);
    return Q_QUEUED;
}

/* Commits the side file if it is done; wait = wait for it. 0 = stop (cancelled). Same as commit_head otherwise. */
static int side_commit(XvcCtx* c, int wait) {
    Pool* p = g_pool;
    if (!p || !p->side_used) return 1;
    Slot* s = &p->side;
    for (unsigned t = 0;; t++) {
        pthread_mutex_lock(&p->lock);
        int done = s->state == S_DONE;
        pthread_mutex_unlock(&p->lock);
        if (done) break;
        if (!wait) return 1;
        if (t % 16 == 15) {
            poll_cancel(c);
            report_progress(c);
        }
        if (c->cancelled) return 0;
        usleep(2000);
    }
    if (c->cancelled) return 0; /* may have stopped half way: pool_stop drops it; a rerun redoes the bank */
    const XvcEntry* e = s->e;
    uint32_t i = s->index;
    int redo = s->redo;
    __atomic_store_n(&g_side_part, 0, __ATOMIC_RELAXED); /* the thread is idle; the commit (or the redo) counts the whole file */
    if (redo) {
        xvc_discard(&s->x);
        pack_free(&s->x);
        notes_free(&s->x);
    } else {
        commit_slot(c, s);
    }
    pthread_mutex_lock(&p->lock);
    s->state = S_FREE;
    p->cost -= s->cost;
    p->need -= s->need;
    pthread_mutex_unlock(&p->lock);
    p->side_used = 0;
    if (redo) return serial_item(c, i, e); /* the side thread is idle: one exporter at a time */
    report_progress(c);
    return 1;
}

/* joins the workers; files not committed lose their temporary outputs */
static void pool_stop(void) {
    Pool* p = g_pool;
    if (!p) return;
    if (p->ln) __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED); // FW: XVC-SONG-LANES: a stopped run does not wait out a whole song
    pthread_mutex_lock(&p->lock);
    p->quit = 1;
    xvc_wake_give(&p->wake, MAX_WORKERS);
    xvc_wake_give(&p->side_wake, 1);
    xvc_wake_give(&p->lane_wake, MAX_LANES);
    pthread_mutex_unlock(&p->lock);
    for (int i = 0; i < p->nth; i++) pthread_join(p->th[i], NULL); /* they finish what is queued first */
    if (p->has_side) pthread_join(p->sth, NULL);
    for (int i = 0; i < p->nlth; i++) pthread_join(p->lth[i], NULL); // FW: XVC-SONG-LANES: uncommitted songs lose their outputs
    for (int i = 0; i < p->ln; i++) {
        XvcCtx* x = &p->lane[(p->lhead + i) % MAX_LANES].x;
        xvc_discard(x);
        notes_free(x);
    }
    xvc_wake_destroy(&p->lane_wake);
    if (p->side_used) { // FW: xvc xact side slot: an uncommitted bank leaves its waves without bank.txt, as a serial cancel does
        xvc_discard(&p->side.x);
        pack_free(&p->side.x);
        notes_free(&p->side.x);
    }
    for (int i = 0; i < p->n; i++) {
        XvcCtx* x = &p->slot[(p->head + i) % SLOTS].x;
        xvc_discard(x);
        pack_free(x);
    }
    xvc_wake_destroy(&p->wake);
    xvc_wake_destroy(&p->side_wake);
    pthread_mutex_destroy(&p->lock);
    g_pool = NULL;
    free(p);
}

// FW: FW-XVC-TMF-COPYAHEAD: 1 = the caller has nothing to do but wait: the ring is full, its oldest file and the side file still convert
static int caller_idle(void) {
    Pool* p = g_pool;
    pthread_mutex_lock(&p->lock);
    int idle = p->n >= SLOTS && p->slot[p->head].state != S_DONE && p->side_used && p->side.state != S_DONE;
    pthread_mutex_unlock(&p->lock);
    return idle;
}

/* ---- job ---- */
static int normalise(char* out, size_t cap, const char* in) {
    size_t n = 0;
    for (const char* p = in; *p; p++) {
        if (*p == '/' && n && out[n - 1] == '/') continue;
        /* "ux0:/data" is "ux0:data" on the Vita: one spelling, or the overlap check misses it */
        if (*p == '/' && n && out[n - 1] == ':' && !memchr(out, '/', n)) continue;
        if (*p == '/' && n > 1 && out[n - 1] == '.' && out[n - 2] == '/') { n--; continue; }
        if (n + 1 >= cap) return -1;
        out[n++] = *p;
    }
    while (n > 1 && (out[n - 1] == '/' || (out[n - 1] == '.' && out[n - 2] == '/'))) n--;
    out[n] = 0;
    return 0;
}
static int inside(const char* a, const char* b) { /* a is b or below it; case ignored like the Vita's file system */
    size_t n = strlen(b);
    return !strncasecmp(a, b, n) && (!a[n] || a[n] == '/' || (n && b[n - 1] == ':'));
}
static int unsafe(const char* p) { /* would leave out_dir */
    if (*p == '/' || strchr(p, ':') || strchr(p, '\\') || !strcasecmp(p, XVC_MANIFEST_NAME)) return 1;
    for (const char* s = p; s; s = strchr(s, '/'), s = s ? s + 1 : NULL)
        if (!strncmp(s, "..", 2) && (!s[2] || s[2] == '/')) return 1;
    return 0;
}

#ifdef __vita__
#define DEPTH_DEFAULT 9
#else
#define DEPTH_DEFAULT 0
#endif

static int has_ext(const char* name, const char* ext);
static int glob_match(const char* g, const char* s);
static void say(char* s, size_t n, const char* text);

static int action_of(const XvcRule* r, const char* rel) {
    for (; r && r->glob; r++)
        if (glob_match(r->glob, rel)) return r->action;
    return XVC_RULE_DEFAULT;
}

/* folders below the device (or the root) in a path to a file */
static int folders(const char* p) {
    const char* colon = strchr(p, ':');
    if (colon) p = colon + 1;
    while (*p == '/') p++;
    int n = 0;
    for (; *p; p++) n += *p == '/';
    return n;
}

/* every output path, before anything is written; 0 = one is too deep (named in err) */
static int depth_ok(const XvcJob* job, const XvcSource* src, const char* out, char* err, size_t errn) {
    int limit = job->max_depth ? job->max_depth : DEPTH_DEFAULT;
    if (limit <= 0) return 1;
    for (uint32_t i = 0; i <= xvc_source_count(src); i++) {
        const XvcEntry* e = xvc_source_entry(src, i); /* past the end: the lists in out_dir itself */
        const char* rel = e ? e->path : "convert.txt";
        if (e && action_of(job->rules, rel) == XVC_RULE_SKIP) continue;
        char p[2 * PATH_CAP];
        /* a wave bank becomes <name>.xwb.waves/NNN */
        snprintf(p, sizeof p, "%s/%s%s", out, e ? out_rel(job, rel) : rel, has_ext(rel, ".xwb") ? ".waves/000.wav" : "");
        int n = folders(p);
        if (n > limit) {
            if (err && errn) snprintf(err, errn, "path too deep (%d folders, limit %d): %s", n, limit, p);
            return 0;
        }
    }
    return 1;
}

/* a generous guess of the output for one file */
static uint64_t output_guess(const XvcSource* s, uint32_t i) {
    const XvcEntry* e = xvc_source_entry(s, i);
    uint64_t size = e->size;
    if (has_ext(e->path, ".wma")) return size * 12; /* 128 kbit/s to 16 bit stereo PCM */
    if (has_ext(e->path, ".xwb")) return size * 8;
    if (!has_ext(e->path, ".xnb")) return size;
    XvcFile* f = xvc_file_open(s, i, NULL, 0);
    if (!f) return size;
    uint8_t h[14];
    if (xvc_file_read(f, h, 14) == 14 && !memcmp(h, "XNB", 3)) {
        if (h[5] & 0xC0) size = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24);
        xvc_file_rewind(f);
        XnbStream x;
        if (xnb_stream_open(&x, xvc_file_read, f) == XNB_OK) {
            const char* r = x.primary_id >= 1 && x.primary_id <= x.nrn ? x.rn[x.primary_id - 1] : NULL;
            if (r && strstr(r, "SoundEffectReader")) size *= 8; /* XMA2 to PCM */
            xnb_stream_close(&x);
        }
    }
    xvc_file_close(f);
    return size;
}

XvcStatus xvc_estimate(const XvcJob* job, uint64_t* bytes, char* err, size_t errn) {
    say(err, errn, "bad job");
    if (!job || job->struct_size != sizeof *job || !job->src || !job->out_dir || !bytes) return XVC_BADARG;
    char out[PATH_CAP], why[200] = "";
    if (normalise(out, sizeof out, job->out_dir) || !*out) return XVC_BADARG;
    int code = 0;
    XvcSource* s = xvc_source_open(job->src, &code, why, sizeof why);
    if (!s) {
        say(err, errn, why);
        return code == XVC_SRC_BADPKG ? XVC_BADPKG : XVC_IOERR;
    }
    if (!depth_ok(job, s, out, err, errn)) {
        xvc_source_close(s);
        return XVC_IOERR;
    }
    uint64_t sum = RESERVE;
    for (uint32_t i = 0; i < xvc_source_count(s); i++) {
        if (action_of(job->rules, xvc_source_entry(s, i)->path) == XVC_RULE_SKIP) continue;
        /* 64 KB a file: cluster slack on a large card, the manifest and lists */
        sum += output_guess(s, i) + (64u << 10);
    }
    xvc_source_close(s);
    *bytes = sum;
    say(err, errn, "");
    return XVC_OK;
}

// FW: xvc (origin: new) sizes before converting; nothing is read but the XNB headers
XvcStatus xvc_job_estimate(const XvcJob* job, XvcEstimate* est, char* err, size_t errn) {
    if (!est) return XVC_BADARG;
    memset(est, 0, sizeof *est);
    uint64_t out = 0;
    XvcStatus st = xvc_estimate(job, &out, err, errn);
    if (st != XVC_OK) return st;
    XvcSource* s = xvc_source_open(job->src, NULL, NULL, 0);
    if (!s) return XVC_IOERR;
    uint64_t in = 0, big = 0;
    for (uint32_t i = 0; i < xvc_source_count(s); i++) {
        const XvcEntry* e = xvc_source_entry(s, i);
        if (action_of(job->rules, e->path) == XVC_RULE_SKIP) continue;
        in += e->size;
        if (has_ext(e->path, ".xnb") && e->size > big) big = e->size;
    }
    xvc_source_close(s);
    int th = job->threads > 1 ? job->threads : 1;
    uint64_t one = big * 3, many = one * (uint64_t)th; /* largest file plus twice its unpacked size, per worker */
#ifdef XVC_LIBDEFLATE
    one += XVC_LIBDEFLATE_EXTRA(big * 2); // FW: FW-XVC-LIBDEFLATE
    many = one * (uint64_t)th;
#endif
    if (job->mem_cap && many > job->mem_cap) many = job->mem_cap > one ? job->mem_cap : one;
    est->bytes_in = in;
    est->bytes_out_est = out;
    est->peak_heap_est = many;
    return XVC_OK;
}

typedef struct { uint32_t order, i; } Ord;
static int by_order(const void* a, const void* b) {
    const Ord *x = (const Ord*)a, *y = (const Ord*)b;
    return x->order < y->order ? -1 : x->order > y->order ? 1 : x->i < y->i ? -1 : x->i > y->i;
}

// FW: xvc scheduler v2: unpacked size from the XNB header (LZX flag 0x80: the 4 bytes at 10), else the file size
static uint64_t xnb_unpacked_hint(XvcCtx* c, const XvcEntry* e) {
    char path[PATH_CAP];
    if (snprintf(path, sizeof path, "%s/%s", c->root, e->path) >= (int)sizeof path) return e->size;
    char reader[160]; // FW: FW-PASS-D16: the one header read of this file; the later probes of the pool and the serial item reuse it
    uint64_t un;
    uint8_t fl;
    probe_hdr(c, path, e->size, reader, sizeof reader, &un, &fl);
    return (fl & 0x80) ? un : e->size;
}
typedef struct { Ord o; uint64_t key; } KeyOrd;
static int by_key_desc(const void* a, const void* b) {
    const KeyOrd *x = (const KeyOrd*)a, *y = (const KeyOrd*)b;
    return x->key > y->key ? -1 : x->key < y->key ? 1 : by_order(&x->o, &y->o);
}
/* order[0..nx) = XNBs, order[nx..nx+ns) = the rest: XNBs largest unpacked first, XACT banks (side-eligible) largest first, then the rest as before */
static void sched_sort(XvcCtx* c, Ord* order, uint32_t nx, uint32_t ns) {
    KeyOrd* t = (KeyOrd*)malloc(((nx > ns ? nx : ns) + 1) * sizeof *t);
    if (!t) return;
    for (uint32_t k = 0; k < nx; k++) { t[k].o = order[k]; t[k].key = xnb_unpacked_hint(c, xvc_source_entry(c->src, order[k].i)); }
    qsort(t, nx, sizeof *t, by_key_desc);
    for (uint32_t k = 0; k < nx; k++) order[k] = t[k].o;
    for (uint32_t k = 0; k < ns; k++) {
        const XvcEntry* e = xvc_source_entry(c->src, order[nx + k].i);
        t[k].o = order[nx + k];
        t[k].key = side_eligible(c, e) ? ((uint64_t)1 << 62) + e->size : 0;
    }
    qsort(t, ns, sizeof *t, by_key_desc);
    for (uint32_t k = 0; k < ns; k++) order[nx + k] = t[k].o;
    free(t);
}

/* ---- FW: XVC-SONG-LANES: songs start first, each on a lane thread, beside the ring; committed in their serial order ---- */
static uint32_t* g_lq; /* source indices of the lane songs, serial order; g_lqi = next to submit */
static uint32_t g_lqn, g_lqi;

/* 1 = the first kind that takes this file with no reader is a song kind, and a lane may serve it */
static int lane_song(XvcCtx* c, const XvcEntry* e) {
    const char* rel = e->path;
    if (!g_pool || !g_pool->nlth || !e->size || unsafe(rel) || rule_for(c, rel) != XVC_RULE_DEFAULT || xvc_manifest_find(&c->man, rel))
        return 0;
    const XvcKind* const* k = c->job->kinds;
    while (*k && !(*k)->match(NULL, rel)) k++;
    return *k && !strncmp((*k)->name, "song", 4);
}
static int rel_meets(const char* a, const char* b) {
    char x[PATH_CAP + 2], y[PATH_CAP + 2];
    snprintf(x, sizeof x, "/%s", a); /* mirrors_meet wants a '/' in each */
    snprintf(y, sizeof y, "/%s", b);
    return mirrors_meet(x, y);
}
/* takes the lane songs out of order[nx..nx+ns) into g_lq; a file whose outputs could meet a lane song's (an .xnb of its name)
 * moves to the end of the serial list, where it waits for the lanes. A song meeting any other file stays serial. */
static void lanes_plan(XvcCtx* c, Ord* order, uint32_t* nx, uint32_t* ns) {
    const uint32_t n = *nx + *ns;
    g_lq = NULL;
    g_lqn = g_lqi = 0;
    if (!g_pool || !g_pool->nlth || !*ns) return;
    uint32_t* lq = (uint32_t*)malloc(n * sizeof *lq);
    Ord* out = (Ord*)malloc(n * sizeof *out);
    Ord* tail = (Ord*)malloc(n * sizeof *tail);
    char* song = (char*)calloc(n, 1);
    uint32_t nl = 0, no = 0, nt = 0, ox = 0;
    if (!lq || !out || !tail || !song) goto done;
    for (uint32_t k = *nx; k < n; k++) {
        const XvcEntry* e = xvc_source_entry(c->src, order[k].i);
        if (!lane_song(c, e)) continue;
        song[k] = 1;
        for (uint32_t j = 0; j < n && song[k]; j++) {
            const char* o = xvc_source_entry(c->src, order[j].i)->path;
            if (j != k && !has_ext(o, ".xnb") && rel_meets(e->path, o)) song[k] = 0;
        }
        if (song[k]) lq[nl++] = order[k].i;
    }
    if (!nl) goto done;
    for (uint32_t k = 0; k < n; k++) {
        if (song[k]) continue;
        const char* rel = xvc_source_entry(c->src, order[k].i)->path;
        int meets = 0;
        for (uint32_t j = 0; j < nl && !meets; j++) meets = rel_meets(rel, xvc_source_entry(c->src, lq[j])->path);
        if (meets) tail[nt++] = order[k];
        else {
            out[no++] = order[k];
            if (k < *nx) ox++;
        }
    }
    memcpy(order, out, no * sizeof *out);
    memcpy(order + no, tail, nt * sizeof *tail);
    *nx = ox;
    *ns = no - ox + nt;
    g_lq = lq;
    g_lqn = nl;
    lq = NULL;
done:
    free(lq);
    free(out);
    free(tail);
    free(song);
}
/* 1 = this file waits for every lane song: its outputs could meet one */
static int lanes_meet(XvcCtx* c, const XvcEntry* e) {
    if (!g_pool || (g_lqi >= g_lqn && !g_pool->ln)) return 0;
    for (uint32_t j = 0; j < g_lqn; j++)
        if (rel_meets(e->path, xvc_source_entry(c->src, g_lq[j])->path)) return 1;
    return 0;
}

/* Hands a song to the free lane at the ring's tail. Q_SERIAL = not taken, run it on this thread as before. */
static int lane_submit(XvcCtx* c, uint32_t i, const XvcEntry* e) {
    Pool* p = g_pool;
    Slot* s = &p->lane[(p->lhead + p->ln) % MAX_LANES];
    const char* rel = e->path;
    uint64_t need = e->size * 4; /* as resume_item */
    const XvcHooks* h = c->hooks;
    uint64_t room = h && h->free_bytes ? h->free_bytes(h->user, c->out) : xvc_free_space(c->out);
    if (room < need + p->need + RESERVE) return Q_SERIAL;
    int optional = (rule_for(c, rel), c->optional);
    s->x = *c;
    s->x.worker = s;
    s->x.optional = optional;
    s->x.ntmp = 0;
    s->x.pf = NULL;
    s->x.pk = NULL;
    s->x.npk = s->x.cappk = s->x.mark = 0;
    s->x.pack_err = 0;
    s->x.notes = NULL;
    s->x.nnotes = s->x.capnotes = 0;
    s->x.bad = s->x.kept = s->x.ndone = 0;
    s->x.optional_failed = s->x.required_failed = 0;
    s->x.kind = NULL;
    s->x.song[0] = 0;
    memset(s->x.count, 0, sizeof s->x.count);
    s->x.size = e->size;
    if (snprintf(s->x.in, sizeof s->x.in, "%s/%s", c->root, rel) >= (int)sizeof s->x.in ||
        snprintf(s->x.mirror, sizeof s->x.mirror, "%s/%s", c->out, out_rel(c->job, rel)) >= (int)sizeof s->x.mirror - 32)
        return Q_SERIAL;
    if (!(s->data = (uint8_t*)malloc((size_t)e->size))) return Q_SERIAL;
    c->size = e->size;
    c->item_read = 0;
    c->p.file = rel;
    s->x.worker = NULL; /* this read is on the caller thread: open_hook serves it from the source */
    FILE* f = open_hook(s->x.in);
    s->x.worker = s;
    size_t got = f ? fread(s->data, 1, (size_t)e->size, f) : 0;
    if (f) fclose(f);
    c->size = 0;
    c->item_read = 0;
    if (got != e->size || c->cancelled) {
        free(s->data);
        s->data = NULL;
        return c->cancelled ? Q_STOP : Q_SERIAL; /* the one-thread path reports the read error */
    }
    s->hash = xvc_hash(0, s->data, got < XVC_HEAD_BYTES ? got : XVC_HEAD_BYTES);
    s->e = e;
    s->index = i;
    s->cost = 0;
    s->need = need;
    s->redo = 0;
    s->big = 0;
    s->lane = 1;
    clear_stale(&s->x, rel);
    pthread_mutex_lock(&p->lock);
    s->state = S_QUEUED;
    p->ln++;
    p->need += need;
    xvc_wake_give(&p->lane_wake, 1);
    pthread_mutex_unlock(&p->lock);
    return Q_QUEUED;
}

/* Commits finished lane songs (oldest first) and fills free lanes; wait = until every lane song is committed. 0 = stop. */
static int lanes_pump(XvcCtx* c, int wait) {
    Pool* p = g_pool;
    if (!p || !g_lqn) return 1;
    for (unsigned t = 0;; t++) {
        while (p->ln) {
            Slot* s = &p->lane[p->lhead];
            pthread_mutex_lock(&p->lock);
            int done = s->state == S_DONE;
            pthread_mutex_unlock(&p->lock);
            if (!done) break;
            if (c->cancelled) return 0; /* pool_stop drops it */
            const XvcEntry* e = s->e;
            uint32_t i = s->index;
            int redo = s->redo;
            if (redo) {
                xvc_discard(&s->x);
                notes_free(&s->x);
            } else
                commit_slot(c, s);
            pthread_mutex_lock(&p->lock);
            s->state = S_FREE;
            s->lane = 0;
            p->need -= s->need;
            p->lhead = (p->lhead + 1) % MAX_LANES;
            p->ln--;
            pthread_mutex_unlock(&p->lock);
            if (redo) {
                if (!serial_item(c, i, e)) return 0; /* a failure is reported as a one-thread run reports it */
            } else
                report_progress(c);
        }
        while (g_lqi < g_lqn && p->ln < p->nlth) {
            uint32_t i = g_lq[g_lqi];
            const XvcEntry* e = xvc_source_entry(c->src, i);
            int q = lane_submit(c, i, e);
            if (q == Q_STOP) return 0;
            g_lqi++;
            if (q == Q_SERIAL && !serial_item(c, i, e)) return 0;
        }
        if (!wait || (!p->ln && g_lqi >= g_lqn)) return 1;
        if (t % 16 == 15) {
            poll_cancel(c);
            report_progress(c);
        }
        if (c->cancelled) return 0;
        usleep(2000);
    }
}

static void say(char* s, size_t n, const char* text) {
    if (s && n) snprintf(s, n, "%s", text);
}

static int marker_write(const char* dst, int failed, int silent) {
    char t[PATH_CAP + 32], p[PATH_CAP + 32];
    snprintf(t, sizeof t, "%.1023s/convert.ok.tmp", dst);
    snprintf(p, sizeof p, "%.1023s/convert.ok", dst);
    FILE* f = xvc_fopen_out(t, "w");
    if (!f) return -1;
    int ok = fprintf(f, "failed %d silent %d\n", failed, silent) > 0;
    if (fflush(f)) ok = 0;
#ifndef _WIN32
    if (fsync(fileno(f))) ok = 0;
#endif
    if (fclose(f)) ok = 0;
    remove(p);
    if (!ok || rename(t, p)) { remove(t); return -1; }
    return 0;
}

XvcStatus xvc_convert(const XvcJob* job, const XvcHooks* hooks, char* summary, size_t n) {
    static XvcCtx ctx;
    XvcCtx* c = &ctx;
    say(summary, n, "bad job");
    if (!job || job->struct_size != sizeof *job || !job->src || !job->out_dir || !job->kinds) return XVC_BADARG;
    if (job->pack && (!job->pack->file || !*job->pack->file || !job->pack->finish)) return XVC_BADARG;
    memset(c, 0, sizeof *c);
    g_peak = 0;
    g_hdr_reads = 0; xh_free(); // FW: FW-PASS-D16
    g_wrong_exe = 0;
    __atomic_fetch_add(&g_pgen, 1, __ATOMIC_RELAXED);
    memset(g_task_us, 0, sizeof g_task_us); // FW: xvc per-kind timing
    memset(g_lane_st, 0, sizeof g_lane_st); // FW: XVC-SONG-LANES
    memset(g_ps, 0, sizeof g_ps);           // FW: xvc pool stats
    g_pool_nth = 0;
    c->job = job;
    c->hooks = hooks;
    if (normalise(c->root, sizeof c->root, job->src) || normalise(c->out, sizeof c->out, job->out_dir) || !*c->root || !*c->out)
        return XVC_BADARG;
    c->nroot = strlen(c->root);
    if (inside(c->out, c->root) || inside(c->root, c->out) || strstr(c->out, "/..") || strstr(c->root, "/..")) {
        say(summary, n, "out_dir overlaps the source");
        return XVC_BADARG;
    }
    int code = 0;
    char err[200] = "";
    g_ph[0] = now_us(); // FW: xvc phase timing
    int loaded = xvc_manifest_load(&c->man, c->out);
    if (loaded == -2) {
        say(summary, n, "cannot read the resume manifest");
        return XVC_IOERR;
    }
    if (!(c->src = xvc_source_open(job->src, &code, err, sizeof err))) {
        xvc_manifest_free(&c->man);
        say(summary, n, err);
        return code == XVC_SRC_BADPKG ? XVC_BADPKG : XVC_IOERR;
    }
    if (!depth_ok(job, c->src, c->out, summary, n)) {
        xvc_source_close(c->src);
        xvc_manifest_free(&c->man);
        return XVC_IOERR;
    }
    uint32_t total = xvc_source_count(c->src);
    /* originals already deleted and nothing new here: the content and its lists stay as they are */
    if (c->man.deleted) {
        uint32_t i = 0;
        for (; i < total; i++) {
            const XvcEntry* e = xvc_source_entry(c->src, i);
            const XvcRec* r = xvc_manifest_find(&c->man, e->path);
            uint64_t hash;
            if (!r || r->size != e->size || !head_hash(c, i, &hash) || hash != r->hash) break;
        }
        /* every original back (restored to repair or update the output): a normal run */
        if (i == total && total < c->man.n) {
            xvc_source_close(c->src);
            xvc_manifest_free(&c->man);
            say(summary, n, "already converted; the originals were deleted");
            return XVC_OK;
        }
        /* rebuilding the pack without a deleted original would lose its entries */
        for (size_t k = 0; job->pack && k < c->man.n; k++) {
            const XvcRec* r = &c->man.recs[k];
            int packed = 0;
            for (int j = 0; j < r->nlines; j++) packed |= r->lines[j][0] == 'P';
            if (packed && xvc_source_find(c->src, r->rel) < 0) {
                xvc_source_close(c->src);
                xvc_manifest_free(&c->man);
                say(summary, n, "originals were deleted: restore them all to rebuild the pack");
                return XVC_FAILED;
            }
        }
    }
    Ord* order = (Ord*)malloc((total ? total : 1) * sizeof *order);
    if (!order) { xvc_source_close(c->src); xvc_manifest_free(&c->man); return XVC_NOMEM; }
    for (uint32_t i = 0; i < total; i++) {
        const XvcEntry* e = xvc_source_entry(c->src, i);
        order[i].order = e->order;
        order[i].i = i;
        c->p.total_bytes += e->size;
    }
    qsort(order, total, sizeof *order, by_order);
    c->p.total_files = total;

    char p[PATH_CAP + 32];
    rep_reset();
    snprintf(p, sizeof p, "%.1023s/convert.txt", c->out);
    parents(p);
    snprintf(p, sizeof p, "%.1023s/convert.ok", c->out);
    remove(p); /* a rerun starts unfinished */
    snprintf(p, sizeof p, "%.1023s", c->out);
    sweep(p, sizeof p, 0);
    snprintf(p, sizeof p, "%.1023s/convert.txt", c->out);
    c->log = fopen(p, "w");
    int open_err = c->log ? 0 : errno;
    snprintf(p, sizeof p, "%.1023s/songs.txt", c->out);
    c->songs = fopen(p, "w");
    snprintf(p, sizeof p, "%.1023s/CONVERT_REPORT.txt", c->out);
    FILE* rep = fopen(p, "w");
    if (c->log && c->songs && rep) {
        c->manf = xvc_manifest_append(c->out);
        if (c->manf && (fprintf(c->manf, "B\t%s\n", c->root) < 0 || xvc_manifest_sync(c->manf))) {
            fclose(c->manf);
            c->manf = NULL;
        }
    }
    if (c->manf && job->pack && pack_open(c)) {
        open_err = errno;
        pack_free(c);
        fclose(c->manf);
        c->manf = NULL;
    }
    if (!c->log || !c->songs || !rep || !c->manf) {
        if (c->log) fclose(c->log);
        xvc_manifest_free(&c->man);
        if (c->songs) fclose(c->songs);
        if (rep) fclose(rep);
        free(order);
        xvc_source_close(c->src);
        char why[PATH_CAP + 80];
        snprintf(why, sizeof why, "cannot write under out_dir (errno %d): %.1023s", open_err ? open_err : errno, c->out);
        say(summary, n, why);
        return XVC_IOERR;
    }
    rep_root(c->root);
    g_job = c;
    xc_open_hook = open_hook;
    xc_cancel_hook = cancel_hook;
    xc_openfail_hook = open_failed;
    xc_audio_keep_bytes = job->audio_keep_bytes;
    xc_xact_max_pcm = job->xact_max_pcm_mb > 0 ? (uint64_t)job->xact_max_pcm_mb << 20 : 0; // FW: FW-XACT-BANK-OGG
    xc_xact_ogg_min = xact_ogg_min(job);
#ifdef XVC_OGG_ENC
    xc_xact_ogg_enc = xvc_xact_ogg_wav;
#endif
    xc_xact_par = (job->overlap >= 2 && job->threads > 1 && !job->pack) ? job->xact_par : 0; // FW: xvc xact parallel decode
#ifdef __vita__
    xc_xact_thread_init = xact_thread_init;
#endif
    xc_xact_trace = getenv("XVC_XACT_TRACE") ? xact_trace : NULL;
    {   // FW: xvc texture pack level (0 = env, else 6)
        extern int xvc_xtex_level;
        int lv = job->tex_level > 0 ? job->tex_level : getenv("XVC_TEX_LEVEL") ? atoi(getenv("XVC_TEX_LEVEL")) : 6;
        xvc_xtex_level = lv >= 1 && lv <= 9 ? lv : 6;
        g_hpar = job->hash_par || getenv("XVC_HASH_PAR") != NULL; // FW: FW-XVC-PARALLEL
        g_cpar = (job->copy_par || getenv("XVC_COPY_PAR")) && job->overlap && job->threads > 1 && !job->pack; // FW: FW-XVC-TMF-COPY
        xc_xact_raw_mb = job->xact_raw_mb ? job->xact_raw_mb : getenv("XVC_XACT_RAW_MB") ? atoi(getenv("XVC_XACT_RAW_MB")) : 0; // FW: FW-XVC-TMF-SPEED
        xc_xact_direct = job->xact_direct || (getenv("XVC_XACT_DIRECT") && atoi(getenv("XVC_XACT_DIRECT")) == 1);
        xc_wav_whole_kb = job->xact_whole_kb ? job->xact_whole_kb : getenv("XVC_XACT_WHOLE_KB") ? atoi(getenv("XVC_XACT_WHOLE_KB")) : 0;
        xc_hash = g_hpar ? xvc_hash : NULL; // FW: FW-XVC-EZMUZE-5MIN
        xc_out_hashed = g_hpar ? on_wave_out : NULL;
        xc_xact_progress = on_wave_walk;
        memset(xc_wav_stat, 0, sizeof xc_wav_stat);
        memset(g_hash_us, 0, sizeof g_hash_us);
        hc_clear();
        g_sched = (job->sched || getenv("XVC_SCHED")) && job->overlap && job->threads > 1 && !job->pack;
        g_big = (uint64_t)(job->big_mb > 0 ? job->big_mb : getenv("XVC_BIG_MB") ? atoi(getenv("XVC_BIG_MB")) : 0) << 20; // FW: texspeed
    }
    g_ph[1] = now_us();
    pool_start(job);
    c->p.stage = XVC_STAGE_SCAN;
    c->p.file = "";
    report_progress(c);
    c->p.stage = XVC_STAGE_CONVERT;

    // FW: xvc serial interleave: with overlap, keep the pool full of .xnb work and run one non-.xnb item (XACT, copy) on this thread
    // each time it is full, instead of blocking on the pool while serial items wait their turn at the end of the list
    uint32_t k0 = 0;
    if (g_pool && job->overlap && !job->pack) {
        uint32_t nx = 0, ns = 0;
        Ord* tmp = (Ord*)malloc((total ? total : 1) * sizeof *tmp);
        if (tmp) {
            for (uint32_t k = 0; k < total; k++) {
                const XvcEntry* e = xvc_source_entry(c->src, order[k].i);
                if (has_ext(e->path, ".xnb")) order[nx++] = order[k]; else tmp[ns++] = order[k]; /* nx <= k: safe in place */
            }
            memcpy(order + nx, tmp, ns * sizeof *tmp);
            free(tmp);
            if (g_sched) sched_sort(c, order, nx, ns); // FW: xvc scheduler v2
            lanes_plan(c, order, &nx, &ns); // FW: XVC-SONG-LANES
            uint32_t ix = 0, is = 0;
            uint8_t* skip = (job->copy_overlap || g_cpar) && ns ? (uint8_t*)calloc(ns, 1) : NULL; // FW: FW-XVC-TMF-SPEED: items run ahead of the side slot
            uint32_t ja = 0; // FW: FW-XVC-TMF-COPYAHEAD: next item to look at; one passed over keeps its old turn
            int stop = 0, first = g_sched;
            while (!stop && (ix < nx || is < ns)) {
                poll_cancel(c);
                if (c->cancelled) break;
                if (!lanes_pump(c, 0)) break; // FW: XVC-SONG-LANES
                while (ix < nx && !first) {
                    const XvcEntry* e = xvc_source_entry(c->src, order[ix].i);
                    int q = pool_submit(c, order[ix].i, e);
                    if (q == Q_STOP) { stop = 1; break; }
                    if (q == Q_QUEUED) { ix++; if (g_pool->n >= SLOTS) break; continue; }
                    if ((serial_meets_queue(c, e)) && !pool_drain(c)) { stop = 1; break; }
                    if (!serial_item(c, order[ix].i, e)) { stop = 1; break; }
                    ix++;
                }
                if (stop || c->cancelled) break;
                if (first) { // the longest XACT bank starts before the ring is fed (once)
                    first = 0;
                    if (is < ns && side_eligible(c, xvc_source_entry(c->src, order[nx].i))) {
                        const XvcEntry* e = xvc_source_entry(c->src, order[nx].i);
                        int q = side_submit(c, order[nx].i, e);
                        if (q == Q_STOP) break;
                        if (q == Q_QUEUED) is++;
                    }
                    continue;
                }
                while (skip && is < ns && skip[is]) is++;
                if (is < ns) {
                    const XvcEntry* e = xvc_source_entry(c->src, order[nx + is].i);
                                    if (side_eligible(c, e)) { // FW: xvc xact side slot: XACT files run on the side thread, committed out of ring order
                        if (!side_commit(c, 0)) break;
                        if (g_pool->side_used) { /* busy: keep the ring fed, or when it is empty wait for the side file */
                            if (ix >= nx && skip) { // FW: FW-XVC-TMF-SPEED: run the next non-XACT item while the bank converts
                                uint32_t j = is + 1;
                                while (j < ns && (skip[j] || side_eligible(c, xvc_source_entry(c->src, order[nx + j].i)))) j++;
                                if (j < ns) {
                                    const XvcEntry* e2 = xvc_source_entry(c->src, order[nx + j].i);
                                    if (serial_meets_queue(c, e2) && !pool_drain(c)) break;
                                    if (lanes_meet(c, e2) && !lanes_pump(c, 1)) break;
                                    if (copy_eligible(c, e2)) { // FW: FW-XVC-TMF-COPY: the write goes to a worker
                                        int q2 = copy_submit(c, order[nx + j].i, e2);
                                        if (q2 == Q_STOP) break;
                                        if (q2 == Q_QUEUED) { skip[j] = 1; continue; }
                                    }
                                    skip[j] = 1;
                                    if (!serial_item(c, order[nx + j].i, e2)) break;
                                    continue;
                                }
                            }
                            // FW: FW-XVC-TMF-COPYAHEAD: .xnb files pending: plain copies run here only while the caller would wait, so the
                            // ring stays fed. One that could meet a queued file, the side file or a song is passed over (never a drain).
                            if (ix < nx && skip && job->copy_overlap && g_cpar) {
                                if (ja <= is) ja = is + 1;
                                while (!stop && ja < ns && caller_idle()) {
                                    const uint32_t j = ja++;
                                    const XvcEntry* e2 = xvc_source_entry(c->src, order[nx + j].i);
                                    if (skip[j] || !copy_eligible(c, e2) || serial_meets_queue(c, e2) || lanes_meet(c, e2)) continue;
                                    skip[j] = 1;
                                    ps_add(11);
                                    if (!serial_item(c, order[nx + j].i, e2)) stop = 1;
                                    poll_cancel(c);
                                    if (c->cancelled) stop = 1;
                                }
                                if (stop) break;
                            }
                            if (ix >= nx && !side_commit(c, 1)) break;
                            continue;
                        }
                        int q = side_submit(c, order[nx + is].i, e);
                        if (q == Q_STOP) break;
                        if (q == Q_QUEUED) { is++; continue; }
                    }
                    if (copy_eligible(c, e) && !lanes_meet(c, e)) { // FW: FW-XVC-TMF-COPY: plain copies run on the workers, in parallel
                        int q = copy_submit(c, order[nx + is].i, e);
                        if (q == Q_STOP) break;
                        if (q == Q_QUEUED) { is++; continue; }
                    }
                    if (serial_meets_queue(c, e) && !pool_drain(c)) break;
                    if (lanes_meet(c, e) && !lanes_pump(c, 1)) break; // FW: XVC-SONG-LANES
                    if (!serial_item(c, order[nx + is].i, e)) break;
                    is++;
                }
            }
            if (!c->cancelled && !c->full && g_lqn) lanes_pump(c, 1); // FW: XVC-SONG-LANES: the last songs
            free(skip);
            free(g_lq);
            g_lq = NULL;
            g_lqn = g_lqi = 0;
            k0 = total; /* the plain loop below has nothing left */
        }
    }
    for (uint32_t k = k0; k < total; k++) {
        const XvcEntry* e = xvc_source_entry(c->src, order[k].i);
        poll_cancel(c);
        if (c->cancelled) break;
        if (g_pool) {
            int q = pool_submit(c, order[k].i, e);
            if (q == Q_QUEUED) continue;
            if (q == Q_STOP) break;
            // FW: xvc serial overlap - copies/XACT run on this thread while workers keep converting; drain only when they may meet
            if ((!job->overlap || job->pack || serial_meets_queue(c, e)) && !pool_drain(c)) break;
        }
        if (!serial_item(c, order[k].i, e)) break;
    }
    if (!c->cancelled && !c->full) pool_drain(c);
    pool_stop();
    g_ph[2] = now_us();
    int full = c->full;
    if (!c->cancelled) report_progress(c);
    xc_open_hook = NULL;
    xc_cancel_hook = NULL;
    xc_openfail_hook = NULL;
    xc_audio_keep_bytes = 0;
    xc_xact_max_pcm = 0;
    xc_xact_ogg_min = 0;
    xc_xact_par = 0;
    xc_xact_thread_init = NULL;
    xc_xact_trace = NULL;
    xc_wav_whole_kb = 0;
    xc_xact_raw_mb = 0;
    xc_xact_direct = 0;
    xc_hash = NULL;
    xc_out_hashed = NULL;
    xc_xact_progress = NULL;
    g_sched = 0;
    xh_free(); // FW: FW-PASS-D16
    g_hpar = 0;
    g_cpar = 0;
    hc_clear();

    int* v = c->count;
    char line[512];
    snprintf(line, sizeof line,
             "textures %d, sounds %d, fonts %d, models %d, animations %d, sprite sheets %d, songs %d, XACT banks %d (waves %d, sound banks %d, "
             "too long %d, failed %d), XNB kept as is %d, other files copied %d, failed %d",
             v[XVC_N_TEXTURE], v[XVC_N_SOUND], v[XVC_N_FONT], v[XVC_N_MODEL], v[XVC_N_ANIM], v[XVC_N_SHEET], v[XVC_N_SONG], v[XVC_N_BANK],
             v[XVC_N_WAVE], v[XVC_N_XSB], v[XVC_N_LONG], v[XVC_N_XACTFAIL], v[XVC_N_KEPT], v[XVC_N_COPIED], v[XVC_N_FAILED]);
    say(summary, n, line);
    sample_heap();
    if (summary && g_peak) { /* not in the files: they match xna_convert's */
        size_t at = strlen(summary);
        snprintf(summary + at, n > at ? n - at : 0, ", peak heap %u KB", (unsigned)(g_peak >> 10));
    }
    if (summary) { // FW: xvc per-kind timing (not in the files)
        size_t at = strlen(summary);
        snprintf(summary + at, n > at ? n - at : 0, ", task ms: tex %u xact %u other %u copy %u", g_task_us[0] / 1000, g_task_us[1] / 1000,
                 g_task_us[2] / 1000, g_task_us[3] / 1000);
        at = strlen(summary); // FW: xvc phase timing: setup (manifest, source, scan, order) / convert loop / tail
        snprintf(summary + at, n > at ? n - at : 0, ", phase ms: setup %u loop %u tail %u", (g_ph[1] - g_ph[0]) / 1000, (g_ph[2] - g_ph[1]) / 1000,
                 (now_us() - g_ph[2]) / 1000);
        at = strlen(summary); // FW: FW-PASS-D16
        snprintf(summary + at, n > at ? n - at : 0, ", xnb header reads %u", __atomic_load_n(&g_hdr_reads, __ATOMIC_RELAXED));
        at = strlen(summary); // FW: xvc pool stats
        snprintf(summary + at, n > at ? n - at : 0,
                 ", pool: tex worker %u caller %u, redo %u, submit-serial %u, max running %u queued %u, drains %u, budget-blocks %u, "
                 "workers %d, repaint %s",
                 g_ps[0], g_ps[1], g_ps[2], g_ps[3], g_ps[4], g_ps[5], g_ps[6], g_ps[7], g_pool_nth, job->repaint ? "set" : "null");
        at = strlen(summary); // FW: FW-XVC-PARALLEL output hashing: caller read-back ms, off-caller ms, cache hits
        snprintf(summary + at, n > at ? n - at : 0, ", hash ms: readback %u offcaller %u hits %u", g_hash_us[0] / 1000, g_hash_us[1] / 1000, g_hash_us[2]);
        if (xc_wav_stat[XC_WS_TRIAL] || xc_wav_stat[XC_WS_DECODE] || xc_wav_stat[XC_WS_FILES]) { // FW: FW-XVC-EZMUZE-5MIN: where the wave threads' time goes
            at = strlen(summary);
            snprintf(summary + at, n > at ? n - at : 0, ", wave threads ms: trial %u decode %u write %u hash %u, whole files %u", xc_wav_stat[XC_WS_TRIAL] / 1000,
                     xc_wav_stat[XC_WS_DECODE] / 1000, xc_wav_stat[XC_WS_WRITE] / 1000, xc_wav_stat[XC_WS_HASH] / 1000, xc_wav_stat[XC_WS_FILES]);
            at = strlen(summary); // FW: inside the trial: opening decoders, used decoders; the thread that walks the bank: reads, copies of kept waves
            snprintf(summary + at, n > at ? n - at : 0, ", trial parts ms: open %u (%u opened) probe %u, bank thread ms: read %u copy %u", xc_wav_stat[XC_WS_OPEN] / 1000,
                     xc_wav_stat[XC_WS_OPENS], xc_wav_stat[XC_WS_PROBE] / 1000, xc_wav_stat[XC_WS_READ] / 1000, xc_wav_stat[XC_WS_COPY] / 1000);
        }
        if (g_ps[9]) { // FW: xvc xact side slot
            at = strlen(summary);
            snprintf(summary + at, n > at ? n - at : 0, ", side slot: files %u busy ms %u", g_ps[9], g_ps[10] / 1000);
        }
        if (g_ps[11]) { // FW: FW-XVC-TMF-COPYAHEAD
            at = strlen(summary);
            snprintf(summary + at, n > at ? n - at : 0, ", copies ahead %u", g_ps[11]);
        }
        if (g_lane_st[0]) { // FW: XVC-SONG-LANES
            at = strlen(summary);
            snprintf(summary + at, n > at ? n - at : 0, ", song lanes: files %u busy ms %u", g_lane_st[0], g_lane_st[1] / 1000);
        }
    }
    fprintf(c->log, "%s\n", line);
    int pack_bad = job->pack && !c->cancelled && !full && pack_finish(c);
    pack_free(c);
    int silent = rep_count(REP_NOOUTPUT) + rep_count(REP_DAMAGED);
    int bad = fclose(c->log) | fclose(c->songs);
    fprintf(rep, "XNA content conversion report\nsource: %s\n%s\n", job->src, line);
    fprintf(rep, "strict mode: off; problems only --strict fails on: %d\n", silent);
    rep_write(rep, 0);
    /* not after originals were deleted: the effects left would replace the full set. Optional: the game runs without. */
    int fx_failed = 0;
    if (job->fxlib && job->fxlib->run && !c->cancelled && !full && !(c->man.deleted && total < c->man.n)) {
        char why[PATH_CAP + 80];
        errno = 0;
        if (job->fxlib->run(job->fxlib, c->src, c->out, rep, why, sizeof why) < 0) {
            if (errno == ENOSPC) c->nospace = 1;
            fprintf(rep, "%s\n", why);
            say(summary, n, why);
            char fx[PATH_CAP + 8];
            snprintf(fx, sizeof fx, "%.1023s/fxlib", c->out);
            drop_flat_dir(fx);
            c->optional_failed = fx_failed = 1;
        }
    }
    // FW: FW-XVC-MDD-ADOPT: the port's extra files, before the layout step so pack360 sees them (optional, like fxlib)
    if (hooks && hooks->extra_files && !c->cancelled && !full && !c->nospace && !(c->man.deleted && total < c->man.n)) {
        errno = 0;
        if (hooks->extra_files(hooks->user, c->out, rep)) {
            if (errno == ENOSPC) c->nospace = 1;
            fprintf(rep, "extra files hook failed\n");
            say(summary, n, "extra files hook failed");
            c->optional_failed = fx_failed = 1;
        }
    }
    // FW: xvc BME2 layout: manifest.json and flat audio/ from the finished tree (optional, like fxlib)
    xvc_pack360_set_zrgba(job->zrgba_min_dim);   // FW: first_boot_zrgba
    xvc_pack360_set_sound(job->layout ? job->layout->pack360_sound_nodup : 0, job->sound_loop);   // FW: FW-XVC-MDD-ADOPT
    if (job->layout && (job->layout->manifest || job->layout->flat_audio || job->layout->pack360 || job->layout->xact_wire) && !c->cancelled && !full && !c->nospace &&
        !(c->man.deleted && total < c->man.n)) {
        char why[PATH_CAP + 80];
        errno = 0;
        if (xvc_layout_run(job->layout, c->out, rep, why, sizeof why) < 0) {
            if (errno == ENOSPC) c->nospace = 1;
            fprintf(rep, "%s\n", why);
            say(summary, n, why);
            c->optional_failed = fx_failed = 1;
        }
    }
    if (fclose(rep)) bad = 1;
    if (pack_bad) bad = 1;
    free(order);
    xvc_source_close(c->src);
    g_job = NULL;
    xvc_manifest_free(&c->man);
    /* no marker and no completion line unless every file was visited */
    if (!c->cancelled && !full) {
        if (marker_write(c->out, v[XVC_N_FAILED] + v[XVC_N_XACTFAIL] + fx_failed + (bad ? 1 : 0), silent)) bad = 1;
        if (!c->nospace && !c->nomem && !bad && !c->required_failed && (fputs(fx_failed ? "X\nC\n" : "C\n", c->manf) == EOF ||xvc_manifest_sync(c->manf))) bad = 1;
    }
    if (fclose(c->manf)) bad = 1;
    if (c->cancelled) return XVC_CANCELLED;
    if (c->nospace) return XVC_NOSPACE;
    if (c->nomem) return XVC_NOMEM;
    if (bad) return XVC_IOERR;
    if (__atomic_load_n(&g_wrong_exe, __ATOMIC_RELAXED)) { say(summary, n, "wrong package: the .exe matches no expected hash"); return XVC_WRONGPKG; } // FW: FW-XVC-EXEHASH
    if (c->required_failed) return XVC_FAILED;
    if (job->warn_empty && total > 0 && !c->optional_failed) { // FW: FW-XVC-FIRSTBOOT-DEFAULT: nothing converted from a package = PARTIAL
        int conv = 0;
        for (int k = XVC_N_TEXTURE; k <= XVC_N_BANK; k++) conv += v[k];
        if (!conv) {
            if (summary) { size_t at = strlen(summary); snprintf(summary + at, n > at ? n - at : 0, ", PARTIAL: %u source files, none converted (stale manifest or wrong package?)", (unsigned)total); }
            return XVC_PARTIAL;
        }
    }
    return c->optional_failed ? XVC_PARTIAL : XVC_OK;
}

/* ---- XACT and song notes reach the report through these (used by kinds) ---- */
void xvc_song_line(XvcCtx* c, const char* path);
void xvc_song_line(XvcCtx* c, const char* path) {
    if (!c->worker) fprintf(c->songs, "%s\n", path); /* FW: XVC-SONG-LANES: a lane's line is written at its commit */
    snprintf(c->song, sizeof c->song, "%s", path + strlen(c->out) + 1);
}
void xvc_note_optional(XvcCtx* c, int failures);
void xvc_note_optional(XvcCtx* c, int failures) {
    if (failures <= 0) return;
    c->bad = 1;
    if (c->optional) c->optional_failed = 1; else c->required_failed = 1;
}
