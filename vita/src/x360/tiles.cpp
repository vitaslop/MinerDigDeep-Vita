// Minor.setTileProperties (D360/Minor.cs 3359) as a table; colours are the XNA named-colour values.
#include "tiles.h"

namespace x360 {

TileTypeData tileData[TILE_TYPE_Count];

static void def(int t, float maxDamage, xna::Color c, int item, bool solid, bool drill) {
    TileTypeData d;
    d.maxDamage = maxDamage;
    d.particleColour = c;
    d.itemGiven = item;
    d.isSolid = solid;
    d.isDrillable = drill;
    tileData[t] = d;
}

void setTileProperties() {
    using xna::Color;
    namespace I = ItemsId;
    const Color white(255, 255, 255), dirt(106, 53, 0, 255), lightGreen(144, 238, 144), purple(128, 0, 128),
        chocolate(210, 105, 30), red(255, 0, 0), powderBlue(176, 224, 230), gold(255, 215, 0), forestGreen(34, 139, 34),
        brown(165, 42, 42), darkGoldenrod(184, 134, 11), silver(192, 192, 192), blue(0, 0, 255), cyan(0, 255, 255),
        green(0, 128, 0);
    for (int i = 0; i < TILE_TYPE_Count; i++) tileData[i] = TileTypeData();
    def(EMPTY, -1, white, I::None, false, false);
    def(EMPTY_UNKNOWN, -1, white, I::None, false, false);
    def(DIRT_STRONG, 9, Color(71, 35, 0), I::None, true, true);
    def(DIRT_WEAK, 3, dirt, I::None, true, true);
    def(GRASS, -1, lightGreen, I::None, true, false);
    def(AURORALITE, 75, Color(0, 133, 166, 255), I::AuroraliteOre, true, true);
    def(COBALT, 30, purple, I::CobaltOre, true, true);
    def(COPPER, 8, chocolate, I::CopperOre, true, true);
    def(GEM_DIAMOND, 70, white, I::GemDiamond, true, true);
    def(GEM_EMERALD, 9, lightGreen, I::GemEmerald, true, true);
    def(GEM_LARGE, 10, white, I::GemLarge, true, true);
    def(GEM_RUBY, 60, red, I::GemRuby, true, true);
    def(GEM_SAPHIRE, 80, powderBlue, I::GemSaphire, true, true);
    def(GEM_SMALL, 10, white, I::GemSmall, true, true);
    def(GOLD_LARGE, 60, gold, I::GoldLarge, true, true);
    def(GOLD_SMALL, 50, gold, I::GoldSmall, true, true);
    def(GRASS_TALL, -1, white, I::None, false, false);
    def(INCEDIOLITE, 125, forestGreen, I::IncedioliteOre, true, true);
    def(IRON, 6, brown, I::IronOre, true, true);
    def(LADDER, -1, white, I::None, false, false);
    def(ROCK, -1, darkGoldenrod, I::None, true, false);
    def(SILVER, 45, silver, I::SilverOre, true, true);
    def(HORRORLITE, 70, red, I::HorrorliteOre, true, true);
    def(ROYALITE, 80, blue, I::RoyaliteOre, true, true);
    def(MYTHOLITE, 90, cyan, I::MytholiteOre, true, true);
    def(DEATHIUM, 100, Color(162, 208, 0, 255), I::SilverOre, true, true);  // SilverOre as in the original
    def(TOXIUM, 110, Color(184, 255, 47, 255), I::ToxiumOre, true, true);
    def(INFERNALITE, 200, cyan, I::InfernaliteOre, true, true);
    def(SKY, -1, white, I::None, false, false);
    def(START, -1, white, I::None, false, false);
    def(TIN, 8, silver, I::TinOre, true, true);
    def(TITANIUM, 55, green, I::TitaniumOre, true, true);
    for (int t = BLUE_PRINT_1_1; t <= BLUE_PRINT_1_5; t++) def(t, 1, dirt, I::BluePrint_1, true, true);
    for (int t = BLUE_PRINT_2_1; t <= BLUE_PRINT_2_5; t++) def(t, 1, dirt, I::BluePrint_2, true, true);
    def(BARRIER_1, 1, white, I::None, true, false);
    def(BARRIER_2, 1, white, I::None, true, false);
    def(TELEPORTER, -1, white, I::None, false, false);
}

}  // namespace x360
