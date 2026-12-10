#include "session_storage.h"
#include <math.h>
#include <stdio.h>

namespace mdd {

void SessionStorage::reset() {
    version = SESSION_VERSION_CURRENT;
    rndSeed = 0;
    money = 0;
    items.clear();
    hasCurrentDigItem = false;
    currentDigItem = 0;
    hasCurrentItem = false;
    currentItem = ItemID();
    hasGiantCrystal = false;
    liftStates.clear();
    caveIns.clear();
    for (int i = 0; i < RESOURCE_COUNT; i++) resourceSoldCounts[i] = 0;
    lastPlayedBinary = 0; // new DateTime(0L)
    totalPlayTimeTicks = 0;
    totalMoneyEarned = 0;
    hasLastTeleporterLocation = false;
    mineType = MINE_ORIGINAL;
    caveInRandomCountdown = 0.0f;
    usingParachute = false;
    for (int i = 0; i < RESOURCE_COUNT; i++) resourceRedeemedCount[i] = 0;
    lunarNewYear2021CoinsCreated = false;
    movingTileFalls.clear();
    movingTileRolls.clear();
    movingTileFallWarnings.clear();
}

// ---- time helpers ----
static const uint64_t kTicksMask = 0x3FFFFFFFFFFFFFFFull;

int64_t datetime_utc_to_binary(int64_t utcTicks) { return (int64_t)((uint64_t)utcTicks | (1ull << 62)); }

int64_t datetime_binary_to_utc_ticks(int64_t binary) { return (int64_t)((uint64_t)binary & kTicksMask); }

double timespan_total_seconds(int64_t ticks) { return (double)ticks * (1.0 / 10000000.0); }

bool timespan_from_seconds(double value, int64_t* ticks) {
    if (isnan(value)) return false;
    double tmp = value * 1000;
    double millis = tmp + (value >= 0 ? 0.5 : -0.5);
    if (millis > (double)(INT64_MAX / 10000) || millis < (double)(INT64_MIN / 10000)) return false;
    *ticks = (int64_t)millis * 10000;
    return true;
}

// ---- writer ----
static void write_cell(ByteWriter& w, const CellCoord& c) { w.i32(c.x); w.i32(c.y); }

static void write_opt32(ByteWriter& w, bool has, int32_t v) {
    w.u8(has ? 1 : 0);
    w.i32(has ? v : 0);
}

static void write_itemid(ByteWriter& w, const ItemID& id) {
    w.i32(id.type);
    write_opt32(w, id.hasResource, id.resource);
    write_opt32(w, id.hasLevel, id.level);
    write_opt32(w, id.hasVariation, id.variation);
}

// FW: bulk copy on little-endian targets (same bytes as per-value writes): per-byte push_back cost a 28 ms save frame.
static void write_int_array(ByteWriter& w, const int32_t* v, size_t n) {
    w.i32((int32_t)n);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (n) w.bytes((const uint8_t*)v, n * sizeof(int32_t));
#else
    for (size_t i = 0; i < n; i++) w.i32(v[i]);
#endif
}

void session_write(const SessionStorage& ss, ByteWriter& w) {
    // GAME: the tile arrays are almost the whole save; reserve once so the buffer is not regrown while writing.
    w.buf.reserve(w.buf.size() + ss.worldTileData.size() + ss.worldTileDamage.size() * 4 + 8192);
    w.i32(SESSION_VERSION_CURRENT);
    w.i32(ss.rndSeed);
    write_cell(w, ss.playerCell);
    w.i32(ss.money);
    w.i32((int32_t)ss.items.size());
    for (size_t i = 0; i < ss.items.size(); i++) {
        write_itemid(w, ss.items[i].id);
        w.i32(ss.items[i].count);
    }
    // WriteItemType
    w.u8(ss.hasCurrentDigItem ? 1 : 0);
    w.i32(ss.hasCurrentDigItem ? (int32_t)ss.currentDigItem : 0);
    w.u8(ss.hasCurrentItem ? 1 : 0);
    write_itemid(w, ss.hasCurrentItem ? ss.currentItem : itemid_resource(RES_AURORALITE));
    w.boolean(ss.currentItemEnabled);
    w.boolean(ss.hasGiantCrystal);
    w.i32((int32_t)ss.worldTileData.size());
    if (!ss.worldTileData.empty()) w.bytes(&ss.worldTileData[0], ss.worldTileData.size());
    write_int_array(w, ss.worldTileDamage.empty() ? 0 : &ss.worldTileDamage[0], ss.worldTileDamage.size());
    w.i32((int32_t)ss.liftStates.size());
    for (size_t i = 0; i < ss.liftStates.size(); i++) {
        const LiftState& l = ss.liftStates[i];
        write_cell(w, l.topCellLoc);
        write_cell(w, l.bottomCellLoc);
        w.i32(l.maxLength);
        w.f32(l.platformDepth);
        w.u8(l.hasSeekPlatformDepth ? 1 : 0);
        w.f32(l.hasSeekPlatformDepth ? l.seekPlatformDepth : 0.0f);
    }
    w.i32((int32_t)ss.caveIns.size());
    for (size_t i = 0; i < ss.caveIns.size(); i++) {
        write_cell(w, ss.caveIns[i].areaMin);
        write_cell(w, ss.caveIns[i].areaMax);
    }
    w.i32((int32_t)ss.movingTileFalls.size());
    for (size_t i = 0; i < ss.movingTileFalls.size(); i++) {
        const MovingTileFall& f = ss.movingTileFalls[i];
        write_cell(w, f.reservedCell);
        w.u8(f.type);
        write_cell(w, f.startCell);
        w.f64(timespan_total_seconds(f.startPlayTimeTicks));
        w.f32(f.initialFallSpeed);
    }
    w.i32((int32_t)ss.movingTileRolls.size());
    for (size_t i = 0; i < ss.movingTileRolls.size(); i++) {
        const MovingTileRoll& r = ss.movingTileRolls[i];
        write_cell(w, r.reservedCell);
        w.u8(r.type);
        write_cell(w, r.startCell);
        write_cell(w, r.endCell);
        w.f64(timespan_total_seconds(r.startPlayTimeTicks));
    }
    w.i32((int32_t)ss.movingTileFallWarnings.size());
    for (size_t i = 0; i < ss.movingTileFallWarnings.size(); i++) {
        const MovingTileFallWarning& f = ss.movingTileFallWarnings[i];
        write_cell(w, f.reservedCell);
        w.u8(f.type);
        write_cell(w, f.startCell);
        w.f64(timespan_total_seconds(f.startPlayTimeTicks));
    }
    write_int_array(w, ss.resourceSoldCounts, RESOURCE_COUNT);
    w.i64(datetime_utc_to_binary(datetime_binary_to_utc_ticks(ss.lastPlayedBinary)));
    w.i64(ss.totalPlayTimeTicks);
    w.i64(ss.totalMoneyEarned);
    w.i32(ss.completionCount);
    write_int_array(w, ss.blueprint1Indexes.empty() ? 0 : &ss.blueprint1Indexes[0], ss.blueprint1Indexes.size());
    write_int_array(w, ss.blueprint2Indexes.empty() ? 0 : &ss.blueprint2Indexes[0], ss.blueprint2Indexes.size());
    w.u8(ss.hasLastTeleporterLocation ? 1 : 0);
    if (ss.hasLastTeleporterLocation) write_cell(w, ss.lastTeleporterLocation);
    w.i32(ss.mineType);
    w.f32(ss.caveInRandomCountdown);
    w.boolean(ss.usingParachute);
    write_int_array(w, ss.resourceRedeemedCount, RESOURCE_COUNT);
    w.boolean(ss.lunarNewYear2021CoinsCreated);
}

// ---- reader ----
namespace {
struct Reader {
    ByteReader r;
    std::string* err;
    bool failed;
    Reader(const uint8_t* d, size_t n, std::string* e) : r(d, n), err(e), failed(false) {}
    bool fail(const char* msg) {
        if (!failed && err) *err = msg;
        failed = true;
        return false;
    }
    bool ok() {
        if (r.eof) return fail("end of stream");
        return !failed;
    }
    CellCoord cell() { CellCoord c; c.x = r.i32(); c.y = r.i32(); return c; }
    bool opt32(int32_t* v) { bool has = r.u8() != 0; *v = r.i32(); return has; }
    bool itemid(ItemID* out) {
        uint8_t type = (uint8_t)r.i32();
        int32_t res, lvl, var;
        bool hr = opt32(&res), hl = opt32(&lvl), hv = opt32(&var);
        if (r.eof) return fail("end of stream");
        const char* why;
        if (!itemid_check(type, hr, res, hl, lvl, hv, var, out, &why)) return fail(why);
        return true;
    }
    bool count(int32_t* n) {
        *n = r.i32();
        if (r.eof) return fail("end of stream");
        if (*n < 0) return fail("negative count");
        if ((size_t)*n > r.n) return fail("count larger than the stream"); // C# would hit EndOfStream
        return true;
    }
    bool int_array(std::vector<int32_t>& v) {
        int32_t n;
        if (!count(&n)) return false;
        v.resize(n);
        for (int32_t i = 0; i < n; i++) v[i] = r.i32();
        return ok();
    }
    bool seconds(int64_t* ticks) {
        double s = r.f64();
        if (!timespan_from_seconds(s, ticks)) return fail("invalid TimeSpan seconds");
        return true;
    }
};
} // namespace

bool session_read(SessionStorage& ss, const uint8_t* data, size_t size, std::string* err) {
    Reader R(data, size, err);
    ByteReader& r = R.r;
    ss.reset();
    ss.version = r.i32();
    ss.rndSeed = r.i32();
    ss.playerCell = R.cell();
    ss.money = r.i32();
    const int32_t version = ss.version;
    int32_t num;
    if (!R.count(&num)) return false;
    ss.items.clear();
    for (int32_t i = 0; i < num; i++) {
        Item item;
        if (version >= 8) {
            if (!R.itemid(&item.id)) return false;
            item.count = r.i32();
        } else {
            uint8_t type = (uint8_t)r.i32();
            int32_t resource = r.i32();
            item.count = r.i32();
            int32_t value = r.i32();
            if (!R.ok()) return false;
            const char* why;
            bool good;
            if (type == ITEM_RESOURCE) good = itemid_check(type, true, resource, false, 0, false, 0, &item.id, &why);
            else if (type == ITEM_LIFT) good = itemid_check(type, false, 0, false, 0, true, value, &item.id, &why);
            else if (item_desc::DoesItemUseLevel(type))
                good = itemid_check(type, false, 0, true, value, false, 0, &item.id, &why);
            else good = itemid_check(type, false, 0, false, 0, false, 0, &item.id, &why);
            if (!good) return R.fail(why);
        }
        ss.items.push_back(item);
    }
    bool flag = r.boolean();
    uint8_t digType = (uint8_t)r.i32();
    ss.hasCurrentDigItem = flag;
    ss.currentDigItem = flag ? digType : 0;
    flag = r.boolean();
    if (version < 9) {
        uint8_t itemTypes = (uint8_t)r.i32();
        int32_t value2 = version >= 6 ? r.i32() : 0;
        if (!R.ok()) return false;
        if (flag) {
            const char* why;
            bool good;
            if (itemTypes == ITEM_LIFT)
                good = itemid_check(itemTypes, false, 0, false, 0, true, value2, &ss.currentItem, &why);
            else if (item_desc::DoesItemUseLevel(itemTypes))
                good = itemid_check(itemTypes, false, 0, true, value2, false, 0, &ss.currentItem, &why);
            else good = itemid_check(itemTypes, false, 0, false, 0, false, 0, &ss.currentItem, &why);
            if (!good) return R.fail(why);
            ss.hasCurrentItem = true;
        } else {
            ss.hasCurrentItem = false;
        }
    } else {
        ItemID id;
        if (!R.itemid(&id)) return false;
        ss.hasCurrentItem = flag;
        ss.currentItem = flag ? id : ItemID();
    }
    ss.currentItemEnabled = r.boolean();
    ss.hasGiantCrystal = r.boolean();
    int32_t count = r.i32();
    if (!R.ok()) return false;
    if (count < 0) return R.fail("negative tile data count");
    r.bytes_upto((size_t)count, ss.worldTileData);
    if (!R.int_array(ss.worldTileDamage)) return false;
    if (!R.count(&num)) return false;
    ss.liftStates.clear();
    for (int32_t j = 0; j < num; j++) {
        LiftState l;
        l.topCellLoc = R.cell();
        l.bottomCellLoc = R.cell();
        l.maxLength = r.i32();
        l.platformDepth = r.f32();
        if (version >= 7) {
            bool has = r.u8() != 0;
            float v = r.f32();
            l.hasSeekPlatformDepth = has;
            l.seekPlatformDepth = has ? v : 0.0f;
        }
        ss.liftStates.push_back(l);
    }
    if (!R.ok()) return false;
    if (version == 0) return true;

    if (!R.count(&num)) return false;
    ss.caveIns.clear();
    for (int32_t k = 0; k < num; k++) {
        CaveIn c;
        c.areaMin = R.cell();
        c.areaMax = R.cell();
        ss.caveIns.push_back(c);
    }
    struct Legacy { CellCoord startLoc; uint8_t type; };
    std::vector<Legacy> legacy;
    bool hasLegacy = false;
    if (version < 18) {
        if (!R.count(&num)) return false;
        hasLegacy = true;
        for (int32_t l = 0; l < num; l++) {
            Legacy lg;
            lg.startLoc = R.cell();
            r.i64(); // startTime (DateTime.FromBinary), unused after conversion
            lg.type = r.u8();
            if (version >= 17) r.f32(); // horizontalVelocity, unused
            legacy.push_back(lg);
        }
    } else {
        if (!R.count(&num)) return false;
        for (int32_t m = 0; m < num; m++) {
            MovingTileFall f;
            f.reservedCell = R.cell();
            f.type = r.u8();
            f.startCell = R.cell();
            if (!R.seconds(&f.startPlayTimeTicks)) return false;
            f.initialFallSpeed = r.f32();
            ss.movingTileFalls.push_back(f);
        }
        if (!R.count(&num)) return false;
        for (int32_t n = 0; n < num; n++) {
            MovingTileRoll f;
            f.reservedCell = R.cell();
            f.type = r.u8();
            f.startCell = R.cell();
            f.endCell = R.cell();
            if (!R.seconds(&f.startPlayTimeTicks)) return false;
            ss.movingTileRolls.push_back(f);
        }
        if (version >= 19) {
            if (!R.count(&num)) return false;
            for (int32_t n = 0; n < num; n++) {
                MovingTileFallWarning f;
                f.reservedCell = R.cell();
                f.type = r.u8();
                f.startCell = R.cell();
                if (!R.seconds(&f.startPlayTimeTicks)) return false;
                ss.movingTileFallWarnings.push_back(f);
            }
        }
    }
    if (!R.ok()) return false;
    if (version == 1) return true;

    std::vector<int32_t> v;
    if (!R.int_array(v)) return false;
    if (v.size() > RESOURCE_COUNT) return R.fail("resourceSoldCounts too long");
    for (size_t i = 0; i < v.size(); i++) ss.resourceSoldCounts[i] = v[i];
    if (version == 2) return true;

    ss.lastPlayedBinary = r.i64();
    ss.totalPlayTimeTicks = r.i64();
    if (!R.ok()) return false;
    if (hasLegacy) {
        for (size_t i = 0; i < legacy.size(); i++) {
            MovingTileFall f;
            f.type = legacy[i].type;
            f.initialFallSpeed = 0.0f;
            f.reservedCell = legacy[i].startLoc;
            f.startCell = legacy[i].startLoc;
            f.startPlayTimeTicks = ss.totalPlayTimeTicks;
            ss.movingTileFalls.push_back(f);
        }
    }
    ss.totalMoneyEarned = r.i64();
    if (!R.ok()) return false;
    if (version == 3) return true;

    ss.completionCount = r.i32();
    if (!R.ok()) return false;
    if (version == 4) {
        ss.blueprint1Indexes.assign(5, 0);
        ss.blueprint2Indexes.assign(5, 0);
        return true;
    }
    if (!R.int_array(ss.blueprint1Indexes)) return false;
    if (ss.blueprint1Indexes.size() < 5) ss.blueprint1Indexes.assign(5, 0);
    if (!R.int_array(ss.blueprint2Indexes)) return false;
    if (ss.blueprint2Indexes.size() < 5) ss.blueprint2Indexes.assign(5, 0);
    if (version == 9) return true;

    if (r.u8() != 0) {
        ss.hasLastTeleporterLocation = true;
        ss.lastTeleporterLocation = R.cell();
    } else {
        ss.hasLastTeleporterLocation = false;
    }
    if (!R.ok()) return false;
    if (version == 10) return true;

    ss.mineType = r.i32();
    if (!R.ok()) return false;
    if (version == 11) return true;

    ss.caveInRandomCountdown = r.f32();
    if (!R.ok()) return false;
    if (version == 12) return true;

    ss.usingParachute = r.boolean();
    if (!R.ok()) return false;
    if (version != 13) {
        std::vector<int32_t> v3;
        if (!R.int_array(v3)) return false;
        if (v3.size() > RESOURCE_COUNT) return R.fail("resourceRedeemedCount too long");
        for (size_t i = 0; i < v3.size(); i++) ss.resourceRedeemedCount[i] = v3[i];
        ss.lunarNewYear2021CoinsCreated = false;
        if (version != 14) {
            ss.lunarNewYear2021CoinsCreated = r.boolean();
            if (!R.ok()) return false;
        }
    }
    return true;
}

// ---- summary ----
void summary_from_session(const SessionStorage& ss, SaveSummary* out) {
    out->lastPlayedBinary = datetime_utc_to_binary(datetime_binary_to_utc_ticks(ss.lastPlayedBinary));
    out->totalPlayTimeTicks = ss.totalPlayTimeTicks;
    out->totalMoneyEarned = ss.totalMoneyEarned;
    out->mineType = ss.mineType;
}

void summary_write(const SaveSummary& s, ByteWriter& w) {
    w.u8(1);
    w.i64(s.lastPlayedBinary);
    w.i64(s.totalPlayTimeTicks);
    w.i64(s.totalMoneyEarned);
    w.i32(s.mineType);
}

bool summary_read(const uint8_t* data, size_t size, SaveSummary* out) {
    ByteReader r(data, size);
    uint8_t b = r.u8();
    if (b > 1) return false;
    out->lastPlayedBinary = r.i64();
    out->totalPlayTimeTicks = r.i64();
    out->totalMoneyEarned = r.i64();
    out->mineType = b >= 1 ? r.i32() : (int32_t)MINE_ORIGINAL;
    return !r.eof;
}

} // namespace mdd
