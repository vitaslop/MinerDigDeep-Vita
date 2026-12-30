// FW: converter input: one reader for a game folder or an STFS package read in place (origin: docs/VITA_CONVERT_REVIEW.md R3)
// C interface. Sources are only ever opened for reading. Memory: the file list, plus per open file a 64 KB stdio
// buffer and (packages) 4 bytes per 4 KB of that file; file contents are never held.
// Threads: a source does not change after open and every XvcFile has its own FILE*, so different handles may be opened
// and read on different threads at once. One handle belongs to one thread. Close all files before the source.
// Limit: offsets go through fseek(long), so a package or file must be under 2 GB on 32-bit targets.
#ifndef XVC_SOURCE_H
#define XVC_SOURCE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct XvcSource XvcSource;
typedef struct XvcFile XvcFile;

enum { XVC_SRC_OK = 0, XVC_SRC_IOERR = -1, XVC_SRC_BADPKG = -2 };

typedef struct {
    const char* path; /* relative to the source root, '/' separated */
    uint64_t size;
    uint32_t order;   /* sorting by this reads the source front to back (package: first block; folder: list index) */
} XvcEntry;

/* A folder or a CON/LIVE/PIRS package. NULL on failure: *code = XVC_SRC_*, err = text (both may be NULL). A folder
 * that cannot be listed completely fails; a package whose header or file table is damaged or cut short fails. */
XvcSource* xvc_source_open(const char* path, int* code, char* err, size_t errn);
void xvc_source_close(XvcSource* s);
int xvc_source_is_package(const XvcSource* s);
/* Files only (no folder entries), sorted by path bytes, the same for a package and its unpacked folder. */
uint32_t xvc_source_count(const XvcSource* s);
const XvcEntry* xvc_source_entry(const XvcSource* s, uint32_t i); /* NULL past the end */
/* Exact path first, else the first ASCII case-insensitive match (360 and Vita file systems ignore case). -1 = none. */
int64_t xvc_source_find(const XvcSource* s, const char* path);

/* NULL on failure, including a package file whose data is not all there. */
XvcFile* xvc_file_open(const XvcSource* s, uint32_t i, char* err, size_t errn);
void xvc_file_close(XvcFile* f);
uint64_t xvc_file_size(const XvcFile* f);
/* Reads at off; *got < n only at the end of the file. XVC_SRC_IOERR if bytes the listing promised cannot be read
 * (*got then counts what was). Does not move the position of xvc_file_read. */
int xvc_file_read_at(XvcFile* f, uint64_t off, void* dst, size_t n, size_t* got);
/* Sequential read, shaped like XnbReadFn (file = XvcFile*). Returns fewer than n at the end of the file or on an
 * error: check xvc_file_error to tell them apart. */
size_t xvc_file_read(void* file, void* dst, size_t n);
void xvc_file_rewind(XvcFile* f); /* also clears the error */
int xvc_file_error(const XvcFile* f); /* XVC_SRC_OK, or the first read error */

/* Calls found() for every package under root, at most max_depth folders down (0 = root only), in path order per
 * folder. title_id 0 = any; all XBLIG games share a few title ids, so two or more results means the caller must ask.
 * Returns the number found, or XVC_SRC_IOERR if root cannot be opened. Unreadable subfolders are skipped. */
int xvc_find_packages(const char* root, int max_depth, uint32_t title_id, void (*found)(void* user, const char* path),
                      void* user);

#ifdef __cplusplus
}
#endif
#endif
