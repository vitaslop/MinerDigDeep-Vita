// FW: perf (origin: xna-vita-framework GPU-COST-MAP, user order O-214). The native engine's one GPU cost map
// (shared/xna_kernels/xk_costmap.h). Does nothing until StartCostMap.
#pragma once
#include <cstdint>
#include "../../../shared/xna_kernels/xk_costmap.h"

namespace xna {

// Game thread. The game is held until the table is written to `path` (nullptr / "" = Backend::CostMapPath()). False while one runs.
bool StartCostMap(const char* path);
bool CostMapRunning();
void AbortCostMap();

// Backend side, draw thread, only while a map runs. w, h = size of the draw's target (target 0 = back buffer).
void CostMapFrameBegin();
xk::CostMap::Act CostMapDraw(uint32_t target, int w, int h, const xk::CostDraw& d);
bool CostMapFrameEnd(double waitMs, double frameMs);   // true = that was the last frame: the table is written

}  // namespace xna
