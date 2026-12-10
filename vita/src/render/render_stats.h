// FW: L2b draw counters (plain C++, host-testable): cumulative draw calls and quads; the perf line takes per-frame deltas.
#pragma once
#include <stdint.h>
namespace mdd_render {
struct RenderStats { uint64_t batches = 0, quads = 0; };  // cumulative since start
inline void stats_draw(RenderStats& s, uint32_t quads) { s.batches++; s.quads += quads; }
}  // namespace mdd_render
