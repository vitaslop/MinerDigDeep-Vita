// Port of System.Random from the .NET reference source, (c) Microsoft Corporation, MIT licence.
#include "random360.h"
#include <ctime>

namespace x360 {

static const int32_t MBIG = 2147483647;
static const int32_t MSEED = 161803398;
// C#'s unchecked int subtraction (wraps): large clock seeds overflow in the seed loops (UBSAN); in-range results unchanged.
static inline int32_t wsub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }

int64_t Random360::totalCalls = 0;
static int32_t timeSeed() { return (int32_t)(uint32_t)std::time(nullptr); }
int32_t (*Random360::autoSeed)() = timeSeed;

Random360 rnd(0);

Random360::Random360(int32_t seed) : seed_(seed) {
    int32_t subtraction = (seed == INT32_MIN) ? MBIG : (seed < 0 ? -seed : seed);
    int32_t mj = MSEED - subtraction;
    seedArray_[55] = mj;
    int32_t mk = 1;
    for (int i = 1; i < 55; i++) {
        int ii = (21 * i) % 55;
        seedArray_[ii] = mk;
        mk = wsub(mj, mk);
        if (mk < 0) mk += MBIG;
        mj = seedArray_[ii];
    }
    for (int k = 1; k < 5; k++)
        for (int i = 1; i < 56; i++) {
            seedArray_[i] = wsub(seedArray_[i], seedArray_[1 + (i + 30) % 55]);
            if (seedArray_[i] < 0) seedArray_[i] += MBIG;
        }
    seedArray_[0] = 0;
    inext_ = 0;
    inextp_ = 21;
}

Random360::Random360() : Random360(autoSeed()) {}

int32_t Random360::internalSample() {
    int locINext = inext_, locINextp = inextp_;
    if (++locINext >= 56) locINext = 1;
    if (++locINextp >= 56) locINextp = 1;
    int32_t ret = wsub(seedArray_[locINext], seedArray_[locINextp]);
    if (ret == MBIG) ret--;
    if (ret < 0) ret += MBIG;
    seedArray_[locINext] = ret;
    inext_ = locINext;
    inextp_ = locINextp;
    return ret;
}

double Random360::sampleLargeRange() {
    int32_t result = internalSample();
    bool negative = (internalSample() % 2 == 0);
    if (negative) result = -result;
    double d = result;
    d += (MBIG - 1);
    d /= 2.0 * (uint32_t)MBIG - 1;
    return d;
}

int32_t Random360::Next() { count(); return internalSample(); }

int32_t Random360::Next(int32_t maxValue) {
    count();
    return (int32_t)(sample() * maxValue);
}

int32_t Random360::Next(int32_t minValue, int32_t maxValue) {
    count();
    int64_t range = (int64_t)maxValue - minValue;
    if (range <= (int64_t)INT32_MAX) return (int32_t)(sample() * range) + minValue;
    return (int32_t)((int64_t)(sampleLargeRange() * range) + minValue);
}

double Random360::NextDouble() { count(); return sample(); }

void Random360::NextBytes(uint8_t* buf, size_t n) {
    count();
    for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)(internalSample() % 256);
}

}  // namespace x360
