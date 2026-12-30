// FW: on-device XNA content conversion job: a folder or STFS package to the tree xna_convert writes
// (origin: docs/VITA_CONVERT_REVIEW.md, card FW-VCONV-JOB). C interface.
// Linking: a port names its kinds in XvcJob.kinds; build the module as a static library and only the kinds named (and the
// tools/xna_convert decoders they use) are linked. xvc_kinds_xc (all of them, needs libavcodec) reproduces xna_convert.
// Sources are only read. The job never deletes anything of the source and refuses an out_dir that overlaps it.
// One job at a time (the decoders and the report keep static state). Callbacks run on the thread that called xvc_convert.
// XvcJob.threads > 1 adds worker threads for XNB kinds marked parallel; the tree, lists and manifest stay the same.
// Link with pthread.
// Resume: out_dir/xvc.manifest lists every finished source file with the size and hash of its outputs; a rerun redoes only
// what is not there, and ends in the same tree as an uninterrupted run. Only xvc_delete_source removes originals.
// Audio: XvcJob.audio_keep_bytes keeps long XACT waves compressed. SoundEffect XNBs are always written as PCM .wav
// (the runtime has no compressed SoundEffect loader).
#ifndef XVC_H
#define XVC_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XVC_OK = 0,
    XVC_CANCELLED,
    XVC_NOSPACE,   /* an output could not be written: no space left */
    XVC_BADPKG,    /* damaged or cut-off package */
    XVC_IOERR,     /* source not readable or out_dir not writable */
    XVC_PARTIAL,   /* only files a rule marks optional failed */
    XVC_NOMEM,     /* a file needed more than mem_cap, or an allocation failed */
    XVC_FAILED,    /* a required file failed */
    XVC_AMBIGUOUS, /* reserved for package search: two or more found, the caller picks (xvc_find_packages) */
    XVC_BADARG,    /* missing field, no kinds, or out_dir overlaps the source */
    XVC_WRONGPKG   /* FW: FW-XVC-EXEHASH: the copied .exe matches none of XvcJob.exe_hash (a different game's package) */
} XvcStatus;

typedef struct XvcCtx XvcCtx; /* the file being converted */

enum { XVC_DONE = 0, XVC_NOT_MINE = 1 };
/* One converter. match: reader is the XNB primary type reader's full name, "" for an XNB whose header cannot be read,
 * NULL for any other file. convert returns XVC_DONE (also after xvc_fail) or XVC_NOT_MINE to offer the file on. The
 * first kind in the list that matches and takes a file wins; a file none takes is copied (XNB: uncompressed). */
typedef struct {
    const char* name;
    uint32_t version; /* bump when the output changes */
    int (*match)(const char* reader, const char* path);
    int (*convert)(XvcCtx* c);
    /* 1 = convert may run on a worker thread: no static state; reads only xvc_in; writes only xvc_out; calls
     * xvc_serial_only before anything else with a side effect (report, song list) */
    int parallel;
    /* XNB kinds: heap held per unpacked byte, for the mem_cap check. 0 = 2; -1 = streams (no size limit) */
    int held;
} XvcKind;

extern const XvcKind xvc_kind_texture, xvc_kind_sound, xvc_kind_font, xvc_kind_model, xvc_kind_anim, xvc_kind_sheet,
    xvc_kind_song, xvc_kind_xact;
extern const XvcKind xvc_kind_song_ogg; /* .wma -> .ogg, opt-in (libvorbisenc, libvorbis, libogg): not in the table below */
/* FW: Artoon mesh/cube kinds (opt-in, port.json "first_boot_amesh"): Model and InstancedModel XNB -> .amesh, TextureCube XNB -> 6-face
 * RGBA .tex. List them BEFORE xvc_kind_model; a Model they cannot take exactly (non-identity bones, 32-bit indices) falls through. */
extern const XvcKind xvc_kind_amesh_model, xvc_kind_amesh_imodel, xvc_kind_cube_xtex;
/* FW: first_boot_custom_bin (opt-in, not in the tables): XNB whose primary reader name contains one of xvc_custom_bin_readers
 * (NULL-terminated, NULL = takes nothing; set before xvc_convert) -> <asset>.bin = the object body after the type id. List it before xvc_kind_*. */
extern const XvcKind xvc_kind_custom_bin;
extern const char* const* xvc_custom_bin_readers;
/* FW: FW-XVC-KODU-UIMESH: xvc_kind_model reader aliases, NULL-terminated pairs { game reader class, built-in reader with the same
 * bytes }: a mesh or part tag of that type is read with it (and kept with the game's reader name). Default: model.c's table (Kodu
 * TileProcessor.UIMeshDataReader = BoundingBoxReader); NULL = none (such files fail, as before). Set before xvc_convert. */
