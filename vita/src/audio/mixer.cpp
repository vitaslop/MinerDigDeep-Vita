#include "mixer.h"
#include <stdlib.h>
#include <string.h>

float mix_slider_to_gain(int t) {
  if (t < 0) t = 0;
  if (t > 10) t = 10;
  float g = t / 10.0f;
  return g < 0.001f ? 0.001f : g;
}

void mix_init(Mixer* m) {
  memset(m, 0, sizeof(*m));
  m->sfxVol = m->musicVol = 1.0f;
  m->sfxUser = m->musicUser = 1.0f;
  m->musicFade = 1.0f;
  m->musicPitch = 1.0f;
  m->nextId = 1;
  m->curMusic = -1;
  m->crossfadeFrames = MIX_RATE * 2;
}

static void slot_release(MixMusic* s) {
  if (s->src.close) s->src.close(s->src.user);
  memset(&s->src, 0, sizeof(s->src));
  free(s->ring);
  s->ring = 0;
}

void mix_free(Mixer* m) {
  for (int i = 0; i < MIX_MUSIC_SLOTS; i++) {
    if (m->music[i].state != SLOT_FREE) slot_release(&m->music[i]);
    m->music[i].state = SLOT_FREE;
  }
  m->curMusic = -1;
}

static uint32_t new_id(Mixer* m) {
  uint32_t id = m->nextId++;
  if (m->nextId == 0) m->nextId = 1;
  return id;
}

uint32_t mix_voice_start(Mixer* m, const MixClip* clip, float vol, float pitch, int loop) {
  if (!clip || !clip->data || clip->frames <= 0) return 0;
  int slot = -1;
  for (int i = 0; i < MIX_MAX_VOICES; i++)
    if (!m->voices[i].clip) { slot = i; break; }
  if (slot < 0) {
    // Steal the non-looping voice with the least audio left; loops only go if every voice loops.
    double best = 1e30;
    for (int i = 0; i < MIX_MAX_VOICES; i++) {
      const MixVoice& v = m->voices[i];
      double left = v.loop ? 1e29 : (v.clip->frames - v.pos);
      if (left < best) { best = left; slot = i; }
    }
  }
  MixVoice& v = m->voices[slot];
  v.clip = clip;
  v.pos = 0;
  v.vol = vol < 0 ? 0 : vol;
  v.pitch = pitch <= 0.01f ? 0.01f : pitch;
  v.loop = loop;
  v.pan = 0.0f;
  v.id = new_id(m);
  return v.id;
}

static MixVoice* find_voice(Mixer* m, uint32_t id) {
  if (!id) return 0;
  for (int i = 0; i < MIX_MAX_VOICES; i++)
    if (m->voices[i].clip && m->voices[i].id == id) return &m->voices[i];
  return 0;
}

void mix_voice_stop(Mixer* m, uint32_t id) {
  MixVoice* v = find_voice(m, id);
  if (v) v->clip = 0;
}

void mix_voice_set(Mixer* m, uint32_t id, float vol, float pitch) {
  MixVoice* v = find_voice(m, id);
  if (!v) return;
  v->vol = vol < 0 ? 0 : vol;
  v->pitch = pitch <= 0.01f ? 0.01f : pitch;
}

int mix_voice_active(const Mixer* m, uint32_t id) { return find_voice((Mixer*)m, id) != 0; }

// FW: IMP 26 voice pan (balance law, see mixer.h)
void mix_pan_gains(float pan, float* gl, float* gr) {
  if (pan != pan) pan = 0.0f;  // NaN plays centred
  pan = pan < -1.0f ? -1.0f : pan > 1.0f ? 1.0f : pan;
  *gl = pan > 0.0f ? 1.0f - pan : 1.0f;
  *gr = pan < 0.0f ? 1.0f + pan : 1.0f;
}

void mix_voice_set_pan(Mixer* m, uint32_t id, float pan) {
  MixVoice* v = find_voice(m, id);
  if (!v) return;
  if (pan != pan) pan = 0.0f;
  v->pan = pan < -1.0f ? -1.0f : pan > 1.0f ? 1.0f : pan;
}

