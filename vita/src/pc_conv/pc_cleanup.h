// L2j6: after a successful first-boot conversion the player may delete the pcgame/ copy. The decision (keep unless
// Triangle is deliberately held) and the recursive size/delete live here, plain C++ + POSIX, for the host test.
#pragma once
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <vector>

namespace pcconv {

// FW: stat that never follows a link out of the tree (the Vita has no symlinks; host builds do).
inline bool StatNoFollow(const std::string& p, struct stat* st) {
#if defined(__vita__) || defined(_WIN32)
    return stat(p.c_str(), st) == 0;
#else
    return lstat(p.c_str(), st) == 0;
#endif
}

// FW: entry names of a folder without "." and "..", read completely so nothing is removed while it is being listed.
inline std::vector<std::string> ListDir(const std::string& p) {
    std::vector<std::string> out;
    if (DIR* d = opendir(p.c_str())) {
        while (struct dirent* e = readdir(d))
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) out.push_back(e->d_name);
        closedir(d);
    }
    return out;
}

// FW: bytes of all files below a path (0 = missing).
inline long long TreeSize(const std::string& p) {
    struct stat st;
    if (!StatNoFollow(p, &st)) return 0;
    if (!S_ISDIR(st.st_mode)) return (long long)st.st_size;
    long long n = 0;
    for (const std::string& name : ListDir(p)) n += TreeSize(p + "/" + name);
    return n;
}

// FW: recursive delete; true when nothing is left at p.
inline bool RemoveTree(const std::string& p) {
    struct stat st;
    if (!StatNoFollow(p, &st)) return true;
    if (!S_ISDIR(st.st_mode)) return remove(p.c_str()) == 0;
    bool ok = true;
    for (const std::string& name : ListDir(p)) ok = RemoveTree(p + "/" + name) && ok;
    return rmdir(p.c_str()) == 0 && ok;
}

// GAME: the only folder the offer may delete. The caller passes the app's data folder (with its trailing '/'), never
// the target itself; anything else gives "".
inline std::string PcGameCopyDir(const std::string& dataDir) {
    if (dataDir.size() < 2 || dataDir.back() != '/') return std::string();
    return dataDir + "pcgame";
}
inline bool DeletePcGameCopy(const std::string& dataDir) {
    const std::string p = PcGameCopyDir(dataDir);
    return !p.empty() && RemoveTree(p);
}

static const unsigned long long kOfferTimeoutUs = 30000000ULL;  // then the files are kept
static const unsigned long long kOfferHoldUs = 2000000ULL;      // Triangle held this long = delete
static const unsigned long long kOfferGapUs = 250000ULL;        // a longer gap between samples restarts the hold

// GAME: keep/delete decision, one step per frame. A button only counts after it was seen released on this screen.
struct DeleteOffer {
    enum Result { WAIT, KEEP, DELETE_COPY };
    unsigned long long start, last = 0, holdStart = 0;
    bool crossArmed = false, triArmed = false, holding = false;
    Result result = WAIT;
    explicit DeleteOffer(unsigned long long nowUs) : start(nowUs) {}
    Result step(unsigned long long nowUs, bool cross, bool triangle) {
        if (result != WAIT) return result;
        if (nowUs - start >= kOfferTimeoutUs) return result = KEEP;
        if (cross && crossArmed) return result = KEEP;
        if (!cross) crossArmed = true;
        if (!triangle) { triArmed = true; holding = false; }
        else if (triArmed) {
            if (!holding || nowUs - last > kOfferGapUs) { holding = true; holdStart = nowUs; }
            else if (nowUs - holdStart >= kOfferHoldUs) result = DELETE_COPY;
        }
        last = nowUs;
        return result;
    }
    float holdFraction() const { return holding ? (float)(last - holdStart) / (float)kOfferHoldUs : 0.0f; }
    int secondsLeft(unsigned long long nowUs) const {
        const unsigned long long e = nowUs - start;
        return e >= kOfferTimeoutUs ? 0 : (int)((kOfferTimeoutUs - e + 999999) / 1000000);
    }
};

}  // namespace pcconv
