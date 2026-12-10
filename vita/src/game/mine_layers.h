// World generation layer tables: verbatim port of decomp Granite/MineLayers.cs.
// `random` is the float the caller made from NextDouble(); thresholds compare (double)random like the C#.
#pragma once
#include <stdint.h>

namespace mdd {

uint8_t mine_layers_fetch_tile(int y, float random, bool generateCaves);
uint8_t mine_layers_fetch_tile_original(int y, float random);

} // namespace mdd
