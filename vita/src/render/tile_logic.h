// Pure tile-presentation rules (no GL): ports of World.CalculateTilesForIndex pieces, see docs/REF_tiles.md section 3.
// Grid: 64 x 1450 bytes, row-major, row 0 = bottom; index = (cellX + 32) + (cellY + 725) * 64.
#pragma once
#include <stdint.h>
#include <stdlib.h>

namespace mdd_render {

const int GRID_W = 64;
const int GRID_H = 1450;
const int GRID_N = GRID_W * GRID_H;

enum Border { B_NONE, B_CONVEX, B_CONVEX_ROOF, B_CONCAVE, B_CONCAVE_ROOF, B_ROOF, B_FLOOR, B_WALL_LEFT, B_WALL_RIGHT, B_DIAGONAL };

// TilePresentationData isDirt: types 2-6, 8-11, 34 and every resource; everything else (Empty, Edge, Ladder, Teleporter, tutorial,
// Ice, LNY empty, RockRound, Lift, Reserve) is not dirt.
inline bool tile_is_dirt(uint8_t b) {
    if (b & 0x80) return true;
    return (b >= 2 && b <= 6) || (b >= 8 && b <= 11) || b == 34;
}

// Cells that show the cave background: everything that is not dirt except the EdgeOfWorld tile.
inline bool tile_draws_background(uint8_t b) { return b != 1 && !tile_is_dirt(b); }

// Marching-squares border of the 2x2 block {self, up (+64), up-right (+65), right (+1)}. Mirrors World.cs:957-1066.
inline Border border_for(const uint8_t* t, int idx, bool* flipX) {
    *flipX = false;
    if (idx < 0 || idx >= GRID_N - 64 || t[idx] == 1) return B_NONE;
    bool self = tile_is_dirt(t[idx]);
    int cnt = self ? 1 : 0;
    bool up = true, upRight = true, right = true;  // missing neighbours count as dirt
    if (idx + 64 < GRID_N) { up = tile_is_dirt(t[idx + 64]); if (up) cnt++; }
    if (idx + 65 < GRID_N) { upRight = tile_is_dirt(t[idx + 65]); if (upRight) cnt++; }
    if (idx + 1 < GRID_N) { right = tile_is_dirt(t[idx + 1]); if (right) cnt++; }
    Border b = B_NONE;
    switch (cnt) {
    case 1:
        b = (self || right) ? B_CONVEX : B_CONVEX_ROOF;
        if (!upRight) { if (up) *flipX = true; else if (!right && self) *flipX = true; }
        break;
    case 3:
        b = (!upRight || !up) ? B_CONCAVE : B_CONCAVE_ROOF;
        if (upRight) { if (!up) *flipX = true; else if (right && !self) *flipX = true; }
        break;
    case 2:
        if (upRight && up) b = B_ROOF;
        else if (self && right) b = B_FLOOR;
        else if (self && up) b = B_WALL_LEFT;
        else if (right && upRight) b = B_WALL_RIGHT;
        else if (self && upRight) { b = B_DIAGONAL; *flipX = true; }
        else if (up && right) b = B_DIAGONAL;
        break;
    }
    return b;
}

// Index into {under rocks_0, _1, _2, stone, stonealt, stone} for a Grass (invulnerable stone) cell.
inline int stone_variant(const uint8_t* t, int idx) {
    if (idx < 960 || ((idx % 64) < 48 && idx >= GRID_N - 7 * 64)) return 3 + (int)((547 * (long long)idx) % 3);
    bool l = idx > 0 && t[idx - 1] == 3, r = idx + 1 < GRID_N && t[idx + 1] == 3;
    if (l && r) return 1;
    if (l) return 2;
    if (r) return 0;
    return 3;
}

inline int damage_variant(int seed, int idx) { return abs((seed + idx * 547) % 7); }

} // namespace mdd_render
