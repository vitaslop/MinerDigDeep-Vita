// FW: shared kernels (origin: core/src/audio/mixer.cpp and modules/tmf-transpiler/engine/vita/vita_mixer.cpp, docs/MERGE_XNA.md step 9)
// The inner loop of both software mixers: one voice, linear resampling, gain per side, added to an int32 stereo sum.
// The interpolation is the same in both. What differs stays a template choice, resolved at compile time (no call or branch per sample):
//   Q    core rounds each product half away from zero (MixRound), the transpiler's mixer cuts it off (MixTrunc)
//   Wrap core loops the whole sound (MixWrapWhole, size_t frames), the transpiler's has loop points and a loop count (MixWrapRegion)
// The pan law stays with the caller, which passes the finished gains (core: equal power; transpiler: XNA linear).
// Header only, no allocation, no XNA types.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace xk {

// FW-PASS-C14: std::lround without the library call (half away from zero), exact for every float inside int32: the fraction of a
// float is exact, and from 2^23 up there is none.
inline int32_t round_away(float x) {
    const int32_t i = (int32_t)x;
    const float f = x - (float)i;
    return i + (f >= 0.5f) - (f <= -0.5f);
}

struct MixRound { static int32_t q(float x) { return round_away(x); } };
struct MixTrunc { static int32_t q(float x) { return (int32_t)x; } };

inline float mix_lerp(int16_t x0, int16_t x1, float f) { const float a = x0, b = x1; return a + (b - a) * f; }

// One stereo output frame between the source frames p0 and p1.
template <class Q> inline void mix_stereo(const int16_t* p0, const int16_t* p1, float f, float gl, float gr, int32_t* acc) {
    acc[0] += Q::q(mix_lerp(p0[0], p1[0], f) * gl);
    acc[1] += Q::q(mix_lerp(p0[1], p1[1], f) * gr);
}

// Wrap policies. wrap(): pos is at or behind `end`; moves it back inside, or returns false = the voice is over.
// next(): the neighbour of the last frame before `end`.
struct MixWrapWhole {
    typedef size_t Index;
    bool loop;
    bool wrap(double& pos, size_t& end) const {
        if (!loop) return false;
        pos -= (double)end;
        if (pos >= (double)end) pos = std::fmod(pos, (double)end);   // C16: a loop shorter than step frames still lands inside
        return true;
    }
    size_t next(size_t i0) const { return loop ? 0 : i0; }
};

struct MixWrapRegion {
    typedef int32_t Index;
    bool loop, counted;            // counted: FW-XACT-LOOPPOINTS, loops `left` times (< 0 = for ever), then plays on to `frames`
    int32_t start, left, frames;   // loop start, loops still to do, length of the whole sound
    bool wrap(double& pos, int32_t& end) {
        if (counted) {   // whole lengths off, so the fraction stays and nothing drifts
            while (loop && pos >= end) {
                pos -= end - start;
                if (left > 0 && --left == 0) { loop = false; end = frames; }   // last pass: on into the tail
            }
            return pos < end;
        }
        if (!loop) return false;
        pos = start + (pos - end);
        if ((int32_t)pos >= end) pos = start;
        return true;
    }
    int32_t next(int32_t i0) const { return loop ? start : i0; }
};

template <class Q, bool Mono, class Wrap> inline bool mix_run(const int16_t* pcm, typename Wrap::Index end, Wrap& wrapRef, double& posRef,
                                                              double step, float gl, float gr, int32_t* acc, int32_t frames) {
    typedef typename Wrap::Index Index;
    Wrap w = wrapRef; double pos = posRef;   // locals, so the stores into acc cannot force a reload in every frame
    bool on = true;
    for (int32_t i = 0; i < frames; i++, acc += 2) {
        Index i0 = (Index)pos;
        if (i0 >= end) {
            if (!w.wrap(pos, end)) { on = false; break; }
            i0 = (Index)pos;
        }
        Index i1 = i0 + 1; if (i1 >= end) i1 = w.next(i0);
        const float f = (float)(pos - (double)i0);
        if (Mono) {
            const float x = mix_lerp(pcm[i0], pcm[i1], f);
            acc[0] += Q::q(x * gl);
            acc[1] += Q::q(x * gr);
        } else {
            mix_stereo<Q>(pcm + (size_t)i0 * 2, pcm + (size_t)i1 * 2, f, gl, gr, acc);
        }
        pos += step;
    }
    wrapRef = w; posRef = pos;
    return on;
}

// Adds `frames` output frames of one voice to acc. `end` = first source frame not played (loop end or length). Returns false when the
// voice ended; pos and the wrap state are written back either way.
template <class Q, class Wrap> inline bool mix_voice(const int16_t* pcm, bool mono, typename Wrap::Index end, Wrap& wrap, double& pos,
                                                     double step, float gl, float gr, int32_t* acc, int32_t frames) {
    return mono ? mix_run<Q, true>(pcm, end, wrap, pos, step, gl, gr, acc, frames)
                : mix_run<Q, false>(pcm, end, wrap, pos, step, gl, gr, acc, frames);
}

}  // namespace xk
