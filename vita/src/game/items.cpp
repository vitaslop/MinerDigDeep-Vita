#include "items.h"

namespace mdd {

bool itemid_check(uint8_t type, bool hasRes, int32_t res, bool hasLevel, int32_t level, bool hasVar, int32_t var,
                  ItemID* out, const char** why) {
    ItemID id;
    id.type = type;
    *why = 0;
    if (type == ITEM_RESOURCE) {
        if (hasLevel || hasVar) *why = "item ID 'resource' must not have level or variation";
        else if (!hasRes) *why = "item ID 'resource' needs a resource";
        id.hasResource = true;
        id.resource = res;
    } else if (item_desc::DoesItemUseVariation(type)) {
        if (hasLevel || hasRes) *why = "item ID must not have level or resource";
        else if (!hasVar) *why = "item ID needs a variation";
        id.hasVariation = true;
        id.variation = var;
    } else if (item_desc::DoesItemUseLevel(type)) {
        if (hasVar || hasRes) *why = "item ID must not have variation or resource";
        else if (!hasLevel) *why = "item ID needs a level";
        id.hasLevel = true;
        id.level = level;
    } else if (hasVar || hasRes || hasLevel) {
        *why = "item ID must not have variation, level or resource";
    }
    if (*why) return false;
    *out = id;
    return true;
}

bool itemid_make(uint8_t type, bool hasRes, int32_t res, bool hasLevel, int32_t level, bool hasVar, int32_t var,
                 ItemID* out) {
    const char* why;
    if (itemid_check(type, hasRes, res, hasLevel, level, hasVar, var, out, &why)) return true;
    game_error("%s (type %d)", why, type);
    return false;
}

ItemID itemid_plain(uint8_t type) { ItemID id; itemid_make(type, false, 0, false, 0, false, 0, &id); return id; }
ItemID itemid_resource(int32_t r) { ItemID id; itemid_make(ITEM_RESOURCE, true, r, false, 0, false, 0, &id); return id; }
ItemID itemid_level(uint8_t type, int32_t level) {
    ItemID id; itemid_make(type, false, 0, true, level, false, 0, &id); return id;
}
ItemID itemid_variation(uint8_t type, int32_t v) {
    ItemID id; itemid_make(type, false, 0, false, 0, true, v, &id); return id;
}

namespace item_desc {

const int LightFuelCapacityByLevel[6] = {120000, 240000, 420000, 840000, 1500000, 2400000};
const float LightRadiusByLevel[6] = {2, 3, 4, 5, 6, 7};
const int PickAxeDamageByLevel[6] = {1, 5, 12, 18, 25, 37};
const int PickAxeMaxLevel = 5;
const int DrillFuelCapacityByLevel[6] = {5000, 10000, 15000, 20000, 30000, 40000};
const int BagCapacityByLevel[6] = {10, 20, 30, 50, 70, 120};
const int GrabHookLengthByLevel[6] = {3, 4, 5, 7, 10, 20};
const int LiftLengthByVariation[2] = {30, 100};
const int DrillDamagePerIntervalByLevel[6] = {8, 10, 12, 18, 25, 45};

static const int kDrill[6] = {35000, 100000, 500000, 1500000, 3500000, 10000000};
static const int kDrillFuelCap[6] = {20000, 70000, 375000, 1000000, 1500000, 5000000};
static const int kGrabHook[6] = {2500, 25000, 85000, 200000, 1000000, 2500000};
static const int kBag[6] = {1200, 10000, 50000, 100000, 700000, 3000000};
static const int kLight[6] = {750, 4500, 35000, 1000000, 3000000, 10000000};
static const int kPickAxe[6] = {500, 4000, 25000, 150000, 500000, 1500000};
static const int kLift[2] = {2000, 10000};

const int* item_level_values(uint8_t it, int* count) {
    *count = 6;
    switch (it) {
    case ITEM_DRILL: return kDrill;
    case ITEM_DRILL_FUEL_CAPACITY: return kDrillFuelCap;
    case ITEM_GRABHOOK: return kGrabHook;
    case ITEM_BAG: return kBag;
    case ITEM_LIGHT: return kLight;
    case ITEM_PICKAXE: return kPickAxe;
    case ITEM_LIFT: *count = 2; return kLift;
    default: *count = 0; return 0;
    }
}

void CalculateHammerAmount(int inventoryCount, int* hammerCount, int* hammerHealth) {
    int num = inventoryCount % 3;
    if (num == 0 && inventoryCount != 0) num = 3;
    *hammerHealth = num;
    *hammerCount = (inventoryCount + 3 - 1) / 3;
}

bool IsItemUsable(uint8_t it) { return it == ITEM_GRABHOOK || it == ITEM_LADDER || it == ITEM_LIFT; }
bool IsItemForDigging(uint8_t it) { return it == ITEM_PICKAXE || it == ITEM_DRILL || it == ITEM_HAMMER; }
// C#: (byte)(it - 11) <= 1
bool IsItemABlueprint(uint8_t it) { return (uint8_t)(it - 11) <= ITEM_PICKAXE; }

bool IsItemAStack(uint8_t it) {
    switch (it) {
    case ITEM_RESOURCE: case ITEM_LADDER: case ITEM_LIFT: case ITEM_BLUEPRINT1: case ITEM_BLUEPRINT2:
    case ITEM_PARACHUTE: case ITEM_LNY2021_COIN: case ITEM_HAMMER:
        return true;
    default:
        return false;
    }
}

bool CanItemBeSoldInShop(uint8_t it) {
    return it == ITEM_LADDER || it == ITEM_LIFT || it == ITEM_PARACHUTE || it == ITEM_HAMMER;
}

bool DoesItemUseLevel(uint8_t it) {
    return it == ITEM_BAG || it == ITEM_DRILL || it == ITEM_DRILL_FUEL_CAPACITY || it == ITEM_GRABHOOK ||
           it == ITEM_LIGHT || it == ITEM_PICKAXE;
}

int LevelLimit(uint8_t it) {
    switch (it) {
    case ITEM_PICKAXE: case ITEM_DRILL: case ITEM_DRILL_FUEL_CAPACITY: case ITEM_LIGHT: case ITEM_GRABHOOK:
    case ITEM_BAG:
        return 5;
    case ITEM_LIFT:
        return 1;
    default:
        return 0;
    }
}

bool DoesItemUseVariation(uint8_t it) { return it == ITEM_LIFT; }

int FetchItemSpaceUsed(const Item& item) {
    switch (item.id.type) {
    case ITEM_RESOURCE: case ITEM_LADDER: case ITEM_LIFT: case ITEM_PARACHUTE: case ITEM_LNY2021_COIN:
        return item.count;
    case ITEM_PICKAXE:
        return g_rules.TakesBagSpacePickaxe ? (item.count != 0 ? 1 : 0) : 0;
    case ITEM_DRILL:
        return g_rules.TakesBagSpaceDrill ? (item.count != 0 ? 1 : 0) : 0;
    case ITEM_GRABHOOK:
        return g_rules.TakesBagSpaceGrabhook ? (item.count != 0 ? 1 : 0) : 0;
    case ITEM_DRILL_FUEL_CAPACITY: case ITEM_DRILL_FUEL: case ITEM_LIGHT: case ITEM_LIGHT_FUEL: case ITEM_BAG:
    case ITEM_BLUEPRINT1: case ITEM_BLUEPRINT2: case ITEM_GRABHOOK_DIG_SUPPORT: case ITEM_DRILL_ROCK_DIG:
    case ITEM_PICKAXE_ROCK_DIG: case ITEM_HAMMER:
        return 0;
    default:
        game_error("Unknown item type: %d", item.id.type);
        return 0;
    }
}

static int ItemSellValue(int purchaseValue) { return purchaseValue * 2 / 3; }

bool SellMoneyValue(const ItemID& id, int* value) {
    if (id.type == ITEM_LADDER) { *value = ItemSellValue(LadderMoneyValue); return true; }
    if (id.type == ITEM_LIFT) {
        if (id.variation < 0 || id.variation > 1) { game_error("lift variation out of range"); *value = 0; return true; }
        *value = ItemSellValue(kLift[id.variation]);
        return true;
    }
    if (id.type == ITEM_PARACHUTE) { *value = 0; return true; }
    if (id.type == ITEM_HAMMER) { *value = ItemSellValue(HammerMoneyValue) / 3; return true; }
    return false;
}

float GetPickAxeDamagePerSecondByLevel(int level) { return (float)PickAxeDamageByLevel[level] / 0.5f; }
float GetDrillDamagePerSecondByLevel(int level) { return (float)DrillDamagePerIntervalByLevel[level] / 0.1f; }

int GetResourceValue(int32_t r) {
    static const int values[21] = {40, 100, 140, 400, 800, 1000, 1500, 4000, 6000, 7000, 10000,
                                   20000, 25000, 30000, 40000, 50000, 70000, 110000, 200000, 250000, 500000};
    if (r < 0 || r >= 21) { game_error("Unknown resource type: %d", r); return 0; } // Deathium has no value
    int num = values[r];
    return g_rules.HalfResourceValues ? num / 2 : num;
}

} // namespace item_desc
} // namespace mdd
