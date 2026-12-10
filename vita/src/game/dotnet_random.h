// System.Random(int seed) as in Mono / .NET Framework (Knuth subtractive generator; .NET 5+ keeps it for seeded use).
// World generation uses it; outputs must match bit for bit (tests/core compares against the C# original).
#pragma once
#include <stdint.h>

namespace mdd {

class DotNetRandom {
public:
    explicit DotNetRandom(int32_t seed);
    double NextDouble() { return Sample(); }
    int32_t Next() { return InternalSample(); }
    int32_t Next(int32_t maxValue);                  // C# throws for maxValue < 0; here returns 0
    int32_t Next(int32_t minValue, int32_t maxValue); // C# throws for min > max; here returns minValue

private:
    int32_t InternalSample();
    double Sample() { return InternalSample() * (1.0 / 2147483647); }
    double GetSampleForLargeRange();
    int32_t seedArray[56];
    int inext, inextp;
};

} // namespace mdd
