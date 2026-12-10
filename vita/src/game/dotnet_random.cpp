#include "dotnet_random.h"
#include <limits.h>

namespace mdd {

static const int32_t MBIG = INT_MAX;
static const int32_t MSEED = 161803398;

DotNetRandom::DotNetRandom(int32_t seed) {
    int32_t subtraction = (seed == INT_MIN) ? INT_MAX : (seed < 0 ? -seed : seed);
    int32_t mj = MSEED - subtraction;
    seedArray[55] = mj;
    int32_t mk = 1;
    for (int i = 1; i < 55; i++) {
        int ii = (21 * i) % 55;
        seedArray[ii] = mk;
        mk = mj - mk;
        if (mk < 0) mk += MBIG;
        mj = seedArray[ii];
    }
    for (int k = 1; k < 5; k++) {
        for (int i = 1; i < 56; i++) {
            // C# int arithmetic wraps (unchecked); do the subtraction in uint32 to avoid signed-overflow UB.
            seedArray[i] = (int32_t)((uint32_t)seedArray[i] - (uint32_t)seedArray[1 + (i + 30) % 55]);
            if (seedArray[i] < 0) seedArray[i] += MBIG;
        }
    }
    inext = 0;
    inextp = 21;
}

int32_t DotNetRandom::InternalSample() {
    int locINext = inext, locINextp = inextp;
    if (++locINext >= 56) locINext = 1;
    if (++locINextp >= 56) locINextp = 1;
    int32_t retVal = (int32_t)((uint32_t)seedArray[locINext] - (uint32_t)seedArray[locINextp]);
    if (retVal == MBIG) retVal--;
    if (retVal < 0) retVal += MBIG;
    seedArray[locINext] = retVal;
    inext = locINext;
    inextp = locINextp;
    return retVal;
}

double DotNetRandom::GetSampleForLargeRange() {
    int32_t result = InternalSample();
    bool negative = InternalSample() % 2 == 0;
    if (negative) result = -result;
    double d = result;
    d += (INT_MAX - 1);
    d /= 2 * (uint32_t)INT_MAX - 1;
    return d;
}

int32_t DotNetRandom::Next(int32_t maxValue) {
    if (maxValue < 0) return 0;
    return (int32_t)(Sample() * maxValue);
}

int32_t DotNetRandom::Next(int32_t minValue, int32_t maxValue) {
    if (minValue > maxValue) return minValue;
    int64_t range = (int64_t)maxValue - minValue;
    if (range <= (int64_t)INT_MAX) return (int32_t)(Sample() * range) + minValue;
    return (int32_t)((int64_t)(GetSampleForLargeRange() * range) + minValue);
}

} // namespace mdd
