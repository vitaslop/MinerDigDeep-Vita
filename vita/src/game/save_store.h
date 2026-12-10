// Save storage. The PC game keeps everything in one SQLite DB (`%LOCALAPPDATA%\minerdigdeep\data`, schema v5,
// docs/REF_save_audio_i18n.md sec. 1); a save is a raw-DEFLATE SessionStorage stream (table c `content`, copy in e)
// plus an uncompressed summary. SaveStore hides the container: SqliteSaveStore reads/writes that DB unchanged (a PC
// `data` file can be copied over), FileSaveStore keeps the same blobs as files in a folder. Blob bytes are identical.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "session_storage.h"

namespace mdd {

// zlib raw DEFLATE (System.IO.Compression.DeflateStream: no zlib header, windowBits -15).
bool deflate_raw(const uint8_t* data, size_t size, std::vector<uint8_t>& out);
bool inflate_raw(const uint8_t* data, size_t size, std::vector<uint8_t>& out);

// GameController.InternalSaveGameAsync: content = deflate(SessionStorage stream), summary = summary blob.
bool save_encode(const SessionStorage& ss, std::vector<uint8_t>& content, std::vector<uint8_t>& summary);
// L2q2: same bytes as save_encode but stops before the deflate: `raw` = SessionStorage stream, `summary` as above.
// Pass raw to SaveStore::WriteSaveRaw (the async wrapper deflates it on the writer thread).
bool save_encode_raw(const SessionStorage& ss, std::vector<uint8_t>& raw, std::vector<uint8_t>& summary);
// LoadGameCoroutine: inflate + SessionStorage.ReadFromStream (into an existing object, like s_sessionStorage).
bool save_decode(const std::vector<uint8_t>& content, SessionStorage& ss, std::string* err);

struct SaveSlotInfo {
    uint32_t id = 0;
    bool hasSummary = false; // summary column may be NULL (DB v1 saves)
    SaveSummary summary;
};

// Misc keys of table b (ints): "b" last save id, "d" save id being loaded (crash guard), "e" input scheme,
// "f" sound volume x10, "h" music volume x10 ("c" legacy music), "g" reduce flashes, "i" UI content scale x100.
class SaveStore {
public:
    virtual ~SaveStore() {}
    // FetchSaveGameDescriptions: non-deleted saves in key order (the original stops collecting after 101).
    virtual bool ListSaves(std::vector<SaveSlotInfo>& out) = 0;
    // `content` of table c (knownGood = false) or e (knownGood = true). False when missing.
    virtual bool ReadContent(uint32_t id, bool knownGood, std::vector<uint8_t>& content) = 0;
    // INSERT OR REPLACE into c (content + summary, deleted back to 0 like a replaced row); also into e if knownGood.
    virtual bool WriteSave(uint32_t id, const std::vector<uint8_t>& content, const std::vector<uint8_t>& summary,
                           bool knownGood) = 0;
    // L2q2: deflate_raw(raw) then WriteSave (default: synchronous; the async wrapper does both on its thread). Consumes raw.
    virtual bool WriteSaveRaw(uint32_t id, std::vector<uint8_t>& raw, const std::vector<uint8_t>& summary, bool knownGood);
    virtual bool DeleteSave(uint32_t id) = 0; // UPDATE c SET deleted = 1
    virtual bool GetMiscInt(const char* key, int32_t* value) = 0;
    virtual bool SetMiscInt(const char* key, int32_t value) = 0;
    // Table d: tutorial keys (tk <> 'a', content 0/1) and the 'a' bitmask of resources seen.
    virtual bool GetTutorialKeys(uint32_t id, std::vector<std::pair<std::string, int> >& keys) = 0;
    virtual bool SetTutorialKey(uint32_t id, const char* key) = 0;
    virtual bool GetResourcesSeen(uint32_t id, bool* present, uint64_t* mask) = 0;
    // Tutorial.ResourceDug: first call inserts 0 (the original's quirk: the first resource is only cached), later
    // calls OR in 1 << resource.
    virtual bool AddResourceSeen(uint32_t id, int resource) = 0;
    // Table f: Unity InputSystem binding overrides (binding id -> path).
    virtual bool GetInputBindings(std::vector<std::pair<std::string, std::string> >& out) = 0;
    virtual bool SetInputBinding(const char* bindingId, const char* path) = 0;
    virtual bool ClearInputBindings() = 0;
};

// LoadGameCoroutine for one slot: reads table c, then e if c is missing or unusable (both world arrays must have
// WORLD_CELLS entries). `live` is written only on success; *err says what failed (also for SAVE_LOAD_BACKUP).
enum SaveLoadResult { SAVE_LOAD_FAILED = 0, SAVE_LOAD_OK, SAVE_LOAD_BACKUP };
SaveLoadResult save_load_session(SaveStore& store, uint32_t id, SessionStorage& live, std::string* err);

// GameController.TryFetchNewSaveID: last id + 1 (1 when none); false when more than 100 saves exist.
bool save_next_id(const std::vector<SaveSlotInfo>& saves, uint32_t* id);

// Folder of files (created if missing). Returns null on failure.
SaveStore* save_store_open_files(const char* dir);
#ifdef MDD_HAVE_SQLITE
// The PC SQLite DB (created and migrated to schema v5 like PersistentData.InternalAsyncOpen).
SaveStore* save_store_open_sqlite(const char* path, std::string* err);
#endif

// L2h: per-part microseconds of the last save_encode (game thread) and the one-line "savetime ..." log hook (called from
// the writer thread, so the logger must be thread-safe; main's logf_ is). Set it before the first save.
struct SaveTiming { unsigned serialiseUs = 0, compressUs = 0, rawBytes = 0; };
SaveTiming save_last_encode_timing();
void save_store_set_logger(void (*fn)(const char* line));
// Wraps a store so writes run on a writer thread. Takes ownership. Default (P9): WriteSave/WriteSaveRaw, SetMiscInt,
// SetTutorialKey and AddResourceSeen are queued in order (a newer save of the same id replaces a queued one, a newer value
// of the same misc key too); reads, deletes, bindings and the destructor wait until the queue is written.
// joinMode = the old L2h path (every call joins the running write first). delayMs: test delay before each save write.
SaveStore* save_store_wrap_async(SaveStore* inner, bool joinMode = false, unsigned delayMs = 0);
// save_store_open without the wrapper (the old synchronous path).
SaveStore* save_store_open_sync(const char* dir, bool preferSqlite, std::string* log);

// The Vita entry point: with preferSqlite and a build with MDD_HAVE_SQLITE, opens `<dir>data` (the PC DB, copy it
// there to import a PC save); on any failure or when SQLite is not built in, falls back to the folder `<dir>saves/`.
// `log` (optional) says which backend was used.
SaveStore* save_store_open(const char* dir, bool preferSqlite, std::string* log);

} // namespace mdd
