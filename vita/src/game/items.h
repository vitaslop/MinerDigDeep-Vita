// Items: port of decomp Granite/{ItemID,Item,ItemDescriptions,ShopItem,PriceResource}.cs.
#pragma once
#include "game_types.h"

namespace mdd {

// ItemID: type + optional resource / level / variation (C# nullable ints). Equality compares all four.
struct ItemID {
    uint8_t type = ITEM_RESOURCE;
    bool hasResource = false, hasLevel = false, hasVariation = false;
    int32_t resource = 0, level = 0, variation = 0;

    bool operator==(const ItemID& o) const {
        return type == o.type && hasResource == o.hasResource && (!hasResource || resource == o.resource) &&
               hasLevel == o.hasLevel && (!hasLevel || level == o.level) && hasVariation == o.hasVariation &&
               (!hasVariation || variation == o.variation);
    }
    bool operator!=(const ItemID& o) const { return !(*this == o); }
};

// The ItemID constructor with its checks (C# throws -> game_error, returns false). itemid_check only reports.
bool itemid_check(uint8_t type, bool hasRes, int32_t res, bool hasLevel, int32_t level, bool hasVar, int32_t var,
                  ItemID* out, const char** why);
bool itemid_make(uint8_t type, bool hasRes, int32_t res, bool hasLevel, int32_t level, bool hasVar, int32_t var,
                 ItemID* out);
ItemID itemid_plain(uint8_t type);              // new ItemID(it)
ItemID itemid_resource(int32_t resource);       // new ItemID(Resources r)
ItemID itemid_level(uint8_t type, int32_t level);
ItemID itemid_variation(uint8_t type, int32_t variation);

struct Item {
    ItemID id;
    int32_t count = 0;
};
inline Item make_item(const ItemID& id, int32_t count) { Item i; i.id = id; i.count = count; return i; }

struct PriceResource {
    int32_t count;
    int32_t resource;
};

struct ShopItem {
    Item item;
    int32_t value = 0;
    // The original never sets price resources in FetchItems; kept for completeness (0 = null).
    const PriceResource* priceResources = 0;
    int priceResourceCount = 0;
};

// ItemDescriptions.cs
namespace item_desc {
enum { BlueprintCount = 5, BlueprintGatesItemLevel = 2, HammerHitsPerHammer = 3, LadderMoneyValue = 75,
       ParachuteMoneyValue = 20000, HammerMoneyValue = 500000, DrillFuelUsedPerInterval = 10 };
static const float HammerSwingTime = 1.0f, PickSwingTime = 0.5f, DrillDigTimeInterval = 0.1f;
extern const int LightFuelCapacityByLevel[6];
extern const float LightRadiusByLevel[6];
extern const int PickAxeDamageByLevel[6];
extern const int PickAxeMaxLevel;
extern const int DrillFuelCapacityByLevel[6];
extern const int BagCapacityByLevel[6];
extern const int GrabHookLengthByLevel[6];
extern const int LiftLengthByVariation[2];
extern const int DrillDamagePerIntervalByLevel[6];

// ItemLevelValues[it]: price per level (Drill, DrillFuelCapacity, GrabHook, Bag, Light, PickAxe: 6; Lift: 2).
// Returns null (count 0) for types without an entry (C# KeyNotFoundException).
const int* item_level_values(uint8_t it, int* count);

void CalculateHammerAmount(int inventoryCount, int* hammerCount, int* hammerHealth);
bool IsItemUsable(uint8_t it);
bool IsItemForDigging(uint8_t it);
bool IsItemABlueprint(uint8_t it);
bool IsItemAStack(uint8_t it);
bool CanItemBeSoldInShop(uint8_t it);
bool DoesItemUseLevel(uint8_t it);
int LevelLimit(uint8_t it);
bool DoesItemUseVariation(uint8_t it);
int FetchItemSpaceUsed(const Item& item);           // unknown type -> game_error, 0
bool SellMoneyValue(const ItemID& id, int* value);   // false = C# null
float GetPickAxeDamagePerSecondByLevel(int level);
float GetDrillDamagePerSecondByLevel(int level);
int GetResourceValue(int32_t r);                     // honours g_rules.HalfResourceValues; Deathium -> game_error, 0
} // namespace item_desc

} // namespace mdd
