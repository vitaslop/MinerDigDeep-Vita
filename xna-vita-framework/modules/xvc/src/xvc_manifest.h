// FW: resume manifest of a conversion job, <out_dir>/xvc.manifest (append only, latest record per source file wins)
#ifndef XVC_MANIFEST_H
#define XVC_MANIFEST_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "xvc.h"

#define XVC_MANIFEST_NAME "xvc.manifest"
#define XVC_HEAD_BYTES (64u << 10)

/* Lines: B src (run begins), I record ... ".", C (run complete), D (originals deleted),
 * X (the run's fxlib step failed: it needs the originals again).
 * I size hash ver action optional kept kind path;  N counts;  O size hash path;  S song path;  R cat wave path reason
 * Pack jobs: P offset size crc i0 i1 i2 i3 name (in a record);  K size hash file (the finished pack, outside records) */
typedef struct {
    const char *rel, *kind;
    uint64_t size, hash;
    uint32_t ver;
    int action, optional, kept;
    char** lines; /* the N, O, S and R lines */
    int nlines;
    uint32_t seq; /* append order */
} XvcRec;

typedef struct {
    char *text, **lines;
    XvcRec* recs; /* sorted by rel, one per file */
    size_t n;
    const char* src; /* of the last run */
    const char* pack; /* the last run's K line, NULL = none */
    int complete, deleted, fx_failed;
} XvcManifest;

int xvc_manifest_load(XvcManifest* m, const char* out_dir); /* 0; -1 = no manifest; -2 = cannot read it */
void xvc_manifest_free(XvcManifest* m);
const XvcRec* xvc_manifest_find(const XvcManifest* m, const char* rel);
FILE* xvc_manifest_append(const char* out_dir); /* opened on a fresh line; NULL = cannot */
int xvc_manifest_sync(FILE* f);                 /* 0 = the lines so far are on disk */
int xvc_manifest_sync_lazy(FILE* f);            /* 0 = flushed; fsync at most once a second (per-file records) */

uint64_t xvc_hash(uint64_t h, const void* data, size_t n); /* FNV-1a; start with h = 0 */
uint32_t xvc_crc32(uint32_t crc, const void* data, size_t n); /* zlib's; start with 0 */
int xvc_hash_file(const char* path, uint64_t* size, uint64_t* hash);
/* every O line of the record names a file of that size and content */
int xvc_record_outputs_ok(const XvcRec* r, const char* out_dir);
uint32_t xvc_kinds_signature(const XvcKind* const* kinds);
/* A record's ver is the kind's version in the low byte; policy_version (xvc_job.c) puts option bits above it (texture, xact, any later
 * kind). xvc_record_current and policy_version both go through this mask, so no kind can forget it. */
#define XVC_VER_KIND_MASK 0xFFu
int xvc_record_current(const XvcRec* r, const XvcKind* const* kinds); /* made by the converter version now running */
uint64_t xvc_free_space(const char* dir);                             /* UINT64_MAX = unknown */
#endif
