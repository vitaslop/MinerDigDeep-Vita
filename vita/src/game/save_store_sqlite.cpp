// SQLite backend of SaveStore: the PC game's DB, schema and statements of decomp GraniteLib/PersistentData.cs,
// GameController.cs, Tutorial.cs and Inputs.cs. Built only with MDD_HAVE_SQLITE (vdpm `sqlite` on Vita).
#ifdef MDD_HAVE_SQLITE
#include <sqlite3.h>
#include "save_store.h"

namespace mdd {

namespace {

class Stmt {
public:
    Stmt(sqlite3* db, const char* sql) : s_(0) { ok_ = sqlite3_prepare_v2(db, sql, -1, &s_, 0) == SQLITE_OK; }
    ~Stmt() { sqlite3_finalize(s_); }
    bool ok() const { return ok_; }
    Stmt& text(int i, const char* v) { if (ok_) ok_ = sqlite3_bind_text(s_, i, v, -1, SQLITE_TRANSIENT) == SQLITE_OK; return *this; }
    Stmt& i64(int i, long long v) { if (ok_) ok_ = sqlite3_bind_int64(s_, i, v) == SQLITE_OK; return *this; }
    Stmt& blob(int i, const std::vector<uint8_t>& v) {
        // empty vector -> zero-length blob (not NULL), like a 0-byte byte[] parameter
        static const uint8_t z = 0;
        if (ok_) ok_ = sqlite3_bind_blob(s_, i, v.empty() ? &z : &v[0], (int)v.size(), SQLITE_TRANSIENT) == SQLITE_OK;
        return *this;
    }
    int step() { return ok_ ? sqlite3_step(s_) : SQLITE_ERROR; }
    bool run() { int rc = step(); return rc == SQLITE_DONE || rc == SQLITE_ROW; }
    sqlite3_stmt* get() { return s_; }
    void column_blob(int c, std::vector<uint8_t>& out) {
        const uint8_t* p = (const uint8_t*)sqlite3_column_blob(s_, c);
        int n = sqlite3_column_bytes(s_, c);
        out.assign(p, p + (p ? n : 0));
    }

private:
    sqlite3_stmt* s_;
    bool ok_;
};

class SqliteSaveStore : public SaveStore {
public:
    explicit SqliteSaveStore(sqlite3* db) : db_(db) {}
    ~SqliteSaveStore() { sqlite3_close(db_); }

    bool exec(const char* sql) { return sqlite3_exec(db_, sql, 0, 0, 0) == SQLITE_OK; }

    bool system_int(const char* key, int* v) {
        Stmt s(db_, "SELECT value FROM a WHERE key=@k;");
        s.text(1, key);
        if (s.step() != SQLITE_ROW) return false;
        *v = sqlite3_column_int(s.get(), 0);
        return true;
    }
    bool write_system(const char* key, int v) {
        Stmt s(db_, "INSERT OR REPLACE INTO a (key, value) VALUES ( @k, @v );");
        return s.text(1, key).i64(2, v).run();
    }

    // PersistentData.InternalAsyncOpen migrations 0 -> 5.
    bool migrate(std::string* err) {
        if (!exec("CREATE TABLE IF NOT EXISTS a ( 'key' TEXT NOT NULL UNIQUE, 'value' BLOB NOT NULL );")) return fail(err);
        int num = 0;
        if (!system_int("v", &num)) num = 0;
        if (num == 0) {
            if (!exec("CREATE TABLE IF NOT EXISTS b ( 'key' TEXT NOT NULL UNIQUE, 'value' BLOB NOT NULL );") ||
                !exec("CREATE TABLE IF NOT EXISTS c ( 'key' INTEGER PRIMARY KEY, 'content' BLOB NOT NULL ) WITHOUT ROWID;") ||
                !exec("CREATE TABLE IF NOT EXISTS d ( sk INTEGER NOT NULL, tk TEXT NOT NULL, content BLOB NOT NULL, "
                      "FOREIGN KEY (sk) REFERENCES c(key),PRIMARY KEY (sk, tk)) WITHOUT ROWID;"))
                return fail(err);
            num++;
            if (!write_system("v", num)) return fail(err);
        }
        if (num == 1) {
            if (!exec("ALTER TABLE c ADD COLUMN summary BLOB;")) return fail(err);
            num++;
            if (!write_system("v", num)) return fail(err);
        }
        if (num == 2) {
            if (!exec("CREATE TABLE IF NOT EXISTS e ( 'key' INTEGER PRIMARY KEY, 'content' BLOB NOT NULL ) WITHOUT ROWID;"))
                return fail(err);
            num++;
            if (!write_system("v", num)) return fail(err);
        }
        if (num == 3) {
            if (!exec("CREATE TABLE IF NOT EXISTS f ( 'binding_id' TEXT PRIMARY KEY, 'path' TEXT NOT NULL ) WITHOUT ROWID;"))
                return fail(err);
            num++;
            if (!write_system("v", num)) return fail(err);
        }
        if (num == 4) {
            if (!exec("ALTER TABLE c ADD COLUMN deleted INTEGER NOT NULL DEFAULT 0;")) return fail(err);
            num++;
            if (!write_system("v", num)) return fail(err);
        }
        if (num > 5) {
            if (err) *err = "Invalid data version";
            return false;
        }
        return true;
    }

