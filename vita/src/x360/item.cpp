// Port of D360 Item.cs (tables generated from the decompiled switch; keep in the C# order).
#include "x360/item.h"
#include <xna/content.h>

namespace x360 {

const xna::Texture2D* Item::itemTextures[128] = {};
bool Item::trialMode = false;

static void set(Item* it, int value, const std::string& name, const std::string& description, int usage, int level,
                ItemType itemType) {
    it->value = value;
    it->name = name;
    it->description = description;
    it->usage = usage;
    it->level = level;
    it->itemType = itemType;
}

Item::Item(Items type) {
    image = itemTextures[(int)type];
    this->type = type;
    count = 1;
    level = 0;
    switch (type) {
    case Items::DrillSlow: set(this, 35000, "Copper Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 50 NX - A", 72, 0, ItemType::Drill); break;
    case Items::DrillMedium: set(this, 100000, "Cobalt Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 50 NX - B", 72, 1, ItemType::Drill); break;
    case Items::DrillFast: set(this, 500000, "Titanium Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 100 NX - F", 72, 2, ItemType::Drill); break;
    case Items::DrillLaser: set(this, 1500000, "Incediolite Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 150 NX - Z", 72, 3, ItemType::Drill); break;
    case Items::DrillGigantic: set(this, 3500000, "Horrorlite Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 500 GX", 72, 4, ItemType::Drill); break;
    case Items::DrillColossal: set(this, 10000000, "Infernal Drill", "Quick and continous digging, but it\nrequires fuel to run.\nEngine: 1000 GX", 72, 5, ItemType::Drill); break;
    case Items::GemSmall: set(this, 20, "Small Crystal", "TODO", 70, -1, ItemType::Resource); break;
    case Items::GemLarge: set(this, 40, "Large Crystal", "TODO", 70, -1, ItemType::Resource); break;
    case Items::GoldSmall: set(this, 7000, "Small Gold Nugget", "A pure deep yellow gold nugget.", 70, -1, ItemType::Resource); break;
    case Items::CopperOre: set(this, 140, "Copper Ore", "Cheap barely sellable copper used \nto create cheap drills and equipment.", 70, -1, ItemType::Resource); break;
    case Items::TinOre: set(this, 400, "Tin Ore", "It looks dull and like a old piece \nof metal needing to be buffed.", 70, -1, ItemType::Resource); break;
    case Items::GemEmerald: set(this, 800, "Emerald", "It eminates a faint green glow of \nlight..", 70, -1, ItemType::Resource); break;
    case Items::IronOre: set(this, 1000, "Iron Ore", "Iron the metal of an age highly useful and common \nin tools such as hammers or nails.", 70, -1, ItemType::Resource); break;
    case Items::CobaltOre: set(this, 1500, "Cobalt Ore", "As you hold and look at the cobalt \nyou see purple sparkles shimmering in \nthe light from your lamp.", 70, -1, ItemType::Resource); break;
    case Items::SilverOre: set(this, 4000, "Silver", "Pure as it can come the silver radiates \nlight from  it as if it has been \nbuffed and polished.", 70, -1, ItemType::Resource); break;
    case Items::GemRuby: set(this, 6000, "Ruby", "As you look deeper into the crystal \nyou can see yourself in a blood red \nreflection.", 70, -1, ItemType::Resource); break;
    case Items::TitaniumOre: set(this, 10000, "Titanium Ore", "Hard as it can come unmalleable to \nany type of physical manipulation.", 70, -1, ItemType::Resource); break;
    case Items::GemSaphire: set(this, 20000, "Sapphire", "Blue as the sky itself the sapphire \nsparkles and gleams.", 70, -1, ItemType::Resource); break;
    case Items::AuroraliteOre: set(this, 25000, "Auroralite Ore", "The glossy almost unatural blue \nof the ore causes you\nto be dazed in its brilliance.", 70, -1, ItemType::Resource); break;
    case Items::GemDiamond: set(this, 40000, "Diamond", "Untainted as when it first came \nfrom the rock, this diamond can\nbe cut to perfection.\n.", 70, -1, ItemType::Resource); break;
    case Items::IncedioliteOre: set(this, 50000, "Incediolite Ore", "Toxic green in its appearence \nglowing and pulsing as if it has been disturbed \nfrom long rest.", 70, -1, ItemType::Resource); break;
    case Items::HorrorliteOre: set(this, 70000, "Horrorlite Ore", "A deep blood red clearly shows where\nthis metal found its name.", 70, -1, ItemType::Resource); break;
    case Items::MytholiteOre: set(this, 110000, "Mytholite Ore", "A cool blue metal with incredible properties\nthat live up to its name.", 70, -1, ItemType::Resource); break;
    case Items::ToxiumOre: set(this, 200000, "Toxium Ore", "Dangerous to touch, but when handled correctly\nthis strange ore has useful properties.", 70, -1, ItemType::Resource); break;
    case Items::RoyaliteOre: set(this, 250000, "Royalite Ore", "A deep royal blue metal, soft to\ntouch and valuable beyond measure.", 70, -1, ItemType::Resource); break;
    case Items::InfernaliteOre: set(this, 500000, "Infernalite Ore", "The rarest of all metals,\nsharp and jagged out of the ground.", 70, -1, ItemType::Resource); break;
    case Items::GoldLarge: set(this, 30000, "Large Gold Nugget", "TODO", 70, -1, ItemType::Resource); break;
    case Items::Ladder: set(this, 75, "Ladder", "When built inside the mine ladders allow\nyou to freely climb up or down.", 108, -1, ItemType::Ladder); break;
    case Items::ElevatorMachineShort: set(this, 2000, "Short Elevator", std::string("When built it will create an elevator shaft.\nMaximum depth is ") + std::to_string(getElevatorLength(type)) + ".", 108, -1, ItemType::Elevator); break;
    case Items::ElevatorMachineLong: set(this, 10000, "Long Elevator", std::string("When built it will create an elevator shaft.\nMaximum depth is ") + std::to_string(getElevatorLength(type)) + ".", 108, -1, ItemType::Elevator); break;
    case Items::FuelTankSmall: set(this, 20000, "Small Fuel Tank", "Holds a small amount of fuel for the\ndrill to run on.", 65, 0, ItemType::FuelTank); break;
    case Items::FuelTankMedium: set(this, 70000, "Medium Fuel Tank", "Holds a medium amount of fuel for the\ndrill to run on.", 65, 1, ItemType::FuelTank); break;
    case Items::FuelTankLarge: set(this, 375000, "Large Fuel Tank", "Holds a large amount of fuel for the\ndrill to run on.", 65, 2, ItemType::FuelTank); break;
    case Items::FuelTankHuge: set(this, 1000000, "Huge Fuel Tank", "Holds a huge amount of fuel for the\ndrill to run on.", 65, 3, ItemType::FuelTank); break;
    case Items::FuelTankGigantic: set(this, 1500000, "Gigantic Fuel Tank", "Holds a gigantic amount of fuel for the\ndrill to run on.", 65, 4, ItemType::FuelTank); break;
    case Items::FuelTankColossal: set(this, 5000000, "Colossal Fuel Tank", "Holds a colossal amount of fuel for the\ndrill to run on.", 65, 5, ItemType::FuelTank); break;
    case Items::JackHammerSlow: set(this, 600, "Jack Hammer - TX 80", "Digs downward quickly.", 72, 0, ItemType::JackHammer); break;
    case Items::JackHammerMedium: set(this, 1800, "Jack Hammer - TX 90", "Digs downward quickly.", 72, 1, ItemType::JackHammer); break;
    case Items::JackHammerFast: set(this, 3000, "Jack Hammer - TX 101", "Digs downward quickly.", 72, 2, ItemType::JackHammer); break;
    case Items::PickAxeSmall: set(this, 500, "Copper Pick Axe", "Digs with a small amount of force.", 72, 0, ItemType::PickAxe); break;
    case Items::PickAxeMedium: set(this, 4000, "Cobalt Pick Axe", "Digs with a medium amount of force.", 72, 1, ItemType::PickAxe); break;
    case Items::PickAxeLarge: set(this, 25000, "Titanium Pick Axe", "Digs with a large amount of force.", 72, 2, ItemType::PickAxe); break;
    case Items::PickAxeHuge: set(this, 150000, "Incediolite Pick Axe", "Digs with a huge amount of force.", 72, 3, ItemType::PickAxe); break;
    case Items::PickAxeGigantic: set(this, 500000, "Horrorlite Pick Axe", "Digs with a gigantic amount of force.", 72, 4, ItemType::PickAxe); break;
    case Items::PickAxeColossal: set(this, 1500000, "Infernal Pick Axe", "Digs with a monsterous amount of force.", 72, 5, ItemType::PickAxe); break;
    case Items::GrabHookShort: set(this, 2500, "Short Grab Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 0, ItemType::GrabHook); break;
    case Items::GrabHookMedium: set(this, 25000, "Medium Grab Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 1, ItemType::GrabHook); break;
    case Items::GrabHookLarge: set(this, 85000, "Long Grab Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 2, ItemType::GrabHook); break;
    case Items::GrabHookHuge: set(this, 200000, "Super Grab Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 3, ItemType::GrabHook); break;
    case Items::GrabHookGigantic: set(this, 1000000, "Super Dooper Grab Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 4, ItemType::GrabHook); break;
    case Items::GrabHookColossal: set(this, 2500000, "Super Dooper Wooper Hook", std::string("Shoots directly up,\nand drags you toward the roof.\nMaximum reach is ") + std::to_string(getGrabHookLength(type)) + " metres.", 72, 5, ItemType::GrabHook); break;
    case Items::OilRefill: set(this, 30, "Kerosene Refill", "Refills your lantern.", ItemUse::InstantUse, -1, ItemType::Refill); break;
    case Items::FuelRefill: set(this, 3500, "Fuel Refill", "Refills your drills fuel tank.", ItemUse::InstantUse, -1, ItemType::Refill); break;
    case Items::BagSmall: set(this, 1200, "Small Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 0, ItemType::Bag); break;
    case Items::BagMedium: set(this, 10000, "Medium Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 1, ItemType::Bag); break;
    case Items::BagLarge: set(this, 50000, "Large Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 2, ItemType::Bag); break;
    case Items::BagHuge: set(this, 100000, "Huge Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 3, ItemType::Bag); break;
    case Items::BagGigantic: set(this, 700000, "Gigantic Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 4, ItemType::Bag); break;
    case Items::BagColossal: set(this, 3000000, "Colossal Bag", std::string("Increases your storage capacity to hold\n") + std::to_string(getBagCapacity(type)) + " items.", ItemUse::InstantUse, 5, ItemType::Bag); break;
    case Items::LanternSmall: set(this, 750, "Small Lantern", "Shows a small area of the mine near you.\nRuns on kerosene.", 65, 0, ItemType::Lantern); break;
    case Items::LanternMedium: set(this, 4500, "Medium Lantern", "Shows a medium area of the mine near you.\nRuns on kerosene.", 65, 1, ItemType::Lantern); break;
    case Items::LanternLarge: set(this, 35000, "Large Lantern", "Shows a large area of the mine near you.\nRuns on kerosene.", 65, 2, ItemType::Lantern); break;
    case Items::LanternHuge: set(this, 1000000, "Huge Lantern", "Shows a huge area of the mine near you.\nRuns on kerosene.", 65, 3, ItemType::Lantern); break;
    case Items::LanternGigantic: set(this, 3000000, "Gigantic Lantern", "Shows a gigantic area of the mine near you.\nRuns on kerosene.", 65, 4, ItemType::Lantern); break;
    case Items::LanternColossal: set(this, 10000000, "Colossal Lantern", "Shows a colossal area of the mine near you.\nRuns on kerosene.", 65, 5, ItemType::Lantern); break;
    case Items::Teleporter: set(this, 10000, "Teleporter", "Transports you back to the surface\nbut requires a sacrifice for each use.", 72, 0, ItemType::Teleporter); break;
    case Items::BluePrint_1_1: set(this, 0, "Blueprint piece 1 / 5", "Blueprint piece for a new tool.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_1_2: set(this, 0, "Blueprint pieces 2 / 5", "Blueprint pieces for a new tool.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_1_3: set(this, 0, "Blueprint pieces 3 / 5", "Blueprint pieces for a new tool.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_1_4: set(this, 0, "Blueprint pieces 4 / 5", "Blueprint pieces for a new tool.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_1_5: set(this, 0, "Blueprint pieces 5 / 5", "Blueprint for a new tool.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2_1: set(this, 0, "Blueprint piece 1 / 5", "Blueprint piece for a new machine.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2_2: set(this, 0, "Blueprint pieces 2 / 5", "Blueprint pieces for a new machine.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2_3: set(this, 0, "Blueprint pieces 3 / 5", "Blueprint pieces for a new machine.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2_4: set(this, 0, "Blueprint pieces 4 / 5", "Blueprint pieces for a new machine.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2_5: set(this, 0, "Blueprint pieces 5 / 5", "Blueprint for a new machine.", ItemUse::AlwaysEquipped, -1, ItemType::BluePrint); break;
    case Items::BluePrint_1: set(this, 0, "Blueprint piece", "Blueprint piece for a new tool.", ItemUse::InstantUse, -1, ItemType::BluePrint); break;
    case Items::BluePrint_2: set(this, 0, "Blueprint piece", "Blueprint piece for a new machine.", ItemUse::InstantUse, -1, ItemType::BluePrint); break;
    default: valid = false; break;  // C#: NotSupportedException("Item type properties not given.")
    }
}

float Item::getLanternDistance(Items item) {
    switch (item) {
    case Items::LanternColossal: return 7.0f;
    case Items::LanternGigantic: return 6.0f;
    case Items::LanternHuge: return 5.0f;
    case Items::LanternLarge: return 4.0f;
    case Items::LanternMedium: return 3.0f;
    case Items::LanternSmall: return 2.0f;
    default: return 0.0f;  // every lantern has a case, so the C# "not specified" throw cannot happen
    }
}

int Item::getLanternCapacity(Items item) {
    switch (item) {
    case Items::LanternSmall: return 120000;
    case Items::LanternMedium: return 240000;
    case Items::LanternLarge: return 420000;
    case Items::LanternHuge: return 840000;
    case Items::LanternGigantic: return 1500000;
    case Items::LanternColossal: return 2400000;
    default: return 0;
    }
}

int Item::getBagCapacity(Items item) {
    switch (item) {
    case Items::BagSmall: return 20;
    case Items::BagMedium: return 30;
    case Items::BagLarge: return 40;
    case Items::BagHuge: return 60;
    case Items::BagGigantic: return 80;
    case Items::BagColossal: return 120;
    default: return 10;
    }
}

int Item::getFuelCapacity(Items item) {
    switch (item) {
    case Items::FuelTankSmall: return 5000;
    case Items::FuelTankMedium: return 10000;
    case Items::FuelTankLarge: return 15000;
    case Items::FuelTankHuge: return 20000;
    case Items::FuelTankGigantic: return 30000;
    case Items::FuelTankColossal: return 40000;
    default: return 0;
    }
}

float Item::getPickDigRate(Items item) {
    float num = 0.0f;
    switch (item) {
    case Items::PickAxeSmall: num = 75.0f; break;
    case Items::PickAxeMedium: num = 300.0f; break;
    case Items::PickAxeLarge: num = 700.0f; break;
    case Items::PickAxeHuge: num = 1100.0f; break;
    case Items::PickAxeGigantic: num = 1500.0f; break;
    case Items::PickAxeColossal: num = 2200.0f; break;
    default: break;
    }
    if (trialMode) num *= 1.5f;
    if (num > 0.0f) return num;
    return 0.0f;
}

float Item::getDrillDigRate(Items item) {
    switch (item) {
    case Items::DrillSlow: return 80.0f;
    case Items::DrillMedium: return 100.2f;
    case Items::DrillFast: return 120.0f;
    case Items::DrillLaser: return 180.0f;
    case Items::DrillGigantic: return 250.0f;
    case Items::DrillColossal: return 450.0f;
    default: return 0.0f;
    }
}

int Item::getElevatorLength(Items item) {
    switch (item) {
    case Items::ElevatorMachineShort: return 30;
    case Items::ElevatorMachineLong: return 100;
    default: return 0;
    }
}

int Item::getGrabHookLength(Items item) {
    switch (item) {
    case Items::GrabHookShort: return 3;
    case Items::GrabHookMedium: return 4;
    case Items::GrabHookLarge: return 5;
    case Items::GrabHookHuge: return 7;
    case Items::GrabHookGigantic: return 10;
    case Items::GrabHookColossal: return 20;
    default: return 0;
    }
}

bool Item::LoadContent(xna::ContentManager& content) {
    static const struct { int index; const char* path; } kTex[] = {
    {1, "items/Drill_Grey"},
    {2, "items/Drill_Blue"},
    {3, "items/Drill_Red"},
    {4, "items/Drill_Green"},
    {64, "items/Drill_Gigantic"},
    {65, "items/Drill_Colossal"},
    {13, "items/jackhammer"},
    {14, "items/jackhammer"},
    {15, "items/jackhammer"},
    {16, "items/pick_small"},
    {17, "items/pick_medium"},
    {18, "items/pick_large"},
    {19, "items/pick_Huge"},
    {70, "items/pick_Gigantic"},
    {71, "items/pick_Colossal"},
    {23, "items/grabhook_Grey"},
    {24, "items/grabhook_blue"},
    {25, "items/grabhook_Red"},
    {26, "items/grabhook_Green"},
    {72, "items/grabhook_Gigantic"},
    {73, "items/grabhook_Colossal"},
    {21, "items/elevator_icon_short"},
    {22, "items/elevator_icon_long"},
    {20, "items/ladder"},
    {5, "items/fuelTankSmall"},
    {6, "items/fuelTankMedium"},
    {7, "items/fuelTankLarge"},
    {8, "items/fuelTankHuge"},
    {66, "items/fuelTankGigantic"},
    {67, "items/fuelTankColossal"},
    {9, "items/lantern_small"},
    {10, "items/lantern_medium"},
    {11, "items/lantern_large"},
    {12, "items/lantern_huge"},
    {68, "items/lantern_Gigantic"},
    {69, "items/lantern_Colossal"},
    {45, "items/Bag_small"},
    {46, "items/Bag_medium"},
    {47, "items/Bag_large"},
    {48, "items/Bag_huge"},
    {49, "items/Bag_Gigantic"},
    {50, "items/Bag_Colossal"},
    {29, "resources/gem_small"},
    {34, "resources/gem_large"},
    {30, "resources/gem_emerald_small"},
    {31, "resources/gem_ruby_Medium"},
    {32, "resources/gem_Saphire_Large"},
    {33, "resources/gem_Diamond_Large"},
    {35, "resources/copper_ore"},
    {36, "resources/tin_ore"},
    {37, "resources/iron_ore"},
    {38, "resources/cobalt_ore"},
    {39, "resources/silver_ore"},
    {40, "resources/titanium_ore"},
    {41, "resources/auroralite_ore"},
    {42, "resources/incediolite_ore"},
    {74, "resources/horrorlite_ore"},
    {76, "resources/royalite_ore"},
    {75, "resources/mytholite_ore"},
    {78, "resources/Deathium_ore"},
    {77, "resources/toxium_ore"},
    {79, "resources/infernalite_ore"},
    {43, "resources/gold_small"},
    {44, "resources/gold_small"},
    {27, "items/oil"},
    {28, "items/fuel"},
    {51, "items/fuel"},
    {52, "items/blueprint"},
    {53, "items/blueprint"},
    {54, "items/blueprint"},
    {55, "items/blueprint"},
    {56, "items/blueprint"},
    {57, "items/blueprint"},
    {58, "items/blueprint"},
    {59, "items/blueprint"},
    {60, "items/blueprint"},
    {61, "items/blueprint"},
    {62, "items/blueprint"},
    {63, "items/blueprint"},
    };
    for (const auto& t : kTex) itemTextures[t.index] = content.Load<xna::Texture2D>(t.path);
    for (int i = 1; i < 80; i++)
        if (!itemTextures[i]) return false;
    return true;
}

}  // namespace x360