extern const char* const* model_reader_alias; /* in tools/xna_convert/model.c */
#define xvc_model_reader_alias model_reader_alias
/* FW: first_boot_font_pad: 0 (default) = off, else the multiple the DXT SpriteFont sheet height is padded to (transparent rows). Set before xvc_convert. */
extern int xvc_font_pad;
/* NULL (default) = the three kinds take every file they understand; else a NULL-terminated glob list (XvcRule globs, source-relative
 * path) and they take only matching files. Set before xvc_convert, never during. */
extern const char* const* xvc_amesh_globs;
int xvc_amesh_path_ok(const char* rel); /* the glob test the kinds use */
extern const XvcKind* const xvc_kinds_xc[]; /* NULL-terminated: everything xna_convert does */
extern const XvcKind* const xvc_kinds_xc_noav[]; /* FW-XVC-LIB-ENTRY: xvc_kinds_xc without sound, song, xact: links no libav */

/* Counters behind the summary line. */
enum { XVC_N_TEXTURE, XVC_N_SOUND, XVC_N_FONT, XVC_N_MODEL, XVC_N_ANIM, XVC_N_SHEET, XVC_N_SONG, XVC_N_BANK, XVC_N_WAVE,
       XVC_N_XSB, XVC_N_LONG, XVC_N_XACTFAIL, XVC_N_KEPT, XVC_N_COPIED, XVC_N_FAILED, XVC_N_COUNT };

/* For kinds. xvc_in is the input's path: read it only through xvc_open or a tools/xna_convert *_file function. */
const char* xvc_in(const XvcCtx* c);
uint64_t xvc_in_size(const XvcCtx* c);
int xvc_keep_mips(const XvcCtx* c); /* XvcJob.keep_mips */
FILE* xvc_open(XvcCtx* c); /* seekable, read only; close with fclose. NULL on failure */
/* A temporary path for the output named like the input with extension ext (NULL = the same name); parent folders are
 * made. It gets its real name after convert returns, unless discarded or the job is cancelled. NULL = cannot. */
const char* xvc_out(XvcCtx* c, const char* ext);
const char* xvc_out_final(XvcCtx* c, const char* ext); /* the path without the temporary suffix (no folders made) */
void xvc_discard(XvcCtx* c);                          /* drops the outputs asked for so far */
void xvc_count(XvcCtx* c, int counter, int n);
/* 1 on a worker: return XVC_DONE at once, the file is converted again on the calling thread */
int xvc_serial_only(XvcCtx* c);
void xvc_fail(XvcCtx* c, const char* what, int code, const char* why); /* this file has no usable output */
void xvc_fail_xnb(XvcCtx* c, const char* what, int code, const char* why); /* same, and keeps the XNB beside it */
void xvc_keep_xnb(XvcCtx* c); /* the XNB as the game's own type reader loads it (uncompressed if it was LZX) */

/* A port's own single-file output (XvcJob.pack): kinds add named entries with xvc_pack_add, the job appends their bytes
 * straight into out_dir/<file> (no part files, no second copy) and at the end the port's finish writes the index. */
typedef struct {
    const char* name;
    uint64_t offset;  /* in the pack */
    uint32_t size;
    uint32_t crc32;   /* zlib's, of the payload */
    uint32_t info[4]; /* as given to xvc_pack_add */
} XvcPackEntry;
typedef struct {
    const char* file; /* name of the pack in out_dir */
    uint32_t header;  /* bytes left zero at the start for finish to fill */
    uint32_t align;   /* each payload starts at a multiple of this; 0 = 1 */
    /* Called after every file was visited, the pack cut to `end` (the end of the last payload). e is in pack order and
     * names are unique. Writes the directory at or after end and the header at 0; 0 = ok. It must write the same bytes
     * for the same entries and must not close the file. */
    int (*finish)(void* user, FILE* pack, const XvcPackEntry* e, size_t n, uint64_t end);
    void* user;
} XvcPack;
/* For kinds, only in a job with a pack. info may be NULL. name: unique in the job, no control characters. 0 = added;
 * -1 = refused or not written, the source file then counts as failed (no need to call xvc_fail). Entries of a file that
 * fails, is discarded or returns XVC_NOT_MINE leave the pack again. On a worker thread the bytes are held in memory until
 * the file is committed. */
int xvc_pack_add(XvcCtx* c, const char* name, const uint32_t info[4], const void* data, size_t n);

