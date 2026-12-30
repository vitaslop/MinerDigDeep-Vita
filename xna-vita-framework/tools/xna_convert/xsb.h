/* FW: PC content converter (origin: xna-games-collection/convert/xsb.h) */
/* Xbox 360 XACT sound bank (.xsb, big-endian, magic bytes 'KBDS' = 'SDBK') parser + JSON manifest exporter.
   Exposes what an XACT runtime shim needs: cues -> (sound | variation table) -> tracks -> events (PlayWave refs = wave bank name index + wave entry index). */
#ifndef XSB_H
#define XSB_H
#include <stdint.h>
#include <stdio.h>

enum { XSB_OK = 0, XSB_ERR_IO = -1, XSB_ERR_FORMAT = -2, XSB_ERR_UNSUPPORTED = -3, XSB_ERR_NOMEM = -4, XSB_ERR_RANGE = -5 };

/* event types (low 5 bits of the event header) */
enum { XSB_EVT_STOP = 0, XSB_EVT_PLAYWAVE = 1, XSB_EVT_PLAYWAVE_TRACKVAR = 3, XSB_EVT_PLAYWAVE_FXVAR = 4, XSB_EVT_PLAYWAVE_TRACKFXVAR = 6,
       XSB_EVT_PITCH = 7, XSB_EVT_VOLUME = 8, XSB_EVT_MARKER = 9, XSB_EVT_PITCH_REP = 16, XSB_EVT_VOLUME_REP = 17, XSB_EVT_MARKER_REP = 18 };
/* variation selection (events with a wave list and variation tables) */
enum { XSB_SEL_ORDERED = 0, XSB_SEL_ORDERED_FROM_RANDOM = 1, XSB_SEL_RANDOM = 2, XSB_SEL_RANDOM_NO_REPEATS = 3, XSB_SEL_SHUFFLE = 4 };
/* variation table kinds (cue level) */
enum { XSB_VT_WAVE = 0, XSB_VT_SOUND = 1, XSB_VT_CLIP = 2, XSB_VT_INTERACTIVE = 3, XSB_VT_COMPACT_WAVE = 4 };
#define XSB_CUE_SINGLE_SOUND 0x04      /* cue.flags bit: cue.code is a sound entry offset (else a variation table offset) */
#define XSB_SOUND_COMPLEX 0x01
#define XSB_LOOP_INFINITE 255          /* PlayWave loop_count value for "loop forever" */
#define XSB_MAX_RPC 8                  /* RPC codes kept per sound / track */
#define XSB_CDB_SILENT (-9600)         /* volume in 1/100 dB for the byte value 0 */

typedef struct { uint16_t wave; uint8_t bank, wmin, wmax; } XsbWave;   /* bank = index into Xsb.wavebank[]; wave = entry index in that .xwb */

typedef struct {
    uint8_t type;                      /* XSB_EVT_* */
    uint32_t timestamp;                /* ms from track start */
    uint16_t random_offset;            /* ms, random start jitter */
    uint8_t flags;                     /* stop flags / PlayWave flags / pitch-volume settings byte */
    uint8_t loop_count;                /* PlayWave: 0 = once, XSB_LOOP_INFINITE = forever */
    uint16_t position, angle;
    int sel;                           /* PlayWave track variation: XSB_SEL_*, -1 if the event has a single wave */
    int has_variation;
    int nwaves; XsbWave *waves;        /* waves to play (1 for simple events; list + weights for track variations) */
    int has_fx;                        /* types 4 and 6: random ranges below are valid */
    int16_t pitch_min, pitch_max;      /* cents (XACT: -1200..1200) */
    int vol_min_cdb, vol_max_cdb;      /* 1/100 dB */
    float freq_min, freq_max, q_min, q_max;
    uint16_t var_flags;                /* bit0 volume add, bit2 pitch add, bit4 freq add, bit6 Q add (else replace) */
    uint8_t eq_flags;                  /* pitch/volume events: 0x01 add, 0x04 set value, 0x08 random range */
    float v[3];                        /* ramp: initial, slope, slope delta; equation: value1, value2 */
    uint16_t duration, repeats, frequency;
    uint32_t marker;
} XsbEvent;

