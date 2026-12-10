#include "audio.h"
#include "decode.h"
#include "mixer.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#endif

static void (*g_log)(const char*, ...);
void audio_set_log(void (*fn)(const char*, ...)) { g_log = fn; }
#define LOG(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)

// Written by the output thread, read by audio_update.
static volatile uint32_t g_dFrames, g_dCalls, g_dPeak;
static volatile int g_dLastRc;

#define MAX_CLIPS 64
#define MAX_GRAIN MIX_OUT_MAX_GRAIN  // sceAudioOut grain: multiple of 64
static int g_grain = 512, g_portRate = MIX_RATE;
static MixResampler g_rs;

struct Entry {
  char stem[96];
  char path[400];
  int isMusic;
  int loaded, failed;
  int claim;        // L1e: set by the one thread decoding this clip (background preloader or a first play)
  int musicFailed;  // the stream did not open: later requests fail at once instead of retrying the file every frame
  MixClip clip;
};

// K21: a music start (file open + ring prefill: the whole .xma file is read) runs on the decoder thread, never on the
// caller. audio_play_music only posts the request; audio_current_music reports it at once so callers see no difference.
static volatile int g_reqEntry = -1, g_reqLoop;  // pending request (written under g_lock)
static volatile int g_openEntry = -1;            // entry the decoder thread is opening right now
static int g_slotEntry[MIX_MUSIC_SLOTS];         // entry playing in each music slot
static AudioCounters g_cnt;
static int g_threadPrio[2] = {0x10000100, 0x10000110};  // out, decoder (sceKernelCreateThread priorities)

static Mixer g_mix;
static Entry g_entries[MAX_CLIPS];
static int g_nEntries;
static int g_ready;
static int g_musicTenths = 10, g_sfxTenths = 10;
static int g_curEntry = -1;
static volatile int g_lock;
static volatile int g_quit;

#ifdef __vita__
static SceUID g_outThread = -1, g_decThread = -1;
static int g_port = -1;
#endif

static void lock() {
  while (__atomic_test_and_set(&g_lock, __ATOMIC_ACQUIRE)) {
#ifdef __vita__
    sceKernelDelayThread(50);
#endif
  }
}
static void unlock() { __atomic_clear(&g_lock, __ATOMIC_RELEASE); }

static int find_entry(const char* name) {
  if (!name) return -1;
  for (int i = 0; i < g_nEntries; i++)
    if (strcmp(g_entries[i].stem, name) == 0) return i;
  size_t n = strlen(name);
  if (n == 0) return -1;
  for (int i = 0; i < g_nEntries; i++)
    if (strncmp(g_entries[i].stem, name, n) == 0) return i;
  return -1;
}

// FW: thread-safe clip decode: the first thread to claim the entry decodes it, any other caller waits for that result
// (the background preloader and a first play can meet on one clip; never decode twice or publish a half-written clip).
static int ensure_loaded(Entry* e) {
  if (__atomic_load_n(&e->loaded, __ATOMIC_ACQUIRE)) return 0;
  if (__atomic_load_n(&e->failed, __ATOMIC_ACQUIRE)) return -1;
  if (__atomic_exchange_n(&e->claim, 1, __ATOMIC_ACQ_REL)) {
    while (!__atomic_load_n(&e->loaded, __ATOMIC_ACQUIRE) && !__atomic_load_n(&e->failed, __ATOMIC_ACQUIRE)) {
#ifdef __vita__
      sceKernelDelayThread(500);
#endif
    }
    return __atomic_load_n(&e->loaded, __ATOMIC_ACQUIRE) ? 0 : -1;
  }
  MixClip c;
  __atomic_fetch_add(&g_cnt.clipLoads, 1, __ATOMIC_RELAXED);
  if (dec_load_clip(e->path, &c) != 0) { __atomic_store_n(&e->failed, 1, __ATOMIC_RELEASE); return -1; }
  e->clip = c;
  __atomic_store_n(&e->loaded, 1, __ATOMIC_RELEASE);
  return 0;
}

