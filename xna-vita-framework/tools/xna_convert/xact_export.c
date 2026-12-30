/* FW: PC content converter (origin: xna-games-collection/loader/xact_export.c) */
// XACT export for the framework runtime; portable POSIX I/O so the same file runs in host tests.
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <dirent.h>
#include <sys/stat.h>
#include "xc_wav.h"
#include "xact_export.h"
#include "xwb.h"
#include "xsb.h"
#include "xgs.h"
#include "../../modules/tmf-transpiler/engine/xna/xna_ima_adpcm.h"
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#ifndef _WIN32
#include <unistd.h>
#endif

XcXactGate xc_xact_gate = 0;
XcXactNote xc_xact_note = 0;
static uint64_t max_pcm(void) { return xc_xact_max_pcm ? xc_xact_max_pcm : XC_XACT_MAX_PCM; }
static void note(XcXactIssue kind, const char *input, int wave, const char *why) { if (xc_xact_note) xc_xact_note(kind, input, wave, why); }
static const char *codec_name(int tag) { return tag == XWB_PCM ? "PCM" : tag == XWB_XMA ? "XMA2" : tag == XWB_ADPCM ? "ADPCM" : "xWMA"; }
// why a bank did not open: Windows banks are the common case and worth naming
static void note_open(const char *xwb, int rc) {
    char magic[4] = {0}, why[128];
    FILE *f = xc_fopen_in(xwb);
    if (f) { if (fread(magic, 1, 4, f) != 4) magic[0] = 0; fclose(f); }
    if (!memcmp(magic, "WBND", 4)) snprintf(why, sizeof why, "XACT wave bank: little-endian (Windows) bank, not handled");
    else snprintf(why, sizeof why, "XACT wave bank: %s (open error %d)", xwb_strerror(rc), rc);
    note(XC_XACT_ERROR, xwb, -1, why);
}
static int exists(const char *p) { struct stat s; return stat(p, &s) == 0; }
static long fsize(const char *p) { struct stat s; return stat(p, &s) == 0 ? (long)s.st_size : -1; }
static void parents(const char *file) {   // create every missing directory above a file path
    char b[640]; snprintf(b, sizeof b, "%s", file);
    char *p = strchr(b, ':'); p = p ? p + 1 : b + 1;   // skip the device prefix or the leading slash
    for (; *p; p++) if (*p == '/') { *p = 0; mkdir(b, 0777); *p = '/'; }
}
static int finish(const char *tmp, const char *dst) { remove(dst); return rename(tmp, dst); }
static int copy_file(const char *src, const char *dst) {
    char tmp[660]; snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    FILE *i = xc_fopen_in(src); if (!i) return -1;
    FILE *o = xc_fopen_out(tmp); if (!o) { fclose(i); return -1; }
    char buf[4096]; size_t n; int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, i)) > 0) if (fwrite(buf, 1, n, o) != n) { rc = -1; break; }
    if (ferror(i)) rc = -1;
    fclose(i); if (fclose(o)) rc = -1;
    if (!rc) rc = finish(tmp, dst); else remove(tmp);
    return rc;
}
/* ---- FW: xact parallel decode (xc_xact_par >= 2) ----
 * The caller walks the entries in index order exactly as the serial loop (skips, gate, notes), reads each payload and queues it;
 * decode threads only run xwb_decode_payload into a per-task temporary file and result; the caller settles (rename, counters, notes)
 * strictly in index order, so files, stats and note order equal the serial run. Waves that need the Xwb stream or other state
 * (AUDIO-KEEP raw copy, ADPCM, large payloads, unreadable entries) are run by the caller at their turn. */
#define XP_RING 12
#define XP_MAX 4
#define XP_BYTES (4u << 20)   /* payload bytes of waves in flight */
#define XP_ONE (1u << 20)     /* a larger payload is decoded by the caller at its turn */
#define XP_STACK (1024u << 10)
// FW: FW-XVC-CMZ-CONVERT: env XVC_XACT_ONE_MB=N lets payloads up to N MB (streaming banks) decode on the worker threads too; default 1 MB = old behaviour
static uint32_t xp_one(void) { static int v = -1; if (v < 0) { const char *e = getenv("XVC_XACT_ONE_MB"); int n = e ? atoi(e) : 0; v = n > 1 && n <= 64 ? n : 1; } return (uint32_t)v << 20; }
enum { T_NOTE, T_SERIAL, T_DECODE, T_GUESS, T_RAW };   // FW: FW-XVC-TMF-SPEED: T_GUESS = kept xWMA wave whose parameter trial runs on a worker;
                                                       // T_RAW = kept wave held whole, tried and written by a worker (xc_xact_raw_mb)
