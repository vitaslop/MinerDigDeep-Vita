// FW: power-loss tolerant read/replace of small files (settings): <path>.new exists only once complete and synced,
// so readers take it first; <path> is removed only while that newer copy exists (rename cannot overwrite on the Vita).
#pragma once
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace safefile {

// FW: MISSING and FAILED differ so a failed read is never taken for an empty file and rewritten
enum Status { OK, MISSING, FAILED };

inline bool present(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

inline Status read_one(const std::string& path, std::string& out) {
    out.clear();
    errno = 0;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        const int e = errno;
        const bool busy = e == EIO || e == ENOMEM || e == EBUSY || e == EMFILE || e == ENFILE || e == EACCES;
        return busy || present(path) ? FAILED : MISSING;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    const bool ok = !ferror(f);
    fclose(f);
    if (!ok) out.clear();
    return ok ? OK : FAILED;
}

// FW: whole file in one fread; a short or failed read is false (xna::ReadWholeFile reports success on those)
inline bool read_bytes(const std::string& path, std::vector<uint8_t>& out) {
    out.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    setvbuf(f, 0, _IONBF, 0);
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
    bool ok = size >= 0 && fseek(f, 0, SEEK_SET) == 0;
    if (ok && size > 0) {
        out.resize((size_t)size);
        ok = fread(out.data(), 1, out.size(), f) == out.size() && !ferror(f);
    }
    fclose(f);
    if (!ok) out.clear();
    return ok;
}

// FW: an unreadable .new is an error, never a reason to use the older <path>
inline Status read(const std::string& path, std::string& out) {
    const Status s = read_one(path + ".new", out);
    return s == MISSING ? read_one(path, out) : s;
}

inline bool promote(const std::string& path) {
    const std::string done = path + ".new";
    remove(path.c_str());
    return rename(done.c_str(), path.c_str()) == 0;
}

// FW: .tmp, fsync, rename to .new (commit mark), then take the place of <path>
inline bool replace(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp", done = path + ".new";
    if (present(done) && !promote(path)) return false;  // finish an interrupted replace first
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp.c_str(), done.c_str()) != 0) {
        remove(tmp.c_str());
        return false;
    }
    return promote(path);
}

}  // namespace safefile
