# xma: FFmpeg's XMA2 decoder, vendored subset (LGPL-2.1-or-later)

Decodes the Xbox 360 sound data (XMA2) of the player's own package on the Vita. Used by `vita/src/x360/conv/xma.cpp` and
`xma_audio.cpp` when compiled with `-DMDD_HAVE_XMA`.

- Origin: FFmpeg 8.0.1, https://ffmpeg.org/releases/ffmpeg-8.0.1.tar.xz,
  sha256 `05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41` (checksum only; the PGP signature was not checked).
- `ffmpeg/` = unmodified copies of the files `wmaprodec.c` (xma2 decoder) needs, at their FFmpeg paths, except
  `ffmpeg/libavcodec/wma_rl.c`: two functions (`ff_wma_get_large_val`, `ff_wma_run_level_decode`) copied unchanged
  out of `libavcodec/wma.c`. All of these files are LGPL-2.1-or-later (checked: every one carries the Lesser GPL notice).
  No GPL or nonfree FFmpeg part is included.
- Ours (same licence, part of this library): `config.h`, `config_components.h`, `libavutil/avconfig.h` (hand-written
  instead of running FFmpeg's configure: plain C, no asm, no threads) and `xma_api.c/.h` (small replacements for the
  libavcodec decode framework, frames, audio FIFO, memory and log, plus a 3-function C API).
- Build: compile every `ffmpeg/**/*.c` except `ffmpeg/libavutil/tx_template.c` (it is `#include`d by `tx_float.c`) and
  `xma_api.c` as C (gnu11) with `-DHAVE_AV_CONFIG_H -I<this dir> -I<this dir>/ffmpeg`. ~200 KB of object code on x86-64.
- Check: `vita/tests/x360_xma/run.sh` decodes all 33 sounds of the real package (as converted by xvc) and compares with `ffmpeg -i x.xma`
  (FFmpeg 8.0.1 build): 17,085,440 samples, 2,023 differ, max difference 1 LSB (float rounding: C code here vs SIMD there).
- Thread safety: the decoder's static tables are initialised on first open without a lock (HAVE_PTHREADS 0): open the
  first decoder on one thread before others may open one.

## For the release licences folder
Ship `COPYING.LGPLv2.1` and this note: "This software uses code of FFmpeg (https://ffmpeg.org) licensed under the
LGPLv2.1; its source (the files in vita/third_party/xma, from FFmpeg 8.0.1) is in the source archive." The LGPL also
requires that users can relink with a modified version of this library: the release's source archive covers that.
