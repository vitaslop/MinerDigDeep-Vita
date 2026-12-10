// Port of decomp Granite/CaveIns.cs (see header).
#include "physics_cave_ins.h"
#include "physics_sim.h"
#include "world.h"

namespace mdd {
namespace phys {

int CaveIns::StopAtSolidPercentage() const { return !g_rules.CaveInsNever ? 75 : 0; }
int CaveIns::StartAtSolidPercentage() const { return !g_rules.CaveInsNever ? 40 : -1; }
int CaveIns::WarnHighAtSolidPercentage() const { return !g_rules.CaveInsNever ? 45 : -1; }
int CaveIns::WarnMediumAtSolidPercentage() const { return !g_rules.CaveInsNever ? 50 : -1; }
int CaveIns::WarnLowAtSolidPercentage() const { return !g_rules.CaveInsNever ? 55 : -1; }

static int solid_percentage(World& w, const CellArea& a) {
    Cell mn = {a.minX, a.minY}, mx = {a.maxX, a.maxY};
    return w.CalculateSolidPercentage(mn, mx);
}

void CaveIns::Update(PhysicsSim& sim, float deltaTime, int playerCellX, int playerCellY) {
    World& w = *sim.world;
    nextFallingDirtTimeRemaining -= deltaTime;
    if (nextFallingDirtTimeRemaining <= 0.0f) {
        nextFallingDirtTimeRemaining += 0.1f;
        if (!caveInArea.empty()) {
            std::vector<CellArea> toRemove;
            for (size_t i = 0; i < caveInArea.size(); i++) {
                CellArea item = caveInArea[i];
                bool created = CreateDirtInArea(sim, item);
                if (!created || solid_percentage(w, item) > StopAtSolidPercentage()) toRemove.push_back(item);
            }
            for (size_t i = 0; i < toRemove.size(); i++) {
                const CellArea& a = toRemove[i];
                sim.emit(EV_CAVEIN_END, a.minX, a.minY, a.maxX, a.maxY);
                for (size_t k = 0; k < caveInArea.size(); k++)
                    if (caveInArea[k] == a) { caveInArea.erase(caveInArea.begin() + k); break; }
            }
        }
    }
    if (!g_rules.CaveInsRandomOccurance) return;
    nextRandomCaveInTimeRemaining -= deltaTime;
    if (nextRandomCaveInTimeRemaining <= 0.0f) {
        nextRandomCaveInTimeRemaining += 120.0f;
        if (caveInArea.empty() && World::CalculateIndexFromCell(playerCellX, playerCellY) != -1)
            CheckForCaveIn(sim, playerCellX, playerCellY + 30, true);
    }
}

void CaveIns::StartCaveIn(PhysicsSim& sim, CellArea area) {
    Cell mn = {area.minX, area.minY}, mx = {area.maxX, area.maxY};
    if (World::ClampCellAreaToWorld(mn, mx)) {
        CellArea a = {mn.x, mn.y, mx.x, mx.y};
        caveInArea.push_back(a);
        sim.emit(EV_CAVEIN_START, a.minX, a.minY, a.maxX, a.maxY);
    }
}

void CaveIns::CheckForCaveIn(PhysicsSim& sim, int cellX, int cellY, bool isRandomCaveIn) {
    World& w = *sim.world;
    for (size_t i = 0; i < caveInArea.size(); i++)
        if (caveInArea[i].Contains(cellX, cellY)) return;
    const int depth = 1440;
    bool flag = true;
    CellArea area = {0, 0, 0, 0};
    int num = 100;
    for (int i = -1; i <= 1; i++) {
        for (int j = -1; j <= 1; j++) {
            int cx = cellX + i * 5, cy = cellY + j * 5;
            CellArea ca = {cx - 10, cy - 10, cx + 10, cy + 10};
            if (ca.minY >= 722) continue;
            if (ca.maxY >= 724) ca.maxY = 723;
            if (!(World::CalculateDepthOfCellY(ca.minY) >= depth)) {
                int num2 = solid_percentage(w, ca);
                if (flag || num2 < num) {
                    area = ca;
                    num = num2;
                    flag = false;
                }
            }
        }
    }
    if (isRandomCaveIn) {
        if (num <= 70) StartCaveIn(sim, area);
    } else if (num <= StartAtSolidPercentage()) {
        StartCaveIn(sim, area);
    } else if (num <= WarnHighAtSolidPercentage()) {
        sim.emit(EV_CAVEIN_WARNING, WARN_HIGH);
    } else if (num <= WarnMediumAtSolidPercentage()) {
        sim.emit(EV_CAVEIN_WARNING, WARN_MEDIUM);
    } else if (num <= WarnLowAtSolidPercentage()) {
        sim.emit(EV_CAVEIN_WARNING, WARN_LOW);
    }
}

void CaveIns::Clear(PhysicsSim& sim) {
    sim.emit(EV_CAVEIN_CLEAR);
    caveInArea.clear();
}

void CaveIns::SaveToStorage(SessionStorage& ss) const {
    ss.caveIns.clear();
    for (size_t i = 0; i < caveInArea.size(); i++) {
        CaveIn c;
        c.areaMin.x = caveInArea[i].minX;
        c.areaMin.y = caveInArea[i].minY;
        c.areaMax.x = caveInArea[i].maxX;
        c.areaMax.y = caveInArea[i].maxY;
        ss.caveIns.push_back(c);
    }
    ss.caveInRandomCountdown = nextRandomCaveInTimeRemaining;
}

void CaveIns::LoadFromStorage(PhysicsSim& sim, const SessionStorage& ss) {
    Clear(sim);
    for (size_t i = 0; i < ss.caveIns.size(); i++) {
        CellArea a = {ss.caveIns[i].areaMin.x, ss.caveIns[i].areaMin.y, ss.caveIns[i].areaMax.x,
                      ss.caveIns[i].areaMax.y};
        caveInArea.push_back(a);
    }
    for (size_t i = 0; i < caveInArea.size(); i++)
        sim.emit(EV_CAVEIN_START, caveInArea[i].minX, caveInArea[i].minY, caveInArea[i].maxX, caveInArea[i].maxY);
    nextRandomCaveInTimeRemaining = ss.caveInRandomCountdown;
}

bool CaveIns::AttemptToCreateDirtAtLocation(PhysicsSim& sim, const CellArea& area, int x, int y) {
    World& w = *sim.world;
    int num = y;
    int num2 = 0;
    while (true) {
        if (num2 > 362) break; // Debug.Log "Potential infinite search"
        if (w.IsSolidAtCell(x, num)) {
            int vy = num - 1;
            if (w.IsEmpty(x, vy)) {
                uint8_t l = w.CalculateTileAtCell(x - 1, vy), r = w.CalculateTileAtCell(x + 1, vy);
                if (l == TILE_TELEPORTER || r == TILE_TELEPORTER || sim.IsTouchingLift(x, vy)) break;
                sim.movingTiles.CreateFallingObject(sim, TILE_DIRT, x, vy);
                return true;
            }
            num--;
            if (num <= area.minY - 5) break;
        } else {
            num++;
            if (num >= area.maxY + 5) break;
        }
        num2++;
    }
    return false;
}

bool CaveIns::CreateDirtInArea(PhysicsSim& sim, const CellArea& area) {
    int num = 0;
    do {
        int x = rnd.Next(area.minX, area.maxX);
        int y = rnd.Next(area.minY, area.maxY);
        if (AttemptToCreateDirtAtLocation(sim, area, x, y)) return true;
        num++;
    } while (num < 5);
    return PlaceDirtSomewhere(sim, area);
}

bool CaveIns::PlaceDirtSomewhere(PhysicsSim& sim, const CellArea& area) {
    World& w = *sim.world;
    for (int i = area.minY; i <= area.maxY; i++) {
        for (int j = area.minX; j <= area.maxX; j++) {
            uint8_t l = w.CalculateTileAtCell(j - 1, i), r = w.CalculateTileAtCell(j + 1, i);
            if (w.IsEmpty(j, i) && !sim.IsTouchingOrDirectlyUnderLift(j, i) && l != TILE_TELEPORTER &&
                r != TILE_TELEPORTER) {
                sim.movingTiles.CreateFallingObject(sim, TILE_DIRT, j, i);
                return true;
            }
        }
    }
    return false;
}

} // namespace phys
} // namespace mdd