/* Rules, first match wins. glob: '*' (also across '/') and '?', ASCII case ignored, against the source-relative path. */
enum { XVC_RULE_DEFAULT = 0, XVC_RULE_COPY, XVC_RULE_KEEP_XNB, XVC_RULE_SKIP };
typedef struct {
    const char* glob; /* NULL ends the list */
    int action;
    int optional; /* its failure gives XVC_PARTIAL instead of XVC_FAILED */
} XvcRule;

/* A port's own change to chosen textures (button prompts) while they are converted. First match wins; glob as XvcRule's.
 * Texture2D XNBs taken by xvc_kind_texture only (not the pages of fonts or sprite sheets). */
typedef struct XvcRepaint {
    const char* glob; /* NULL ends the list */
    uint32_t version; /* bump when paint changes: a rerun redoes the matched files */
    /* rgba: level 0, w*h*4 bytes, R first, changed in place; path: source-relative. Runs on the calling thread.
     * 0 = painted. Non-zero = not the expected image: the texture is written as without the entry. A painted texture
     * is stored as RGBA8 with level 0 only (keep_mips does not apply to it). */
    int (*paint)(void* user, const char* path, uint8_t* rgba, uint32_t w, uint32_t h);
    void* user;
} XvcRepaint;

/* Optional step after the last file: replacement effects, out_dir/fxlib (include/xvc_fxlib.h; .run = xvc_fxlib_run, so
 * only a port that names it links it). */
struct XvcSource;
typedef struct XvcFxlib XvcFxlib;
struct XvcFxlib {
    int (*run)(const XvcFxlib* fx, const struct XvcSource* src, const char* out_dir, FILE* report, char* err, size_t errn);
    const char* lib_dir;      /* holds the templates of tools/xna_convert/fxlib */
    const char* override_dir; /* NULL, or hand-ported .cg files / fxlib_map.txt copied over the generated ones */
    int blur_vs;              /* XNA_FXLIB_BLURVS=1 */
    int mask;                 /* XNA_FXLIB_MASK=1: base + mask texture effects sample both */
    /* FW: Xbox 360 microcode -> the game's own Cg (xvc_xenos_fx.c, port of tools/xenos/xenos2cg.py). 0 = off (old output); each
     * field is also switched on by its env var, read at the start of the run. UNPROVEN on Vita. */
    int xenos2cg;             /* XNA_FXLIB_XENOS2CG=1: translate the pixel programs of effects not already "full" */
    int xenos2cg_vs;          /* XNA_FXLIB_XENOS2CG_VS=1: also the vertex programs */
    int xenos2cg_wide;        /* XENOS2CG_WIDE_ATTR=1 */
    int xenos2cg_drop_oc;     /* XENOS2CG_DROP_OC=1: leave out writes to a second to fourth render target (named in the report) */
    int xenos2cg_units8;      /* XENOS2CG_UNITS8=1: also translate sampler registers 4-7; the game must set the engine key samplerUnits8=1 */
    int xenos2cg_lift;        /* XENOS2CG_LIFT=1: texture coordinates linear over the screen come from a vertex program of our own */
    int xenos2cg_vsarray;     /* XENOS2CG_VSARRAY=1: a vertex shader picked from an array by a bool/int parameter: take the one
                               * for its default value (with xenos2cg_vs). 0 = old output */
    int xenos2cg_skin43;      /* XENOS2CG_SKIN43=1: vertex programs that index a float4x3 bone array (with xenos2cg_vs). 0 = old output */
    int xenos2cg_gradients;   /* XENOS2CG_GRADIENTS=1: pixel programs that use getGradients (with xenos2cg). 0 = old output */
    int xenos2cg_matarray;    /* XENOS2CG_MATARRAY=1: static reads of a float4x4 array (with xenos2cg). 0 = old output */
    int xenos2cg_scaorder;    /* XENOS2CG_SCAORDER=1: scalar operand order as Xenia (with xenos2cg). 0 = old output */
    int xenos2cg_rreg;        /* XENOS2CG_RREG=1: pixel inputs tracked per register component (with xenos2cg). 0 = old output */
    int xenos2cg_ops2;        /* XENOS2CG_OPS2=1: the max4 op and int constants (with xenos2cg). 0 = old output */
    int xenos2cg_passrows;    /* XENOS2CG_PASSROWS=1: one map row per pass for techniques whose passes differ (with xenos2cg; needs the
                               * engine pass lookup). 0 = old output */
    int xenos2cg_predpush;    /* XENOS2CG_PREDPUSH=1: predicate push/pop instructions (with xenos2cg). 0 = old output */
    int bytes_effects;        /* XNA_FXLIB_BYTES=1: also effects made from a byte[] (custom readers, XNBs inside .dll/.exe), named
                               * fx_<hash> as the engine names them; the game must set the engine switch fxBytesReflect=1. 0 = old output */
};