typedef struct {
    int volume_cdb;                    /* 1/100 dB */
    uint32_t code;                     /* offset of the event list in the file */
    uint16_t filter, freq;             /* raw filter data (bit0 enabled), filter frequency */
    int nevents; XsbEvent *events;
    int nrpc;                          /* RPC preset codes on this track (not exported) */
    uint32_t rpc_code[XSB_MAX_RPC];    /* first codes (.xgs file offsets of RPC curves) */
} XsbTrack;

typedef struct {
    uint32_t offset;                   /* position in the file (the key cues and variation tables use) */
    uint8_t flags, priority;
    uint16_t category;
    int volume_cdb;                    /* 1/100 dB */
    int16_t pitch;                     /* cents */
    int ntracks; XsbTrack *tracks;
    int nrpc, ndsp;                    /* sound-level RPC / DSP preset code counts (not exported) */
    uint32_t rpc_code[XSB_MAX_RPC];    /* first sound-level RPC codes (.xgs file offsets of RPC curves) */
} XsbSound;

typedef struct {
    uint16_t wave; uint8_t bank;       /* XSB_VT_WAVE / COMPACT_WAVE */
    uint32_t sound_offset; int sound;  /* XSB_VT_SOUND / INTERACTIVE: sound entry (index, -1 unresolved) */
    uint8_t wmin, wmax;                /* weights 0..255 */
    float var_min, var_max; uint32_t linger;   /* interactive */
} XsbVarEntry;

typedef struct {
    uint32_t offset;
    int kind;                          /* XSB_VT_* */
    int sel;                           /* XSB_SEL_* (bits 16..18 of the header) */
    int16_t variable;                  /* global variable index for interactive tables */
    uint32_t raw;                      /* header u32 as stored */
    int nentries; XsbVarEntry *entries;
} XsbVar;

typedef struct {
    char *name;                        /* NULL if the bank has no name table */
    uint8_t flags;
    uint32_t code;                     /* sound offset or variation table offset */
    int sound;                         /* index into sounds (single-sound cues), else -1 */
    int var;                           /* index into variation tables, else -1 */
    int is_complex;
    uint32_t transition_offset;        /* complex cues; 0 = none (transition tables are NOT parsed) */
    uint8_t instance_limit, max_instance_behavior;  /* behavior: 0 fail,1 queue,2 replace oldest,3 replace quietest,4 replace lowest priority */
    uint16_t fade_in_ms, fade_out_ms;
} XsbCue;

typedef struct {
    int content_version, tool_version, platform;
    char name[65];
    int ncues, nsounds, nvars, nbanks;
    char (*wavebank)[65];              /* names of the .xwb banks referenced (match Xwb.name) */
    XsbCue *cues; XsbSound *sounds; XsbVar *vars;
    int unknown_events;                /* count of events skipped as unsupported (parsing then fails) */
} Xsb;

int xsb_open(Xsb *x, const char *path);            /* returns XSB_OK or XSB_ERR_*; x is cleaned up on failure */
int xsb_open_mem(Xsb *x, const uint8_t *data, size_t len);
void xsb_close(Xsb *x);
int xsb_cue_count(const Xsb *x);
int xsb_sound_count(const Xsb *x);
int xsb_bank_count(const Xsb *x);
int xsb_cue(const Xsb *x, int i, XsbCue *out);     /* copy of cue i (name pointer stays owned by x) */
const XsbSound *xsb_sound(const Xsb *x, int i);
/* every wave reference cue i can play, in bank order (variation entries, then tracks and events; repeats are kept, wmin/wmax are
   the referencing list's). Writes the first `max` to out (may be NULL with max 0) and returns the total, or XSB_ERR_RANGE. */
int xsb_cue_waves(const Xsb *x, int i, XsbWave *out, int max);
int xsb_find_cue(const Xsb *x, const char *name);  /* -1 if missing */
int xsb_dump_json(const Xsb *x, FILE *f);          /* compact manifest, see xsb.c for the schema */
const char *xsb_strerror(int code);
#endif
