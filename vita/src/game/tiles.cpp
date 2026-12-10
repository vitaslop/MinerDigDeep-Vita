#include "tiles.h"

namespace mdd {

namespace {
struct TileDesc {
    bool canDig, isSolid;
    int damageTotal;
    float damagePerSecondThreshold;
    bool hasItem;
    uint8_t itemType;
};

// TileDescriptions static constructor (_tileDescs[129]; unlisted entries stay all-false/0).
struct TileDescTable {
    TileDesc d[129];
    TileDescTable() {
        for (int i = 0; i < 129; i++) d[i] = TileDesc{false, false, 0, 0.0f, false, 0};
        set(TILE_EMPTY, false, false);
        set(TILE_EDGE_OF_WORLD, false, true);
        set(TILE_DIRT, true, true, 1);
        set(TILE_GRASS, false, true);
        set(TILE_DIRT_STRONG, true, true, 1);
        set(TILE_FAKE_DIRT, true, false);
        set(TILE_ROCK, false, true);
        set(TILE_LADDER, false, false);
        set(TILE_BLUEPRINT_1, true, true, 1, 0.0f, ITEM_BLUEPRINT1);
        set(TILE_BLUEPRINT_2, true, true, 1, 0.0f, ITEM_BLUEPRINT2);
        set(TILE_BARRIER_1, true, true, 1, item_desc::GetPickAxeDamagePerSecondByLevel(2));
        set(TILE_BARRIER_2, true, true, 1, item_desc::GetDrillDamagePerSecondByLevel(2));
        set(TILE_TELEPORTER, false, false);
        set(TILE_RESOURCE, true, true, 1);
        set(TILE_ICE, false, true);
        set(TILE_LNY2021_COIN_EMPTY, true, true, 2, 0.0f, ITEM_LNY2021_COIN);
        set(TILE_LNY2021_COIN_DIRT, true, true, 10, 0.0f, ITEM_LNY2021_COIN);
        set(TILE_ROCK_ROUND, false, true);
        set(TILE_LIFT, false, false);
        set(TILE_RESERVE_ROCK_ROUND_SPACE, false, false);
    }
    void set(int t, bool canDig, bool solid, int dmg = 0, float dps = 0.0f, int item = -1) {
        d[t] = TileDesc{canDig, solid, dmg, dps, item >= 0, (uint8_t)(item >= 0 ? item : 0)};
    }
};

const TileDesc& desc(uint8_t t) {
    static TileDescTable table;
    static const TileDesc none = {false, false, 0, 0.0f, false, 0};
    return t <= 128 ? table.d[t] : none; // C# would index out of range for >128; never reached via bytes
}
} // namespace

bool tile_is_solid(uint8_t t) { return desc(t).isSolid; }
bool tile_byte_is_solid(uint8_t b) { return tile_is_solid(tile_type_from_byte(b)); }

bool tile_can_dig(uint8_t t, float damagePerSecond) {
    const TileDesc& d = desc(t);
    if (damagePerSecond < d.damagePerSecondThreshold) return false;
    return d.canDig;
}

bool tile_does_fall_when_dug_under(uint8_t t) { return t == TILE_ROCK || t == TILE_ROCK_ROUND || t == TILE_LADDER; }
bool tile_is_tutorial(uint8_t t) { return t >= 13 && t < 32; }

int tile_dirt_damage_by_depth(int playerDepth) {
    if (playerDepth >= 1000) return 150;
    if (playerDepth <= 17) return 2;
    int num = 3;
    for (int i = 100; playerDepth > i; i += 150) num *= 2;
    return num;
}

int tile_resource_damage(int32_t r) {
    static const int dmg[22] = {4, 5, 8, 8, 9, 6, 30, 45, 60, 50, 55, 80, 75, 60, 70, 125, 70, 90, 110, 80, 200, 100};
    if (r < 0 || r >= 22) { game_error("GetResourceDamage: unknown resource: %d", r); return 1; }
    return dmg[r];
}

int tile_max_damage(uint8_t t, int32_t resource, int playerDepth) {
    switch (t) {
    case TILE_DIRT: return tile_dirt_damage_by_depth(playerDepth);
    case TILE_DIRT_STRONG: return tile_dirt_damage_by_depth(playerDepth) * 3;
    case TILE_ROCK: return 1;
    case TILE_RESOURCE: return tile_resource_damage(resource);
    default: return desc(t).damageTotal;
    }
}

bool tile_item_given(const TileData& td, Item* out) {
    if (td.type == TILE_RESOURCE) {
        *out = make_item(itemid_resource(td.resource), 1);
        return true;
    }
    const TileDesc& d = desc(td.type);
    if (!d.hasItem) return false;
    *out = make_item(itemid_plain(d.itemType), 1);
    return true;
}

// TilePresentationData.asset: keyList 02 03 04 05 06 0c 0b 0a 09 08 07 80 21 22 23 24 3f with isDirt per entry.
bool tile_has_presentation(uint8_t t) {
    switch (t) {
    case 2: case 3: case 4: case 5: case 6: case 12: case 11: case 10: case 9: case 8: case 7: case 128:
    case 33: case 34: case 35: case 36: case 63:
        return true;
    default:
        return false;
    }
}

bool tile_presentation_is_dirt(uint8_t t) {
    switch (t) {
    case 2: case 3: case 4: case 5: case 6: case 11: case 10: case 9: case 8: case 128: case 34:
        return true;
    default:
        return false; // 12, 7, 33, 35, 36, 63 and every type without an entry
    }
}

} // namespace mdd