/* FW: xvc texture output options for xvc_kind_texture (opt-in; NULL or zeros = the .xtex bytes xna_convert writes). */
typedef struct {
    /* 0 = .xtex. 1 = <n>.dxt (XDXT, docs/DXT_TEXTURES.md, level 0 only): DXT1/DXT5 sources pass through, Color is encoded
     * (DXT1 when every alpha is 255, else DXT5). 2 = as 1 and LZ4-packed as <n>.dxl (XDXL) where that is smaller. Other
     * formats stay .xtex. keep_mips does not apply while this is 1 or 2.
     * FW: FW-XVC-DXT-IN-XTEX: 3 = the blocks inside the normal <n>.xtex (XTZ1/XTX1 format 2 = DXT1, 4 = DXT5; with keep_mips a
     * full chain as XTZM/XTM1, every level in level 0's format) that the transpiled loader already reads: Color levels 0 whose sizes
     * are multiples of 4 are encoded as for 1, DXT sources and all else give the bytes of 0. port.json "first_boot_tex_dxt". */
    int dxt;
    /* NULL, or a folder with ready files <source path without extension>.xtex|.dxt|.dxl (e.g. "images/buttons/abxy.dxt")
     * that replace the converted texture (first of that order found). The caller supplies the art; nothing is shipped here.
     * FW: with XvcJob.content_root the name is the output path (what follows "Content/"). */
    const char* override_dir;
    /* FW: FW-TEXMIP-DXT: non-zero = a DXT1/DXT5 texture that ships only level 0, with power-of-two sides, gets a full mip chain
     * (<n>.xtex as XTZM/XTM1, level 0 its own blocks, lower levels box-filtered and re-encoded; the loader reads it as is).
     * A DXT1/DXT5 texture that ships a full chain keeps it (its own blocks), with or without keep_mips.
     * Off (0) = the bytes as before. About a third more texture memory, 2D sprites included, and a game that rewrites level 0
     * with SetData keeps the old lower levels. No effect while dxt is 1 or 2. port.json "first_boot_tex_dxt_mips". */
    int dxt_mips;
} XvcTexOpt;

/* FW: xvc BME2-layout output (opt-in), a post step after the last file, never after a cancel. */
typedef struct {
    /* write out_dir/manifest.json: {"entries":{key:{kind,file|dxt,w,h}|{kind:"sound",file,duration_ms,loop_length}}}, keys are
     * the output path without extension (images/..., sounds/...); a sound's file is its .ogg when one exists, else .wav */
    int manifest;
    /* copy every .wav/.ogg below out_dir/sounds into out_dir/audio/<basename> (flat; the first of a repeated name wins) */
    int flat_audio;
    /* FW: xvc pack360-native-1 (opt-in; replaces `manifest`, which is then ignored): from the finished tree write out_dir/manifest.json
     * {"format":"pack360-native-1","entries":{key:{kind,file,...}}} for xna::ContentManager, textures/<key>.png (from .xtex, DXT
     * decoded), fonts/<name>.png + .json (from .xfnt), sound/<key>.wav|.wma, data/<name> (loose .txt/.xml/.mod outside Content/).
     * Keys: lowercase path below a "Content/" folder (or the tree root) without extension. The .xtex/.xfnt/.wav stay in the tree.
     * The tree's own top-level folders textures, fonts, sound, data are outputs here, not inputs. */
    int pack360;
    /* FW: xvc XACT auto-wire (opt-in, independent of the above): write out_dir/xact.txt listing the wave banks (.xwb: converted to
     * <name>.xwb.waves/bank.txt), sound banks (.xsb) and settings (.xgs) the XACT kind found, as "wavebank|soundbank|settings<TAB>
     * <path below out_dir>"; the report names sound banks with no wave bank or no .xgs in their folder. Needs XvcJob.layout set.
     * FW: FABLE-XACT: 2 = the same lines, then what was measured in the converted banks ("waves", "globals") and the runtime
     * settings that follow from it ("tune" lines; rules and reader: xvc_xact_tune.h). 1 = the old file, byte for byte. */
    int xact_wire;
    /* FW: FW-XVC-MDD-ADOPT. non-zero (pack360 only): a sound whose key starts with "sound/" (Content/sound/x.xnb) is written as
     * sound/x.<ext>, not sound/sound/x.<ext>; the manifest key stays "sound/x". 0 = the doubled folder (default, old output). */
    int pack360_sound_nodup;
    /* FW: FW-XVC-MANIFEST-FONTS (manifest only): 1 = also write fonts/<name>.png (the glyph page of each .xfnt) and a manifest entry
     * "<name>":{"kind":"font","file":"fonts/<name>.json","png":"fonts/<name>.png","w":W,"h":H} per readable font, so ContentManager::LoadFont
     * finds it. A texture/sound key equal to the font name (any case) loses to the font (the report says so). The port also runs this
     * layout once on an already converted install (marker out_dir/manifest_fonts.ok). 0 = old output, byte for byte (default). */
    int manifest_fonts;
} XvcLayout;