// FW: L1e background sfx preload (lazy first-play decodes cost 20-320 ms on the main thread during digging).
// Smallest files first so most clips are ready soonest; results are logged by audio_update (main thread) once.
static volatile int g_preDone, g_preLoaded, g_preFailed;
static volatile uint32_t g_preMs;
#ifdef __vita__
static const char* g_preMode = "thread";
// L1f: per-clip decode ms (written by the preloader, printed as ONE line by audio_update: each main-thread log line is
// a synchronous fflush, so 29 lines would be a hitch of their own).
static char g_preClipMs[1024];
static int g_preClipLen;
static void pre_note_clip(const char* stem, unsigned ms) {
  if (g_preClipLen < (int)sizeof(g_preClipMs) - 1) {
    int n = snprintf(g_preClipMs + g_preClipLen, sizeof(g_preClipMs) - g_preClipLen, " %s=%u", stem, ms);
    if (n > 0) g_preClipLen += n;
    if (g_preClipLen > (int)sizeof(g_preClipMs) - 1) g_preClipLen = (int)sizeof(g_preClipMs) - 1;
  }
}
// FW: SCE user priorities are 64..191; 0x10000000|n = 160 + (n - 0x100). L1e used decoder+0x10 = 0x10000120 = 192:
// sceKernelCreateThread returned 0x80028023 (ILLEGAL_PRIORITY). The preloader now runs ABOVE the main thread (160) on
// its own core while it loads (card L1f), and exits when done.
static const int kPrioPreload = 0x100000F8;  // 152
static_assert(160 + (kPrioPreload & 0x0FFFFFFF) - 0x100 >= 64 && 160 + (kPrioPreload & 0x0FFFFFFF) - 0x100 <= 191,
              "preload thread priority out of the SCE user range");
static SceUID g_preThread = -1;
static int preload_thread(SceSize, void*) {
  uint64_t t0 = sceKernelGetProcessTimeWide();
  int order[MAX_CLIPS], n = 0;
  long size[MAX_CLIPS];
  for (int i = 0; i < g_nEntries; i++) {
    if (g_entries[i].isMusic) continue;
    FILE* f = fopen(g_entries[i].path, "rb");
    long s = 0;
    if (f) { fseek(f, 0, SEEK_END); s = ftell(f); fclose(f); }
    int j = n++;
    while (j > 0 && size[j - 1] > s) { size[j] = size[j - 1]; order[j] = order[j - 1]; j--; }
    size[j] = s; order[j] = i;
  }
  for (int k = 0; k < n && !g_quit; k++) {
    const uint64_t c0 = sceKernelGetProcessTimeWide();
    if (ensure_loaded(&g_entries[order[k]]) == 0) g_preLoaded++; else g_preFailed++;
    pre_note_clip(g_entries[order[k]].stem, (unsigned)((sceKernelGetProcessTimeWide() - c0) / 1000));
  }
  g_preMs = (uint32_t)((sceKernelGetProcessTimeWide() - t0) / 1000);
  __atomic_store_n(&g_preDone, 1, __ATOMIC_RELEASE);
  return 0;
}
#endif

void audio_render(int16_t* out, int frames) {
  lock();
  mix_render_rate(&g_mix, &g_rs, out, frames, g_portRate);
  unlock();
}

// Decoder-thread work: start a requested track (open + prefill outside the lock, commit under it), then refill rings.
static volatile int g_musicHold;
void audio_set_music_hold(int hold) { g_musicHold = hold; }

static void service_music(void) {
  if (g_musicHold) { mix_music_pump(&g_mix); return; }
  lock();
  int ei = g_reqEntry, loop = g_reqLoop;
  // open marker before clearing the request: audio_current_music (no lock) reads them in the other order
  __atomic_store_n(&g_openEntry, ei, __ATOMIC_RELEASE);
  __atomic_store_n(&g_reqEntry, -1, __ATOMIC_RELEASE);
  unlock();
  if (ei >= 0) {
    Entry* e = &g_entries[ei];
    MixSource src;
    g_cnt.musicOpens++;
    int slot = -1;
    if (dec_open_stream(e->path, &src) != 0) {
      e->musicFailed = 1;
      LOG("audio: dec_open_stream failed %s err=%d", e->path, dec_last_error());
    } else {
      slot = mix_music_prepare(&g_mix, src, loop);  // closes src itself on failure
      if (slot < 0) LOG("audio: mix_music_start failed");
    }
    lock();
    // a stop or another track posted meanwhile wins: this one is dropped unheard
    const bool wanted = g_curEntry == ei && g_reqEntry < 0;
    uint32_t id = 0;
    if (slot >= 0 && wanted) id = mix_music_commit(&g_mix, slot);
    else if (slot >= 0) g_mix.music[slot].state = SLOT_DONE;  // the pump below releases it
    if (id) g_slotEntry[slot] = ei;
    if (!id && wanted) {  // failed: the track still playing stays current (as when the open failed on the caller)
      const int cm = g_mix.curMusic;
      g_curEntry = cm >= 0 && g_mix.music[cm].state == SLOT_ACTIVE ? g_slotEntry[cm] : -1;
    }
    __atomic_store_n(&g_openEntry, -1, __ATOMIC_RELEASE);  // after the commit: a reader seeing -1 sees the ACTIVE slot
    unlock();
  }
  mix_music_pump(&g_mix);
}

