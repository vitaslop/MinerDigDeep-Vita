// Audio module: music streaming (ogg, ring buffer, loop, crossfade), SFX voices, volumes. No dependency on game/ or render/.
// Backend: sceAudioOut on Vita (blocking 512-frame grains on its own thread, no SDL needed), none on host (tests render directly).
// Names are file stems of the ogg files in the pack's audio dir (pack_out/audio), e.g. "above_ground_music_0", "jump_3".
// A name that is not an exact stem matches the first stem starting with it, so "music_under_3" finds "music_under_3_fadeout".
#pragma once
#include <stdint.h>

// audio_dir: folder with the *.ogg files. Returns 0 on success (also when the device is unavailable: then it is silent
// but every call stays safe), nonzero if no ogg was found.
int audio_init(const char* audio_dir);
void audio_shutdown(void);

// Optional printf-style log sink; audio_update (main thread) logs a diagnostics line once per second.
void audio_set_log(void (*fn)(const char* fmt, ...));

// Per-frame call from the main thread (host builds also pump the music decoder here; on Vita a decoder thread does).
void audio_update(void);

// Decode a clip now (otherwise it is decoded on first play). audio_preload_all decodes every non-music clip.
int audio_preload(const char* name);
void audio_preload_all(void);
// L1e: the same on a low-priority background thread (Vita; host: synchronous). A play that needs a clip still being
// decoded waits for it, so every sound still starts on the frame it is played. Result logged once by audio_update.
void audio_preload_all_async(void);

// Music: crossfades from the current track. loop=1 repeats forever. Playing the track that is already current is a no-op.
// Returns 0 when the start was posted (the decoder thread starts it within ~12 ms; if the file then fails to open,
// audio_current_music turns NULL and later requests for it return -1). crossfade_ms applies to this and later changes
// (default 2000).
int audio_play_music(const char* name, int loop);
void audio_stop_music(int fade_ms);
void audio_set_crossfade_ms(int ms);
const char* audio_current_music(void);  // NULL if none or the (non-looping) track has finished
int audio_music_playing(void);          // 1 while a track is still playing
// Playback ratio for music (1 = normal; the original above-ground track plays at 1.189). Linear resampling, changes tempo too.
// Hook: music_map calls audio_set_music_pitch(1.189f) above ground, 1.0f below.
void audio_set_music_pitch(float pitch);

// SFX: vol 0..1 and pitch (1 = normal) per voice. Returns a voice id (>0) or 0 on failure. 24 voices, oldest/shortest stolen.
uint32_t audio_play_sfx(const char* name, float vol);
uint32_t audio_play_sfx_ex(const char* name, float vol, float pitch, int loop);
void audio_set_sfx(uint32_t voice, float vol, float pitch);  // e.g. drill wind-up
void audio_stop_sfx(uint32_t voice);
int audio_sfx_active(uint32_t voice);
// FW: IMP 26 XNA pan (-1 left .. 1 right). Start/update with pan under one lock (no centred first grain). The pan is only
// heard while audio_set_sfx_pan_enabled(1) (device switch switch_360_sfxpan); default off = the old centred mix exactly.
uint32_t audio_play_sfx_pan(const char* name, float vol, float pitch, float pan, int loop);
void audio_set_sfx_pan(uint32_t voice, float vol, float pitch, float pan);
void audio_set_sfx_pan_enabled(int on);

// Volume settings in the game's save units: tenths 0..10 (misc key "h" music, "f" sound). Linear amplitude, floor 0.001.
void audio_set_music_volume(int tenths);
void audio_set_sfx_volume(int tenths);
int audio_get_music_volume(void);
int audio_get_sfx_volume(void);
// K25: exact linear music gain (the 360 sets SoundEffectInstance.Volume, e.g. 0.5, and fades it: no tenths rounding).
void audio_set_music_gain(float gain);
// K25: the player's music / sound-effect volume settings, multiplied on top of the game's own levels (1, 1 = the
// original mix). Applies at once, also to playing voices. Clamped to 0..4.
void audio_set_user_gains(float music, float sfx);
// FW: extra music gain 0..1 (1 = none) for fading the running track out and back without restarting it.
void audio_set_music_fade(float gain);

uint32_t audio_underruns(void);  // music ring underruns since init (diagnostics)

// K21 work counters (diagnostics + the host bound test). audio_play_music only posts a request: the decoder thread (host:
// audio_update) opens the file, prefills and crossfades, so no caller-side call reads a file except a lazy sfx load.
struct AudioCounters {
  uint32_t musicRequests;   // audio_play_music calls that posted a start
  uint32_t musicOpens;      // streams opened (decoder thread)
  uint32_t clipLoads;       // sfx decoded (preload or lazy)
  uint32_t lazyClipLoads;   // sfx decoded at first play on the caller because they were not preloaded
  uint32_t lastPumpFrames;  // frames decoded by the last music pump
  uint32_t maxPumpFrames;   // largest pump since the last reset
};
void audio_get_counters(AudioCounters* out);
void audio_reset_counters(void);
// sceKernelCreateThread priorities of the output and decoder threads; call before audio_init (default 0x10000100,
// 0x10000110). Host: no effect.
void audio_set_thread_priorities(int out_prio, int dec_prio);
// hold=1: music requests wait (still reported by audio_current_music) until hold=0. For decoders whose first open must
// happen on the main thread (the xma plugin's FFmpeg tables).
void audio_set_music_hold(int hold);

// Backend/test hook: render the mix (stereo s16). The Vita output thread calls this; host tests may call it directly.
void audio_render(int16_t* out, int frames);