typedef struct {
    size_t struct_size;           /* sizeof(XvcJob) */
    const char* src;              /* folder or CON/LIVE/PIRS package */
    const char* out_dir;          /* a content folder, never the saves */
    const XvcKind* const* kinds;  /* NULL-terminated, required (no default, so nothing is linked unasked) */
    const XvcRule* rules;         /* may be NULL */
    uint64_t mem_cap;             /* bytes, 0 = none. Checked per XNB against its unpacked size times the kind's XvcKind.held (an
                                   * estimate); XNBs no kind takes and streaming kinds have no limit */
    /* bytes, 0 = always PCM. An XACT xWMA/XMA2 wave (mono or stereo) whose PCM would exceed this is written as NNN.xwav2
     * (the bank's own payload, not decoded, so bad blocks are not detected here). Set it only in a port that installs
     * xwav2_stream_install() with streaming on and whose libavcodec has the wmav2 and xma2 decoders. */
    uint64_t audio_keep_bytes;
    /* 0 or 1 = everything on the calling thread; 2 or 3 = that many workers beside it. The files held by the workers
     * stay within mem_cap (32 MB when 0) by the estimate of file size plus twice the unpacked size. */
    int threads;
    /* most folders an output path may have below its device ("ux0:data/a/f" has 2). 0 = the platform's (Vita 9:
     * open and mkdir fail below that; elsewhere none), -1 = none. A job that would exceed it writes nothing and
     * returns XVC_IOERR, the summary naming the path. */
    int max_depth;
    /* non-zero: a Texture2D XNB with a full mip chain keeps it (<n>.xtex as XTZM / XTM1, about a third larger; needs the
     * xna_content.cpp that reads them). 0 = level 0 only, the bytes xna_convert writes. Sheets and fonts: always level 0.
     * A rerun with another value redoes the textures. */
    int keep_mips;
    /* NULL = the standard content tree (default). Set: kinds write into this pack with xvc_pack_add, and a file no kind
     * takes is left out instead of copied; xvc_delete_source keeps such a file (a package stays whole) unless a
     * XVC_RULE_SKIP rule names it (.exe/.dll as ever). A rerun keeps the entries already in the pack as long as they are
     * byte for byte where an uninterrupted run would put them, and redoes the rest. Do not switch an out_dir between the
     * two modes. */
    const XvcPack* pack;
    const XvcRepaint* repaint; /* NULL = none (default) */
    const XvcFxlib* fxlib;     /* NULL = none (default) */
    /* FW: xvc serial overlap. Non-zero (with threads > 1): copies, XACT and other caller-thread files run while the workers
     * convert, instead of first waiting for them. The files are the same; the order of the lines in xvc.manifest,
     * convert.txt, songs.txt and the report may differ. 0 = the exact one-thread order. */
    int overlap; /* 2 also runs XACT banks on a side thread (the Vita port's default since FW-XVC-XACT-PAR-DEFAULT, with threads > 1) */
    /* FW: xvc xact parallel decode: 2..4 = that many threads decode the waves of one XACT bank (payloads read and waves committed in
     * order by the caller; same bytes). Only with overlap >= 2 and threads > 1. 0 = the old one-wave-at-a-time decode. */
    int xact_par;
    const XvcTexOpt* tex;   /* NULL = none (default) */
    const XvcLayout* layout; /* NULL = none (default) */
    /* FW: xvc texture pack zlib level for .xtex (1..9); 0 = 6 (the old output). Lower is faster and the file a little bigger; the
     * pixels decode identically. Env XVC_TEX_LEVEL does the same when this is 0. */
    int tex_level;
    /* FW: xvc scheduler v2 (only with overlap >= 1 and threads > 1; env XVC_SCHED=1 does the same when 0): heap cost estimates
     * matched to the measured peaks, the largest XACT bank handed to the side slot first, textures largest first. Same files. */
    int sched;
    /* FW: FW-XVC-TMF-SPEED: 1 = while the XACT side slot is busy, the caller runs the next non-XACT item (copies) instead of waiting; 0 = old order (default).
     * With copy_par also while .xnb files are pending, whenever the worker queue is full and the caller would wait (summary: "copies ahead N"). */
    int copy_overlap;
    /* FW: FW-XVC-TMF-COPY (env XVC_COPY_PAR=1 does the same when 0): with overlap and threads > 1, plain copies (no kind takes them, up to 8 MB)
     * are read on the caller thread and written by the pool workers, in parallel with each other and with a busy XACT bank. Same files and manifest. */
    int copy_par;
    /* FW: FW-XVC-FIRSTBOOT-DEFAULT: non-zero: a run that visited files but converted none of texture/sound/font/model/anim/sheet/
     * song/bank (stale manifest, wrong package) returns XVC_PARTIAL and says so in the summary. 0 = old result (default). */
    int warn_empty;
    /* FW: FW-XVC-PARALLEL (env XVC_HASH_PAR=1 does the same when 0): the worker that wrote an output (and the copy loop) hashes it,
     * so the caller thread no longer reads every output back for its manifest record. Same files and manifest lines. */
    int hash_par;
    /* FW: FW-XVC-COPYEXE. 1 = .exe files are copied to the output like other files (a game reading resources from its
     * own .exe). 0 (default) = skipped as 'compiled into the port'. .dll files are always skipped. */
    int copy_exe;
    /* FW: first_boot_zrgba. >0 (pack360 layout, build with -DXVC_ZRGBA and libzstd): textures/<key>.png with w or h >= this also get a
     * <key>.zrgba ("ZRGB", u32 w, h, PNG file size, zstd RGBA) that xna_content.cpp reads instead of inflating the PNG. 0 = off (default). */
    int zrgba_min_dim;
    /* FW: texspeed big lane (env XVC_BIG_MB does the same when 0): >0 = one XNB too big for the in-flight budget (a 4096x4096 texture)
     * may still go to a worker when its pixels + source + 512 KB fit in this many MB, beside the normal budget, instead of running on
     * the caller thread while the workers starve. Same files. 0 = old behaviour (default). Peak heap rises by up to this much. */
    int big_mb;
    /* FW: XVC-SONG-LANES (env XVC_SONG_LANES does the same when 0): 1-4 = up to this many .wma songs (song/song_ogg kinds) convert
     * from the start on their own threads beside the texture workers, instead of one by one on the caller thread after them. Needs
     * threads > 1 and overlap. Same files; songs commit in their usual order. Peak heap rises by each song file plus its decoder and
     * encoder (about 2 MB). 0 = old behaviour (default). */
    int song_lanes;
    /* FW: FW-XVC-MDD-ADOPT. non-zero: a SoundEffect XNB (XMA2) is written as <n>.xma, a RIFF/XMA2 file (fmt tag 0x0166, payload untouched,
     * no libavcodec decode; ~5x smaller than PCM) instead of <n>.wav. The game must decode XMA2 itself. Not for XACT waves (see
     * audio_keep_bytes) and not for songs. A rerun with another value does not redo finished sounds: use a fresh out_dir. 0 = .wav (default). */
    int xma_passthrough;
    /* FW: FW-XVC-MDD-ADOPT. non-zero: each converted SoundEffect also gets <n>.loop ("loop_start loop_length duration_ms\n": samples,
     * samples, ms; from the XNB trailer, 0 0 = no loop). With XvcLayout.pack360 the manifest sound entry then carries loop_start,
     * loop_length and duration_ms from it, and .xma files are listed too. 0 = no sidecar, manifest loop fields 0 (default). */
    int sound_loop;
    /* FW: FW-XVC-STRIP-PREFIX. non-zero: a source file below a "Content/" folder (first such folder, ASCII case ignored, as pack360's keys)
     * is written below out_dir WITHOUT the folders up to and including it: "584E07D1/Content/images/a.xnb" -> out_dir/images/a.xtex, the
     * layout the PC route (tools/xna_convert on the package's extracted Content folder) makes. Other files keep their path. Rules, repaint
     * globs and xvc.manifest I lines stay source-relative; O lines, songs.txt and XvcTexOpt.override_dir names follow the output path.
     * Do not switch an out_dir between the two values (a rerun keeps the outputs of the old value): use a fresh out_dir. 0 = default. */
    int content_root;
    /* FW: FW-XACT-BANK-OGG. >0: an XACT wave whose output file would be larger than this many MB is left out and reported (kept
     * waves count their compressed size). A rerun with another value redoes the banks. 0 = 256 (default). */
    int xact_max_pcm_mb;
    /* FW: FW-XVC-EXEHASH. n_exe_hash > 0 (with copy_exe): the .exe copied out of the package must hash (xvc_hash, FNV-1a 64 over the
     * whole file, start 0) to one of these values, else the copy is dropped and the job returns XVC_WRONGPKG. NULL / 0 = no check (default). */
    const uint64_t* exe_hash;
    int n_exe_hash;
    /* FW: FW-XACT-BANK-OGG. Long mono/stereo XACT waves as <bank>.xwb.waves/NNN.ogg (Vorbis -q 5, same rate and channels, loop points as
     * LOOPSTART / LOOPLENGTH comments and in loops.txt) instead of NNN.wav, when that is smaller. 1 = waves whose WAV is over 2 MiB: those the
     * runtime streams from the file anyway (XVC_XACT_STREAM_BYTES); every play of an .ogg wave opens and decodes the file, so a
     * shorter one, played from memory as .wav, would cost more. N > 1 = over N KiB (for a game with another xact_stream_bytes).
     * Needs a build with -DXVC_OGG_ENC and libvorbisenc; without it the waves stay WAV and the report says so. audio_keep_bytes goes
     * first; xact_max_pcm_mb still counts the WAV size. The game must switch the .ogg player on: xact_ogg_stream_install() and
     * xna::xact_ogg_stream = 1. Their loop regions are played from
     * loops.txt (Config::xactLoopRegion); nothing reads the comments. A rerun with another value redoes the banks. 0 = .wav (default). */
    int xact_ogg;
    /* FW: FW-XVC-EZMUZE-5MIN: an XACT wave whose WAV is at most this many KB is decoded into memory, hashed there and written with one
     * call, instead of 64 KB pieces that hash_par reads back. Same files. Memory: one such WAV per xact_par thread (3 threads and
     * the default: at most 6 MB). 0 = 2048 (default), -1 = off (the old writer). Env XVC_XACT_WHOLE_KB does the same when this is 0.
     * The run does not read these waves back, so a card that stored them wrongly is noticed by xvc_verify, which xvc_delete_source
     * always runs first. A port that removes originals by itself must call xvc_verify before it does. */
    int xact_whole_kb;
    /* FW: FW-XVC-TMF-SPEED: N > 0: XACT waves kept compressed (audio_keep) with a payload up to N MB are read once and tried, hashed and written by
     * the xact_par threads (needs xact_par >= 2); larger ones, or without xact_par, are copied in 256 KB pieces. Same files. Memory: N MB (1..64) in
     * flight instead of 4. 0 = off (default): the thread that walks the bank copies 4 KB at a time. Env XVC_XACT_RAW_MB does the same when 0. */
    int xact_raw_mb;
    /* FW: 1 = the xact_par threads (needs xact_par >= 2) write XACT waves under their final names: no rename per wave. Same files. A run killed in
     * the middle of a bank converts that bank again, as before. 0 = off (default). Env XVC_XACT_DIRECT=1 does the same when 0. */
    int xact_direct;
    /* FW: ZG-VB-GETDATA: 1 = the model kind keeps Tangent0 + Binormal0 (.xmdl part flags 32 and 64, tools/xna_convert/model.h).
     * Turning it on (or off again) converts the model records of a finished copy again. 0 = off (default): files and records as
     * before. The engine reading the .xmdl must know the two flags. */
    int model_tangents;
    /* FW: 1 = a model whose custom Model.Tag lies behind a shared effect only the game can read keeps its XNB (model_keep_tag,
     * tools/xna_convert/model.h); the game then needs readers for the effect and the tag. Turning it on (or off again) converts
     * the model records of a finished copy again. 0 = off (default): files and records as before. */
    int model_keep_tag;
} XvcJob;

