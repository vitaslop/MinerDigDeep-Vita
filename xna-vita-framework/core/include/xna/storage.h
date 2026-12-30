// FW: storage. StorageDevice / StorageContainer mapped onto a root directory: <root>/<container name>/<file>.
// Writes are crash-safe on Close/Flush: data goes to "<file>.fw-tmp", the old file moves to "<file>.fw-bak" (the Vita cannot
// rename over a file), the tmp takes its name, the bak is deleted. A kill leaves the old or the new file: read / open /
// exists / list / delete finish an interrupted swap. A lone ".fw-tmp" (first save cut short) may be partial: never promoted.
// A lone "<file>.tmp" from older builds is not promoted either (partial or complete: unknown); it stays on the card, hidden
// from listings, readable by its exact name (a game that can validate it may recover it), and goes when <file> is deleted.
// Held deletes (SetHoldDeletes, default on): DeleteFile renames <file> to hidden "<file>.fw-del", for games that delete a save and
// then write it again. The game sees it as gone; a kill before the new file is there brings the old one back at the next start.
// Unreadable saves: a file that exists but could not be read is kept once as hidden "<file>.fw-unread" when a new save replaces it.
// No exceptions: every call reports success through its return value. File names may not be absolute, contain ".." or end
// in ".fw-tmp" / ".fw-bak" / ".fw-del" / ".fw-ubak" / ".fw-unread".
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace xna {

enum class FileMode { CreateNew, Create, Open, OpenOrCreate, Truncate, Append };

// In-memory stream over one container file; committed atomically by Close() / destructor when written.
class StorageStream {
public:
    ~StorageStream() { Close(); }
    StorageStream(const StorageStream&) = delete;
    StorageStream& operator=(const StorageStream&) = delete;
    bool IsOpen() const { return open_; }
    int64_t Length() const { return (int64_t)data_.size(); }
    int64_t Position() const { return pos_; }
    void Seek(int64_t p) { pos_ = p < 0 ? 0 : p; }
    int64_t Read(void* dst, int64_t n);
    bool Write(const void* src, int64_t n);
    bool Flush();   // commit now (atomic); returns false on I/O error
    bool Close();   // Flush + close
private:
    friend class StorageContainer;
    StorageStream() {}
    std::string path_;
    std::vector<uint8_t> data_;
    int64_t pos_ = 0;
    bool open_ = false, dirty_ = false, writable_ = false;
};

class StorageContainer {
public:
    const std::string& Name() const { return dir_; }
    bool IsValid() const { return valid_; }
    bool FileExists(const std::string& file) const;
    bool DirectoryExists(const std::string& dir) const;
    bool CreateDirectory(const std::string& dir);
    bool DeleteFile(const std::string& file);
    // Pattern: "*" or "*.ext" or exact name (files only, sorted).
    std::vector<std::string> GetFileNames(const std::string& pattern = "*") const;
    // Returns nullptr on failure (missing file for Open, bad name, I/O error). Caller deletes.
    StorageStream* OpenFile(const std::string& file, FileMode mode);
    // Convenience: whole-file atomic write / read.
    bool WriteAllBytes(const std::string& file, const void* data, int64_t n);
    bool ReadAllBytes(const std::string& file, std::vector<uint8_t>* out) const;
    void Dispose();  // also makes this container's held deletes final
private:
    friend class StorageDevice;
    std::string dir_, root_;
    std::string Path(const std::string& file) const;
    bool valid_ = false;
};

class StorageDevice {
public:
    // XNA 4 shows a selector (async). Here the "device" is the root directory: set it before opening containers
    // (Vita: ux0:data/<App>/saves). Default root is "./saves".
    static void SetRoot(const std::string& dir);
    static const std::string& Root();
    static bool IsConnected();
    static int64_t FreeSpace() { return INT64_MAX; }
    // Opens (creating) <root>/<name>. Returns an invalid container when the root cannot be created.
    static StorageContainer OpenContainer(const std::string& name);
    static bool DeleteContainer(const std::string& name);
    // Background writes (default off = synchronous). On: WriteAllBytes / StorageStream::Flush copy the data and return true at once;
    // a worker thread writes it (same crash-safe swap). Any other storage call waits for queued writes first, so reads see the newest data.
    // Failures are counted (AsyncFailures). FlushPending() = barrier (call before exit / suspend). Not for use from GL-bound threads.
    static void SetAsyncWrites(bool on);
    static bool AsyncWrites();
    static void FlushPending();
    static int AsyncFailures();
    // FW: FW-SAVE-FSYNC: full path of the newest failed background write ("" = none so far). Any thread; poll with AsyncFailures().
    static std::string AsyncLastFailedPath();
    // On (default): a deleted file stays as a hidden "<file>.fw-del" until a new <file> is committed, the container is disposed,
    // FlushPending, or 3 s later (HeldDeletesTick or any storage call). While a replacement is open or queued only its commit ends
    // the hold, so the card always has the old or the new file. A folder deleted after its files is held with them (DirectoryExists
    // = false). Off: DeleteFile removes at once, as before.
    // Full card: DeleteFile also removes at once when a new file of the same size (+ 1 MiB) would not fit beside the held one. A
    // write that fails for want of space makes other held deletes final, then gives up its own old file, and tries again.
    // A file deleted after a save as a "busy" marker can come back after a kill within 3 s: SetHoldDeletes(false) for such a game.
    // A crash path must not call FlushPending (it makes held deletes final); SetAsyncWrites(false) only waits for queued saves.
    static void SetHoldDeletes(bool on);
    static bool HoldDeletes();
    // Once per frame (Game::Tick does it): one atomic load when nothing is held. Deletes on the writer thread when that is running.
    static void HeldDeletesTick();
private:
    static std::string root_;
};

}  // namespace xna