    bool ListSaves(std::vector<SaveSlotInfo>& out) {
        out.clear();
        Stmt s(db_, "SELECT key, summary FROM c WHERE deleted = 0;");
        if (!s.ok()) return false;
        int rc;
        while ((rc = s.step()) == SQLITE_ROW) {
            if (out.size() > 100) continue;
            SaveSlotInfo info;
            info.id = (uint32_t)sqlite3_column_int(s.get(), 0);
            if (sqlite3_column_type(s.get(), 1) != SQLITE_NULL) {
                std::vector<uint8_t> sum;
                s.column_blob(1, sum);
                info.hasSummary = !sum.empty() && summary_read(&sum[0], sum.size(), &info.summary);
            }
            out.push_back(info);
        }
        return rc == SQLITE_DONE;
    }
    bool ReadContent(uint32_t id, bool knownGood, std::vector<uint8_t>& content) {
        Stmt s(db_, knownGood ? "SELECT content FROM e WHERE key=@k" : "SELECT content FROM c WHERE key=@k");
        s.i64(1, (int32_t)id);
        if (s.step() != SQLITE_ROW) return false;
        s.column_blob(0, content);
        return true;
    }
    bool WriteSave(uint32_t id, const std::vector<uint8_t>& content, const std::vector<uint8_t>& summary,
                   bool knownGood) {
        Stmt s(db_, "INSERT OR REPLACE INTO c (key, content, summary) VALUES ( @k, @c, @s );");
        if (!s.i64(1, (int32_t)id).blob(2, content).blob(3, summary).run()) return false;
        if (knownGood) {
            Stmt e(db_, "INSERT OR REPLACE INTO e (key, content) VALUES ( @k, @c );");
            if (!e.i64(1, (int32_t)id).blob(2, content).run()) return false;
        }
        return true;
    }
    bool DeleteSave(uint32_t id) {
        Stmt s(db_, "UPDATE c    SET deleted = 1  WHERE key = @k;");
        return s.i64(1, (int32_t)id).run();
    }
    bool GetMiscInt(const char* key, int32_t* value) {
        Stmt s(db_, "SELECT value FROM b WHERE key=@k;");
        s.text(1, key);
        if (s.step() != SQLITE_ROW) return false;
        *value = sqlite3_column_int(s.get(), 0);
        return true;
    }
    bool SetMiscInt(const char* key, int32_t value) {
        Stmt s(db_, "INSERT OR REPLACE INTO b (key, value) VALUES ( @k, @v );");
        return s.text(1, key).i64(2, value).run();
    }
    bool GetTutorialKeys(uint32_t id, std::vector<std::pair<std::string, int> >& keys) {
        keys.clear();
        Stmt s(db_, "SELECT tk, content FROM d WHERE sk=@s AND tk<>'a';");
        s.i64(1, (int32_t)id);
        int rc;
        while ((rc = s.step()) == SQLITE_ROW) {
            const char* tk = (const char*)sqlite3_column_text(s.get(), 0);
            keys.push_back(std::make_pair(std::string(tk ? tk : ""), sqlite3_column_int(s.get(), 1)));
        }
        return rc == SQLITE_DONE;
    }
    bool SetTutorialKey(uint32_t id, const char* key) {
        Stmt s(db_, "INSERT INTO d(sk, tk, content) VALUES(@s, @t, 1) ON CONFLICT(sk, tk) DO UPDATE SET content=1;");
        return s.i64(1, (int32_t)id).text(2, key).run();
    }
    bool GetResourcesSeen(uint32_t id, bool* present, uint64_t* mask) {
        Stmt s(db_, "SELECT content FROM d WHERE sk=@s AND tk='a';");
        s.i64(1, (int32_t)id);
        int rc = s.step();
        *present = rc == SQLITE_ROW;
        *mask = *present ? (uint64_t)sqlite3_column_int64(s.get(), 0) : 0;
        return rc == SQLITE_ROW || rc == SQLITE_DONE;
    }
    bool AddResourceSeen(uint32_t id, int resource) {
        Stmt s(db_, "INSERT INTO d(sk, tk, content) VALUES(@s, 'a', 0) ON CONFLICT(sk, tk) "
                    "DO UPDATE SET content=content | @b;");
        return s.i64(1, (int32_t)id).i64(2, (int32_t)(1u << resource)).run();
    }
    bool GetInputBindings(std::vector<std::pair<std::string, std::string> >& out) {
        out.clear();
        Stmt s(db_, "SELECT binding_id, path FROM f;");
        int rc;
        while ((rc = s.step()) == SQLITE_ROW) {
            const char* a = (const char*)sqlite3_column_text(s.get(), 0);
            const char* b = (const char*)sqlite3_column_text(s.get(), 1);
            out.push_back(std::make_pair(std::string(a ? a : ""), std::string(b ? b : "")));
        }
        return rc == SQLITE_DONE;
    }
    bool SetInputBinding(const char* bindingId, const char* path) {
        Stmt s(db_, "INSERT OR REPLACE INTO f (binding_id, path) VALUES ( @b, @p );");
        return s.text(1, bindingId).text(2, path).run();
    }
    bool ClearInputBindings() { return exec("DELETE FROM f"); }

private:
    bool fail(std::string* err) {
        if (err) *err = sqlite3_errmsg(db_);
        return false;
    }
    sqlite3* db_;
};

} // namespace

SaveStore* save_store_open_sqlite(const char* path, std::string* err) {
    sqlite3* db = 0;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, 0) != SQLITE_OK) {
        if (err) *err = db ? sqlite3_errmsg(db) : "sqlite3_open_v2 failed";
        sqlite3_close(db);
        return 0;
    }
    SqliteSaveStore* s = new SqliteSaveStore(db);
    if (!s->migrate(err)) {
        delete s;
        return 0;
    }
    return s;
}

} // namespace mdd
#endif // MDD_HAVE_SQLITE