enum { XVC_STAGE_SCAN, XVC_STAGE_CONVERT, XVC_STAGE_VERIFY };
/* Bytes are SOURCE bytes; the totals are fixed from the first call. */
typedef struct {
    int stage;
    const char* file;
    uint64_t done_bytes, total_bytes;
    uint32_t done_files, total_files;
    /* highest heap use seen since the job began (bytes, the whole process; sampled, on the Vita the heap's own
     * high-water mark since the process started); 0 = the system does not say */
    uint64_t peak_heap;
} XvcProgress;

typedef struct {
    void (*progress)(void* user, const XvcProgress* p); /* per file and about every 256 KB read */
    int (*cancelled)(void* user);                       /* polled as often; non-zero stops the job */
    void (*file_error)(void* user, const char* file, int code, const char* text);
    void* user;
    /* free bytes where out_dir is; NULL = ask the system. Checked before each file is written */
    uint64_t (*free_bytes)(void* user, const char* out_dir);
    /* FW: FW-XVC-MDD-ADOPT. Optional (NULL = none). Called once after the last file and the fxlib step, BEFORE the layout step, on the
     * calling thread, only after a run that visited every file and was not cancelled. The port writes extra files into out_dir (e.g.
     * generated textures as <dir>/<name>.xtex so pack360 turns them into textures/<key>.png and lists them). They are not in xvc.manifest:
     * xvc_verify / xvc_delete_source ignore them. report may be NULL-safe text sink (the conversion report). Non-zero return = failure:
     * the job gets XVC_PARTIAL-like optional failure (like fxlib), the message goes to the report. */
    int (*extra_files)(void* user, const char* out_dir, FILE* report);
} XvcHooks;

