// FW: shared kernels (origin: core/src/ogg.cpp + modules/tmf-transpiler/engine/vita/vita_ogg_music.h, docs/MERGE_XNA.md step 7)
// Chunked stereo decode with linear resampling, one copy for both OGG wrappers. The caller owns the decoder and the buffer.
// Slot 0 of `in` holds the previous chunk's last frame, so interpolation across a chunk edge sees the real neighbour.
#pragma once
#include <cstddef>
#include <cstdint>

namespace xk {

struct PcmWindow { double pos = 0; int32_t inFrames = 0; bool eof = false; };   // read position in `in`, frames held (slot 0 included)

// decode(out, shorts) writes interleaved stereo and returns the frames written (0 or less = end). inShorts = size of `in`.
template <class Decode> inline bool pcm_fill(PcmWindow& w, int16_t* in, int inShorts, Decode decode) {
    if (w.eof) return false;
    int16_t l = in[0], r = in[1];   // saved before the decode overwrites it (else a click at every chunk edge)
    if (w.inFrames > 0) { l = in[(size_t)(w.inFrames - 1) * 2]; r = in[(size_t)(w.inFrames - 1) * 2 + 1]; }
    const int32_t n = decode(in + 2, inShorts - 2);
    if (n <= 0) { w.eof = true; return false; }
    if (w.inFrames > 0) { in[0] = l; in[1] = r; w.pos -= w.inFrames - 1; }
    else { in[0] = in[2]; in[1] = in[3]; w.pos += 1; }   // first chunk: slot 0 repeats frame 0, pos 1 = frame 0
    w.inFrames = n + 1;
    return true;
}

// Returns the frames written to out (fewer than asked = end of the stream). fill() = pcm_fill on the same window.
template <class Fill> inline size_t pcm_read(PcmWindow& w, const int16_t* in, double step, int16_t* out, size_t frames, Fill fill) {
    if (w.inFrames == 0 && !fill()) return 0;
    for (size_t n = 0; n < frames; n++) {
        int32_t i0 = (int32_t)w.pos;
        while (i0 + 1 >= w.inFrames) {
            if (!fill()) { if (i0 >= w.inFrames) return n; break; }
            i0 = (int32_t)w.pos;
        }
        const int32_t i1 = i0 + 1 < w.inFrames ? i0 + 1 : i0;
        const float f = (float)(w.pos - i0);
        const int16_t* a = in + (size_t)i0 * 2; const int16_t* b = in + (size_t)i1 * 2;
        out[n * 2] = (int16_t)(a[0] + (b[0] - a[0]) * f);
        out[n * 2 + 1] = (int16_t)(a[1] + (b[1] - a[1]) * f);
        w.pos += step;
    }
    return frames;
}

}  // namespace xk
