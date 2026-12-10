// Falling / rolling / wobbling tiles: port of decomp Granite/MovingTiles.cs and FallingObjectHazard.cs.
// Positions are closed-form functions of totalPlayTime - start (REF_physics.md), so they survive save/load.
// The GameObjects of the original become MovingObject entries (id, kind, position, rotation) that the renderer
// draws; their trigger box is checked against the player by PhysicsSim (FallingObjectHazard).
#pragma once
#include <vector>
#include "physics_common.h"
#include "session_storage.h"

namespace mdd {
namespace phys {
struct PhysicsSim;

enum MovingObjectKind { MO_FALL, MO_ROLL, MO_FALL_WARNING };

// The prefab instance (FallingRock / FallingRockRound / FallingDirt / FallingLadder).
struct MovingObject {
    int id;
    uint8_t type;         // TileType: Rock, RockRound, Dirt or Ladder
    Vec2 pos;             // last MovePosition target (set in Update)
    Vec2 bodyPos;         // body/transform position: takes `pos` at each fixed physics step (triggers, OnImpact)
    float rotationDeg;    // MoveRotation (rolls, fall-warning wobble)
    float startY;         // FallingObjectHazard._startY (spawn position)
    bool hasHitGround;    // FallingObjectHazard.HasHitGround
    bool hasHazard;       // FallingLadder has no FallingObjectHazard
    float colliderSize;   // BoxCollider2D size (0.95 rock, 0.9 others), offset 0
};

struct MovingTileCommon {
    bool hasReserved;
    int reservedX, reservedY;
    uint8_t type;
    Vec2 startPos;
    double startPlayTime; // TimeSpan.TotalSeconds
};
struct MovingFall {
    MovingTileCommon common;
    float initialFallSpeed;
    MovingObject go;
};
struct MovingRoll {
    MovingTileCommon common;
    Vec2 endPos;
    MovingObject go;
};
struct MovingFallWarning {
    MovingTileCommon common;
    MovingObject go;
};

struct MovingTiles {
    std::vector<MovingFall> falls;
    std::vector<MovingRoll> rolls;
    std::vector<MovingFallWarning> fallWarnings;
    // FollowCamera.ReduceVisualFlashesCache.GetValueOrDefault(true): wobble by rotation (true) or x-shake.
    bool reduceVisualFlashes = true;
    int nextId = 1;

    void Clear(); // TransientObjectCollection.OnDestroy
    void LoadFrom(PhysicsSim& sim, const SessionStorage& ss);
    void SaveTo(SessionStorage& ss) const; // GraniteError on Empty types -> game_error
    void CreateFallingObject(PhysicsSim& sim, uint8_t type, int cx, int cy);
    void AddFallWarning(PhysicsSim& sim, uint8_t type, int cx, int cy, double startPlayTime, const int* existingReserved);
    void AddFalling(PhysicsSim& sim, uint8_t type, int cx, int cy, float initialFallSpeed, double startPlayTime,
                    const int* existingReserved);
    void OnTileChangedToEmpty(PhysicsSim& sim, int cx, int cy, double totalPlayTime);
    // MovingTiles.Update (once per frame; reads sim.totalPlayTimeTicks).
    void Update(PhysicsSim& sim);
    bool CanPlaceMovingTileAtCell(PhysicsSim& sim, int cx, int cy) const;

    // All live objects, for drawing and the hazard test.
    void ForEachObject(void (*fn)(void* ctx, MovingObject& o, int kind), void* ctx);

private:
    void AddRoll(PhysicsSim& sim, uint8_t type, int cx, int cy, int horizontalDirection, double startPlayTime,
                 const int* existingReserved);
    MovingObject MakeObject(PhysicsSim& sim, uint8_t type, Vec2 pos, int kind);
};

// FallingObjectHazard.OnPlayerHit (trigger enter/stay with the player): push sideways or kill.
void falling_object_on_player_hit(PhysicsSim& sim, const MovingObject& o);

} // namespace phys
} // namespace mdd
