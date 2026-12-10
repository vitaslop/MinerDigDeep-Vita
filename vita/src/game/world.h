// World grid, generation and tile queries: port of the pure-data parts of decomp Granite/World.cs.
// Grid: 64 x 1450 bytes, row 0 = bottom; index = (cell.x + 32) + (cell.y + 725) * 64 (docs/REF_tiles.md sec. 1).
// Unity-side effects (tilemaps, particles, lights, lifts, moving tiles, cave-ins) stay with the caller: the functions
// here change data and report what changed through `onCellChanged` (RefreshViewTile in the original).
#pragma once
#include <vector>
#include "dotnet_random.h"
#include "session_storage.h"
#include "tiles.h"

namespace mdd {

struct Cell {
    int x, y;
};

enum DigResult { DIG_NOTHING, DIG_DIGGING, DIG_COMPLETED };

// One renderer cell (World.TileSet). Kinds say which sprite family; arg selects inside it.
enum TileSetKind : uint8_t {
    TS_NONE = 0,
    TS_ERROR,        // World.TileError (magenta debug tile)
    TS_PRESENTATION, // TilePresentationData entry of tile type `arg` (its .tile sprite)
    TS_RESOURCE,     // ResourcePresentation of resource `arg`
    TS_STONE,        // TilePresentationData.StoneVariations[arg] (0..5)
    TS_BLUEPRINT1,   // Blueprint1Variations[arg] (0..4)
    TS_BLUEPRINT2    // Blueprint2Variations[arg]
};
enum BorderKind : uint8_t {
    BORDER_NONE = 0, BORDER_FLOOR, BORDER_ROOF, BORDER_WALL_LEFT, BORDER_WALL_RIGHT, BORDER_CONCAVE,
    BORDER_CONCAVE_ROOF, BORDER_CONVEX, BORDER_CONVEX_ROOF, BORDER_DIAGONAL
};
struct TileSet {
    uint8_t fill = TS_NONE;  // TS_ERROR or TS_PRESENTATION (TileDirt) or none; never drawn by the original
    uint8_t objKind = TS_NONE, objArg = 0;
    uint8_t objAlwaysKind = TS_NONE, objAlwaysArg = 0;
    uint8_t border = BORDER_NONE;
    bool borderFlipX = false;
    bool hasDamage = false;
    uint8_t damageIndex = 0; // DamagedTiles[0..6]
    float damageAlpha = 0.0f;
    bool overdrawnBackground = false; // TileEmpty on the background tilemap
};

class World {
public:
    World();

    uint8_t tileData[WORLD_CELLS];
    int32_t tileDamage[WORLD_CELLS];
    int32_t seed;
    int32_t mineType;
    int32_t endGameObjectIndex;
    // _blueprintNIndexes: the original keeps its own arrays until a load, then aliases the SessionStorage arrays
    // (so a later new mine writes into the session's arrays). Same here: points at own or the session's vector.
    std::vector<int32_t>* blueprint1Indexes;
    std::vector<int32_t>* blueprint2Indexes;

    void (*onCellChanged)(void* ctx, int index); // RefreshViewTile; may be null
    void* onCellChangedCtx;

    // ---- generation / load ----
    // NewWorldCoroutine data part. The caller also clears lifts, cave-ins and blueprint lights like the original.
    void NewWorld(DotNetRandom& rnd, int32_t seed, int32_t type, bool isFirstMine);
    // LoadCoroutine data part (patches ss.worldTileData in place like the original, then adopts it).
    // False if the tile arrays are not 92800 long (the original throws).
    bool Load(SessionStorage& ss);
    // World.Save: copies tile data, damage and mine type into ss (lifts, cave-ins, moving tiles: caller).
    void Save(SessionStorage& ss) const;

    // ---- cells ----
    static int CalculateIndexFromCell(int x, int y);
    static Cell CalculateCellFromIndex(int i) { Cell c = {i % 64 - 32, i / 64 - 725}; return c; }
    static int CalculateDepthOfCellY(int cellY) { return -cellY - 725 + 1450; }
    static int CalculateCellYFromDepth(int depth) { return -(depth - 1450 + 725); }
    static Cell CalculateCellAtPosition(float x, float y);
    static bool ClampCellAreaToWorld(Cell& min, Cell& max);

    bool IsSolidAtCell(int x, int y) const;
    bool IsSolidAtPosition(float x, float y) const;
    bool IsSolidForPlayerInCellArea(Cell min, Cell max) const;
    bool IsTouchingSolidForPlayer(float minX, float minY, float maxX, float maxY) const;
    bool IsTouchingSolidForPlayerByCenterAndSize(float ox, float oy, float sx, float sy) const;
    bool IsEmpty(int x, int y) const { return CalculateTileAtCell(x, y) == TILE_EMPTY; }
    uint8_t CalculateTileAtCell(int x, int y) const;
    uint8_t CalculateTileAtPosition(float x, float y) const;
    int CalculateSolidPercentage(Cell min, Cell max) const;
    void CalculateRemainingResources(int out[RESOURCE_COUNT]) const;

    // ---- changes ----
    // DigCell data part. On DIG_COMPLETED the cell is already Empty; the caller then runs
    // MovingTiles.OnTileChangedToEmpty, CaveIns.CheckForCaveIn, particles and removes the blueprint light.
    DigResult DigCell(int x, int y, int damageAmount, float damagePerSecond, bool canDigRock, int playerDepth,
                      TileData* dugTile);
    void SetTile(int x, int y, uint8_t tileType);
    void SetTileArea(Cell min, Cell max, uint8_t tileType);
    bool CanBuildLadder(float px, float py) const;
    bool BuildLadder(float px, float py); // caller saves the game afterwards like the original
    // CanBuildLift: lifts = current lift states (LiftModel.State).
    bool CanBuildLift(int x, int y, const LiftState* lifts, int nLifts, int* tileIndex) const;
    static bool IsTouchingLift(int x, int y, const LiftState* lifts, int nLifts);
    static bool IsTouchingOrDirectlyUnderLift(int x, int y, const LiftState* lifts, int nLifts);
    void TouchFakeDirt(float px, float py);
    void ClearReservedCell(int x, int y);
    void ClearTutorialTile(uint8_t tutorialTile);
    bool WillShopKeeperClearStones() const;
    // Returns the indexes it cleared (the caller spawns DestroyStone + DigDust effects at each).
    std::vector<int> ClearTutorialStones();

    // ---- presentation ----
    TileSet CalculateTilesForIndex(int dataIndex) const;
    // Teleporter cells at x = 0 (CreateMineObjects), and blueprint cells that get a light.
    std::vector<int> FindTeleporterCellYs() const;

private:
    World(const World&);
    World& operator=(const World&);
    void changed(int index) { if (onCellChanged) onCellChanged(onCellChangedCtx, index); }
    std::vector<int32_t> ownBlueprint1_, ownBlueprint2_;
};

} // namespace mdd