static int on_worker(int kind) { return kind == T_DECODE || kind == T_GUESS || kind == T_RAW; }
static uint32_t raw_cap(void) { return xc_xact_raw_mb > 0 ? (uint32_t)(xc_xact_raw_mb < 64 ? xc_xact_raw_mb : 64) << 20 : 0; }
enum { TS_QUEUED, TS_RUN, TS_DONE };
typedef struct {
    int i, kind, state, keep, cnt, note;   /* cnt: 1 long_skipped, 2 no_space */
    XcXactIssue issue; char why[128];
    XwbEntry e; uint8_t *buf; uint32_t plen;
    char p[680], tmp[680];
    XwbResult r; double ms;
    int gba, gsi, ga, gf;   /* T_GUESS: trial input and result */
    int ogg, oggr;          /* FW: FW-XACT-BANK-OGG: try Ogg; result of to_ogg */
} XTask;
typedef struct XPool XPool;
typedef struct { XPool *p; int me; } XArg;
struct XPool {
    pthread_mutex_t m; pthread_cond_t wake, done;
    XTask t[XP_RING]; XArg arg[XP_MAX]; pthread_t th[XP_MAX];
    int head, n, quit, stop, nth; uint64_t held;
};
typedef struct { Xwb *x; const char *xwb, *dir; XcXactStats *st; int adpcm, fresh; XPool *p; double rd_ms, dec_ms, ser_ms; int waves;
    int direct, stuck; } XB;   /* direct: waves of the decode threads go straight to their final names; stuck: a bad one could not be removed */

/* ---- FW: xc_xact_direct: no rename per wave ----
 * A wave under its final name counts as finished, which held because only a rename put it there. Written in place it can be cut short, so
 * <bank>.waves/direct.tmp stands on the card from before the first such wave until every wave is complete or removed. A folder that still
 * has it was left by a killed run: nothing in it is trusted, bank() empties it (whatever the switch says) and exports the bank again.
 * bank.txt comes after the marker is gone, so the runtime never opens such a folder. */
static void direct_name(char *p, size_t n, const char *dir) { snprintf(p, n, "%s/direct.tmp", dir); }
static int direct_begin(const char *dir) {   /* 1 = the marker is on the card; 0 = keep to temporary names */
    char p[680]; snprintf(p, sizeof p, "%s/bank.txt", dir);
    if (exists(p)) return 0;   /* a bank the runtime accepts: no half wave may appear in it */
    direct_name(p, sizeof p, dir);
    FILE *f = fopen(p, "w");
    if (!f) return 0;
    int ok = fputs("waves in this folder may be incomplete\n", f) >= 0;
    if (fflush(f)) ok = 0;
#ifndef _WIN32
    if (fsync(fileno(f))) ok = 0;
#endif
    if (fclose(f)) ok = 0;
    if (!ok) remove(p);
    return ok;
}
static int gone(const char *p) { return remove(p) == 0 || !exists(p); }
static int direct_end(const char *dir) { char p[680]; direct_name(p, sizeof p, dir); return gone(p); }
static int direct_purge(const char *dir) {   /* 1 = no marker, or everything the exporter wrote is gone and the marker last */
    char p[1000]; direct_name(p, sizeof p, dir);
    if (!exists(p)) return 1;
    snprintf(p, sizeof p, "%s/bank.txt", dir);
    if (!gone(p)) return 0;
    for (int found = 1; found;) {   /* again until a pass finds nothing: removing while reading may hide entries */
        DIR *d = opendir(dir); struct dirent *e; int bad = 0;
        if (!d) return 0;
        for (found = 0; (e = readdir(d)) != NULL;) {
            const char *n = e->d_name;
            if (!(*n >= '0' && *n <= '9') && strncmp(n, "bank.", 5) && strcmp(n, "loops.txt")) continue;
            snprintf(p, sizeof p, "%s/%s", dir, n);
            found = 1;
            if (!gone(p)) bad = 1;
        }
        closedir(d);
        if (bad) return 0;
    }
    return direct_end(dir);
}

// FW: FW-XVC-EZMUZE-5MIN: 1 = a new bank's folder: the "is this wave there already" checks (3 file-system calls per wave) are not needed
static int folder_empty(const char *dir) {
    DIR *d = opendir(dir); struct dirent *e; int n = 0;
    if (!d) return 0;
    while (!n && (e = readdir(d)) != NULL) n = strcmp(e->d_name, ".") && strcmp(e->d_name, "..");
    closedir(d);
    return !n;
}
static void told(const char *path, const XcOut *o) { if (o->have && o->hashed && xc_out_hashed) xc_out_hashed(path, o->bytes, o->hash); }
static void walked(int done, int count) { if (xc_xact_progress) xc_xact_progress(done, count); }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
// ---- FW: FW-XACT-BANK-OGG (xc_xact_ogg_min / xc_xact_ogg_enc, both unset by default) ----
static int want_ogg(const XwbEntry *e, int keep, uint64_t pcm) {
    return xc_xact_ogg_min && xc_xact_ogg_enc && !keep && e->channels >= 1 && e->channels <= 2 && pcm + 44 > xc_xact_ogg_min;
}
static void ogg_name(char *p, size_t n, const char *dir, int i) { snprintf(p, n, "%s/%03d.ogg", dir, i); }
/* tmp holds the wave's WAV: 1 = it now holds Ogg, 0 = Ogg would not be smaller, -1 = encoder failed (both: the WAV is untouched),
 * -2 = the WAV was lost. adpcm: the WAV would shrink 4:1, so Ogg has to beat that. */
