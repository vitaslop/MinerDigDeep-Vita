// System.Random of .NET Framework / XNA 360 (Knuth subtractive generator), bit-exact, plus draw counters for golden tests.
#pragma once
#include <cstddef>
#include <cstdint>

namespace x360 {

class Random360 {
public:
    explicit Random360(int32_t seed);
    Random360();                         // `new Random()`: seed from autoSeed (time on device, fixed in tests)
    int32_t Next();
    int32_t Next(int32_t maxValue);
    int32_t Next(int32_t minValue, int32_t maxValue);
    double NextDouble();
    void NextBytes(uint8_t* buf, size_t n);  // counts as one call, like the K3 harness
    int32_t seed() const { return seed_; }
    int64_t calls = 0;                   // draws from this instance (golden "rnd_calls")
    static int64_t totalCalls;           // draws from every instance (golden "rnd")
    static int32_t (*autoSeed)();        // source of seeds for Random360(); default = time
private:
    int32_t internalSample();
    double sample() { return internalSample() * (1.0 / 2147483647.0); }
    double sampleLargeRange();
    void count() { calls++; totalCalls++; }
    int32_t seedArray_[56];
    int inext_ = 0, inextp_ = 21;
    int32_t seed_ = 0;
};

// Minor.rnd: the game's shared generator (World ctor, newMap, particles, scenery, player draw all draw from it in order).
extern Random360 rnd;

}  // namespace x360
