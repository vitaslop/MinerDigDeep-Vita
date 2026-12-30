/* FW: PC content converter (origin: xna-games-collection/loader/xact_export.h) */
// XACT files in the layout the framework runtime loads (engine/xna/xna_xact.h): raw .xsb next to <xwb name>.waves/ (bank.txt + NNN.wav).
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* The framework streams large waves from their .wav, so music is exported in full (Avatar Snake: 683 MB PCM). Only absurd entries are left out. */
#include <stdint.h>
#define XC_XACT_MAX_PCM (256u << 20)
/* xgs = global settings files copied (+ .json manifest), cues_no_wave = cues that resolve to no wave (each also reported as XC_XACT_DAMAGED). */
typedef struct { int banks, waves, long_skipped, no_space, fail, xsb, xgs, cues_no_wave; } XcXactStats;
/* Asked before each missing wave is decoded (progress screen, free space); returning 0 leaves that wave out. NULL = export all. */
typedef int (*XcXactGate)(uint64_t pcmBytes, int index, int count);
extern XcXactGate xc_xact_gate;
/* FW: FW-XACT-BANK-OGG: a wave whose output would be larger than this is left out (long_skipped). 0 (default) = XC_XACT_MAX_PCM. */
/* Told about every wave or file that gave no (or damaged) output. wave -1 = the whole file. NULL = counters only.
 * XC_XACT_LEFTOUT: the output is complete, but as WAV where Ogg was asked for (xc_xact_ogg_min, xc_io.h). */
typedef enum { XC_XACT_ERROR, XC_XACT_SKIPPED, XC_XACT_DAMAGED, XC_XACT_LEFTOUT } XcXactIssue;
typedef void (*XcXactNote)(XcXactIssue kind, const char *input, int wave, const char *why);
extern XcXactNote xc_xact_note;
/* FW: xact parallel decode. >= 2: a bank's waves decode on that many threads (the caller reads and commits in index order; same files, same notes
 * order). 0 (default) = the exact serial path. Set by the host job; the PC tool leaves it 0. */
extern int xc_xact_par;
extern void (*xc_xact_thread_init)(int idx);          /* optional: run first on each decode thread (core affinity) */
extern void (*xc_xact_trace)(const char *line);       /* optional: per-wave codec/decode ms and a bank total, one line each */
/* Walks srcRoot (imported package) and writes under convRoot with the same relative paths. Safe to repeat: existing files are kept. */
/* one .xwb/.xsb/.xgs (others ignored) to conv; size = its size. Adds to *st, which the caller zeroes. */
void xc_xact_file(const char *src, const char *conv, long size, XcXactStats *st);
void xc_xact_export(const char *srcRoot, const char *convRoot, XcXactStats *st);
/* Next to every .xsb / .xgs copy the export writes <file>.json (xsb_dump_json / xgs_dump_json: the full cue event list, categories,
   variables, RPC curves). The runtime keeps reading the raw files; the manifests are for tools, tests and reports. */
/* 1 if cue i of a parsed bank (const Xsb *, xsb.h) reaches at least one wave (through its sound or variation table). */
int xc_xact_cue_has_wave(const void *xsb, int cue);
#ifdef __cplusplus
}
#endif