static int to_ogg(const char *tmp, const XwbEntry *e, int adpcm) {
    char o[700]; snprintf(o, sizeof o, "%s.o.tmp", tmp);
    if (xc_xact_ogg_enc(tmp, o, e->loop_start, e->loop_length)) { remove(o); return -1; }
    if (fsize(o) >= fsize(tmp) / (adpcm ? 4 : 1)) { remove(o); return 0; }
    if (finish(o, tmp)) { remove(o); return -2; }
    return 1;
}
static void note_ogg(const char *xwb, int i, int r) { if (r == -1) note(XC_XACT_LEFTOUT, xwb, i, "XACT wave: Ogg encoding failed, written as WAV"); }
static void trace_wave(const char *xwb, int i, const XwbEntry *e, int rc, double ms, const char *how) {
    if (!xc_xact_trace) return;
    const char *b = strrchr(xwb, '/'); char s[256];
    snprintf(s, sizeof s, "xact wave %s#%d %s ch %d rate %d payload %u samples %u rc %d decode_ms %.1f (%s)", b ? b + 1 : xwb, i, codec_name(e->tag), e->channels, e->rate, e->length, e->duration, rc, ms, how);
    xc_xact_trace(s);
}
// the workers lower p->held under the lock as they finish: read it the same way
static uint64_t xp_held(XPool *p) { pthread_mutex_lock(&p->m); const uint64_t h = p->held; pthread_mutex_unlock(&p->m); return h; }
static void *xp_work(void *arg) {
    XArg *a = (XArg *)arg; XPool *p = a->p;
    if (xc_xact_thread_init) xc_xact_thread_init(a->me);
    pthread_mutex_lock(&p->m);
    for (;;) {
        XTask *t = NULL;
        for (int k = 0; k < p->n && !t; k++) { XTask *c = &p->t[(p->head + k) % XP_RING]; if (on_worker(c->kind) && c->state == TS_QUEUED) t = c; }
        if (!t) { if (p->quit) break; pthread_cond_wait(&p->wake, &p->m); continue; }
        t->state = TS_RUN;
        int skip = p->stop;
        pthread_mutex_unlock(&p->m);
        double t0 = now_ms();
        if (t->kind == T_GUESS) {
            if (skip) t->r.rc = XWB_ERR_IO; else { const uint32_t u0 = xc_us(); t->r.rc = 0; xwb_wma_trial(&t->e, t->buf, t->gba, t->gsi, &t->ga, &t->gf); xc_stat_add(XC_WS_TRIAL, xc_us() - u0); }
        }
        else if (skip) memset(&t->r, 0, sizeof t->r), t->r.rc = XWB_ERR_IO;
        else if (t->kind == T_RAW) xwb_raw_finish(&t->e, t->buf, t->tmp, &t->r);
        else {
            xwb_decode_payload(&t->e, t->buf, t->tmp, &t->r);
            if (t->ogg && t->r.rc == XWB_OK && (t->oggr = to_ogg(t->tmp, &t->e, 0)) == -2) t->r.rc = -100;
        }
        if (!skip && t->kind != T_GUESS && getenv("XVC_XACT_NOMEM")) remove(t->tmp), t->r.rc = XWB_ERR_NOMEM;   /* test hook: a decode thread ran out of memory */
        t->ms = now_ms() - t0;
        free(t->buf); t->buf = NULL;
        pthread_mutex_lock(&p->m);
        p->held -= t->plen;
        t->state = TS_DONE;
        pthread_cond_broadcast(&p->done);
    }
    pthread_mutex_unlock(&p->m);
    return NULL;
}
static void xp_join(XPool *p) {
    pthread_mutex_lock(&p->m); p->quit = 1; pthread_cond_broadcast(&p->wake); pthread_mutex_unlock(&p->m);
    for (int k = 0; k < p->nth; k++) pthread_join(p->th[k], NULL);
    p->nth = 0;
}
// the old per-wave end of the serial loop (rename, counters, notes), for one wave whose export returned rc
// out: the file exactly as it stands in t->tmp, or have = 0 (then it is looked at / read back as before)
static void settle(XB *b, const XTask *t, int rc, uint32_t bad, const XcOut *out) {
    XcXactStats *st = b->st; char why[128], op[680];
    const char *dst = t->p;
    if (t->oggr == 1) { ogg_name(op, sizeof op, b->dir, t->i); dst = op; }
    if (rc == XWB_OK) note_ogg(b->xwb, t->i, t->oggr);
    if (rc == XWB_OK && (!strcmp(t->tmp, dst) || rename(t->tmp, dst) == 0)) {   /* same name: written in place (b->direct). dst was absent when the wave was queued: no remove(dst) first (one file-system call less) */
        st->waves++;
        char other[680];   /* the runtime prefers NNN.wav: no file of the other form may stay beside this one */
        snprintf(other, sizeof other, "%s/%03d.%s", b->dir, t->i, t->keep ? "wav" : "xwav2");
        if (!b->fresh) remove(other);
        told(dst, out);
        if (!t->keep && (out->have ? (long)out->bytes : fsize(dst)) <= 44) { snprintf(why, sizeof why, "XACT %s wave: WAV with no samples", codec_name(t->e.tag)); note(XC_XACT_SKIPPED, b->xwb, t->i, why); }
        else if (bad) { snprintf(why, sizeof why, "XACT %s wave: undecodable blocks skipped", codec_name(t->e.tag)); note(XC_XACT_DAMAGED, b->xwb, t->i, why); }
    } else {
        if (!gone(t->tmp)) b->stuck = 1;
        st->fail++;
        snprintf(why, sizeof why, "XACT %s wave failed: %s (error %d)", codec_name(t->e.tag), rc ? xwb_strerror(rc) : "cannot rename the output", rc);
        note(XC_XACT_ERROR, b->xwb, t->i, why);
    }
}
static void xb_commit(XB *b) {
    XPool *p = b->p; XTask *t = &p->t[p->head];
    static const XcOut none = {0};
    if (on_worker(t->kind)) {   // FW: FW-XVC-XACT-PAR-DEFAULT: several decodes at once need more heap than one: a wave that ran out is redone here
        pthread_mutex_lock(&p->m);
        while (t->state != TS_DONE) pthread_cond_wait(&p->done, &p->m);
        if (t->r.rc == XWB_ERR_NOMEM) t->kind = T_SERIAL, t->oggr = 0;
        pthread_mutex_unlock(&p->m);
    }
    if (t->kind == T_NOTE) {
        if (t->cnt == 1) b->st->long_skipped++; else if (t->cnt == 2) b->st->no_space++; else if (t->cnt == 3) b->st->fail++;
        if (t->note) note(t->issue, b->xwb, t->i, t->why);
    } else if (t->kind == T_SERIAL) {
        double t0 = now_ms();
        int rc = t->keep ? xwb_export_raw(b->x, t->i, t->tmp) : xwb_export(b->x, t->i, t->tmp);
        if (rc == XWB_OK && t->ogg && (t->oggr = to_ogg(t->tmp, &t->e, b->adpcm)) == -2) rc = -100;
        if (rc == XWB_OK && b->adpcm && !t->keep && t->oggr != 1) {
            char small[690]; snprintf(small, sizeof small, "%s.ima", t->tmp);
            int a = xna_ima_from_pcm_wav(t->tmp, small);
            if (a == 0) { if (finish(small, t->tmp)) { remove(small); rc = -100; } }
            else if (a == -1) rc = -100;   /* -2: not PCM16 (8 bit), kept as exported */
        }
        double ms = now_ms() - t0; b->ser_ms += ms; b->waves++;
        trace_wave(b->xwb, t->i, &t->e, rc, ms, t->oggr == 1 ? "caller, ogg" : "caller");
        settle(b, t, rc, b->x->last_bad_blocks, b->adpcm || t->oggr == 1 ? &none : &b->x->last_out);
    } else if (t->kind == T_GUESS) {
        pthread_mutex_lock(&p->m);
        while (t->state != TS_DONE) pthread_cond_wait(&p->done, &p->m);
        pthread_mutex_unlock(&p->m);
        double t0 = now_ms();
        int rc = t->r.rc ? t->r.rc : xwb_write_raw(b->x, t->i, t->tmp, t->ga, t->gf);
        if (!rc) { b->x->last_wma_avg = t->ga; b->x->last_wma_flags = t->gf; }
        b->dec_ms += t->ms; b->ser_ms += now_ms() - t0; b->waves++; xc_stat_add(XC_WS_COPY, (uint32_t)((now_ms() - t0) * 1000));
        trace_wave(b->xwb, t->i, &t->e, rc, t->ms + (now_ms() - t0), "thread-trial");
        settle(b, t, rc, b->x->last_bad_blocks, &none);
    } else {
        pthread_mutex_lock(&p->m);
        while (t->state != TS_DONE) pthread_cond_wait(&p->done, &p->m);
        pthread_mutex_unlock(&p->m);
        b->dec_ms += t->ms; b->waves++;
        if (t->kind == T_RAW && t->r.wma_set) { b->x->last_wma_avg = t->r.wma_avg; b->x->last_wma_flags = t->r.wma_flags; }
        trace_wave(b->xwb, t->i, &t->e, t->r.rc, t->ms, t->kind == T_RAW ? "thread, kept" : t->oggr == 1 ? "thread, ogg" : "thread");
        settle(b, t, t->r.rc, t->r.rc ? 0 : t->r.bad, t->oggr == 1 ? &none : &t->r.out);
    }
    walked(t->i + 1, b->x->count);
    pthread_mutex_lock(&p->m); p->head = (p->head + 1) % XP_RING; p->n--; pthread_mutex_unlock(&p->m);
}
static void xb_abort(XB *b) {   /* cancel: nothing uncommitted stays (no bank.txt: a rerun exports the rest) */
    XPool *p = b->p;
    pthread_mutex_lock(&p->m); p->stop = 1; pthread_mutex_unlock(&p->m);
    xp_join(p);
    for (int k = 0; k < p->n; k++) { XTask *t = &p->t[(p->head + k) % XP_RING]; if (on_worker(t->kind) && !gone(t->tmp)) b->stuck = 1; }
    p->n = 0;
}
/* 1 = the whole bank was walked, 0 = cancelled, -1 = not started, -2 = walked, but direct.tmp has to stay */
static int bank_par(Xwb *x, const char *xwb, const char *dir, XcXactStats *st, int adpcm, int fresh) {
    XPool *p = (XPool *)calloc(1, sizeof *p);
    if (!p) return -1;   /* the caller takes the serial path */
    XB b; memset(&b, 0, sizeof b);
    b.x = x; b.xwb = xwb; b.dir = dir; b.st = st; b.adpcm = adpcm; b.p = p; b.fresh = fresh;
    pthread_mutex_init(&p->m, NULL); pthread_cond_init(&p->wake, NULL); pthread_cond_init(&p->done, NULL);
    int started = 0, ret = 1; double wall0 = now_ms();
    for (int i = 0; i < x->count; i++) {
        if (xc_cancelled()) { xb_abort(&b); ret = 0; break; }
        XTask lt; memset(&lt, 0, sizeof lt);
        lt.i = i;
        if (xwb_entry(x, i, &lt.e)) { lt.kind = T_NOTE; lt.cnt = 3; lt.note = 1; lt.issue = XC_XACT_ERROR; snprintf(lt.why, sizeof lt.why, "XACT wave: unreadable entry"); }
        else {
            const XwbEntry *e = &lt.e;
            uint64_t pcm = e->tag == XWB_PCM ? e->length * (e->bits == 8 ? 2u : 1u) : (uint64_t)e->duration * (unsigned)e->channels * 2u;
            int keep = xc_audio_keep_bytes && (e->tag == XWB_XMA || e->tag == XWB_WMA) && e->channels >= 1 && e->channels <= 2 && pcm > xc_audio_keep_bytes;
            uint64_t out_bytes = keep ? (uint64_t)e->length + (e->tag == XWB_XMA ? 92u : 40u) : adpcm ? pcm / 4 : pcm;
            lt.keep = keep; lt.kind = T_NOTE; lt.ogg = want_ogg(e, keep, pcm);
            char op[680]; ogg_name(op, sizeof op, dir, i);
            snprintf(lt.p, sizeof lt.p, "%s/%03d.%s", dir, i, keep ? "xwav2" : "wav");
            snprintf(lt.tmp, sizeof lt.tmp, "%s/%03d.tmp", dir, i);
            if (out_bytes > max_pcm() || !pcm) {
                lt.cnt = 1; lt.note = 1; lt.issue = XC_XACT_SKIPPED;
                snprintf(lt.why, sizeof lt.why, "XACT %s wave skipped: %s", codec_name(e->tag), pcm ? "larger than the size limit" : "empty entry (no samples)");
            } else if (!fresh && lt.ogg && exists(op)) continue;
            else if (!fresh && exists(lt.p)) {
                if (!keep && fsize(lt.p) <= 44) { lt.note = 1; lt.issue = XC_XACT_SKIPPED; snprintf(lt.why, sizeof lt.why, "XACT %s wave: WAV with no samples", codec_name(e->tag)); }
                else continue;
            } else if (xc_xact_gate && !xc_xact_gate(out_bytes, i, x->count)) {
                lt.cnt = 2; lt.note = 1; lt.issue = XC_XACT_SKIPPED; snprintf(lt.why, sizeof lt.why, "XACT wave left out by the caller (free space)");
            } else lt.kind = (keep || adpcm || e->length > xp_one()) ? T_SERIAL : T_DECODE;
            if (lt.kind == T_SERIAL && keep && !adpcm && e->tag == XWB_WMA && xc_xact_par >= 2) lt.kind = T_GUESS;   // FW: FW-XVC-TMF-SPEED
            if ((lt.kind == T_SERIAL || lt.kind == T_GUESS) && keep && !adpcm && e->length <= raw_cap()) lt.kind = T_RAW;
        }
        // room in the ring and in the payload budget (committing the oldest also frees what it holds)
        const uint64_t room = lt.kind == T_RAW && raw_cap() > XP_BYTES ? raw_cap() : XP_BYTES;
        while (p->n == XP_RING || (on_worker(lt.kind) && p->n > 0 && xp_held(p) + lt.e.length > room)) xb_commit(&b);
        if (on_worker(lt.kind)) {
            if (!started) {
                started = 1; xwb_warm();
                if (xc_xact_direct) b.direct = direct_begin(dir);
                pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, XP_STACK);
                int want = xc_xact_par < XP_MAX ? xc_xact_par : XP_MAX;
                for (int k = 0; k < want; k++) { p->arg[k].p = p; p->arg[k].me = k; if (pthread_create(&p->th[k], &a, xp_work, &p->arg[k])) break; p->nth++; }
                pthread_attr_destroy(&a);
            }
            double t0 = now_ms(); XwbEntry e2; uint8_t *buf = NULL; uint32_t hl = 0;
            int rc;
            if (lt.kind == T_GUESS) rc = p->nth ? xwb_wma_trial_load(x, i, &e2, &buf, &hl, &lt.gba, &lt.gsi) : XWB_ERR_IO;
            else if (lt.kind == T_RAW) rc = p->nth ? xwb_raw_load(x, i, &e2, &buf) : XWB_ERR_IO;
            else rc = p->nth ? xwb_read_payload(x, i, &e2, &buf) : XWB_ERR_IO;
            b.rd_ms += now_ms() - t0; xc_stat_add(XC_WS_READ, (uint32_t)((now_ms() - t0) * 1000));
            if (rc || !buf) { free(buf); lt.kind = T_SERIAL; }   /* the caller meets the same error at its turn */
            else {
                lt.buf = buf; lt.plen = lt.kind == T_GUESS ? hl : lt.e.length;
                if (b.direct && !lt.ogg) snprintf(lt.tmp, sizeof lt.tmp, "%s", lt.p);
            }
        }
        XTask *slot = &p->t[(p->head + p->n) % XP_RING];
        pthread_mutex_lock(&p->m);
        *slot = lt; slot->state = TS_QUEUED; p->held += lt.plen; p->n++;
        pthread_cond_broadcast(&p->wake);
        pthread_mutex_unlock(&p->m);
    }
    if (ret) while (p->n > 0) xb_commit(&b);
    xp_join(p);
    if (b.direct && (b.stuck || !direct_end(dir)) && ret) ret = -2;   /* cancelled: a marker left behind makes the rerun start over */
    if (xc_xact_trace) {
        char s[200]; const char *nm = strrchr(xwb, '/');
        snprintf(s, sizeof s, "xact bank %s waves %d threads %d wall_ms %.1f read_ms %.1f decode_ms_thread_sum %.1f decode_ms_caller %.1f", nm ? nm + 1 : xwb, b.waves, started ? xc_xact_par : 0, now_ms() - wall0, b.rd_ms, b.dec_ms, b.ser_ms);
        xc_xact_trace(s);
    }
    free(p);
    return ret;
}
static void bank(const char *xwb, const char *dir, XcXactStats *st) {
    Xwb x;
    int orc = xwb_open(&x, xwb);
    if (orc != XWB_OK) { st->fail++; note_open(xwb, orc); return; }
    char p[680], tmp[680];   /* dir (< 660) + "/<index>.wav" */
    const char *ad = getenv("XNA_CONVERT_ADPCM");   /* FW: opt-in 4:1 IMA ADPCM output; default PCM16 */
    int adpcm = ad && !strcmp(ad, "1");
    snprintf(p, sizeof p, "%s/bank.txt", dir);
    parents(p);
    if (!direct_purge(dir)) { st->fail++; note(XC_XACT_ERROR, xwb, -1, "XACT wave bank: waves of a stopped run cannot be removed"); xwb_close(&x); return; }
    const int fresh = folder_empty(dir);
    int par = xc_xact_par >= 2 ? bank_par(&x, xwb, dir, st, adpcm, fresh) : -1;   // FW: xact parallel decode; -1 = serial
    if (par == 0) { xwb_cool(); xwb_close(&x); return; }   /* cancelled: no bank.txt */
    if (par == -2) { st->fail++; note(XC_XACT_ERROR, xwb, -1, "XACT wave bank: a damaged wave cannot be removed"); xwb_cool(); xwb_close(&x); return; }
    double ser_wall0 = now_ms(); int ser_keep = 0, ser_n = 0;   // FW: FW-XVC-CMZ-CONVERT: serial-path bank stat line (log only)
    if (par < 0) for (int i = 0; i < x.count; i++) {
        if (xc_cancelled()) { xwb_close(&x); return; }   /* no bank.txt: a rerun exports the rest */
        walked(i, x.count);
        XwbEntry e;
        char why[128];
        if (xwb_entry(&x, i, &e)) { st->fail++; note(XC_XACT_ERROR, xwb, i, "XACT wave: unreadable entry"); continue; }
        uint64_t pcm = e.tag == XWB_PCM ? e.length * (e.bits == 8 ? 2u : 1u) : (uint64_t)e.duration * (unsigned)e.channels * 2u;
        /* FW: AUDIO-KEEP: a long compressed wave is copied as it is (the runtime streams mono and stereo only) */
        int keep = xc_audio_keep_bytes && (e.tag == XWB_XMA || e.tag == XWB_WMA) && e.channels >= 1 && e.channels <= 2 && pcm > xc_audio_keep_bytes;
        /* the limit and the space gate count what is written (XWV1 header + XMA2 format + payload) */
        uint64_t out_bytes = keep ? (uint64_t)e.length + (e.tag == XWB_XMA ? 92u : 40u) : adpcm ? pcm / 4 : pcm;
        if (out_bytes > max_pcm() || !pcm) {
            st->long_skipped++;
            snprintf(why, sizeof why, "XACT %s wave skipped: %s", codec_name(e.tag), pcm ? "larger than the size limit" : "empty entry (no samples)");
            note(XC_XACT_SKIPPED, xwb, i, why);
            continue;
        }
        const int ogg = want_ogg(&e, keep, pcm);
        if (ogg) { ogg_name(p, sizeof p, dir, i); if (exists(p)) continue; }
        snprintf(p, sizeof p, "%s/%03d.%s", dir, i, keep ? "xwav2" : "wav");
        if (exists(p)) {
            if (!keep && fsize(p) <= 44) { snprintf(why, sizeof why, "XACT %s wave: WAV with no samples", codec_name(e.tag)); note(XC_XACT_SKIPPED, xwb, i, why); }
            continue;
        }
        if (xc_xact_gate && !xc_xact_gate(out_bytes, i, x.count)) { st->no_space++; note(XC_XACT_SKIPPED, xwb, i, "XACT wave left out by the caller (free space)"); continue; }
        snprintf(tmp, sizeof tmp, "%s/%03d.tmp", dir, i);
        double t_dec = xc_xact_trace ? now_ms() : 0;
        ser_n++; ser_keep += keep;
        int rc = keep ? xwb_export_raw(&x, i, tmp) : xwb_export(&x, i, tmp);
        int oggr = 0;
        if (rc == XWB_OK && ogg) {
            oggr = to_ogg(tmp, &e, adpcm); note_ogg(xwb, i, oggr);
            if (oggr == 1) ogg_name(p, sizeof p, dir, i); else if (oggr == -2) rc = -100;
        }
        if (xc_xact_trace) trace_wave(xwb, i, &e, rc, now_ms() - t_dec, oggr == 1 ? "serial, ogg" : "serial");
        if (rc == XWB_OK && adpcm && !keep && oggr != 1) {
            char small[690]; snprintf(small, sizeof small, "%s.ima", tmp);
            int a = xna_ima_from_pcm_wav(tmp, small);
            if (a == 0) { if (finish(small, tmp)) { remove(small); rc = -100; } }
            else if (a == -1) rc = -100;   /* -2: not PCM16 (8 bit), kept as exported */
        }
        if (rc == XWB_OK && finish(tmp, p) == 0) {
            st->waves++;
            char other[680];   /* the runtime prefers NNN.wav: no file of the other form may stay beside this one */
            snprintf(other, sizeof other, "%s/%03d.%s", dir, i, keep ? "wav" : "xwav2");
            remove(other);
            if (!adpcm && oggr != 1) told(p, &x.last_out);
            if (!keep && fsize(p) <= 44) { snprintf(why, sizeof why, "XACT %s wave: WAV with no samples", codec_name(e.tag)); note(XC_XACT_SKIPPED, xwb, i, why); }
            else if (x.last_bad_blocks) { snprintf(why, sizeof why, "XACT %s wave: undecodable blocks skipped", codec_name(e.tag)); note(XC_XACT_DAMAGED, xwb, i, why); }
        } else {
            remove(tmp); st->fail++;
            snprintf(why, sizeof why, "XACT %s wave failed: %s (error %d)", codec_name(e.tag), rc ? xwb_strerror(rc) : "cannot rename the output", rc);
            note(XC_XACT_ERROR, xwb, i, why);
        }
    }
    if (par < 0 && xc_xact_trace) {
        char s[240]; const char *nm = strrchr(xwb, '/');
        snprintf(s, sizeof s, "xact bank %s SERIAL xc_xact_par %d adpcm %d waves_exported %d keep %d wall_ms %.1f", nm ? nm + 1 : xwb, xc_xact_par, adpcm, ser_n, ser_keep, now_ms() - ser_wall0);
        xc_xact_trace(s);
    }
    xwb_cool();
    snprintf(p, sizeof p, "%s/bank.txt", dir);
    if (!exists(p)) {   // written last: an interrupted export leaves no bank the runtime would accept
        {   // FW: FW-XVC-XACT-LOOPS: loops.txt, one "<wave index> <loop_start> <loop_length>" line (samples) per looping wave; absent = no loops
            char lp[700]; snprintf(lp, sizeof lp, "%s/loops.txt", dir);
            FILE *lf = NULL; XwbEntry le;
            for (int i = 0; i < x.count; i++) {
                if (xwb_entry(&x, i, &le) || !le.loop_length) continue;
                if (!lf && !(lf = xc_fopen_out(lp))) break;
                fprintf(lf, "%d %u %u\n", i, (unsigned)le.loop_start, (unsigned)le.loop_length);
            }
            if (lf) fclose(lf);
        }
        snprintf(tmp, sizeof tmp, "%s/bank.tmp", dir);
        FILE *f = xc_fopen_out(tmp);
        if (f) { int ok = fprintf(f, "%s\n%d\n", x.name, x.count) > 0; if (fclose(f)) ok = 0;
                 if (ok && finish(tmp, p) == 0) {
                     st->banks++;
                     if (xc_xact_ogg_min && !xc_xact_ogg_enc) note(XC_XACT_LEFTOUT, xwb, -1, "xact_ogg asked for, but this build has no Ogg encoder (XVC_OGG_ENC): waves written as WAV");
                 } else { remove(tmp); st->fail++; note(XC_XACT_ERROR, xwb, -1, "XACT wave bank: cannot write bank.txt"); } }
        else { st->fail++; note(XC_XACT_ERROR, xwb, -1, "XACT wave bank: cannot write bank.txt"); }
    }
    xwb_close(&x);
}
static int sound_has_wave(const Xsb *x, int s) {
    if (s < 0 || s >= x->nsounds) return 0;
    const XsbSound *so = &x->sounds[s];
    for (int t = 0; t < so->ntracks; t++)
        for (int e = 0; e < so->tracks[t].nevents; e++) if (so->tracks[t].events[e].nwaves > 0) return 1;
    return 0;
}
int xc_xact_cue_has_wave(const void *xsb, int cue) {
    const Xsb *x = (const Xsb *)xsb;
    if (cue < 0 || cue >= x->ncues) return 0;
    const XsbCue *c = &x->cues[cue];
    if (c->sound >= 0) return sound_has_wave(x, c->sound);
    if (c->var < 0 || c->var >= x->nvars) return 0;
    const XsbVar *v = &x->vars[c->var];
    for (int i = 0; i < v->nentries; i++) {
        if (v->kind == XSB_VT_WAVE || v->kind == XSB_VT_COMPACT_WAVE) return 1;
        if (sound_has_wave(x, v->entries[i].sound)) return 1;
    }
    return 0;
}
// <dst>.json manifest of a sound bank / global settings file; also reports cues that reach no wave (silent in the port)
static void manifest(const char *src, const char *dst, int is_xgs, XcXactStats *st) {
    char j[680], tmp[700];
    snprintf(j, sizeof j, "%s.json", dst); snprintf(tmp, sizeof tmp, "%s.json.tmp", dst);
    Xsb x; Xgs g; int rc;
    memset(&x, 0, sizeof x); memset(&g, 0, sizeof g);
    if (is_xgs) rc = xgs_open(&g, src); else rc = xsb_open(&x, src);
    if (rc) { note(XC_XACT_DAMAGED, src, -1, is_xgs ? "XACT global settings: cannot parse (raw file still copied)" : "XACT sound bank: cannot parse (raw file still copied)"); return; }
    if (!is_xgs)
        for (int i = 0; i < x.ncues; i++)
            if (!xc_xact_cue_has_wave(&x, i)) {
                char why[160]; st->cues_no_wave++;
                snprintf(why, sizeof why, "XACT cue %d (%s) resolves to no wave", i, x.cues[i].name ? x.cues[i].name : "?");
                note(XC_XACT_DAMAGED, src, -1, why);
            }
    FILE *f = exists(j) ? NULL : xc_fopen_out(tmp);
    if (f) {
        int bad = is_xgs ? xgs_dump_json(&g, f) : xsb_dump_json(&x, f);
        if (fclose(f)) bad = -1;
        if (bad || finish(tmp, j)) { remove(tmp); note(XC_XACT_ERROR, src, -1, "XACT manifest: cannot write .json"); }
    }
    if (is_xgs) xgs_close(&g); else xsb_close(&x);
}
void xc_xact_file(const char *s, const char *c, long size, XcXactStats *st) {
    size_t n = strlen(s); if (n <= 4) return;
    if (!strcasecmp(s + n - 4, ".xwb")) {
        char dir[660]; snprintf(dir, sizeof dir, "%s.waves", c);
        bank(s, dir, st);
    } else if (!strcasecmp(s + n - 4, ".xsb") || !strcasecmp(s + n - 4, ".xgs")) {
        int g = !strcasecmp(s + n - 4, ".xgs");
        if (fsize(c) != size) {
            parents(c);
            if (copy_file(s, c) == 0) { if (g) st->xgs++; else st->xsb++; }
            else { st->fail++; note(XC_XACT_ERROR, s, -1, g ? "XACT global settings: copy failed" : "XACT sound bank: copy failed"); return; }
        }
        manifest(s, c, g, st);
    }
}
static void walk(const char *src, const char *conv, XcXactStats *st) {
    DIR *d = opendir(src); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char s[512], c[640]; snprintf(s, sizeof s, "%s/%s", src, e->d_name); snprintf(c, sizeof c, "%s/%s", conv, e->d_name);
        struct stat sb; if (stat(s, &sb)) continue;
        if (S_ISDIR(sb.st_mode)) walk(s, c, st);
        else xc_xact_file(s, c, (long)sb.st_size, st);
    }
    closedir(d);
}
void xc_xact_export(const char *srcRoot, const char *convRoot, XcXactStats *st) {
    memset(st, 0, sizeof *st);
    walk(srcRoot, convRoot, st);
}
