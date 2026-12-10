// 360 tile types, the Tile cell and Minor.tileData (setTileProperties), hand-ported from D360/TILE_TYPE.cs, Tile.cs, Minor.cs.
#pragma once
#include <cstdint>
#include <xna/xna_math.h>

namespace x360 {

enum TILE_TYPE {
    SKY, EMPTY, DIRT_WEAK, DIRT_STRONG, GRASS, ROCK, GEM_SMALL, GEM_EMERALD, GEM_RUBY, GEM_SAPHIRE, GEM_DIAMOND,
    COPPER, TIN, IRON, COBALT, SILVER, TITANIUM, AURORALITE, INCEDIOLITE, GEM_LARGE, GOLD_SMALL, GOLD_LARGE,
    LADDER, START, GRASS_TALL, EMPTY_UNKNOWN,
    BLUE_PRINT_1_1, BLUE_PRINT_1_2, BLUE_PRINT_1_3, BLUE_PRINT_1_4, BLUE_PRINT_1_5,
    BLUE_PRINT_2_1, BLUE_PRINT_2_2, BLUE_PRINT_2_3, BLUE_PRINT_2_4, BLUE_PRINT_2_5,
    BARRIER_1, BARRIER_2, HORRORLITE, TOXIUM, MYTHOLITE, INFERNALITE, ROYALITE, DEATHIUM, TELEPORTER,
    TILE_TYPE_Count
};

struct Tile {
    uint8_t type = 0;
    uint8_t edges = 0;
    uint8_t random = 0;
    float damage = 0.0f;
};

// itemGiven holds the 360 `Items` enum value as int (the Items enum itself lives with the player/item code).
struct TileTypeData {
    float maxDamage = 0.0f;
    xna::Color particleColour;
    int itemGiven = 0;
    bool isSolid = false;
    bool isDrillable = false;
};

// Items values used by setTileProperties (D360/Items.cs order).
namespace ItemsId {
enum {
    None = 0, GemSmall = 29, GemEmerald = 30, GemRuby = 31, GemSaphire = 32, GemDiamond = 33, GemLarge = 34,
    CopperOre = 35, TinOre = 36, IronOre = 37, CobaltOre = 38, SilverOre = 39, TitaniumOre = 40, AuroraliteOre = 41,
    IncedioliteOre = 42, GoldSmall = 43, GoldLarge = 44, BluePrint_1 = 62, BluePrint_2 = 63,
    HorrorliteOre = 74, MytholiteOre = 75, RoyaliteOre = 76, ToxiumOre = 77, DeathiumOre = 78, InfernaliteOre = 79,
    Count = 80
};
}

extern TileTypeData tileData[TILE_TYPE_Count];  // Minor.tileData (updateGame changes maxDamage/isDrillable with depth)
void setTileProperties();                        // Minor.setTileProperties defaults

}  // namespace x360
