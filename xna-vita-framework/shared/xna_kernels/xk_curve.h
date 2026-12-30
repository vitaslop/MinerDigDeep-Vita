// FW: shared kernels (origin: modules/tmf-transpiler/engine/xna/xna_curve.h Evaluate + core/include/xna/curve.h strict_xna paths, docs/MERGE_XNA.md step 6)
// XNA Curve evaluation on plain key data. Keys are read through `at(i)` (a callable returning a xk::CurveKey by value, inlined
// away) so both dialects keep their own key storage: a POD array (curve_keys) or the shim's object list.
// Two forms exist because the dialects round differently; each caller keeps the one it has today:
//   *_lit  : the transpiler shim's literal transcription of the XNA 4.0 code (Step compares the position with the literal 1,
//            Hermite with the (2t^3 - 3t^2 + 1) * value grouping, cycles by float division, fmod for Oscillate).
//   *_xna  : core's strict_xna path (segment found by key boundary, t through double, loops wrapped like XNA's float math).
// Header only, inline, no allocation, no XNA types. Build with -ffp-contract=off.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace xk {

enum : int32_t { LoopConstant = 0, LoopCycle = 1, LoopCycleOffset = 2, LoopOscillate = 3, LoopLinear = 4 };
enum : int32_t { ContSmooth = 0, ContStep = 1 };

struct CurveKey { float position, value, tangent_in, tangent_out; int32_t continuity; };

// at(i) for a contiguous CurveKey array.
struct CurveKeys {
    const CurveKey* p;
    CurveKey operator()(size_t i) const { return p[i]; }
};
inline CurveKeys curve_keys(const CurveKey* p) { return CurveKeys{p}; }

// float -> int32 as the shim's rt::f2i: saturating, NaN -> 0.
inline int32_t f2i_sat(float f) {
    if (f != f) return 0;
    if (f <= (float)std::numeric_limits<int32_t>::min()) return std::numeric_limits<int32_t>::min();
    if (f >= (float)std::numeric_limits<int32_t>::max()) return std::numeric_limits<int32_t>::max();
    return (int32_t)f;
}

// ---- shim form ------------------------------------------------------------------------------------------------------
template <class At> inline float curve_cycles_lit(At at, size_t n, float position) {
    const CurveKey f = at(0), l = at(n - 1);
    float cycle = (position - f.position) / (l.position - f.position);
    if (cycle < 0.0f) cycle--;
    return (float)f2i_sat(cycle);
}
// The Hermite segment that holds position (0 past the last key).
template <class At> inline float curve_segment_lit(At at, size_t n, float position) {
    CurveKey prev = at(0);
    for (size_t i = 1; i < n; ++i) {
        const CurveKey next = at(i);
        if (next.position >= position) {
            if (prev.continuity == ContStep) {
                if (position >= 1.0f) return next.value;
                return prev.value;
            }
            float t = (position - prev.position) / (next.position - prev.position);
            float ts = t * t; float tss = ts * t;
            return (2 * tss - 3 * ts + 1.0f) * prev.value + (tss - 2 * ts + t) * prev.tangent_out + (3 * ts - 2 * tss) * next.value + (tss - ts) * next.tangent_in;
        }
        prev = next;
    }
    return 0.0f;
}
// Oscillate: even cycles run forward, odd ones backward.
template <class At> inline float curve_wrapped_lit(At at, size_t n, float position, float cycle) {
    const CurveKey first = at(0), last = at(n - 1);
    if (0 == std::fmod(cycle, 2.0f)) return position - (cycle * (last.position - first.position));
    return last.position - position + first.position + (cycle * (last.position - first.position));
}
template <class At> inline float curve_eval_lit(At at, size_t n, int32_t pre, int32_t post, float position) {
    if (n == 0) return 0.0f;
    if (n == 1) return at(0).value;
    const CurveKey first = at(0), last = at(n - 1);
    if (position < first.position) {
        switch (pre) {
        case LoopConstant: return first.value;
        case LoopLinear: return first.value - first.tangent_in * (first.position - position);
        case LoopCycle: { float cycle = curve_cycles_lit(at, n, position); float v = position - (cycle * (last.position - first.position)); return curve_segment_lit(at, n, v); }
        case LoopCycleOffset: {
            float cycle = curve_cycles_lit(at, n, position); float v = position - (cycle * (last.position - first.position));
            return curve_segment_lit(at, n, v) + cycle * (last.value - first.value); }
        case LoopOscillate: { float cycle = curve_cycles_lit(at, n, position); return curve_segment_lit(at, n, curve_wrapped_lit(at, n, position, cycle)); }
        }
    } else if (position > last.position) {
        float cycle = curve_cycles_lit(at, n, position);
        switch (post) {
        case LoopConstant: return last.value;
        case LoopLinear: return last.value + first.tangent_out * (position - last.position);
        case LoopCycle: { float v = position - (cycle * (last.position - first.position)); return curve_segment_lit(at, n, v); }
        case LoopCycleOffset: {
            float v = position - (cycle * (last.position - first.position));
            return curve_segment_lit(at, n, v) + ((last.value - first.value) * cycle); }
        case LoopOscillate: return curve_segment_lit(at, n, curve_wrapped_lit(at, n, position, cycle));
        }
    }
    return curve_segment_lit(at, n, position);
}

// ---- core strict_xna form ---------------------------------------------------------------------------------------------
// The first key at or after the position ends the segment (n >= 2).
template <class At> inline float curve_segment_xna(At at, size_t n, float position) {
    size_t i = 1;
    while (i + 1 < n && !(at(i).position >= position)) i++;
    const CurveKey a = at(i - 1), b = at(i);
    float t = position;
    if (b.position >= position) { const double d = (double)b.position - (double)a.position; t = d > 1e-10 ? (float)(((double)position - (double)a.position) / d) : 0.0f; }
    if (a.continuity == ContStep) return t >= 1.0f ? b.value : a.value;
    const float t2 = t * t, t3 = t2 * t;
    return a.value * (2 * t3 - 3 * t2 + 1) + b.value * (-2 * t3 + 3 * t2) + a.tangent_out * (t3 - 2 * t2 + t) + b.tangent_in * (t3 - t2);
}
// Cycle, CycleOffset and Oscillate outside the key range (n >= 2).
template <class At> inline float curve_wrapped_xna(At at, size_t n, int32_t loop, float position) {
    const CurveKey first = at(0), last = at(n - 1);
    const float p0 = first.position, dur = last.position - p0;
    float c = (position - p0) * (dur > 1.401298464e-45f ? 1.0f / dur : 0.0f);
    if (c < 0.0f) c -= 1.0f;
    const int cnt = (int)c;
    const float rest = position - (p0 + (float)cnt * dur);
    float x = p0 + rest, add = 0;
    if (loop == LoopCycleOffset) add = (last.value - first.value) * (float)cnt;
    else if (loop == LoopOscillate && (cnt & 1) != 0) x = last.position - rest;
    return add + curve_segment_xna(at, n, x);
}
// Smooth tangent of the key at kpos between its neighbours (XNA: epsilon test on the value step).
inline float curve_tangent_smooth_xna(float kpos, float ppos, float npos, float pval, float nval, bool in) {
    const float pn = npos - ppos;
    const float dv = nval - pval;
    return std::fabs(dv) < 1.192092896e-07f ? 0.0f : dv * std::fabs(in ? ppos - kpos : npos - kpos) / pn;
}

}  // namespace xk