// Writer side only: fill the ring while there is room for another chunk.
static int ring_fill(MixMusic* s, int maxFrames) {
  enum { CH = 2048 };
  int16_t tmp[CH * 2];
  int done = 0;
  while (!s->eof && done < maxFrames) {
    uint32_t used = s->wr - s->rd;
    if (MIX_RING_FRAMES - used < (uint32_t)CH) break;
    int n = s->src.read(s->src.user, tmp, CH);
    if (n <= 0) {
      if (s->loop && s->src.rewind && s->src.rewind(s->src.user) == 0) {
        n = s->src.read(s->src.user, tmp, CH);
        if (n <= 0) { s->eof = 1; break; }
      } else {
        s->eof = 1;
        break;
      }
    }
    for (int i = 0; i < n; i++) {
      uint32_t w = (s->wr + i) & (MIX_RING_FRAMES - 1);
      s->ring[w * 2] = tmp[i * 2];
      s->ring[w * 2 + 1] = tmp[i * 2 + 1];
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s->wr += n;
    done += n;
  }
  return done;
}

void mix_music_pump(Mixer* m) {
  uint32_t frames = 0;
  for (int i = 0; i < MIX_MUSIC_SLOTS; i++) {
    MixMusic* s = &m->music[i];
    int st = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
    if (st == SLOT_ACTIVE) {
      frames += (uint32_t)ring_fill(s, 16384);
    } else if (st == SLOT_DONE) {
      slot_release(s);
      __atomic_store_n(&s->state, SLOT_FREE, __ATOMIC_RELEASE);
    }
  }
  m->lastPumpFrames = frames;
  if (frames > m->maxPumpFrames) m->maxPumpFrames = frames;
}

void mix_music_stop(Mixer* m, int fadeFrames) {
  if (m->curMusic < 0) return;
  MixMusic* s = &m->music[m->curMusic];
  if (fadeFrames <= 0) fadeFrames = m->crossfadeFrames;
  if (fadeFrames <= 0) fadeFrames = 1;
  s->target = 0;
  s->step = s->gain / fadeFrames;
  if (s->step <= 0) s->step = 1.0f;
  m->curMusic = -1;
}

int mix_music_prepare(Mixer* m, MixSource src, int loop) {
  int slot = -1;
  for (int i = 0; i < MIX_MUSIC_SLOTS; i++)
    if (m->music[i].state == SLOT_FREE) { slot = i; break; }
  if (slot < 0) {
    if (src.close) src.close(src.user);
    return -1;
  }
  MixMusic* s = &m->music[slot];
  memset(s, 0, sizeof(*s));
  s->ring = (int16_t*)malloc((size_t)MIX_RING_FRAMES * 2 * sizeof(int16_t));
  if (!s->ring) {
    if (src.close) src.close(src.user);
    return -1;
  }
  __atomic_store_n(&s->state, SLOT_PREP, __ATOMIC_RELEASE);
  s->src = src;
  s->loop = loop;
  ring_fill(s, 8192);  // prefill so playback never starts on an empty ring
  return slot;
}

uint32_t mix_music_commit(Mixer* m, int slot) {
  if (slot < 0 || slot >= MIX_MUSIC_SLOTS || m->music[slot].state != SLOT_PREP) return 0;
  bool hadCur = m->curMusic >= 0;
  mix_music_stop(m, m->crossfadeFrames);
  MixMusic* s = &m->music[slot];
  s->gain = hadCur ? 0.0f : 1.0f;  // first track starts at full level, later ones fade in
  s->target = 1.0f;
  s->step = (hadCur && m->crossfadeFrames > 0) ? 1.0f / m->crossfadeFrames : 1.0f;
  s->id = new_id(m);
  __atomic_store_n(&s->state, SLOT_ACTIVE, __ATOMIC_RELEASE);
  m->curMusic = slot;
  return s->id;
}

uint32_t mix_music_start(Mixer* m, MixSource src, int loop) {
  int slot = mix_music_prepare(m, src, loop);
  return slot < 0 ? 0 : mix_music_commit(m, slot);
}

static inline int16_t clip16(float v) {
  if (v > 32767.0f) return 32767;
  if (v < -32768.0f) return -32768;
  return (int16_t)v;
}

static inline float ramp(float g, float target, float step) {
  if (g < target) { g += step; if (g > target) g = target; }
  else if (g > target) { g -= step; if (g < target) g = target; }
  return g;
}

void mix_render(Mixer* m, int16_t* out, int frames) {
  enum { MAXF = 1024 };
  float acc[MAXF * 2];
  while (frames > 0) {
    int n = frames < MAXF ? frames : MAXF;
    memset(acc, 0, sizeof(float) * n * 2);
    const float sv = m->sfxVol * m->sfxUser, mv = m->musicVol * m->musicUser * m->musicFade;

    for (int vi = 0; vi < MIX_MAX_VOICES; vi++) {  // SFX voices, linear interpolation for pitch
      MixVoice* v = &m->voices[vi];
      if (!v->clip) continue;
      const int16_t* d = v->clip->data;
      const int cf = v->clip->frames;
      double pos = v->pos;
      const float vol = v->vol * sv, pitch = v->pitch;
      float gl = 1.0f, gr = 1.0f;  // IMP 26: switch off -> vol * 1.0f == vol exactly (bit-identical output)
      if (m->sfxPan) mix_pan_gains(v->pan, &gl, &gr);
      const float volL = vol * gl, volR = vol * gr;
      for (int i = 0; i < n; i++) {
        int ip = (int)pos;
        if (ip >= cf) {
          if (v->loop) { pos -= cf; ip = (int)pos; if (ip >= cf) ip = 0; }
          else { v->clip = 0; break; }
        }
        float f = (float)(pos - ip);
        int in = ip + 1;
        if (in >= cf) in = v->loop ? 0 : ip;
        float l = d[ip * 2] + (d[in * 2] - d[ip * 2]) * f;
        float r = d[ip * 2 + 1] + (d[in * 2 + 1] - d[ip * 2 + 1]) * f;
        acc[i * 2] += l * volL;
        acc[i * 2 + 1] += r * volR;
        pos += pitch;
      }
      if (v->clip) v->pos = pos;
    }

    for (int si = 0; si < MIX_MUSIC_SLOTS; si++) {
      MixMusic* s = &m->music[si];
      if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != SLOT_ACTIVE) continue;
      uint32_t avail = s->wr - s->rd;
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      const float mp = m->musicPitch;
      float g = s->gain;
      int take = 0;
      if (mp == 1.0f && s->fpos == 0.0) {  // exact original path
        take = avail < (uint32_t)n ? (int)avail : n;
        if (take < n && !s->eof) m->underruns++;
        for (int i = 0; i < take; i++) {
          uint32_t r = (s->rd + i) & (MIX_RING_FRAMES - 1);
          float gg = g * mv;
          acc[i * 2] += s->ring[r * 2] * gg;
          acc[i * 2 + 1] += s->ring[r * 2 + 1] * gg;
          g = ramp(g, s->target, s->step);
        }
        for (int i = take; i < n; i++) g = ramp(g, s->target, s->step);  // a fade-out still finishes on underrun
        s->gain = g;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        s->rd += take;
      } else {  // pitched: linear interpolation over the ring (music pitch hook)
        double p = s->fpos;
        int i = 0;
        for (; i < n; i++) {
          int ip = (int)p;
          if ((uint32_t)ip >= avail) break;
          bool haveNext = (uint32_t)(ip + 1) < avail;
          if (!haveNext && !s->eof) break;
          uint32_t r0 = (s->rd + ip) & (MIX_RING_FRAMES - 1), r1 = haveNext ? ((s->rd + ip + 1) & (MIX_RING_FRAMES - 1)) : r0;
          float f = (float)(p - ip), gg = g * mv;
          acc[i * 2] += (s->ring[r0 * 2] + (s->ring[r1 * 2] - s->ring[r0 * 2]) * f) * gg;
          acc[i * 2 + 1] += (s->ring[r0 * 2 + 1] + (s->ring[r1 * 2 + 1] - s->ring[r0 * 2 + 1]) * f) * gg;
          g = ramp(g, s->target, s->step);
          p += mp;
        }
        if (i < n && !s->eof) m->underruns++;
        take = i;
        for (; i < n; i++) g = ramp(g, s->target, s->step);
        uint32_t adv = (uint32_t)p;
        if (adv > avail) adv = avail;
        s->fpos = (adv == avail && s->eof) ? 0.0 : p - (double)(uint32_t)p;
        s->gain = g;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        s->rd += adv;
        bool ended2 = s->eof && s->rd == s->wr;
        if ((s->target == 0 && g == 0) || ended2) __atomic_store_n(&s->state, SLOT_DONE, __ATOMIC_RELEASE);
        continue;
      }
      bool ended = s->eof && s->rd == s->wr;
      if ((s->target == 0 && g == 0) || ended) __atomic_store_n(&s->state, SLOT_DONE, __ATOMIC_RELEASE);
    }

    for (int i = 0; i < n * 2; i++) out[i] = clip16(acc[i]);
    out += n * 2;
    frames -= n;
  }
}

