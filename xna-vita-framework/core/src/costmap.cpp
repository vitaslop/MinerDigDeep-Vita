// FW: perf (origin: xna-vita-framework GPU-COST-MAP, user order O-214). See xna/costmap.h.
#include <xna/costmap.h>
#include <xna/backend.h>
#include <cstdio>
#include <string>

namespace xna {

static xk::CostMap g_map;
static std::string g_path;
static uint32_t g_target = 0;
static bool g_inPass = false;   // false until the frame's first draw: it opens pass 1

bool StartCostMap(const char* path) {
    if (!g_map.Start()) return false;
    g_path = path && *path ? std::string(path) : GetBackend()->CostMapPath();
    GetBackend()->LogLine("costmap: started, the game is held until the table is written");
    return true;
}
bool CostMapRunning() { return g_map.Holding(); }
void AbortCostMap() { g_map.Abort(); }

void CostMapFrameBegin() { g_inPass = false; g_map.BeginFrame(); }

xk::CostMap::Act CostMapDraw(uint32_t target, int w, int h, const xk::CostDraw& d) {
    if (!g_map.Holding()) return xk::CostMap::kDraw;
    if (!g_inPass || target != g_target) { g_inPass = true; g_target = target; g_map.Pass(w, h, target == 0); }
    return g_map.Draw(d);
}

bool CostMapFrameEnd(double waitMs, double frameMs) {
    if (!g_map.EndFrame(waitMs, frameMs)) return false;
    const std::string& t = g_map.Table();
    std::FILE* f = std::fopen(g_path.c_str(), "wb");
    bool ok = f && std::fwrite(t.data(), 1, t.size(), f) == t.size();
    if (f && std::fclose(f) != 0) ok = false;
    GetBackend()->LogLine(((ok ? "costmap: written " : "costmap: could not write ") + g_path).c_str());
    return true;
}

}  // namespace xna
