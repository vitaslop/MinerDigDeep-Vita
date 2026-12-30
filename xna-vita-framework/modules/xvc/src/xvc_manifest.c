// FW: resume manifest, output verify, state and delete of originals (origin: docs/VITA_CONVERT_REVIEW.md R4, R12)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __vita__
#include <psp2/io/devctl.h>
#else
#include <sys/statvfs.h>
#endif
#include "report.h"
#include "xvc_manifest.h"
#include "xvc_source.h"

#define PATH_CAP 1024

uint64_t xvc_hash(uint64_t h, const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    if (!h) h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

uint32_t xvc_crc32(uint32_t crc, const void* data, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            t[i] = v;
        }
    const uint8_t* p = (const uint8_t*)data;
    crc = ~crc;
    while (n--) crc = t[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

int xvc_hash_file(const char* path, uint64_t* size, uint64_t* hash) {
    static char buf[1 << 16];
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    /* large refills: with the small default buffer the Vita reads about 3.5 MB/s (inferred) */
    setvbuf(f, NULL, _IOFBF, sizeof buf);
    uint64_t h = xvc_hash(0, buf, 0), total = 0;
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        h = xvc_hash(h, buf, n);
        total += n;
    }
    int bad = ferror(f);
    fclose(f);
    *size = total;
    *hash = h;
    return bad ? -1 : 0;
}

uint64_t xvc_free_space(const char* dir) {
#ifdef __vita__
    char dev[16];
    const char* colon = strchr(dir, ':');
    if (!colon || (size_t)(colon - dir) + 2 > sizeof dev) return UINT64_MAX;
    snprintf(dev, sizeof dev, "%.*s", (int)(colon - dir + 1), dir);
    SceIoDevInfo info;
    memset(&info, 0, sizeof info);
    return sceIoDevctl(dev, 0x3001, NULL, 0, &info, sizeof info) < 0 ? UINT64_MAX : (uint64_t)info.free_size;
#else
    struct statvfs v;
    return statvfs(dir, &v) ? UINT64_MAX : (uint64_t)v.f_bavail * (uint64_t)v.f_frsize;
#endif
}

/* FW: pass-through records (copy, keep, skip, left) carry this signature, so it must change only when which files the kinds TAKE
 * may change. The model kind's raise to 2 only changed its own output: the signature keeps 1 for it (its own records are redone by
 * their own version). A raise that only changes output is handled the same way; one that makes a kind take more files is not. */
static uint32_t signature_with(const XvcKind* const* kinds, uint32_t model_ver) {
    uint64_t h = 0;
    for (const XvcKind* const* k = kinds; *k; k++) {
        const uint32_t v = strcmp((*k)->name, "model") ? (*k)->version : model_ver;
        h = xvc_hash(h, (*k)->name, strlen((*k)->name) + 1);
        h = xvc_hash(h, &v, sizeof v);
    }
    uint32_t s = (uint32_t)(h ^ (h >> 32));
    return s ? s : 1;
}

uint32_t xvc_kinds_signature(const XvcKind* const* kinds) { return signature_with(kinds, 1); }

int xvc_record_current(const XvcRec* r, const XvcKind* const* kinds) {
    if (!kinds) return 1;
    if (!strcmp(r->kind, "copy") || !strcmp(r->kind, "keep") || !strcmp(r->kind, "skip") || !strcmp(r->kind, "left")) {
        if (r->ver == xvc_kinds_signature(kinds)) return 1;
        /* written while the signature still held the model kind's real version: not redone either */
        for (const XvcKind* const* k = kinds; *k; k++)
            if (!strcmp((*k)->name, "model"))
                for (uint32_t v = 2; v <= (*k)->version; v++)
                    if (r->ver == signature_with(kinds, v)) return 1;
        return 0;
    }
    for (const XvcKind* const* k = kinds; *k; k++)
        if (!strcmp((*k)->name, r->kind)) return ((*k)->version & XVC_VER_KIND_MASK) == (r->ver & XVC_VER_KIND_MASK); /* upper bits: option policy, every kind */
    return 0;
}

/* splits "O\t<size>\t<hash>\t<path>" */
static const char* out_line(const char* line, uint64_t* size, uint64_t* hash) {
    char* e;
    *size = strtoull(line + 2, &e, 10);
    *hash = strtoull(e, &e, 16);
    return *e == '\t' ? e + 1 : NULL;
}

int xvc_record_outputs_ok(const XvcRec* r, const char* out_dir) {
    for (int i = 0; i < r->nlines; i++) {
        if (r->lines[i][0] != 'O') continue;
        uint64_t size, hash, s, h;
        const char* rel = out_line(r->lines[i], &size, &hash);
        char p[PATH_CAP];
        if (!rel || snprintf(p, sizeof p, "%s/%s", out_dir, rel) >= (int)sizeof p) return 0;
        if (xvc_hash_file(p, &s, &h) || s != size || h != hash) return 0;
    }
    return 1;
}

/* ---- load ---- */
static int by_rel(const void* a, const void* b) {
    const XvcRec *x = (const XvcRec*)a, *y = (const XvcRec*)b;
    int c = strcmp(x->rel, y->rel);
    return c ? c : x->seq < y->seq ? -1 : x->seq > y->seq;
}

/* "I\tsize\thash\tver\taction\toptional\tkept\tkind\tpath" */
static int parse_item(char* line, XvcRec* r) {
    char* f[9];
    int n = 0;
    for (char* p = line; n < 9; n++) {
        f[n] = p;
        if (!(p = strchr(p, '\t'))) { n++; break; }
        if (n < 8) *p++ = 0;
    }
    if (n != 9) return 0;
    r->size = strtoull(f[1], NULL, 10);
    r->hash = strtoull(f[2], NULL, 16);
    r->ver = (uint32_t)strtoul(f[3], NULL, 10);
    r->action = atoi(f[4]);
    r->optional = atoi(f[5]);
    r->kept = atoi(f[6]);
    r->kind = f[7];
    r->rel = f[8];
    return 1;
}

static int manifest_path(char* p, size_t cap, const char* out_dir) {
    return snprintf(p, cap, "%s/" XVC_MANIFEST_NAME, out_dir) < (int)cap ? 0 : -1;
}

int xvc_manifest_load(XvcManifest* m, const char* out_dir) {
    char path[PATH_CAP];
    memset(m, 0, sizeof *m);
    m->src = "";
    if (manifest_path(path, sizeof path, out_dir)) return -2;
    FILE* f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? -1 : -2;
    long len = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (len < 0 || fseek(f, 0, SEEK_SET) || !(m->text = (char*)malloc((size_t)len + 1)) || fread(m->text, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        xvc_manifest_free(m);
        return -2;
    }
    fclose(f);
    m->text[len] = 0;
    size_t nl = 0, ni = 0;
    for (long i = 0; i < len; i++) {
        if (!m->text[i]) m->text[i] = '\n'; /* a zero-filled tail after power loss must not end the parse (same pass) */
        if (m->text[i] == '\n') {
            nl++;
            if (i + 1 < len && m->text[i + 1] == 'I') ni++;
        }
    }
    m->lines = (char**)malloc((nl + 1) * sizeof *m->lines);
    m->recs = (XvcRec*)malloc((ni + 2) * sizeof *m->recs);
    if (!m->lines || !m->recs) { xvc_manifest_free(m); return -2; }
    XvcRec cur;
    int open = 0;
    size_t k = 0;
    char *p = m->text, *end;
    while ((end = strchr(p, '\n'))) { /* a line cut off by a kill has no newline and is dropped */
        *end = 0;
        m->lines[k] = p;
        if (p[0] == 'I' && p[1] == '\t') {
            memset(&cur, 0, sizeof cur);
            open = parse_item(p, &cur);
            cur.lines = m->lines + k + 1;
        } else if (!strcmp(p, ".")) {
            if (open) {
                cur.seq = (uint32_t)m->n;
                m->recs[m->n++] = cur;
            }
            open = 0;
        } else if (p[0] == 'B' && p[1] == '\t') {
            m->src = p + 2;
            m->complete = 0;
            m->fx_failed = 0;
            m->pack = NULL;
            open = 0;
        } else if (p[0] == 'K' && p[1] == '\t') {
            m->pack = p;
            open = 0;
        } else if (!strcmp(p, "C")) {
            m->complete = 1;
        } else if (!strcmp(p, "X")) {
            m->fx_failed = 1;
        } else if (!strcmp(p, "D")) {
            m->deleted = 1;
        } else if (open && *p) {
            cur.nlines++;
        }
        k++;
        p = end + 1;
    }
    qsort(m->recs, m->n, sizeof *m->recs, by_rel);
    size_t w = 0;
    for (size_t i = 0; i < m->n; i++)
        if (i + 1 >= m->n || strcmp(m->recs[i].rel, m->recs[i + 1].rel)) m->recs[w++] = m->recs[i];
    m->n = w;
    return 0;
}

void xvc_manifest_free(XvcManifest* m) {
    free(m->text);
    free(m->lines);
    free(m->recs);
    memset(m, 0, sizeof *m);
    m->src = "";
}

static int find_cmp(const void* key, const void* rec) { return strcmp((const char*)key, ((const XvcRec*)rec)->rel); }
const XvcRec* xvc_manifest_find(const XvcManifest* m, const char* rel) {
    return m->n ? (const XvcRec*)bsearch(rel, m->recs, m->n, sizeof *m->recs, find_cmp) : NULL;
}

FILE* xvc_manifest_append(const char* out_dir) {
    char path[PATH_CAP];
    if (manifest_path(path, sizeof path, out_dir)) return NULL;
    FILE* f = fopen(path, "ab");
    if (f && fputc('\n', f) == EOF) { fclose(f); return NULL; } /* ends a line a kill cut off */
    return f;
}

int xvc_manifest_sync(FILE* f) {
    if (fflush(f) || ferror(f)) return -1;
#ifndef _WIN32
    if (fsync(fileno(f))) return -1;
#endif
    return 0;
}

/* FW: per-file record sync: always fflush (a kill leaves at worst a torn tail line, which resume ignores), fsync at most once a second.
   The first-boot convert wrote a full fsync after every file; on ux0 that dominates a many-small-file copy. */
int xvc_manifest_sync_lazy(FILE* f) {
    static time_t last;
    if (fflush(f) || ferror(f)) return -1;
#ifndef _WIN32
    const time_t now = time(NULL);
    if (now != last) {
        last = now;
        if (fsync(fileno(f))) return -1;
    }
#endif
    return 0;
}

/* ---- state, verify, delete ---- */
int xvc_state(const char* out_dir, const XvcKind* const* kinds) {
    XvcManifest m;
    int rc = xvc_manifest_load(&m, out_dir);
    if (rc) return rc == -1 ? XVC_STATE_NONE : XVC_STATE_PARTIAL;
    int state = m.complete ? XVC_STATE_COMPLETE : XVC_STATE_PARTIAL;
    for (size_t i = 0; state == XVC_STATE_COMPLETE && i < m.n; i++)
        if (strcmp(m.recs[i].kind, "optfail") && !xvc_record_current(&m.recs[i], kinds)) state = XVC_STATE_COMPLETE_OLD;
    xvc_manifest_free(&m);
    return state;
}

static int cancelled(const XvcHooks* h) { return h && h->cancelled && h->cancelled(h->user); }
static void tell(const XvcHooks* h, const char* file, const char* text) {
    if (h && h->file_error) h->file_error(h->user, file, -1, text);
}

typedef struct { const char* path; uint32_t seq; const XvcRec* rec; const char* line; } Out;
static int by_out(const void* a, const void* b) {
    const Out *x = (const Out*)a, *y = (const Out*)b;
    int c = strcasecmp(x->path, y->path);
    return c ? c : x->seq < y->seq ? -1 : x->seq > y->seq;
}

/* every O line, sorted by output name (case ignored like the Vita's file system), then append order */
static Out* outputs(const XvcManifest* m, size_t* count) {
    size_t n = 0, k = 0;
    for (size_t i = 0; i < m->n; i++)
        for (int j = 0; j < m->recs[i].nlines; j++)
            if (m->recs[i].lines[j][0] == 'O') n++;
    Out* o = (Out*)malloc((n ? n : 1) * sizeof *o);
    if (!o) return NULL;
    for (size_t i = 0; i < m->n; i++)
        for (int j = 0; j < m->recs[i].nlines; j++) {
            uint64_t size, hash;
            const char* line = m->recs[i].lines[j];
            if (line[0] != 'O' || !(o[k].path = out_line(line, &size, &hash))) continue;
            o[k].seq = m->recs[i].seq;
            o[k].rec = &m->recs[i];
            o[k++].line = line;
        }
    qsort(o, k, sizeof *o, by_out);
    *count = k;
    return o;
}

static XvcStatus verify(const XvcManifest* m, const char* out_dir, const XvcHooks* hooks) {
    size_t k = 0;
    Out* o = outputs(m, &k);
    if (!o) return XVC_NOMEM;
    XvcProgress p;
    memset(&p, 0, sizeof p);
    p.stage = XVC_STAGE_VERIFY;
    for (size_t i = 0; i < k; i++) {
        uint64_t size, hash;
        out_line(o[i].line, &size, &hash);
        p.total_bytes += size;
    }
    p.total_files = (uint32_t)k;
    XvcStatus st = XVC_OK;
    /* the finished pack is checked whole: payloads and the port's index alike */
    if (m->pack) {
        uint64_t size, hash, s, h;
        const char* rel = out_line(m->pack, &size, &hash);
        char path[PATH_CAP];
        p.file = rel ? rel : "";
        if (hooks && hooks->progress) hooks->progress(hooks->user, &p);
        if (!rel || snprintf(path, sizeof path, "%s/%s", out_dir, rel) >= (int)sizeof path || xvc_hash_file(path, &s, &h) || s != size || h != hash) {
            tell(hooks, p.file, "output missing or changed");
            st = XVC_FAILED;
        }
    } else {
        for (size_t i = 0; i < m->n && st == XVC_OK; i++)
            for (int j = 0; j < m->recs[i].nlines; j++)
                if (m->recs[i].lines[j][0] == 'P') {
                    tell(hooks, m->recs[i].rel, "the pack was not finished");
                    st = XVC_FAILED;
                    break;
                }
    }
    for (size_t i = 0; i < k; i++) {
        if (cancelled(hooks)) { st = XVC_CANCELLED; break; }
        uint64_t size, hash, s, h;
        out_line(o[i].line, &size, &hash);
        p.file = o[i].path;
        if (hooks && hooks->progress) hooks->progress(hooks->user, &p);
        p.done_bytes += size;
        p.done_files = (uint32_t)i + 1;
        if (i + 1 < k && !strcasecmp(o[i].path, o[i + 1].path)) continue; /* written again by a later file */
        char path[PATH_CAP];
        if (snprintf(path, sizeof path, "%s/%s", out_dir, o[i].path) >= (int)sizeof path || xvc_hash_file(path, &s, &h) || s != size || h != hash) {
            tell(hooks, o[i].path, "output missing or changed");
            st = XVC_FAILED;
        }
    }
    if (st == XVC_OK && hooks && hooks->progress) hooks->progress(hooks->user, &p);
    free(o);
    return st;
}

XvcStatus xvc_verify(const char* out_dir, const XvcHooks* hooks) {
    XvcManifest m;
    if (xvc_manifest_load(&m, out_dir)) return XVC_IOERR;
    XvcStatus st = verify(&m, out_dir, hooks);
    xvc_manifest_free(&m);
    return st;
}

/* the source file is the one that was converted */
static int same_source(const XvcSource* s, uint32_t i, const XvcRec* r) {
    static char buf[XVC_HEAD_BYTES];
    const XvcEntry* e = xvc_source_entry(s, i);
    if (e->size != r->size) return 0;
    XvcFile* f = xvc_file_open(s, i, NULL, 0);
    size_t got = 0;
    int ok = f && xvc_file_read_at(f, 0, buf, sizeof buf, &got) == XVC_SRC_OK && xvc_hash(0, buf, got) == r->hash;
    if (f) xvc_file_close(f);
    return ok;
}

static int inside(const char* a, const char* b) {
    size_t n = strlen(b);
    return !strncasecmp(a, b, n) && (!a[n] || a[n] == '/' || (n && b[n - 1] == '/'));
}

/* Why the original of this record must be kept, NULL = its converted copy is complete. "skip" records were left out on
 * purpose (the job rules, programs): no failure, a package takes them with it and a folder keeps them (*leftout). */
static const char* unproven(const XvcRec* r, int* leftout) {
    int outs = 0;
    *leftout = !strcmp(r->kind, "skip");
    if (*leftout) return NULL;
    for (int i = 0; i < r->nlines; i++) {
        const char* l = r->lines[i];
        if (l[0] == 'O' || l[0] == 'P') outs++;
        if (l[0] == 'R' && (atoi(l + 2) == REP_NOOUTPUT || atoi(l + 2) == REP_DAMAGED)) {
            const char* why = strrchr(l, '\t');
            return why ? why + 1 : "lost data";
        }
    }
    if (!strcmp(r->kind, "optfail")) return "conversion failed (see CONVERT_REPORT.txt)";
    return outs ? NULL : "no output was written";
}

typedef struct { const XvcRec* other; const char* path; } Clash; /* other == NULL and path set: overwritten */

/* per record (index as in m->recs): an output name it shares with another file of the source, or has lost to a later one */
static Clash* clashes(const XvcManifest* m, XvcSource* s) {
    size_t k = 0;
    Out* o = outputs(m, &k);
    Clash* c = (Clash*)calloc(m->n ? m->n : 1, sizeof *c);
    if (!o || !c) { free(o); free(c); return NULL; }
    for (size_t a = 0, b; a < k; a = b) {
        for (b = a + 1; b < k && !strcasecmp(o[a].path, o[b].path); b++) {}
        const XvcRec *first = NULL, *second = NULL;
        for (size_t i = a; i < b; i++) {
            if (o[i].rec == first || xvc_source_find(s, o[i].rec->rel) < 0) continue;
            if (!first) first = o[i].rec;
            else second = o[i].rec;
        }
        for (size_t i = a; i < b; i++) {
            if (xvc_source_find(s, o[i].rec->rel) < 0) continue;
            Clash* hit = &c[o[i].rec - m->recs];
            uint64_t size, hash, ls, lh;
            out_line(o[i].line, &size, &hash);
            out_line(o[b - 1].line, &ls, &lh); /* the one verify() compared with the disk */
            if (second) {
                hit->other = o[i].rec == first ? second : first;
                hit->path = o[i].path;
            } else if (size != ls || hash != lh)
                hit->path = o[i].path;
        }
    }
    free(o);
    return c;
}

/* tells why this file of the source is not proven converted; 1 = it is not. *leftout: nothing to delete on its own */
static int blocked(const XvcManifest* m, const Clash* c, const char* rel, const XvcHooks* hooks, int* leftout) {
    const XvcRec* r = xvc_manifest_find(m, rel);
    *leftout = 0;
    if (!r) { tell(hooks, rel, "kept: was never converted"); return 1; }
    const char* why = unproven(r, leftout);
    const Clash* hit = &c[r - m->recs];
    char text[PATH_CAP + 200];
    if (hit->other)
        snprintf(text, sizeof text, "kept: same output name %.500s as %.500s", hit->path, hit->other->rel);
    else if (hit->path)
        snprintf(text, sizeof text, "kept: its output %.500s was overwritten", hit->path);
    else if (why)
        snprintf(text, sizeof text, "kept: %.900s", why);
    else
        return 0;
    tell(hooks, rel, text);
    return 1;
}

static XvcStatus delete_checked(const XvcManifest* m, XvcSource* s, const XvcHooks* hooks, uint64_t* freed) {
    uint32_t total = xvc_source_count(s);
    int package = xvc_source_is_package(s);
    char path[PATH_CAP];
    /* every original is checked before the first one goes */
    for (uint32_t i = 0; i < total; i++) {
        if (cancelled(hooks)) return XVC_CANCELLED;
        const XvcEntry* e = xvc_source_entry(s, i);
        const XvcRec* r = xvc_manifest_find(m, e->path);
        if (r ? !same_source(s, i, r) : package) {
            tell(hooks, e->path, r ? "not the file that was converted" : "was never converted");
            return XVC_FAILED;
        }
    }
    Clash* c = clashes(m, s);
    if (!c) return XVC_NOMEM;
    int leftout;
    if (package) {
        /* all or nothing: every file that is in the way is reported */
        uint32_t bad = 0;
        for (uint32_t i = 0; i < total; i++) bad += (uint32_t)blocked(m, c, xvc_source_entry(s, i)->path, hooks, &leftout);
        free(c);
        if (bad) return XVC_FAILED;
        struct stat sb;
        if (stat(m->src, &sb) || remove(m->src)) return XVC_IOERR;
        if (freed) *freed = (uint64_t)sb.st_size;
        return XVC_OK;
    }
    XvcStatus st = XVC_OK;
    size_t root = strlen(m->src);
    for (uint32_t i = 0; i < total; i++) {
        const XvcEntry* e = xvc_source_entry(s, i);
        if (blocked(m, c, e->path, hooks, &leftout)) {
            if (st == XVC_OK) st = XVC_PARTIAL;
            continue;
        }
        if (leftout) continue;
        if (snprintf(path, sizeof path, "%s/%s", m->src, e->path) >= (int)sizeof path || remove(path)) {
            tell(hooks, e->path, "cannot delete");
            st = XVC_IOERR;
            continue;
        }
        if (freed) *freed += e->size;
        for (char* cut = strrchr(path, '/'); cut && (size_t)(cut - path) > root; cut = strrchr(path, '/')) {
            *cut = 0;
            if (rmdir(path)) break; /* not empty */
        }
    }
    free(c);
    return st;
}

/* an unfinished conversion deletes nothing; names the files that have no converted copy */
static void tell_unrecorded(const char* out_dir, const XvcHooks* hooks) {
    XvcManifest m;
    if (xvc_manifest_load(&m, out_dir)) return;
    XvcSource* s = *m.src ? xvc_source_open(m.src, NULL, NULL, 0) : NULL;
    for (uint32_t i = 0; s && i < xvc_source_count(s); i++) {
        const char* rel = xvc_source_entry(s, i)->path;
        if (!xvc_manifest_find(&m, rel)) tell(hooks, rel, "kept: not converted (failed or not reached, see CONVERT_REPORT.txt)");
    }
    if (s) xvc_source_close(s);
    xvc_manifest_free(&m);
}

XvcStatus xvc_delete_source(const char* out_dir, const XvcKind* const* kinds, const XvcHooks* hooks, uint64_t* freed) {
    if (freed) *freed = 0;
    if (!kinds) return XVC_BADARG;
    if (xvc_state(out_dir, kinds) != XVC_STATE_COMPLETE) {
        tell_unrecorded(out_dir, hooks);
        return XVC_FAILED;
    }
    XvcManifest m;
    if (xvc_manifest_load(&m, out_dir)) return XVC_IOERR;
    if (m.fx_failed) {
        tell(hooks, "fxlib", "originals kept: the replacement effects failed and need them (see CONVERT_REPORT.txt)");
        xvc_manifest_free(&m);
        return XVC_FAILED;
    }
    XvcStatus st = XVC_BADARG;
    if (*m.src &&!inside(m.src, out_dir) && !inside(out_dir, m.src)) st = verify(&m, out_dir, hooks);
    XvcSource* s = NULL;
    if (st == XVC_OK && !(s = xvc_source_open(m.src, NULL, NULL, 0))) st = XVC_IOERR;
    if (s) {
        /* noted first: after a kill half way, a run on what is left must not rewrite the lists from it */
        FILE* f = xvc_manifest_append(out_dir);
        if (!f || fputs("D\n", f) == EOF || xvc_manifest_sync(f)) st = XVC_IOERR;
        if (f && fclose(f)) st = XVC_IOERR;
        if (st == XVC_OK) st = delete_checked(&m, s, hooks, freed);
        xvc_source_close(s);
    }
    xvc_manifest_free(&m);
    return st;
}