#ifdef __vita__
static int out_thread(SceSize, void*) {
  static MixOutBufs bufs;  // rotate: the port still plays the previously submitted grain while this one renders
  while (!g_quit) {
    const int G = g_grain;
    int16_t* buf = mix_out_next(&bufs);
    audio_render(buf, G);
    int pk = 0;
    for (int i = 0; i < G * 2; i++) { int v = buf[i] < 0 ? -buf[i] : buf[i]; if (v > pk) pk = v; }
    if ((uint32_t)pk > g_dPeak) g_dPeak = (uint32_t)pk;
    int rc = sceAudioOutOutput(g_port, buf);
    g_dLastRc = rc;
    g_dCalls++;
    if (rc < 0) sceKernelDelayThread(10000);  // do not spin if the port is broken
    else g_dFrames += G;  // blocks until the port can take the next grain: this paces the thread
  }
  return 0;
}
static int dec_thread(SceSize, void*) {
  while (!g_quit) {
    service_music();
    sceKernelDelayThread(12000);
  }
  return 0;
}
#endif

int audio_init(const char* dir) {
  if (g_ready) return 0;
  mix_init(&g_mix);
  g_nEntries = 0;
  g_curEntry = -1;
  g_quit = 0;
  DIR* d = opendir(dir);
  if (d) {
    struct dirent* de;
    while ((de = readdir(d)) && g_nEntries < MAX_CLIPS) {
      size_t n = strlen(de->d_name);
      const DecPlugin* plug = dec_plugin_for(de->d_name);  // registered extra formats (.xma), else .ogg
      size_t ext = plug ? strlen(plug->ext) : 4;
      if (n < ext + 1 || (!plug && strcmp(de->d_name + n - 4, ".ogg") != 0) || n - ext >= sizeof(g_entries[0].stem)) continue;
      Entry* e = &g_entries[g_nEntries];
      memset(e, 0, sizeof(*e));
      memcpy(e->stem, de->d_name, n - ext);
      snprintf(e->path, sizeof(e->path), "%s/%s", dir, de->d_name);
      e->isMusic = strstr(e->stem, "music") != 0;
      g_nEntries++;
    }
    closedir(d);
  }
  g_ready = 1;
  LOG("audio: %d clips in %s", g_nEntries, dir);
#ifdef __vita__
  // sceAudioOut on our own thread (no SDL in the project). MAIN/512/44100 failed on a real Vita with 0x80260008
  // (INVALID_SAMPLE_FREQ), so try (port type, grain, rate) in order and log each; the mixer resamples 44.1k -> rate.
  static const struct { int type, grain, rate; } combos[] = {
    {SCE_AUDIO_OUT_PORT_TYPE_MAIN, 512, 48000}, {SCE_AUDIO_OUT_PORT_TYPE_MAIN, 1024, 48000},
    {SCE_AUDIO_OUT_PORT_TYPE_MAIN, 512, 44100}, {SCE_AUDIO_OUT_PORT_TYPE_BGM, 512, 48000},
    {SCE_AUDIO_OUT_PORT_TYPE_BGM, 512, 44100},  {SCE_AUDIO_OUT_PORT_TYPE_BGM, 1024, 48000},
    {SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000}, {SCE_AUDIO_OUT_PORT_TYPE_MAIN, 2048, 48000},
  };
  g_port = -1;
  for (unsigned ci = 0; ci < sizeof(combos) / sizeof(combos[0]) && g_port < 0; ci++) {
    int p = sceAudioOutOpenPort((SceAudioOutPortType)combos[ci].type, combos[ci].grain, combos[ci].rate, SCE_AUDIO_OUT_MODE_STEREO);
    LOG("audio: try type=%d grain=%d rate=%d -> 0x%x%s", combos[ci].type, combos[ci].grain, combos[ci].rate, p, p >= 0 ? " OK" : "");
    if (p >= 0) { g_port = p; g_grain = combos[ci].grain; g_portRate = combos[ci].rate; }
  }
  mix_resampler_init(&g_rs);
  if (g_port >= 0) {
    LOG("audio: using port=%d grain=%d rate=%d resample=%d", g_port, g_grain, g_portRate, g_portRate != MIX_RATE);
    int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
    sceAudioOutSetVolume(g_port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
    g_outThread = sceKernelCreateThread("mdd_audio_out", out_thread, g_threadPrio[0], 0x10000, 0, 0, NULL);
    g_decThread = sceKernelCreateThread("mdd_audio_dec", dec_thread, g_threadPrio[1], 0x10000, 0, 0, NULL);
    int so = g_outThread >= 0 ? sceKernelStartThread(g_outThread, 0, NULL) : g_outThread;
    int sd = g_decThread >= 0 ? sceKernelStartThread(g_decThread, 0, NULL) : g_decThread;
    LOG("audio: port=%d outThread=0x%x start=0x%x decThread=0x%x start=0x%x prio=0x%x,0x%x", g_port, g_outThread, so,
        g_decThread, sd, g_threadPrio[0], g_threadPrio[1]);
  } else {
    LOG("audio: all sceAudioOutOpenPort combinations FAILED (silent)");
  }
#endif
  return g_nEntries > 0 ? 0 : 1;
}

void audio_shutdown(void) {
  if (!g_ready) return;
  g_quit = 1;
#ifdef __vita__
  if (g_outThread >= 0) { sceKernelWaitThreadEnd(g_outThread, NULL, NULL); sceKernelDeleteThread(g_outThread); }
  if (g_decThread >= 0) { sceKernelWaitThreadEnd(g_decThread, NULL, NULL); sceKernelDeleteThread(g_decThread); }
  if (g_preThread >= 0) { sceKernelWaitThreadEnd(g_preThread, NULL, NULL); sceKernelDeleteThread(g_preThread); }
  g_outThread = g_decThread = g_preThread = -1;
  g_preDone = g_preLoaded = g_preFailed = 0;
  g_preClipLen = 0;
  g_preMode = "thread";
  if (g_port >= 0) { sceAudioOutReleasePort(g_port); g_port = -1; }
#endif
  mix_free(&g_mix);
  for (int i = 0; i < g_nEntries; i++)
    if (g_entries[i].loaded) free(g_entries[i].clip.data);
  g_nEntries = 0;
  g_reqEntry = g_openEntry = -1;
  g_ready = 0;
}

// Main thread, once per frame. On Vita it only formats a diagnostics line once a second (decode, file opens and music
// starts all run on the decoder thread); host builds have no threads, so the decoder thread's work runs here.
void audio_update(void) {
  if (!g_ready) return;
#ifndef __vita__
  service_music();
#else
  static uint64_t last;
  static uint32_t lastFrames;
  static int preLogged;
  if (!preLogged && __atomic_load_n(&g_preDone, __ATOMIC_ACQUIRE)) {
    preLogged = 1;
    LOG("audio: background sfx preload done mode=%s loaded=%d failed=%d ms=%u", g_preMode, g_preLoaded, g_preFailed,
        (unsigned)g_preMs);
    g_preClipMs[g_preClipLen] = 0;
    LOG("audio: sfx preload clip_ms%s", g_preClipMs);
  }
  uint64_t now = sceKernelGetProcessTimeWide();
  if (g_log && now - last >= 1000000) {
    last = now;
    uint32_t fr = g_dFrames;
    int cm = g_mix.curMusic;
    const char* cur = audio_current_music();
    LOG("audio: out_frames/s=%u calls=%u lastrc=%d underruns=%u music=%s slot=%d state=%d rd=%u wr=%u mvol=%.2f peak=%u "
        "opens=%u lazy_sfx=%u pump_max=%u user_music=%.2f user_sfx=%.2f",
        fr - lastFrames, g_dCalls, g_dLastRc, g_mix.underruns, cur ? cur : "none", cm,
        cm >= 0 ? g_mix.music[cm].state : -1, cm >= 0 ? (unsigned)g_mix.music[cm].rd : 0u,
        cm >= 0 ? (unsigned)g_mix.music[cm].wr : 0u, (double)g_mix.musicVol, g_dPeak, g_cnt.musicOpens,
        g_cnt.lazyClipLoads, g_mix.maxPumpFrames, (double)g_mix.musicUser, (double)g_mix.sfxUser);
    g_mix.maxPumpFrames = 0;
    lastFrames = fr;
    g_dPeak = 0;
  }
#endif
}

int audio_preload(const char* name) {
  int i = find_entry(name);
  return i < 0 ? -1 : ensure_loaded(&g_entries[i]);
}

void audio_preload_all(void) {
  for (int i = 0; i < g_nEntries; i++)
    if (!g_entries[i].isMusic) ensure_loaded(&g_entries[i]);
}

void audio_preload_all_async(void) {
  if (!g_ready) return;
#ifdef __vita__
  if (g_preThread >= 0) return;
  // Above the main thread while loading, pinned to user core 2 (the main thread runs on core 0); exits when done.
  g_preThread = sceKernelCreateThread("mdd_sfx_preload", preload_thread, kPrioPreload, 0x10000,
                                      0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
  int rc = g_preThread >= 0 ? sceKernelStartThread(g_preThread, 0, NULL) : g_preThread;
  LOG("audio: background sfx preload thread=0x%x start=0x%x prio=0x%x", g_preThread, rc, kPrioPreload);
  if (rc < 0) {   // no thread: decode them now (the old lazy path's work, moved before the first frame)
    if (g_preThread >= 0) { sceKernelDeleteThread(g_preThread); g_preThread = -1; }
    uint64_t t0 = sceKernelGetProcessTimeWide();
    audio_preload_all();
    // L1f: the L1e fallback never set g_preDone, so its "done" line never appeared (the clips WERE loaded: lazy_sfx=0)
    for (int i = 0; i < g_nEntries; i++)
      if (!g_entries[i].isMusic) { if (g_entries[i].loaded) g_preLoaded++; else g_preFailed++; }
    g_preMs = (uint32_t)((sceKernelGetProcessTimeWide() - t0) / 1000);
    g_preMode = "sync";
    __atomic_store_n(&g_preDone, 1, __ATOMIC_RELEASE);
  }
#else
  audio_preload_all();   // host builds have no threads
#endif
}

int audio_play_music(const char* name, int loop) {
  if (!g_ready) return -1;
  int i = find_entry(name);
  if (i < 0) { LOG("audio: music '%s' not found", name); return -1; }
  if (g_entries[i].musicFailed) return -1;
  if (i == g_curEntry && audio_current_music()) return 0;  // already playing or already starting
  lock();
  g_reqLoop = loop;
  g_curEntry = i;
  __atomic_store_n(&g_reqEntry, i, __ATOMIC_RELEASE);  // the decoder thread opens + prefills + crossfades it
  unlock();
  g_cnt.musicRequests++;
  return 0;
}

void audio_stop_music(int fade_ms) {
  if (!g_ready) return;
  lock();
  g_reqEntry = -1;  // a track not started yet is dropped
  mix_music_stop(&g_mix, fade_ms > 0 ? (int)((int64_t)fade_ms * MIX_RATE / 1000) : 0);
  g_curEntry = -1;
  unlock();
}

void audio_set_crossfade_ms(int ms) {
  if (ms < 0) ms = 0;
  g_mix.crossfadeFrames = (int)((int64_t)ms * MIX_RATE / 1000);
}

const char* audio_current_music(void) {
  // NULL once a non-looping track has ended (slot no longer ACTIVE), so callers can start the next one. A track still
  // being started by the decoder thread counts as current.
  const int ce = g_curEntry;
  if (ce < 0) return 0;
  if (__atomic_load_n(&g_reqEntry, __ATOMIC_ACQUIRE) == ce || __atomic_load_n(&g_openEntry, __ATOMIC_ACQUIRE) == ce)
    return g_entries[ce].stem;
  const int cm = g_mix.curMusic;
  if (cm < 0) return 0;
  if (__atomic_load_n(&g_mix.music[cm].state, __ATOMIC_ACQUIRE) != SLOT_ACTIVE) return 0;
  return g_entries[ce].stem;
}

int audio_music_playing(void) { return audio_current_music() != 0; }

void audio_set_music_pitch(float pitch) {
  if (pitch < 0.25f) pitch = 0.25f;
  if (pitch > 4.0f) pitch = 4.0f;
  g_mix.musicPitch = pitch;
}

static uint32_t play_sfx(const char* name, float vol, float pitch, float pan, int loop) {
  if (!g_ready) return 0;
  int i = find_entry(name);
  if (i < 0) return 0;
  if (!__atomic_load_n(&g_entries[i].loaded, __ATOMIC_ACQUIRE) && !__atomic_load_n(&g_entries[i].failed, __ATOMIC_ACQUIRE)) {
    // not preloaded yet: decoded here on the caller, or waited for the background preloader (logged with the cost)
    g_cnt.lazyClipLoads++;
    const int bg = __atomic_load_n(&g_entries[i].claim, __ATOMIC_ACQUIRE);
#ifdef __vita__
    uint64_t t0 = sceKernelGetProcessTimeWide();
#endif
    int rc = ensure_loaded(&g_entries[i]);
#ifdef __vita__
    LOG("audio: sfx '%s' %s at first play %.1f ms", g_entries[i].stem, bg ? "waited for background preload" : "decoded (not preloaded)",
        (sceKernelGetProcessTimeWide() - t0) / 1000.0);
#else
    LOG("audio: sfx '%s' %s at first play", g_entries[i].stem, bg ? "waited for background preload" : "decoded (not preloaded)");
#endif
    if (rc != 0) return 0;
  }
  if (ensure_loaded(&g_entries[i]) != 0) return 0;
  lock();
  uint32_t id = mix_voice_start(&g_mix, &g_entries[i].clip, vol, pitch, loop);
  if (pan != 0.0f) mix_voice_set_pan(&g_mix, id, pan);
  unlock();
  return id;
}

uint32_t audio_play_sfx_ex(const char* name, float vol, float pitch, int loop) { return play_sfx(name, vol, pitch, 0.0f, loop); }
uint32_t audio_play_sfx_pan(const char* name, float vol, float pitch, float pan, int loop) {
  return play_sfx(name, vol, pitch, pan, loop);
}

uint32_t audio_play_sfx(const char* name, float vol) { return audio_play_sfx_ex(name, vol, 1.0f, 0); }

void audio_set_sfx(uint32_t v, float vol, float pitch) {
  lock();
  mix_voice_set(&g_mix, v, vol, pitch);
  unlock();
}
void audio_set_sfx_pan(uint32_t v, float vol, float pitch, float pan) {
  lock();
  mix_voice_set(&g_mix, v, vol, pitch);
  mix_voice_set_pan(&g_mix, v, pan);
  unlock();
}
void audio_set_sfx_pan_enabled(int on) {
  lock();
  g_mix.sfxPan = on ? 1 : 0;
  unlock();
}
void audio_stop_sfx(uint32_t v) {
  lock();
  mix_voice_stop(&g_mix, v);
  unlock();
}
int audio_sfx_active(uint32_t v) {
  lock();
  int a = mix_voice_active(&g_mix, v);
  unlock();
  return a;
}

void audio_set_music_volume(int t) {
  g_musicTenths = t < 0 ? 0 : t > 10 ? 10 : t;
  g_mix.musicVol = mix_slider_to_gain(g_musicTenths);
}
void audio_set_sfx_volume(int t) {
  g_sfxTenths = t < 0 ? 0 : t > 10 ? 10 : t;
  g_mix.sfxVol = mix_slider_to_gain(g_sfxTenths);
}
void audio_set_music_gain(float g) {
  g = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
  g_musicTenths = (int)(g * 10.0f + 0.5f);
  g_mix.musicVol = g;
}
// FW: running-track fade (Unity AudioSource.volume style) without stopping or restarting the stream
void audio_set_music_fade(float gain) {
  g_mix.musicFade = gain < 0.0f ? 0.0f : gain > 1.0f ? 1.0f : gain;
}
void audio_set_user_gains(float music, float sfx) {
  g_mix.musicUser = music < 0.0f ? 0.0f : music > 4.0f ? 4.0f : music;
  g_mix.sfxUser = sfx < 0.0f ? 0.0f : sfx > 4.0f ? 4.0f : sfx;
}
int audio_get_music_volume(void) { return g_musicTenths; }
int audio_get_sfx_volume(void) { return g_sfxTenths; }
uint32_t audio_underruns(void) { return g_mix.underruns; }

void audio_get_counters(AudioCounters* out) {
  *out = g_cnt;
  out->lastPumpFrames = g_mix.lastPumpFrames;
  out->maxPumpFrames = g_mix.maxPumpFrames;
}
void audio_reset_counters(void) {
  memset(&g_cnt, 0, sizeof g_cnt);
  g_mix.maxPumpFrames = 0;
}
void audio_set_thread_priorities(int out_prio, int dec_prio) {
  g_threadPrio[0] = out_prio;
  g_threadPrio[1] = dec_prio;
}
