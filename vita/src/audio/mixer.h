// Pure mixer core (no platform, no libs): SFX voices + streamed music slots with crossfade. Output is 44.1 kHz stereo s16.
#pragma once
#include <stdint.h>

#define MIX_RATE 44100
#define MIX_MAX_VOICES 24
#define MIX_MUSIC_SLOTS 3
#define MIX_RING_FRAMES 65536  // ~1.5 s per music slot; power of two

struct MixClip {  // fully decoded stereo s16 interleaved
  int16_t* data;
  int frames;
};

// Music source callbacks. read() returns frames written (0 = end of stream). rewind() restarts for looping. close() frees.
struct MixSource {
  void* user;
  int (*read)(void* user, int16_t* dst, int frames);
  int (*rewind)(void* user);  // returns 0 on success
  void (*close)(void* user);
};

struct MixVoice {
  const MixClip* clip;
  double pos;
  float vol, pitch;
  uint32_t id;
  int loop;
  float pan;  // IMP 26: XNA Pan -1..1, only heard while Mixer::sfxPan is on (start = 0)
};

enum { SLOT_FREE = 0, SLOT_ACTIVE = 1, SLOT_DONE = 2, SLOT_PREP = 3 };  // PREP: reserved + prefilling, never rendered

struct MixMusic {
  volatile int state;  // FREE->ACTIVE by control thread, ACTIVE->DONE by render, DONE->FREE by pump
  MixSource src;
  int loop;
  int eof;                   // pump saw the end of a non-looping source
  float gain, target, step;  // per-frame ramp (step is a magnitude)
  volatile uint32_t rd, wr;  // ring indices in frames (free-running)
  int16_t* ring;             // MIX_RING_FRAMES * 2
  uint32_t id;
  double fpos;               // fractional read offset from rd (music pitch)
};

struct Mixer {
  MixVoice voices[MIX_MAX_VOICES];
  MixMusic music[MIX_MUSIC_SLOTS];
  float sfxVol, musicVol;  // linear 0..1
  float sfxUser, musicUser;  // K25: the player's volume settings on top of the game's levels (1 = original mix)
  float musicFade;         // FW: game-driven music fade 0..1 on top of volume (1 = none)
  float musicPitch;        // 1 = normal; playback ratio of every music slot (also changes tempo, like Unity pitch)
  uint32_t nextId;
  int curMusic;  // slot of the current track or -1
  int crossfadeFrames;
  uint32_t underruns;
  uint32_t lastPumpFrames, maxPumpFrames;  // frames decoded by the last / the largest mix_music_pump call (K21 bound)
  int sfxPan;  // IMP 26 switch: 0 (default) = voices play centred, bit-identical to before; 1 = per-voice pan
};

void mix_init(Mixer* m);
void mix_free(Mixer* m);  // closes sources, frees rings

// Slider tenths (0..10) to linear amplitude. The game's mixer maps to dB = 20*log10(max(0.001, v)), i.e. amplitude max(0.001, v).
float mix_slider_to_gain(int tenths);

// Voices (caller holds the lock). Return id (never 0), or 0 if nothing started.
uint32_t mix_voice_start(Mixer* m, const MixClip* clip, float vol, float pitch, int loop);
void mix_voice_stop(Mixer* m, uint32_t id);
void mix_voice_set(Mixer* m, uint32_t id, float vol, float pitch);
int mix_voice_active(const Mixer* m, uint32_t id);
// FW: IMP 26 per-voice pan (XNA SoundEffectInstance.Pan), clamped to -1..1; stored always, applied only while m->sfxPan.
void mix_voice_set_pan(Mixer* m, uint32_t id, float pan);
// Balance law (FNA's XNA 4 output matrix for stereo sources): pan<0 scales R by 1+pan, pan>0 scales L by 1-pan.
// Centre = (1, 1) exactly, so pan 0 equals the unpanned mix and a hard pan never boosts (no clipping risk).
void mix_pan_gains(float pan, float* gl, float* gr);

// Music: takes ownership of src (closed on failure too). Fades the current track out and the new one in over crossfadeFrames.
// The ring is prefilled before the slot becomes ACTIVE. Returns an id or 0.
uint32_t mix_music_start(Mixer* m, MixSource src, int loop);
// mix_music_start in two halves (K21): prepare reserves a slot and prefills its ring (decoder thread, no lock: the render
// never reads a PREP slot); commit fades the current track out and makes the slot ACTIVE (under the lock). Same output.
int mix_music_prepare(Mixer* m, MixSource src, int loop);  // slot index, or -1 (src closed)
uint32_t mix_music_commit(Mixer* m, int slot);             // id, or 0 for a slot that is not PREP
void mix_music_stop(Mixer* m, int fadeFrames);  // fade the current track out (<=0: use crossfadeFrames)

// Decoder-thread side: refill rings of ACTIVE slots, close DONE slots. One thread only; safe against mix_render.
void mix_music_pump(Mixer* m);

// Render-thread side: overwrite out[frames*2] with the mix.
void mix_render(Mixer* m, int16_t* out, int frames);

// Output-rate adapter: the mix is always 44.1 kHz; a device port that needs another rate (48000) is fed through this
// linear resampler. State persists across calls. outRate == MIX_RATE is a straight pass-through to mix_render.
struct MixResampler {
  double pos;  // fractional position between prev and next source frame, [0,1)
  int primed;
  float prev[2], next[2];
  int16_t buf[256 * 2];
  int bufPos, bufLen;
};
void mix_resampler_init(MixResampler* r);
void mix_render_rate(Mixer* m, MixResampler* r, int16_t* out, int frames, int outRate);

// sceAudioOutOutput keeps reading the buffer it was given while the next grain is rendered (it only blocks on the one
// before), so the output thread must rotate buffers; rendering into the submitted one was the E4 distortion.
#define MIX_OUT_BUFS 3
#define MIX_OUT_MAX_GRAIN 2048
struct MixOutBufs {
  int16_t data[MIX_OUT_BUFS][MIX_OUT_MAX_GRAIN * 2] __attribute__((aligned(64)));
  int next;
};
static inline int16_t* mix_out_next(MixOutBufs* b) {
  int16_t* p = b->data[b->next];
  b->next = (b->next + 1) % MIX_OUT_BUFS;
  return p;
}
