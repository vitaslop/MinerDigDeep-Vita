#include "decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

// ov_fopen's own stdio callbacks (vorbisfile.h's static copies are excluded: unused-variable warnings)
static size_t cb_read(void* p, size_t s, size_t n, void* f) { return fread(p, s, n, (FILE*)f); }
static int cb_seek(void* f, ogg_int64_t off, int whence) { return f ? fseek((FILE*)f, (long)off, whence) : -1; }
static int cb_close(void* f) { return fclose((FILE*)f); }
static long cb_tell(void* f) { return ftell((FILE*)f); }
static const ov_callbacks kStdioCallbacks = {cb_read, cb_seek, cb_close, cb_tell};

static const DecPlugin* g_plugins[4];
static int g_nPlugins = 0;
void dec_register(const DecPlugin* p) {
  for (int i = 0; i < g_nPlugins; i++) if (g_plugins[i] == p) return;
  if (p && g_nPlugins < 4) g_plugins[g_nPlugins++] = p;
}
const DecPlugin* dec_plugin_for(const char* path) {
  size_t n = strlen(path);
  for (int i = 0; i < g_nPlugins; i++) {
    size_t e = strlen(g_plugins[i]->ext);
    if (n > e && strcmp(path + n - e, g_plugins[i]->ext) == 0) return g_plugins[i];
  }
  return 0;
}

static int g_lastErr = 0;  // diagnostics: last open failure (vorbisfile code, -100 bad format, -101 oom)
int dec_last_error(void) { return g_lastErr; }

struct Stream {
  OggVorbis_File vf;
  int channels;
  long rate;
  int16_t* tmp;  // scratch for mono/foreign-rate reads
  int tmpCap;
};

// Reads up to `frames` stereo frames at the file rate into dst; returns frames or 0 at end / error.
static int read_native(Stream* s, int16_t* dst, int frames) {
  int got = 0;
  while (got < frames) {
    int bs;
    int16_t* target = s->channels == 1 ? s->tmp : dst + got * 2;
    int want = frames - got;
    if (s->channels == 1 && want > s->tmpCap) want = s->tmpCap;
    long r = ov_read(&s->vf, (char*)target, want * s->channels * 2, 0, 2, 1, &bs);
    if (r == OV_HOLE) continue;
    if (r <= 0) break;
    int n = (int)(r / (2 * s->channels));
    if (s->channels == 1)
      for (int i = 0; i < n; i++) dst[(got + i) * 2] = dst[(got + i) * 2 + 1] = s->tmp[i];
    got += n;
  }
  return got;
}

static int stream_read(void* u, int16_t* dst, int frames) { return read_native((Stream*)u, dst, frames); }
static int stream_rewind(void* u) { return ov_pcm_seek(&((Stream*)u)->vf, 0) == 0 ? 0 : -1; }
static void stream_close(void* u) {
  Stream* s = (Stream*)u;
  ov_clear(&s->vf);
  free(s->tmp);
  free(s);
}

static Stream* open_stream(const char* path) {
  Stream* s = (Stream*)calloc(1, sizeof(Stream));
  if (!s) return 0;
  // As ov_fopen, but with a 32 KB stdio buffer: a few large card reads instead of many 1-4 KB ones (K21: a busy
  // memory card stretched each read to hundreds of ms). Same bytes, same decode.
  FILE* f = fopen(path, "rb");
  if (!f) { g_lastErr = OV_EREAD; free(s); return 0; }
  setvbuf(f, NULL, _IOFBF, 32 * 1024);
  int orc = ov_open_callbacks(f, &s->vf, NULL, 0, kStdioCallbacks);
  if (orc != 0) { g_lastErr = orc; fclose(f); free(s); return 0; }
  vorbis_info* vi = ov_info(&s->vf, -1);
  s->channels = vi->channels;
  s->rate = vi->rate;
  if (s->channels < 1 || s->channels > 2 || s->rate != MIX_RATE) {  // the converter only emits 44.1 kHz mono/stereo
    g_lastErr = -100;
    ov_clear(&s->vf);
    free(s);
    return 0;
  }
  s->tmpCap = 2048;
  s->tmp = (int16_t*)malloc(s->tmpCap * sizeof(int16_t));
  if (!s->tmp) { g_lastErr = -101; ov_clear(&s->vf); free(s); return 0; }
  return s;
}

int dec_open_stream(const char* path, MixSource* src) {
  if (const DecPlugin* p = dec_plugin_for(path)) return p->open_stream(path, src) == 0 ? 0 : (g_lastErr = -102, -1);
  Stream* s = open_stream(path);
  if (!s) return -1;
  src->user = s;
  src->read = stream_read;
  src->rewind = stream_rewind;
  src->close = stream_close;
  return 0;
}

int dec_load_clip(const char* path, MixClip* out) {
  if (const DecPlugin* p = dec_plugin_for(path)) return p->load_clip(path, out) == 0 ? 0 : (g_lastErr = -102, -1);
  Stream* s = open_stream(path);
  if (!s) return -1;
  ogg_int64_t total = ov_pcm_total(&s->vf, -1);
  int cap = total > 0 ? (int)total : MIX_RATE;
  int16_t* buf = (int16_t*)malloc((size_t)cap * 2 * sizeof(int16_t));
  int frames = 0;
  while (buf) {
    if (frames == cap) {  // length unknown or wrong: grow
      cap *= 2;
      int16_t* nb = (int16_t*)realloc(buf, (size_t)cap * 2 * sizeof(int16_t));
      if (!nb) { free(buf); buf = 0; break; }
      buf = nb;
    }
    int n = read_native(s, buf + frames * 2, cap - frames);
    if (n <= 0) break;
    frames += n;
  }
  stream_close(s);
  if (!buf || frames == 0) { free(buf); return -1; }
  out->data = buf;
  out->frames = frames;
  return 0;
}
