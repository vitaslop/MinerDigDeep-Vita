// Item tables of the 360 game (D360 Item.cs, Items.cs, ItemType.cs, ItemUse.cs): price/value, names, usage bits, tiers,
// lantern/fuel/bag capacities, dig rates, elevator and grab hook lengths, icon textures.
#pragma once
#include <string>
#include <xna/texture.h>

namespace xna { class ContentManager; }

namespace x360 {

// D360 Items enum (values are saved: keep the order).
enum class Items : int {
    None, DrillSlow, DrillMedium, DrillFast, DrillLaser, FuelTankSmall, FuelTankMedium, FuelTankLarge, FuelTankHuge,
    LanternSmall, LanternMedium, LanternLarge, LanternHuge, JackHammerSlow, JackHammerMedium, JackHammerFast, PickAxeSmall,
    PickAxeMedium, PickAxeLarge, PickAxeHuge, Ladder, ElevatorMachineShort, ElevatorMachineLong, GrabHookShort,
    GrabHookMedium, GrabHookLarge, GrabHookHuge, OilRefill, FuelRefill, GemSmall, GemEmerald, GemRuby, GemSaphire,
    GemDiamond, GemLarge, CopperOre, TinOre, IronOre, CobaltOre, SilverOre, TitaniumOre, AuroraliteOre, IncedioliteOre,
    GoldSmall, GoldLarge, BagSmall, BagMedium, BagLarge, BagHuge, BagGigantic, BagColossal, Teleporter, BluePrint_1_1,
    BluePrint_1_2, BluePrint_1_3, BluePrint_1_4, BluePrint_1_5, BluePrint_2_1, BluePrint_2_2, BluePrint_2_3,
    BluePrint_2_4, BluePrint_2_5, BluePrint_1, BluePrint_2, DrillGigantic, DrillColossal, FuelTankGigantic,
    FuelTankColossal, LanternGigantic, LanternColossal, PickAxeGigantic, PickAxeColossal, GrabHookGigantic,
    GrabHookColossal, HorrorliteOre, MytholiteOre, RoyaliteOre, ToxiumOre, DeathiumOre, InfernaliteOre, Count
};

enum class ItemType : int {
    Drill, FuelTank, Lantern, JackHammer, PickAxe, Ladder, Elevator, GrabHook, Refill, Resource, Bag, BluePrint, Teleporter
};

// ItemUse flags (an int bit set in Item::usage).
namespace ItemUse {
enum : int { AlwaysEquipped = 1, Resource = 2, Sellable = 4, Usable = 8, InstantUse = 0x10, Buildable = 0x20, CapacityAdd = 0x40 };
}

class Item {
public:
    static const int oilRefillAmount = 120000;
    static const int fuelRefillAmount = 5000;

    const xna::Texture2D* image = nullptr;
    int value = 0;
    std::string name;
    Items type = Items::None;
    int count = 1;
    std::string description;
    int usage = 0;  // ItemUse bits
    int level = 0;
    ItemType itemType = ItemType::Drill;
    // false for Items without a table entry (None, DeathiumOre): the C# ctor throws NotSupportedException there.
    bool valid = true;

    explicit Item(Items type);

    static float getLanternDistance(Items item);
    static int getLanternCapacity(Items item);
    static int getBagCapacity(Items item);
    static int getFuelCapacity(Items item);
    static float getPickDigRate(Items item);  // x1.5 in trial mode
    static float getDrillDigRate(Items item);
    static int getElevatorLength(Items item);
    static int getGrabHookLength(Items item);

    static const xna::Texture2D* itemTextures[128];
    static bool trialMode;  // Guide.IsTrialMode (K8 sets it; the port has no trial: false)
    // Item.LoadContent. Returns false if a texture of items 1..79 is missing (the C# throws "Texture has not been given.").
    static bool LoadContent(xna::ContentManager& content);
};

}  // namespace x360