void mix_resampler_init(MixResampler* r) { memset(r, 0, sizeof(*r)); }

static void rs_fetch(Mixer* m, MixResampler* r, float* dst) {
  if (r->bufPos >= r->bufLen) { mix_render(m, r->buf, 256); r->bufPos = 0; r->bufLen = 256; }
  dst[0] = r->buf[r->bufPos * 2];
  dst[1] = r->buf[r->bufPos * 2 + 1];
  r->bufPos++;
}

void mix_render_rate(Mixer* m, MixResampler* r, int16_t* out, int frames, int outRate) {
  if (outRate == MIX_RATE || outRate <= 0) { mix_render(m, out, frames); return; }
  const double step = (double)MIX_RATE / (double)outRate;
  if (!r->primed) { rs_fetch(m, r, r->prev); rs_fetch(m, r, r->next); r->pos = 0; r->primed = 1; }
  for (int i = 0; i < frames; i++) {
    while (r->pos >= 1.0) {
      r->pos -= 1.0;
      r->prev[0] = r->next[0]; r->prev[1] = r->next[1];
      rs_fetch(m, r, r->next);
    }
    const float f = (float)r->pos;
    out[i * 2] = clip16(r->prev[0] + (r->next[0] - r->prev[0]) * f);
    out[i * 2 + 1] = clip16(r->prev[1] + (r->next[1] - r->prev[1]) * f);
    r->pos += step;
  }
}
