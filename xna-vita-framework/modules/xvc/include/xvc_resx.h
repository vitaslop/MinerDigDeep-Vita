// FW: xvc (origin: FW-RESX-OBJECTS)
// First-boot step for games whose assets sit in the .resources of their own .exe/.dll (ResourceManager, ResourceContentManager).
// Opt-in: port.json "first_boot_resx". The .NET reading is shared with the runtime (tmf-transpiler/tools/a2/shim/pe_res.h, resx_read.h).
#ifndef XVC_RESX_H
#define XVC_RESX_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int assemblies; // .exe/.dll with embedded resources
    int tables;     // .resources written to keep_dir
    int xnb;        // byte[]/Stream entries that are XNB files, written to xnb_dir
    int skipped;    // damaged tables, unsafe names, unreadable assemblies (each has a log line)
} XvcResxStat;

// src: folder or package, only read. Every "<name>.resources" embedded in its .exe/.dll files goes to keep_dir/<name>.resources, and each XNB
// entry of it to xnb_dir/<base name>/<entry>.xnb, for xvc_convert(src = xnb_dir, out_dir = keep_dir). A first of two equal names wins.
// Returns an XvcStatus: XVC_OK (also with skipped > 0), XVC_IOERR (source not readable or a file not written), XVC_BADARG.
int xvc_resx_extract(const char* src, const char* xnb_dir, const char* keep_dir, XvcResxStat* st, void (*log)(void* user, const char* line), void* user);

// Deletes xnb_dir with everything in it. Refuses (-1) a path whose last part is not "resx_tmp".
int xvc_resx_clean(const char* xnb_dir);

#ifdef __cplusplus
}
#endif
#endif
