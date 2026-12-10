// Gameplay simulation context (card C3): ties World (C2) to the ported player, lifts, moving tiles, cave-ins and
// the trigger tests that replace Unity's Physics2D. One PhysicsSim per running game.
//
// Frame order (sim_frame): Unity runs FixedUpdate/physics steps (0.016 s, triggers) before Update; the Update
// order of the original MonoBehaviours is unspecified (no script execution order is set), this port uses
// GameController (play time) -> World (cave-ins, lifts) -> MovingTiles -> PlatformerCharacter -> TouchTracker ->
// LiftPresentation.
#pragma once
#include <deque>
#include <vector>
#include "inventory.h"
#include "physics_cave_ins.h"
#include "physics_common.h"
#include "physics_lift.h"
#include "physics_moving_tiles.h"
#include "physics_player.h"
#include "world.h"

namespace mdd {
namespace phys {

// Collider tags the player reacts to (TouchTracker).
enum TouchTag { TAG_SHOP, TAG_SELL_CART, TAG_TELEPORTER, TAG_TELEPORTER_GO_DOWN, TAG_GIANT_CRYSTAL,
                TAG_VIEW_STATISTICS, TAG_COUNT };

struct TaggedTrigger {
    int tag;
    Box box;
    bool touching; // trigger contact state with the player
    bool enabled = true; // BoxCollider2D.enabled (the sell cart's is off while it dumps)
};

// TouchTracker.cs: tag counts from trigger enter/exit, re-polled with an overlap box every 0.5 s.
struct TouchTracker {
    int globalTouchCount = 0;
    int count[TAG_COUNT] = {};
    bool present[TAG_COUNT] = {}; // dictionary key exists
    float refreshTick = 0.5f;
    bool IsTouchingTag(int tag) const { return present[tag] && count[tag] > 0; }
};

struct PhysicsSim {
    World* world = 0;
    SessionStorage* ss = 0;
    PlayerInventory* inv = 0;
    std::deque<LiftModel> lifts; // World._lifts (deque: indexes/pointers stay valid on push_back)
    MovingTiles movingTiles;
    CaveIns caveIns;
    Player player;
    TouchTracker touch;
    std::vector<TaggedTrigger> tagged;
    std::vector<SimEvent> events;
    double fixedAccumulator = 0.0;
    bool paused = false; // GameController.s_isPaused: no play time, no player update, no physics callbacks

    PhysicsSim(World* w, SessionStorage* s, PlayerInventory* i, int32_t caveInSeed);

    void emit(int type, int a = 0, int b = 0, int c = 0, int d = 0, float x = 0.0f, float y = 0.0f);
    // TimeSpan.TotalSeconds (Mono: ticks * 1e-7). Replaceable only so the host test can follow .NET 7's rule.
    double (*totalSecondsFn)(int64_t ticks) = timespan_total_seconds;
    double TotalPlayTimeSeconds() const { return totalSecondsFn(ss->totalPlayTimeTicks); }

    // World.DigCell with its side effects (MovingTiles.OnTileChangedToEmpty, CaveIns.CheckForCaveIn, EV_CELL_DUG).
    DigResult DigCell(int x, int y, int damage, float damagePerSecond, bool canDigRock, int playerDepth, TileData* dug);

    // World lift helpers over `lifts`
    void CreateLiftFromState(const LiftState& ls);
    bool CanBuildLift(int x, int y) const;
    void BuildLift(float px, float py, const Item& item);
    void RaiseLiftPlatforms();
    void OnTileBecomingSolid(int x, int y);
    bool IsTouchingLift(int x, int y) const;
    bool IsTouchingOrDirectlyUnderLift(int x, int y) const;
    void ClearLifts();

    // World.Load / Save tails: lifts, cave-ins, moving tiles from/to the session.
    void LoadFromStorage();
    void SaveToStorage();

    // Tagged trigger volumes (shop, sell cart, teleporters, crystal, statistics board: REF_tiles.md sec. 4).
    void AddTaggedTrigger(int tag, float cx, float cy, float sx, float sy);
    void SetTagEnabled(int tag, bool on) {   // takes effect (enter / exit) at the next physics step
        for (size_t i = 0; i < tagged.size(); i++) if (tagged[i].tag == tag) tagged[i].enabled = on;
    }

    // Destroyed trigger objects: a contact with the player ends (Physics2D callbacksOnDisable) before they go.
    void RemoveTaggedTriggers(int tag) {
        for (size_t i = 0; i < tagged.size();) {
            if (tagged[i].tag != tag) { i++; continue; }
            bool was = tagged[i].touching;
            tagged.erase(tagged.begin() + i);
            if (was) TouchEnded(tag);
        }
    }

    // One Unity frame. deltaTime is clamped to the maximum allowed timestep like Time.deltaTime.
    void Frame(const PlayerInput& in, float deltaTime);
    // One 0.016 s physics step: trigger enter/stay/exit between the player box and lifts, tags and hazards.
    void FixedStep();
    // TouchTracker.Update
    void TouchTrackerUpdate(float deltaTime);
    void TouchStarted(int tag);
    void TouchEnded(int tag);
};

} // namespace phys
} // namespace mdd
