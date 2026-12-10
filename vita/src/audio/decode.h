// Ogg Vorbis decoding via libvorbisfile. Everything is converted to 44.1 kHz stereo s16 (mono is duplicated).
#pragma once
#include "mixer.h"

// Decode a whole file into a malloc'd clip (SFX). Returns 0 on success; free clip->data with free().
int dec_load_clip(const char* path, MixClip* out);

// Open a streaming source (music). Returns 0 on success and fills *src (read/rewind/close).
int dec_open_stream(const char* path, MixSource* src);
int dec_last_error(void);  // last open failure code (diagnostics)

// Extra decoders by file extension (the 360 pack's ".xma": x360/conv/xma_audio.h). Register before audio_init, which then
// also lists files with that extension; dec_load_clip/dec_open_stream dispatch on it. Same output contract as the ogg path.
struct DecPlugin {
  const char* ext;  // with the dot, e.g. ".xma"
  int (*load_clip)(const char* path, MixClip* out);
  int (*open_stream)(const char* path, MixSource* src);
};
void dec_register(const DecPlugin* p);  // keeps the pointer; up to 4 plugins
const DecPlugin* dec_plugin_for(const char* path);  // NULL = ogg
