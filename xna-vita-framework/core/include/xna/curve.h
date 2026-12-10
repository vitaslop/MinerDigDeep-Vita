// FW: math. XNA Curve / CurveKey / CurveKeyCollection (header-only). Semantics follow the MonoGame implementation (tangents are NOT
// scaled by segment length, so Linear tangents give exactly linear segments); compared against the XNA 4.0 binary (tests/oracle): strict_xna = true selects XNA's
// Smooth tangents, key-boundary segment choice and loop wrapping; the default keeps the earlier behaviour.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <xna/strict.h>

namespace xna {
enum CurveLoopType { CurveLoopType_Constant, CurveLoopType_Cycle, CurveLoopType_CycleOffset, CurveLoopType_Oscillate, CurveLoopType_Linear };
enum CurveContinuity { CurveContinuity_Smooth, CurveContinuity_Step };
enum CurveTangent { CurveTangent_Flat, CurveTangent_Linear, CurveTangent_Smooth };

struct CurveKey {
    float Position, Value, TangentIn, TangentOut; CurveContinuity Continuity;
    CurveKey() : Position(0), Value(0), TangentIn(0), TangentOut(0), Continuity(CurveContinuity_Smooth) {}
    CurveKey(float p, float v) : Position(p), Value(v), TangentIn(0), TangentOut(0), Continuity(CurveContinuity_Smooth) {}
    CurveKey(float p, float v, float tin, float tout, CurveContinuity c = CurveContinuity_Smooth) : Position(p), Value(v), TangentIn(tin), TangentOut(tout), Continuity(c) {}
};

class Curve {
public:
    CurveLoopType PreLoop = CurveLoopType_Constant, PostLoop = CurveLoopType_Constant;
    std::vector<CurveKey> Keys;   // kept sorted by Position via Add

    void Add(const CurveKey& k) {   // sorted insert; equal positions go after existing ones
        auto it = std::upper_bound(Keys.begin(), Keys.end(), k, [](const CurveKey& a, const CurveKey& b) { return a.Position < b.Position; });
        Keys.insert(it, k);
    }
    bool IsConstant() const { return Keys.size() <= 1; }

    float Evaluate(float position) const {
        if (Keys.empty()) return 0;
        if (Keys.size() == 1) return Keys[0].Value;
        const CurveKey& first = Keys.front(); const CurveKey& last = Keys.back();
        if (position < first.Position) {
            switch (PreLoop) {
            case CurveLoopType_Constant: return first.Value;
            case CurveLoopType_Linear: return first.Value - first.TangentIn * (first.Position - position);
            default: return Wrapped(position, PreLoop);
            }
        }
        if (position > last.Position) {
            switch (PostLoop) {
            case CurveLoopType_Constant: return last.Value;
            case CurveLoopType_Linear: return last.Value + last.TangentOut * (position - last.Position);
            default: return Wrapped(position, PostLoop);
            }
        }
        return strict_xna ? XnaSegment(position) : Segment(position);
    }

    void ComputeTangent(size_t i, CurveTangent t) { ComputeTangent(i, t, t); }
    void ComputeTangent(size_t i, CurveTangent tin, CurveTangent tout) {
        if (i >= Keys.size()) return;
        CurveKey& k = Keys[i];
        const CurveKey& prev = i > 0 ? Keys[i - 1] : k;
        const CurveKey& next = i + 1 < Keys.size() ? Keys[i + 1] : k;
        k.TangentIn = Tangent(k, prev, next, tin, true);
        k.TangentOut = Tangent(k, prev, next, tout, false);
    }
    void ComputeTangents(CurveTangent t) { ComputeTangents(t, t); }
    void ComputeTangents(CurveTangent tin, CurveTangent tout) { for (size_t i = 0; i < Keys.size(); i++) ComputeTangent(i, tin, tout); }

private:
    static float Tangent(const CurveKey& k, const CurveKey& p, const CurveKey& n, CurveTangent t, bool in) {
        switch (t) {
        case CurveTangent_Linear: return in ? k.Value - p.Value : n.Value - k.Value;
        case CurveTangent_Smooth: {
            const float pn = n.Position - p.Position;
            if (strict_xna) {
                const float dv = n.Value - p.Value;
                return std::fabs(dv) < 1.192092896e-07f ? 0.0f : dv * std::fabs(in ? p.Position - k.Position : n.Position - k.Position) / pn;
            }
            return std::fabs(pn) < 1e-12f ? 0.0f : (n.Value - p.Value) * ((k.Position - p.Position) / pn);
        }
        default: return 0;
        }
    }
    float Segment(float position) const {
        size_t i = 0;
        while (i + 2 < Keys.size() && position >= Keys[i + 1].Position) i++;   // last segment includes its end
        const CurveKey& a = Keys[i]; const CurveKey& b = Keys[i + 1];
        if (a.Continuity == CurveContinuity_Step) return position >= b.Position ? b.Value : a.Value;
        const float len = b.Position - a.Position;
        if (len <= 0) return b.Value;
        const float t = (position - a.Position) / len, t2 = t * t, t3 = t2 * t;
        return a.Value * (2 * t3 - 3 * t2 + 1) + a.TangentOut * (t3 - 2 * t2 + t) + b.Value * (-2 * t3 + 3 * t2) + b.TangentIn * (t3 - t2);
    }
    float XnaSegment(float position) const {   // the first key at or after the position ends the segment
        size_t i = 1;
        while (i + 1 < Keys.size() && !(Keys[i].Position >= position)) i++;
        const CurveKey& a = Keys[i - 1]; const CurveKey& b = Keys[i];
        float t = position;
        if (b.Position >= position) { const double d = (double)b.Position - (double)a.Position; t = d > 1e-10 ? (float)(((double)position - (double)a.Position) / d) : 0.0f; }
        if (a.Continuity == CurveContinuity_Step) return t >= 1.0f ? b.Value : a.Value;
        const float t2 = t * t, t3 = t2 * t;
        return a.Value * (2 * t3 - 3 * t2 + 1) + b.Value * (-2 * t3 + 3 * t2) + a.TangentOut * (t3 - 2 * t2 + t) + b.TangentIn * (t3 - t2);
    }
    float Wrapped(float position, CurveLoopType loop) const {
        const float p0 = Keys.front().Position, dur = Keys.back().Position - p0;
        if (strict_xna) {
            float c = (position - p0) * (dur > 1.401298464e-45f ? 1.0f / dur : 0.0f);
            if (c < 0.0f) c -= 1.0f;
            const int n = (int)c;
            const float rest = position - (p0 + (float)n * dur);
            float at = p0 + rest, add = 0;
            if (loop == CurveLoopType_CycleOffset) add = (Keys.back().Value - Keys.front().Value) * (float)n;
            else if (loop == CurveLoopType_Oscillate && (n & 1) != 0) at = Keys.back().Position - rest;
            return add + XnaSegment(at);
        }
        if (dur <= 0) return Keys.front().Value;
        float cycles = std::floor((position - p0) / dur);           // negative before the start
        float pos = position - cycles * dur;
        float off = 0;
        if (loop == CurveLoopType_CycleOffset) off = cycles * (Keys.back().Value - Keys.front().Value);
        else if (loop == CurveLoopType_Oscillate) { if (((long)cycles & 1) != 0) pos = p0 + dur - (pos - p0); }
        return Segment(pos) + off;
    }
};
}