/* Writes what xna_convert writes, including convert.txt, songs.txt, CONVERT_REPORT.txt and, only after a run that visited
 * every file, convert.ok ("failed N silent M"). summary (may be NULL) gets the count line or the error. */
XvcStatus xvc_convert(const XvcJob* job, const XvcHooks* hooks, char* summary, size_t n);

/* Before converting: *bytes = free space to ask for where out_dir will be, from the file listing and each XNB's header
 * (job fields src, out_dir, rules, max_depth; also reports a too deep path as xvc_convert does). Meant to be high, not
 * exact: textures pack below their estimate, compressed audio expands by a fixed factor. A resumed job needs less. */
XvcStatus xvc_estimate(const XvcJob* job, uint64_t* bytes, char* err, size_t errn);
/* FW: xvc (origin: new) The same listing in full: source bytes to read (skipped files left out), output bytes to ask for
 * (= xvc_estimate) and the converter's peak heap to expect (largest XNB x3 per worker, bounded by mem_cap; high, not
 * exact). Nothing is converted. */
typedef struct { uint64_t bytes_in, bytes_out_est, peak_heap_est; } XvcEstimate;
XvcStatus xvc_job_estimate(const XvcJob* job, XvcEstimate* est, char* err, size_t errn);

/* From the manifest alone (no output is read). COMPLETE_OLD: finished by older kinds (kinds may be NULL: not checked). */
enum { XVC_STATE_NONE, XVC_STATE_PARTIAL, XVC_STATE_COMPLETE, XVC_STATE_COMPLETE_OLD };
int xvc_state(const char* out_dir, const XvcKind* const* kinds);
/* Option bits of a finished copy (call after job's options are filled in; src is not read): 1 = every record carries what xvc_convert(job)
 * would write for it (or there is no manifest), 0 = a run would redo items (texture option, override file, repaint, xact policy changed). */
