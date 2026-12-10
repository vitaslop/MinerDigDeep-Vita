// Save game state: port of decomp Granite/SessionStorage.cs (+ CellCoordinate, LiftState, CaveIn, MovingTile*,
// LegacyFallingObjectState). Stream layout and version chain (0..19) are the original's; the writer always writes 19.
// docs/REF_save_audio_i18n.md sec. 2 describes the layout.
#pragma once
#include <string>
#include <vector>
#include "binio.h"
#include "items.h"

namespace mdd {

struct CellCoord {
    int32_t x = 0, y = 0;
};

struct LiftState {
    CellCoord topCellLoc, bottomCellLoc;
    int32_t maxLength = 0;
    float platformDepth = 0.0f;
    bool hasSeekPlatformDepth = false;
    float seekPlatformDepth = 0.0f;
};

struct CaveIn {
    CellCoord areaMin, areaMax;
};

// StartPlayTime is a C# TimeSpan: kept as ticks (100 ns). Streams store TotalSeconds as a double.
struct MovingTileFall {
    CellCoord reservedCell;
    uint8_t type = 0;
    CellCoord startCell;
    int64_t startPlayTimeTicks = 0;
    float initialFallSpeed = 0.0f;
};
struct MovingTileRoll {
    CellCoord reservedCell;
    uint8_t type = 0;
    CellCoord startCell, endCell;
    int64_t startPlayTimeTicks = 0;
};
struct MovingTileFallWarning {
    CellCoord reservedCell;
    uint8_t type = 0;
    CellCoord startCell;
    int64_t startPlayTimeTicks = 0;
};

enum { SESSION_VERSION_CURRENT = 19 };

struct SessionStorage {
    int32_t version = SESSION_VERSION_CURRENT;
    int32_t rndSeed = 0;
    CellCoord playerCell;
    int32_t money = 0;
    std::vector<Item> items;
    bool hasCurrentDigItem = false;
    uint8_t currentDigItem = 0;            // ItemType
    bool hasCurrentItem = false;
    ItemID currentItem;
    bool currentItemEnabled = false;
    bool hasGiantCrystal = false;
    std::vector<uint8_t> worldTileData;    // 92800 when valid (checked by world_load)
    std::vector<int32_t> worldTileDamage;
    std::vector<LiftState> liftStates;
    std::vector<CaveIn> caveIns;
    int32_t resourceSoldCounts[RESOURCE_COUNT] = {};
    int64_t lastPlayedBinary = 0;          // DateTime.ToBinary form (see datetime_* helpers)
    int64_t totalPlayTimeTicks = 0;
    int64_t totalMoneyEarned = 0;
    int32_t completionCount = 0;
    std::vector<int32_t> blueprint1Indexes = std::vector<int32_t>(5, -1);
    std::vector<int32_t> blueprint2Indexes = std::vector<int32_t>(5, -1);
    bool hasLastTeleporterLocation = false;
    CellCoord lastTeleporterLocation;
    int32_t mineType = MINE_ORIGINAL;
    float caveInRandomCountdown = 0.0f;
    bool usingParachute = false;
    int32_t resourceRedeemedCount[RESOURCE_COUNT] = {};
    bool lunarNewYear2021CoinsCreated = false;
    std::vector<MovingTileFall> movingTileFalls;
    std::vector<MovingTileRoll> movingTileRolls;
    std::vector<MovingTileFallWarning> movingTileFallWarnings;

    // SessionStorage.Reset(): leaves playerCell, currentItemEnabled, world arrays, completionCount and the
    // blueprint arrays untouched, exactly like the original (old-version loads keep the previous values).
    void reset();
};

// SessionStorage.WriteToStream (uncompressed BinaryWriter stream).
void session_write(const SessionStorage& ss, ByteWriter& w);
// SessionStorage.ReadFromStream into an existing object (calls reset() first). False + *err on what the C# would
// throw for (end of stream, bad ItemID, oversize arrays, NaN times).
bool session_read(SessionStorage& ss, const uint8_t* data, size_t size, std::string* err);

// DateTime helpers. ToBinary of a UTC DateTime = ticks | 1<<62.
int64_t datetime_utc_to_binary(int64_t utcTicks);
// Ticks of a DateTime.FromBinary(...).ToUniversalTime(); local/unspecified kinds are treated as UTC (the game
// writes UTC only).
int64_t datetime_binary_to_utc_ticks(int64_t binary);
// TimeSpan.TotalSeconds / TimeSpan.FromSeconds as in Mono (.NET Framework): FromSeconds rounds to milliseconds.
double timespan_total_seconds(int64_t ticks);
bool timespan_from_seconds(double seconds, int64_t* ticks);

// Summary blob of table c (GameController.InternalSaveGameAsync): u8 1, i64 lastPlayed, i64 playTicks,
// i64 moneyEarned, i32 mineType. Version 0 summaries have no mine type (-> Original).
struct SaveSummary {
    int64_t lastPlayedBinary = 0, totalPlayTimeTicks = 0, totalMoneyEarned = 0;
    int32_t mineType = MINE_ORIGINAL;
};
void summary_from_session(const SessionStorage& ss, SaveSummary* out);
void summary_write(const SaveSummary& s, ByteWriter& w);
bool summary_read(const uint8_t* data, size_t size, SaveSummary* out);

} // namespace mdd
