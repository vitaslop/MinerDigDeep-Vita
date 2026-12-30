// FW: core random (origin: Mount Your Friends Vita/src/game/dotnet_random.h; algorithm: .NET Framework System.Random, the Knuth
// subtractive generator from Numerical Recipes). Same sequence for the same seed as a game got on XNA/.NET 2.0-4.x, so seeded
// level generation, replays and shuffles match the original. Header only, no framework dependency.
// Deviations from .NET: no exceptions (Next(max < 0) and Next(min > max) return what the arithmetic gives; .NET throws); there is
// no time-seeded constructor: pass your own seed (the null backend must stay deterministic).
#pragma once
#include <cstddef>
#include <cstdint>

namespace xna {

class DotNetRandom {
public:
    explicit DotNetRandom(int32_t seed) { Seed(seed); }
    void Seed(int32_t seed) {
        const int32_t subtraction = (seed == INT32_MIN) ? INT32_MAX : (seed < 0 ? -seed : seed);
        int32_t mj = 161803398 - subtraction;
        seedArray_[0] = 0;
        seedArray_[55] = mj;
        int32_t mk = 1;
        for (int i = 1; i < 55; i++) {
            const int ii = (21 * i) % 55;
            seedArray_[ii] = mk;
            mk = (int32_t)((uint32_t)mj - (uint32_t)mk);   // .NET unchecked wrap
            if (mk < 0) mk += INT32_MAX;
            mj = seedArray_[ii];
        }
        for (int k = 1; k < 5; k++) {
            for (int i = 1; i < 56; i++) {
                seedArray_[i] = (int32_t)((uint32_t)seedArray_[i] - (uint32_t)seedArray_[1 + (i + 30) % 55]);
                if (seedArray_[i] < 0) seedArray_[i] += INT32_MAX;
            }
        }
        inext_ = 0;
        inextp_ = 21;
    }
    int32_t Next() { return InternalSample(); }                                             // [0, Int32.MaxValue)
    int32_t Next(int32_t maxValue) { return (int32_t)(Sample() * (double)maxValue); }       // [0, maxValue)
    int32_t Next(int32_t minValue, int32_t maxValue) {                                      // [minValue, maxValue)
        const int64_t range = (int64_t)maxValue - (int64_t)minValue;
        if (range <= (int64_t)INT32_MAX) return (int32_t)(Sample() * (double)range) + minValue;
        return (int32_t)((int64_t)(SampleForLargeRange() * (double)range) + minValue);
    }
    double NextDouble() { return Sample(); }                                                // [0.0, 1.0)
    void NextBytes(uint8_t* buffer, size_t count) {
        for (size_t i = 0; i < count; i++) buffer[i] = (uint8_t)(InternalSample() % 256);
    }

private:
    int32_t seedArray_[56];
    int inext_, inextp_;
    int32_t InternalSample() {
        int locINext = inext_, locINextp = inextp_;
        if (++locINext >= 56) locINext = 1;
        if (++locINextp >= 56) locINextp = 1;
        int32_t retVal = seedArray_[locINext] - seedArray_[locINextp];
        if (retVal == INT32_MAX) retVal--;
        if (retVal < 0) retVal += INT32_MAX;
        seedArray_[locINext] = retVal;
        inext_ = locINext;
        inextp_ = locINextp;
        return retVal;
    }
    double Sample() { return (double)InternalSample() * (1.0 / 2147483647.0); }
    double SampleForLargeRange() {
        int32_t result = InternalSample();
        if (InternalSample() % 2 == 0) result = -result;
        double d = (double)result;
        d += 2147483646.0;
        return d / 4294967293.0;
    }
};

}  // namespace xna
