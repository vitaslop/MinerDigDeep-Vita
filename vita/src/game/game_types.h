// Core enums and constants of Miner: Dig Deep (port of decomp Granite/{TileTypes,MineTypes,Resources,ItemTypes,
// GameplayRules}.cs). Portable: no Vita or Unity dependency. Values are the save-file values; never renumber.
#pragma once
#include <stdint.h>

namespace mdd {

enum { WORLD_W = 64, WORLD_H = 1450, WORLD_CELLS = WORLD_W * WORLD_H, WORLD_LAST_INDEX = WORLD_CELLS - 1 };
enum { SURFACE_CELL_Y = 724 };
static const float SURFACE_POSITION_Y = 725.0f;
enum { BARRIER1_DEPTH = 150, BARRIER2_DEPTH = 500, FIRST_TELEPORTER_DEPTH = 200, LIFT_NO_BUILD_DEPTH = 1050 };
enum { RESOURCE_COUNT = 22, BLUEPRINT_COUNT = 5 };

enum TileType : uint8_t {
    TILE_EMPTY = 0, TILE_EDGE_OF_WORLD = 1, TILE_DIRT = 2, TILE_GRASS = 3, TILE_DIRT_STRONG = 4, TILE_FAKE_DIRT = 5,
    TILE_ROCK = 6, TILE_LADDER = 7, TILE_BLUEPRINT_1 = 8, TILE_BLUEPRINT_2 = 9, TILE_BARRIER_1 = 10, TILE_BARRIER_2 = 11,
    TILE_TELEPORTER = 12, TILE_TUTORIAL_FIRST_DIG = 13, TILE_TUTORIAL_FIRST_SCRAMBLE_HELP = 14, TILE_TUTORIAL_COMPLETE = 15,
    TILE_TUTORIAL_FIRST_JUMP = 16, TILE_TUTORIAL_FIRST_LADDER_HELP = 17, TILE_ICE = 32, TILE_LNY2021_COIN_EMPTY = 33,
    TILE_LNY2021_COIN_DIRT = 34, TILE_ROCK_ROUND = 35, TILE_LIFT = 36, TILE_RESERVE_ROCK_ROUND_SPACE = 63,
    TILE_WORLDGEN_FALL_TRAP_SHORT = 64, TILE_WORLDGEN_FALL_TRAP_LONG_HIDDEN = 65, TILE_WORLDGEN_ICE = 66,
    TILE_WORLDGEN_CAVE = 67, TILE_RESOURCE = 128
};

enum MineType : int32_t { MINE_ORIGINAL = 0, MINE_XMAS2020 = 1, MINE_PEACEFUL = 2, MINE_CHALLENGING = 3 };

enum Resource : int32_t {
    RES_GEM_SMALL, RES_GEM_LARGE, RES_COPPER, RES_TIN, RES_GEM_EMERALD, RES_IRON, RES_COBALT, RES_SILVER, RES_GEM_RUBY,
    RES_GOLD_SMALL, RES_TITANIUM, RES_GEM_SAPPHIRE, RES_AURORALITE, RES_GOLD_LARGE, RES_GEM_DIAMOND, RES_INCEDIOLITE,
    RES_HORRORLITE, RES_MYTHOLITE, RES_TOXIUM, RES_ROYALITE, RES_INFERNALITE, RES_DEATHIUM
};

// C# `enum ItemTypes : byte`: casts from int truncate to the low byte (kept in the save readers).
enum ItemType : uint8_t {
    ITEM_RESOURCE, ITEM_PICKAXE, ITEM_DRILL, ITEM_DRILL_FUEL_CAPACITY, ITEM_DRILL_FUEL, ITEM_LIGHT, ITEM_LIGHT_FUEL,
    ITEM_LADDER, ITEM_LIFT, ITEM_GRABHOOK, ITEM_BAG, ITEM_BLUEPRINT1, ITEM_BLUEPRINT2, ITEM_PARACHUTE,
    ITEM_GRABHOOK_DIG_SUPPORT, ITEM_DRILL_ROCK_DIG, ITEM_PICKAXE_ROCK_DIG, ITEM_LNY2021_COIN, ITEM_HAMMER
};

// GameplayRules.cs statics (defaults = original); ApplyRulesByMineType changes some per mine.
struct GameplayRules {
    enum EdgeScramble { ALWAYS_UNLESS_INPUT_DOWN = 0, ONLY_WHEN_INPUT_UP = 1, GROUND_INPUT_UP_AIR_ALWAYS = 2 };
    enum FaintingRemoveResources { FAINT_ALL, FAINT_NONE, FAINT_HALF };
    bool TakesBagSpacePickaxe = false, TakesBagSpaceDrill = false, TakesBagSpaceGrabhook = false;
    bool LightConsumedWhileInactive = false, WalkingPastLaddersIsSlow = false, LiftsCanBeBesideEachOther = false;
    bool CanDigOnGrabhook = true, CanJumpWhileDigging = false, CanJumpFromLadder = false;
    EdgeScramble EdgeScrambleRule = ALWAYS_UNLESS_INPUT_DOWN;
    bool ReturnTeleporter = true, OriginalMineGeneration = false, HalfResourceValues = false, LiftsDigUnderRocks = true;
    FaintingRemoveResources FaintingRemoveResourcesRule = FAINT_ALL;
    bool FallingRockPushExtra = false, FallingRockWarningAnimation = false, CaveInsNever = false;
    bool CaveInsRandomOccurance = false, MinerOldStyleStopping = false;
};
extern GameplayRules g_rules;
// GameController.ApplyRulesByMineType.
void apply_rules_by_mine_type(MineType type);

// Where the C# throws GraniteError (the game then shows its error screen) the port calls this and returns early.
// Default handler records the message (game_error_message) and sets game_error_flag.
typedef void (*GameErrorHandler)(const char* msg);
void set_game_error_handler(GameErrorHandler h);
void game_error(const char* fmt, ...);
extern bool game_error_flag;
const char* game_error_message();

} // namespace mdd
