#include "world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "mine_layers.h"

namespace mdd {

namespace {
const int kTeleporterDepths[5] = {FIRST_TELEPORTER_DEPTH, BARRIER2_DEPTH + 50, 900, 1200, 1430};
const Cell kTeleporterGoDownCell = {17, 721};

// Mine maps from World.NewWorldCoroutine (top line first). Characters: ' ' Empty, '#' Dirt, '@' Rock, '=' Grass
// (invulnerable stone), 'H' Ladder, '*' Emerald, '1'..'5' tutorial triggers.
const char* const kFirstMineEntrance[] = {
    "==================   =",
    "####=############    =",
    "*5  =4       ##   ===#",
    "===H=H=    =2 #1 =# ##",
    "##=H=H=3  =======#===#",
    "##=H H====############",
    "##====################",
};
const char* const kLaterMineEntrance[] = {
    "=   =",
    "#   #",
    "#===#",
};
const char* const kFinale[] = {
    "###==============####",
    "###=            =####",
    "###=            =####",
    "###=            =####",
    "###=            =####",
    "###=            ===##",
    "###=               ##",
    "###=               ##",
    "###=               ##",
    "###=               ##",
    "###=               ##",
};

// UnityEngine.RectInt: the entrance bounds are built through its setters, whose clamping is reproduced here.
struct RectInt {
    int x = 0, y = 0, w = 0, h = 0;
    int xMin() const { return x < x + w ? x : x + w; }
    int yMin() const { return y < y + h ? y : y + h; }
    int xMax() const { return x > x + w ? x : x + w; }
    int yMax() const { return y > y + h ? y : y + h; }
    void setXMin(int v) { int oldxmax = xMax(); x = v; w = oldxmax - x; }
    void setYMin(int v) { int oldymax = yMax(); y = v; h = oldymax - y; }
    void setXMax(int v) { w = v - x; }
    void setYMax(int v) { h = v - y; }
    bool Contains(int px, int py) const { return px >= xMin() && py >= yMin() && px < xMax() && py < yMax(); }
};

int entrance_char(char c) {
    switch (c) {
    case ' ': return 0;
    case '#': return 2;
    case '@': return 6;
    case '=': return 3;
    case 'H': return 7;
    case '*': return 132;
    case '1': return 13;
    case '2': return 16;
    case '3': return 14;
    case '4': return 17;
    case '5': return 15;
    default: return -1;
    }
}
} // namespace

World::World()
    : seed(0), mineType(MINE_ORIGINAL), endGameObjectIndex(0), onCellChanged(0), onCellChangedCtx(0),
      ownBlueprint1_(5, 0), ownBlueprint2_(5, 0) {
    memset(tileData, 0, sizeof tileData);
    memset(tileDamage, 0, sizeof tileDamage);
    blueprint1Indexes = &ownBlueprint1_;
    blueprint2Indexes = &ownBlueprint2_;
}

// ---- generation ----
static void create_mine_entrance(uint8_t* tileData, const char* const* lines, int nLines, RectInt* bounds) {
    const char* text = lines[0];
    const char* hit = strstr(text, "=   =");
    int num = (int)(hit - text);
    int num2 = 48 - (num + 1);
    RectInt b;
    b.setXMin(num2);
    b.setYMax(1449);
    b.setXMax(b.xMin());
    b.setYMin(b.yMax());
    int length = (int)strlen(text);
    int num3 = 1449;
    for (int line = 0; line < nLines; line++) {
        text = lines[line];
        int m = b.xMin() + length;
        b.setXMax(b.xMax() > m ? b.xMax() : m);
        b.setYMin(b.yMin() < num3 ? b.yMin() : num3);
        for (int i = 0; i < length; i++) {
            int v = entrance_char(text[i]);
            if (v < 0) { game_error("invalid mine opening description: %c", text[i]); continue; }
            tileData[num2 + i + 64 * num3] = (uint8_t)v;
        }
        num3--;
    }
    *bounds = b;
}

void World::NewWorld(DotNetRandom& rnd, int32_t newSeed, int32_t type, bool isFirstMine) {
    seed = newSeed;
    mineType = type;
    memset(tileDamage, 0, sizeof tileDamage);
    const bool flag = !g_rules.OriginalMineGeneration;
    for (int j = 0; j < 1449; j++) {
        tileData[j * 64] = 1;
        tileData[63 + j * 64] = 1;
        for (int k = 1; k < 63; k++) {
            float r = (float)rnd.NextDouble();
            uint8_t b = flag ? mine_layers_fetch_tile(1450 - j, r, type == MINE_CHALLENGING)
                             : mine_layers_fetch_tile_original(1450 - j, r);
            if (b == 6 && j > 0) {
                int num2 = k + (j - 1) * 64;
                if (tileData[num2] == 0) tileData[num2] = 2;
            }
            switch (b) {
            case 64:
            case 65: {
                int num6 = b == 64 ? 5 : 10;
                for (int num7 = j; num7 >= j - num6; num7--) {
                    if (num7 < 0) { game_error("world gen: fall trap below the world"); break; }
                    tileData[k + num7 * 64] = 5;
                }
                break;
            }
            case 66:
                for (int num8 = k; num8 >= k - 5; num8--)
                    if (num8 >= 1 && num8 < 63) tileData[num8 + j * 64] = 32;
                break;
            case 67: {
                int num3 = k % 2 == 0 ? 5 : 8;
                for (int num4 = j; num4 >= j - 10; num4--)
                    if (num4 >= 1 && num4 < 1449)
                        for (int num5 = k; num5 >= k - num3; num5--)
                            if (num5 >= 1 && num5 < 63) tileData[num5 + num4 * 64] = 0;
                break;
            }
            default:
                tileData[k + j * 64] = b;
                break;
            }
        }
    }
    for (int l = 1; l < 63; l++) {
        tileData[l + 64 * (1450 - (1 + BARRIER1_DEPTH))] = 10;
        tileData[l + 64 * (1450 - (1 + BARRIER2_DEPTH))] = 11;
    }
    for (int t = 0; t < 5; t++) {
        int num10 = 32 + (1450 - kTeleporterDepths[t]) * 64;
        tileData[num10] = 12;
        tileData[-1 + num10 - 64] = 3;
        tileData[num10 - 64] = 3;
        tileData[1 + num10 - 64] = 3;
        tileData[-1 + num10] = 2;
        tileData[1 + num10] = 2;
        tileData[-1 + num10 + 64] = 3;
        tileData[num10 + 64] = 3;
        tileData[1 + num10 + 64] = 3;
    }
    for (int n = 1; n < 63; n++) tileData[n + 64] = 3;
    for (int n = 1; n < 63; n++) tileData[n] = 1;
    for (int n = 1; n < 63; n++) tileData[n + 92736] = (n < 48 || n > 50) ? 3 : 0;
    RectInt bounds;
    if (isFirstMine) create_mine_entrance(tileData, kFirstMineEntrance, 7, &bounds);
    else create_mine_entrance(tileData, kLaterMineEntrance, 3, &bounds);
    if (g_rules.ReturnTeleporter) tileData[CalculateIndexFromCell(kTeleporterGoDownCell.x, kTeleporterGoDownCell.y)] = 0;
    {
        const int nLines = (int)(sizeof kFinale / sizeof kFinale[0]);
        int length = (int)strlen(kFinale[0]);
        int num14 = 32 - length / 2;
        int num15 = 1 + nLines; // '\n' count of the original string minus one
        for (int line = 0; line < nLines; line++) {
            for (int i = 0; i < length; i++) {
                char c = kFinale[line][i];
                int v = c == ' ' ? 0 : c == '#' ? 2 : c == '@' ? 6 : c == '=' ? 3 : -1;
                if (v < 0) { game_error("invalid mine finale description: %c", c); continue; }
                tileData[num14 + i + 64 * num15] = (uint8_t)v;
            }
            num15--;
        }
    }
    std::vector<int32_t>& bp1 = *blueprint1Indexes;
    std::vector<int32_t>& bp2 = *blueprint2Indexes;
    for (int i = 0; i < 5; i++) {
        bp1[i] = -1;
        bp2[i] = -1;
    }
    if (isFirstMine) {
        for (int i = 0; i < 5; i++) {
            bool placed = false;
            while (!placed) {
                int num20 = rnd.Next(1, 62);
                int num21 = rnd.Next(2, BARRIER1_DEPTH - 1);
                int num22 = 1450 - num21;
                if (!bounds.Contains(num20, num22)) {
                    int num23 = num20 + num22 * 64;
                    uint8_t b3 = tileData[num23];
                    if (b3 != 10 && b3 != 11 && b3 != 8) {
                        tileData[num23] = 8;
                        bp1[i] = num23;
                        placed = true;
                    }
                }
            }
        }
        for (int i = 0; i < 5; i++) {
            bool placed = false;
            while (!placed) {
                int num25 = rnd.Next(1, 62);
                int num26 = rnd.Next(BARRIER1_DEPTH + 100, BARRIER2_DEPTH - 150);
                int num28 = num25 + (1450 - num26) * 64;
                uint8_t b4 = tileData[num28];
                if (b4 != 10 && b4 != 11 && b4 != 9 && b4 != 12) {
                    tileData[num28] = 9;
                    bp2[i] = num28;
                    placed = true;
                }
            }
        }
    }
}

bool World::Load(SessionStorage& ss) {
    if (ss.worldTileData.size() != (size_t)WORLD_CELLS) { game_error("Session storage load: invalid world data size"); return false; }
    if (ss.worldTileDamage.size() != (size_t)WORLD_CELLS) {
        game_error("Session storage load: invalid world damage data size");
        return false;
    }
    seed = ss.rndSeed;
    endGameObjectIndex = ss.completionCount;
    uint8_t* d = &ss.worldTileData[0];
    int num = CalculateIndexFromCell(-32, CalculateCellYFromDepth(BARRIER1_DEPTH - 1));
    int num2 = CalculateIndexFromCell(31, CalculateCellYFromDepth(1));
    for (int i = num; i < num2; i++)
        if (d[i] == 10) d[i] = 8;
    int num3 = CalculateIndexFromCell(-32, CalculateCellYFromDepth(BARRIER2_DEPTH - 1));
    int num4 = CalculateIndexFromCell(31, CalculateCellYFromDepth(BARRIER1_DEPTH + 2));
    for (int j = num3; j < num4; j++)
        if (d[j] == 11) d[j] = 9;
    for (int t = 0; t < 5; t++) {
        int num6 = 32 + (1450 - kTeleporterDepths[t]) * 64;
        d[num6] = 12;
        for (int dx = -1; dx <= 1; dx++) {
            int idx = dx + num6 + 64;
            if (d[idx] == 0 || d[idx] == 2) d[idx] = 3; // PlaceInvulnerableRock
        }
    }
    if (ss.mineType == MINE_XMAS2020)
        for (int l = 0; l < WORLD_CELLS; l++)
            if (d[l] == 32) d[l] = 2;
    if (ss.lunarNewYear2021CoinsCreated) {
        for (int m = 0; m < WORLD_CELLS; m++) {
            if (d[m] == TILE_LNY2021_COIN_DIRT) d[m] = 2;
            else if (d[m] == TILE_LNY2021_COIN_EMPTY) d[m] = 0;
        }
        ss.lunarNewYear2021CoinsCreated = false;
    }
    for (int n = 0; n < 1449; n++) {
        d[n * 64] = 1;
        d[63 + n * 64] = 1;
    }
    d[CalculateIndexFromCell(16, 724)] = 0;
    memcpy(tileData, d, WORLD_CELLS);
    memcpy(tileDamage, &ss.worldTileDamage[0], sizeof tileDamage);
    blueprint1Indexes = &ss.blueprint1Indexes;
    blueprint2Indexes = &ss.blueprint2Indexes;
    mineType = ss.mineType;
    return true;
}

void World::Save(SessionStorage& ss) const {
    ss.worldTileDamage.assign(tileDamage, tileDamage + WORLD_CELLS);
    ss.worldTileData.assign(tileData, tileData + WORLD_CELLS);
    ss.mineType = mineType;
}

// ---- cells ----
int World::CalculateIndexFromCell(int x, int y) {
    int num = x + 32, num2 = y + 725;
    if (num >= 0 && num < 64 && num2 >= 0 && num2 < 1450) return num + num2 * 64;
    return -1;
}

Cell World::CalculateCellAtPosition(float x, float y) {
    Cell c = {(int)floorf(x), (int)floorf(y)};
    return c;
}

bool World::ClampCellAreaToWorld(Cell& min, Cell& max) {
    if (min.x >= 32 || min.y >= 725 || max.x < -32 || max.y < -725) return false;
    min.x = min.x > -32 ? min.x : -32;
    min.y = min.y > -725 ? min.y : -725;
    max.x = max.x < 31 ? max.x : 31;
    max.y = max.y < 724 ? max.y : 724;
    return true;
}

bool World::IsSolidAtCell(int x, int y) const {
    if (x <= -32) return true;
    if (x >= 31) return true;
    int num = CalculateIndexFromCell(x, y);
    if (num == -1) return false;
    return tile_byte_is_solid(tileData[num]);
}

bool World::IsSolidAtPosition(float x, float y) const {
    Cell c = CalculateCellAtPosition(x, y);
    return IsSolidAtCell(c.x, c.y);
}

bool World::IsSolidForPlayerInCellArea(Cell min, Cell max) const {
    if (min.x <= -32) return true;
    if (max.x >= 31) return true;
    if (!ClampCellAreaToWorld(min, max)) return false;
    int num = CalculateIndexFromCell(min.x, min.y);
    int width = max.x - min.x + 1;
    int num2 = num;
    for (int i = min.y; i <= max.y; i++) {
        for (int j = num2; j < num2 + width; j++)
            if (tile_byte_is_solid(tileData[j])) return true;
        num2 += 64;
    }
    return false;
}

bool World::IsTouchingSolidForPlayer(float minX, float minY, float maxX, float maxY) const {
    return IsSolidForPlayerInCellArea(CalculateCellAtPosition(minX, minY), CalculateCellAtPosition(maxX, maxY));
}

bool World::IsTouchingSolidForPlayerByCenterAndSize(float ox, float oy, float sx, float sy) const {
    float hx = sx * 0.5f, hy = sy * 0.5f;
    return IsTouchingSolidForPlayer(ox - hx, oy - hy, ox + hx, oy + hy);
}

uint8_t World::CalculateTileAtCell(int x, int y) const {
    int num = CalculateIndexFromCell(x, y);
    if (num == -1) return TILE_EMPTY;
    return tile_type_from_byte(tileData[num]);
}

uint8_t World::CalculateTileAtPosition(float x, float y) const {
    Cell c = CalculateCellAtPosition(x, y);
    return CalculateTileAtCell(c.x, c.y);
}

int World::CalculateSolidPercentage(Cell min, Cell max) const {
    int num = 0;
    if (!ClampCellAreaToWorld(min, max)) return 0;
    int area = (max.x - min.x + 1) * (max.y - min.y + 1);
    for (int i = min.y; i <= max.y; i++) {
        int num2 = CalculateIndexFromCell(min.x, i), num3 = CalculateIndexFromCell(max.x, i);
        for (int j = num2; j <= num3; j++)
            if (tile_byte_is_solid(tileData[j])) num++;
    }
    return area != 0 ? num * 100 / area : 0;
}

void World::CalculateRemainingResources(int out[RESOURCE_COUNT]) const {
    for (int i = 0; i < RESOURCE_COUNT; i++) out[i] = 0;
    for (int i = 0; i < WORLD_CELLS; i++) {
        uint8_t b = tileData[i];
        if (tile_byte_is_resource(b)) {
            int r = b - 128;
            if (r < RESOURCE_COUNT) out[r]++;
            else game_error("CalculateRemainingResources: resource %d out of range", r);
        }
    }
}

// ---- changes ----
DigResult World::DigCell(int x, int y, int damageAmount, float damagePerSecond, bool canDigRock, int playerDepth,
                         TileData* dugTile) {
    int num = CalculateIndexFromCell(x, y);
    if (num == -1) {
        *dugTile = tile_data_from_byte(TILE_EMPTY);
        return DIG_NOTHING;
    }
    *dugTile = tile_data_from_byte(tileData[num]);
    if ((canDigRock && (dugTile->type == TILE_ROCK || dugTile->type == TILE_ROCK_ROUND)) ||
        tile_can_dig(dugTile->type, damagePerSecond)) {
        tileDamage[num] += damageAmount;
        int maxDamage = tile_max_damage(dugTile->type, dugTile->resource, playerDepth);
        if (tileDamage[num] >= maxDamage) {
            SetTile(x, y, TILE_EMPTY);
            return DIG_COMPLETED;
        }
        changed(num);
        return DIG_DIGGING;
    }
    return DIG_NOTHING;
}

void World::SetTile(int x, int y, uint8_t tt) {
    int num = CalculateIndexFromCell(x, y);
    if (num == -1) return;
    if (tileData[num] == TILE_RESERVE_ROCK_ROUND_SPACE) return; // Debug.LogError "Stomping reserved cell"
    tileData[num] = tt;
    tileDamage[num] = 0;
    changed(num);
}

void World::SetTileArea(Cell min, Cell max, uint8_t tt) {
    if (!ClampCellAreaToWorld(min, max)) return;
    for (int i = min.y; i <= max.y; i++) {
        int num = CalculateIndexFromCell(min.x, i);
        for (int j = min.x; j <= max.x; j++, num++) {
            tileData[num] = tt;
            tileDamage[num] = 0;
        }
    }
    for (int k = min.y; k <= max.y; k++) {
        int num2 = CalculateIndexFromCell(min.x, k);
        for (int l = min.x; l <= max.x; l++, num2++) changed(num2);
    }
}

bool World::CanBuildLadder(float px, float py) const {
    Cell c = CalculateCellAtPosition(px, py);
    if (CalculateIndexFromCell(c.x, c.y) == -1) return false;
    if (!IsSolidAtCell(c.x, c.y - 1) && CalculateTileAtCell(c.x, c.y - 1) != TILE_LADDER) return false;
    return IsEmpty(c.x, c.y);
}

bool World::BuildLadder(float px, float py) {
    Cell c = CalculateCellAtPosition(px, py);
    int num = CalculateIndexFromCell(c.x, c.y);
    if (num == -1) { game_error("build ladder: out of bounds failure"); return false; }
    if (!CanBuildLadder(px, py)) { game_error("build ladder: failed as cell is not empty"); return false; }
    tileData[num] = TILE_LADDER;
    tileDamage[num] = 0;
    changed(num);
    return true;
}

bool World::CanBuildLift(int x, int y, const LiftState* lifts, int nLifts, int* tileIndex) const {
    int depth = CalculateDepthOfCellY(y);
    if (depth <= 3 || depth >= LIFT_NO_BUILD_DEPTH) {
        *tileIndex = -1;
        return false;
    }
    *tileIndex = CalculateIndexFromCell(x, y);
    if (*tileIndex == -1) return false;
    if (!g_rules.LiftsCanBeBesideEachOther) {
        for (int i = 0; i < nLifts; i++) {
            const CellCoord& top = lifts[i].topCellLoc;
            if (abs(top.x - x) > 1) continue;
            const CellCoord& bottom = lifts[i].bottomCellLoc;
            if (y < top.y + 2) {
                if (y > bottom.y) return false;
                if (y == bottom.y && bottom.y == top.y) return false;
            }
        }
    }
    return IsEmpty(x, y);
}

bool World::IsTouchingLift(int x, int y, const LiftState* lifts, int nLifts) {
    for (int i = 0; i < nLifts; i++)
        if (lifts[i].topCellLoc.x == x && y >= lifts[i].bottomCellLoc.y && y <= lifts[i].topCellLoc.y) return true;
    return false;
}

bool World::IsTouchingOrDirectlyUnderLift(int x, int y, const LiftState* lifts, int nLifts) {
    for (int i = 0; i < nLifts; i++)
        if (lifts[i].topCellLoc.x == x && y >= lifts[i].bottomCellLoc.y - 1 && y <= lifts[i].topCellLoc.y) return true;
    return false;
}

void World::TouchFakeDirt(float px, float py) {
    Cell c = CalculateCellAtPosition(px, py);
    int num = CalculateIndexFromCell(c.x, c.y);
    if (num != -1 && tileData[num] == TILE_FAKE_DIRT) {
        tileData[num] = 0;
        changed(num);
    }
}

void World::ClearReservedCell(int x, int y) {
    int num = CalculateIndexFromCell(x, y);
    if (num != -1 && tileData[num] == TILE_RESERVE_ROCK_ROUND_SPACE) {
        tileData[num] = 0;
        tileDamage[num] = 0;
        changed(num);
    }
}

void World::ClearTutorialTile(uint8_t tutorialTile) {
    if (!tile_is_tutorial(tutorialTile)) { game_error("ClearTutorialTile: invalid tile type"); return; }
    for (int i = 0; i < WORLD_CELLS; i++)
        if (tileData[i] == tutorialTile) tileData[i] = 0; // no view refresh in the original either
}

bool World::WillShopKeeperClearStones() const {
    bool flag = false, flag2 = false;
    for (int i = 1443; i < 1449; i++)
        for (int j = 28; j < 52; j++)
            if (j < 48 || j > 50) {
                uint8_t b = tileData[j + i * 64];
                if (b == 3) flag = true;
                else if (b == 15) flag2 = true;
            }
    return flag ? !flag2 : false;
}

std::vector<int> World::ClearTutorialStones() {
    std::vector<int> cleared;
    for (int i = 1443; i < 1449; i++)
        for (int j = 28; j < 52; j++)
            if (j < 48 || j > 50) {
                int num = j + i * 64;
                if (tileData[num] == 3) {
                    tileData[num] = 2;
                    cleared.push_back(num);
                    changed(num);
                }
            }
    return cleared;
}

// ---- presentation (World.CalculateTilesForIndex) ----
static bool is_dirt_of(uint8_t b) { return tile_presentation_is_dirt(tile_type_from_byte(b)); }

TileSet World::CalculateTilesForIndex(int dataIndex) const {
    TileSet result;
    if (dataIndex < 0 || dataIndex > WORLD_LAST_INDEX || tileData[dataIndex] == 1) {
        result.fill = TS_ERROR;
        return result;
    }
    uint8_t b = tileData[dataIndex];
    if (tile_is_tutorial(b)) b = 0;
    TileData td = tile_data_from_byte(b);
    bool hasPres = tile_has_presentation(td.type);
    bool flag = hasPres && tile_presentation_is_dirt(td.type);
    if (b == 0) {
        result.overdrawnBackground = true;
    } else if (hasPres) {
        if (flag) result.fill = TS_PRESENTATION;
        else result.overdrawnBackground = true;
        if (td.type == TILE_RESOURCE) {
            result.objKind = TS_RESOURCE;
            result.objArg = (uint8_t)td.resource;
        } else if (td.type == TILE_GRASS) {
            if (dataIndex < WORLD_LAST_INDEX - 64 && dataIndex >= 128) {
                if (dataIndex < 960 || (dataIndex % 64 < 48 && dataIndex > WORLD_LAST_INDEX - 448)) {
                    result.objKind = TS_STONE;
                    result.objArg = (uint8_t)(3 + 547 * dataIndex % 3);
                } else {
                    bool l = tileData[dataIndex - 1] == 3, r = tileData[dataIndex + 1] == 3;
                    result.objKind = TS_STONE;
                    result.objArg = (uint8_t)(l ? (r ? 1 : 2) : (!r ? 3 : 0));
                }
            }
        } else if (td.type == TILE_LADDER || td.type == TILE_ROCK_ROUND) {
            result.objAlwaysKind = TS_PRESENTATION;
            result.objAlwaysArg = td.type;
        } else {
            result.objKind = TS_PRESENTATION;
            result.objArg = td.type;
        }
        int num4 = tileDamage[dataIndex];
        if (num4 != 0) {
            int num5 = (int32_t)((uint32_t)seed + (uint32_t)dataIndex * 547u) % 7;
            if (num5 < 0) num5 = -num5;
            result.hasDamage = true;
            result.damageIndex = (uint8_t)num5;
            int depth = CalculateDepthOfCellY(CalculateCellFromIndex(dataIndex).y);
            int maxDamage = tile_max_damage(td.type, td.resource, depth);
            result.damageAlpha = (float)num4 / (float)maxDamage;
        }
    } else {
        result.fill = TS_ERROR;
        result.objKind = TS_ERROR;
    }
    if (td.type == TILE_BLUEPRINT_1 || td.type == TILE_BLUEPRINT_2) {
        const std::vector<int32_t>& bp = td.type == TILE_BLUEPRINT_1 ? *blueprint1Indexes : *blueprint2Indexes;
        int i = 0;
        while (i < 5 && bp[i] != dataIndex) i++;
        if (i == 5) i = 0;
        result.objAlwaysKind = td.type == TILE_BLUEPRINT_1 ? TS_BLUEPRINT1 : TS_BLUEPRINT2;
        result.objAlwaysArg = (uint8_t)i;
        result.objKind = TS_NONE;
    }
    if (dataIndex < WORLD_CELLS - 64) {
        int num6 = 0;
        bool flag3 = flag;
        if (flag3) num6++;
        bool flag4 = true, flag5 = true, flag6 = true;
        if (dataIndex + 64 < WORLD_CELLS) { flag4 = is_dirt_of(tileData[dataIndex + 64]); if (flag4) num6++; }
        if (dataIndex + 65 < WORLD_CELLS) { flag5 = is_dirt_of(tileData[dataIndex + 65]); if (flag5) num6++; }
        if (dataIndex + 1 < WORLD_CELLS) { flag6 = is_dirt_of(tileData[dataIndex + 1]); if (flag6) num6++; }
        switch (num6) {
        case 1:
            result.border = (flag3 || flag6) ? BORDER_CONVEX : BORDER_CONVEX_ROOF;
            if (!flag5) {
                if (flag4) result.borderFlipX = true;
                else if (!flag6 && flag3) result.borderFlipX = true;
            }
            break;
        case 3:
            result.border = (!flag5 || !flag4) ? BORDER_CONCAVE : BORDER_CONCAVE_ROOF;
            if (flag5) {
                if (!flag4) result.borderFlipX = true;
                else if (flag6 && !flag3) result.borderFlipX = true;
            }
            break;
        case 2:
            if (flag5 && flag4) result.border = BORDER_ROOF;
            else if (flag3 && flag6) result.border = BORDER_FLOOR;
            else if (flag3 && flag4) result.border = BORDER_WALL_LEFT;
            else if (flag6 && flag5) result.border = BORDER_WALL_RIGHT;
            else if (flag3 && flag5) { result.border = BORDER_DIAGONAL; result.borderFlipX = true; }
            else if (flag4 && flag6) result.border = BORDER_DIAGONAL;
            break;
        }
    }
    return result;
}

std::vector<int> World::FindTeleporterCellYs() const {
    std::vector<int> ys;
    for (int y = -725; y < 725; y++)
        if (CalculateTileAtCell(0, y) == TILE_TELEPORTER) ys.push_back(y);
    return ys;
}

} // namespace mdd
