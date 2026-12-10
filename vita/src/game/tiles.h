// Tile rules: port of decomp Granite/TileDescriptions.cs and World.TileData, plus tile presentation keys
// (TilePresentationData.asset keyList / isDirt) used by the border rule.
#pragma once
#include "game_types.h"
#include "items.h"

namespace mdd {

// World.TileData: a byte with bit 7 set is a resource (id = b - 128), else a TileType.
struct TileData {
    uint8_t type;      // TileType (TILE_RESOURCE for resources)
    bool hasResource;
    int32_t resource;  // valid when hasResource
};
inline bool tile_byte_is_resource(uint8_t b) { return (b & 0x80) != 0; }
inline uint8_t tile_type_from_byte(uint8_t b) { return tile_byte_is_resource(b) ? (uint8_t)TILE_RESOURCE : b; }
inline TileData tile_data_from_byte(uint8_t b) {
    TileData d;
    d.hasResource = tile_byte_is_resource(b);
    d.type = d.hasResource ? (uint8_t)TILE_RESOURCE : b;
    d.resource = d.hasResource ? (int32_t)(b - 128) : 0;
    return d;
}

bool tile_is_solid(uint8_t tileType);              // TileDescriptions.IsSolid (types > 128 -> false)
bool tile_byte_is_solid(uint8_t tileByte);         // World._tileDataSolid[b]
bool tile_can_dig(uint8_t tileType, float damagePerSecond);
bool tile_does_fall_when_dug_under(uint8_t tileType);
bool tile_is_tutorial(uint8_t tileType);
int tile_max_damage(uint8_t tileType, int32_t resource, int playerDepth); // TileDescriptions.GetMaxDamage
int tile_resource_damage(int32_t resource);
int tile_dirt_damage_by_depth(int playerDepth);
// TileDescriptions.GetItemGiven: false when the tile gives nothing.
bool tile_item_given(const TileData& td, Item* out);

// TilePresentationData: has a presentation entry (keyList) and its isDirt flag.
bool tile_has_presentation(uint8_t tileType);
bool tile_presentation_is_dirt(uint8_t tileType);

} // namespace mdd
