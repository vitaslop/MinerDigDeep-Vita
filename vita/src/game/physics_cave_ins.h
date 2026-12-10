// Cave-ins: port of decomp Granite/CaveIns.cs (+ CellArea). The original uses an unseeded System.Random, so
// the sequence is not reproducible on PC either; here it is a DotNetRandom seeded by the caller.
#pragma once
#include <vector>
#include "dotnet_random.h"
#include "physics_common.h"
#include "session_storage.h"

namespace mdd {
class World;
namespace phys {
struct PhysicsSim;

struct CellArea {
    int minX, minY, maxX, maxY;
    bool Contains(int x, int y) const { return x >= minX && y >= minY && x <= maxX && y <= maxY; }
    bool operator==(const CellArea& o) const {
        return minX == o.minX && minY == o.minY && maxX == o.maxX && maxY == o.maxY;
    }
};

struct CaveIns {
    enum WarningLevels { WARN_LOW, WARN_MEDIUM, WARN_HIGH };
    static const int Diameter = 20;

    std::vector<CellArea> caveInArea;
    float nextRandomCaveInTimeRemaining = 0.0f;
    float nextFallingDirtTimeRemaining = 0.0f;
    DotNetRandom rnd;

    explicit CaveIns(int32_t seed = 0) : rnd(seed) {}

    void Update(PhysicsSim& sim, float deltaTime, int playerCellX, int playerCellY);
    void StartCaveIn(PhysicsSim& sim, CellArea area);
    void CheckForCaveIn(PhysicsSim& sim, int cellX, int cellY, bool isRandomCaveIn);
    void Clear(PhysicsSim& sim);
    void SaveToStorage(SessionStorage& ss) const;
    void LoadFromStorage(PhysicsSim& sim, const SessionStorage& ss);

private:
    int StopAtSolidPercentage() const;
    int StartAtSolidPercentage() const;
    int WarnHighAtSolidPercentage() const;
    int WarnMediumAtSolidPercentage() const;
    int WarnLowAtSolidPercentage() const;
    bool AttemptToCreateDirtAtLocation(PhysicsSim& sim, const CellArea& area, int x, int y);
    bool CreateDirtInArea(PhysicsSim& sim, const CellArea& area);
    bool PlaceDirtSomewhere(PhysicsSim& sim, const CellArea& area);
};

} // namespace phys
} // namespace mdd
