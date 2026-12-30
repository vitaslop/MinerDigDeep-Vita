// FW: xvc (origin: baby-maker-extreme tools/convert.py body[objpos+1:]): conversion kind custom-reader XNB -> <asset>.bin
/* Opt-in (port.json "first_boot_custom_bin", default off): an XNB whose primary reader name contains one of the strings in
 * xvc_custom_bin_readers is written as its object body, the bytes after the primary type id (shared resources included, as
 * the game's Python converter did), to <asset>.bin, which the engine's register_reader/read_custom loads. NULL list = takes nothing.
 * The body is decompressed (LZX) by the stream. A file it cannot read is left for the next kind. No other static state. */
#include <stdio.h>
#include <stdlib.h>
#include "xvc_kind.h"

const char* const* xvc_custom_bin_readers = NULL;

static size_t file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }

static int match(const char* reader, const char* path) {
    (void)path;
    if (!xvc_custom_bin_readers || !reader || !*reader) return 0;
    for (const char* const* r = xvc_custom_bin_readers; *r; r++)
        if (**r && strstr(reader, *r)) return 1;
    return 0;
}

static int convert(XvcCtx* c) {
    FILE* in = xvc_open(c);
    if (!in) return XVC_NOT_MINE;
    XnbStream s;
    if (xnb_stream_open(&s, file_rd, in) != XNB_OK) { fclose(in); return XVC_NOT_MINE; }
    if (!match(s.reader0, NULL)) { xnb_stream_close(&s); fclose(in); return XVC_NOT_MINE; }
    const char* to = xvc_out(c, ".bin");
    FILE* out = to ? xvc_fopen_out(to, "wb") : NULL;
    int bad = !out;
    uint8_t buf[4096];
    for (;;) {
        size_t n = xnb_stream_read(&s, buf, sizeof buf);
        if (n && out && fwrite(buf, 1, n, out) != n) { bad = 1; break; }
        if (n < sizeof buf) break;
    }
    int rd_bad = s.z && lzx_failed(s.z); /* a short read is the end of the body */
    if (out && fclose(out)) bad = 1;
    xnb_stream_close(&s);
    fclose(in);
    if (rd_bad) { xvc_discard(c); xvc_fail(c, "custom bin", -1, "cannot read the XNB body"); return XVC_DONE; }
    if (bad) { xvc_fail_write(c, "custom bin write"); return XVC_DONE; }
    xvc_count(c, XVC_N_KEPT, 1);
    return XVC_DONE;
}
const XvcKind xvc_kind_custom_bin = { "custom-bin", 1, match, convert, 1, -1 };
