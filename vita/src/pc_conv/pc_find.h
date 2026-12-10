// L2j5: finds the player's PC (Unity) game copy: a folder holding UnityPlayer.dll and one *_Data folder.
// Header-only, plain POSIX (opendir/stat), so the host test and the Vita share it.
#pragma once
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>
#include <string>

namespace pcconv {

inline bool PathExists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }

// dir is the folder to check (with or without a trailing '/'): true when it holds UnityPlayer.dll and a *_Data folder.
inline bool IsPcGameDir(const std::string& dir) {
    std::string d = dir;
    if (!d.empty() && d.back() != '/') d += '/';
    if (!PathExists(d + "UnityPlayer.dll")) return false;
    DIR* dp = opendir(d.c_str());
    if (!dp) return false;
    bool found = false;
    while (struct dirent* e = readdir(dp)) {
        size_t n = strlen(e->d_name);
        if (n > 5 && strcmp(e->d_name + n - 5, "_Data") == 0) { found = true; break; }
    }
    closedir(dp);
    return found;
}

// pcgame/ itself, or one level below it (the player copied the whole install folder into pcgame/). "" = none.
inline std::string FindPcGame(const std::string& pcgameDir) {
    std::string d = pcgameDir;
    if (!d.empty() && d.back() != '/') d += '/';
    if (IsPcGameDir(d)) return d;
    DIR* dp = opendir(d.c_str());
    if (!dp) return std::string();
    std::string out;
    while (struct dirent* e = readdir(dp)) {
        if (e->d_name[0] == '.') continue;
        std::string sub = d + e->d_name;
        if (IsPcGameDir(sub)) { out = sub + "/"; break; }
    }
    closedir(dp);
    return out;
}

}  // namespace pcconv