int xvc_policy_current(const XvcJob* job);
/* For every start: a complete copy (xvc manifest) with no <out_dir>/xact.txt gets it written from the output tree, as
 * XvcLayout.xact_wire = xact_wire would have (1 or 2). 1 = written, 0 = nothing to do (xact_wire 0, file there, copy not
 * complete or not made by xvc), -1 = could not be written (err). Nothing is reconverted and the source is not needed. */
int xvc_xact_wire_missing(const char* out_dir, int xact_wire, char* err, size_t errn);
/* Reads every output back: OK, FAILED (missing or changed; a rerun of xvc_convert redoes it), CANCELLED, IOERR. */
XvcStatus xvc_verify(const char* out_dir, const XvcHooks* hooks);
/* Deletes the originals the manifest recorded, never a path the caller names. Refuses (XVC_FAILED) unless the state is
 * COMPLETE, the last run's fxlib step did not fail, every output verifies and every original is still the file that was
 * converted. An original is proven only if
 * its conversion wrote outputs, lost nothing (silent, damaged, skipped, unreadable, failed) and shares no output name with
 * another file of the source; hooks->file_error names every file kept and why. A package goes as a whole, and only if each
 * file in it is proven. From a folder the proven files go (XVC_PARTIAL if others had to stay); emptied subfolders are
 * removed, the folder itself stays. Files left out on purpose (XVC_RULE_SKIP, .exe/.dll) are no failure: a package
 * takes them with it, a folder keeps them. */
XvcStatus xvc_delete_source(const char* out_dir, const XvcKind* const* kinds, const XvcHooks* hooks, uint64_t* freed);

#ifdef __cplusplus
}
#endif
#endif
