// FW: xvc XACT runtime tuning derived at first boot (origin: new, card FABLE-XACT)
#ifndef XVC_XACT_TUNE_H
#define XVC_XACT_TUNE_H
#ifdef __cplusplus
extern "C" {
#endif

/* XvcLayout.xact_wire = 2 appends to <content>/xact.txt, after the bank lines:
 *   waves<TAB><dir/name>.xwb<TAB><waves held in memory><TAB><their bytes><TAB><waves streamed from file>
 *   globals<TAB><dir/name>.xgs<TAB><categories><TAB><variables><TAB><RPCs><TAB><1 = the settings change the sound>
 *   tune<TAB>version<TAB>1          always: the file carries tune lines (also when no setting is needed)
 *   tune<TAB>globals<TAB>1          an .xgs has RPCs, or a category that is not Global/Default/Music, or one with an instance
 *                                   limit, a fade or a volume other than 0 dB: the runtime must apply it (xna::xact_globals)
 *   tune<TAB>preload_mb<TAB>N       all in-memory waves fit in XVC_XACT_PRELOAD_MAX_MB: decode them at bank load, not at the
 *                                   first Play (xna::xact_preload_bytes); N = their size rounded up
 *   tune<TAB>preload_wait<TAB>1     with preload_mb, when a bank mixes streamed and in-memory waves (xna::xact_preload_wait)
 *   tune<TAB>cache_mb<TAB>N         in-memory waves exceed XVC_XACT_CACHE_OVER_MB: keep decoded waves in an LRU cache of
 *                                   XVC_XACT_CACHE_MB instead of holding all of them (xna::xact_cache_bytes); no preload
 * A wave is "streamed" by the runtime's own rule: its NNN.wav is larger than XVC_XACT_STREAM_BYTES, or only NNN.xwav2 / NNN.ogg
 * exists. Unknown lines and keys are skipped by the reader, so later versions may add some. */
#define XVC_XACT_STREAM_BYTES (2L * 1024 * 1024) /* = the default of xna::xact_stream_bytes */
#define XVC_XACT_PRELOAD_MAX_MB 32
#define XVC_XACT_CACHE_OVER_MB 96
#define XVC_XACT_CACHE_MB 40

typedef struct {
    int found;        /* 1 = xact.txt has tune lines (written with xact_wire = 2) */
    int globals;      /* 0/1 */
    int preload_mb;   /* 0 = none */
    int preload_wait; /* 0/1 */
    int cache_mb;     /* 0 = none */
} XvcXactTune;

/* Reads <content_dir>/xact.txt. 0 = file read (see found), -1 = no such file. Never fails on damaged text: bad values are 0.
 * A hand-built port calls this after its conversion and sets the xna::xact_* switches it has not set itself. */
int xvc_xact_tune_read(const char* content_dir, XvcXactTune* out);

#ifdef __cplusplus
}
#endif
#endif
