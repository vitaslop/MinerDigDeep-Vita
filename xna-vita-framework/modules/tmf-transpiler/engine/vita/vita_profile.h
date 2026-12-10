// FW: collection profiles (origin: xna-games-collection/ports/common/profile_save.h, same file format; this is the engine's own reader)
// The collection loader writes <root>/profile_active.txt:  id=p1\nname=..\ndir=<root>/profiles/p1\nend 3\n  (default profile: dir= empty).
// A game started from the collection saves to <dir>/saves/<gameId> for any non-default profile; default profile, a missing or damaged
// file or anything unexpected returns "" (= keep the original save folder). Nothing is moved, copied or deleted here.
#pragma once
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <string>
namespace xna { namespace vita {
// FW: MDD request 12-09: tell "default profile" from "could not read the profile", so a game can refuse to save into the wrong folder.
// NoFile = the loader never wrote one; Error = unreadable or damaged file, or bad arguments. `out` is set only for Profile.
enum class ProfileSave { Default, NoFile, Profile, Error };
inline ProfileSave profile_save_lookup(const std::string& root, const std::string& gameId, std::string& out) {
    out.clear();
    if (root.empty() || gameId.empty() || gameId.find('/') != std::string::npos || gameId.find("..") != std::string::npos) return ProfileSave::Error;
    errno = 0;
    FILE* f = fopen((root + "/profile_active.txt").c_str(), "rb");
    if (!f) return errno == ENOENT ? ProfileSave::NoFile : ProfileSave::Error;
    char b[512]; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
    if (!strstr(b, "\nend 3")) return ProfileSave::Error;   // written atomically by the loader; anything else = damaged
    const char* d = strstr(b, "\ndir="); if (!d) return ProfileSave::Error;
    d += 5; std::string dir;
    while (*d && *d != '\n' && *d != '\r' && dir.size() < 199) dir += *d++;
    if (dir.empty()) return ProfileSave::Default;           // default profile: today's folders
    std::string want = root + "/profiles/p";   // strict: exactly <root>/profiles/p<digits>
    if (dir.compare(0, want.size(), want) != 0 || dir.size() == want.size()) return ProfileSave::Error;
    for (size_t i = want.size(); i < dir.size(); i++) if (dir[i] < '0' || dir[i] > '9') return ProfileSave::Error;
    out = dir + "/saves/" + gameId;
    return ProfileSave::Profile;
}
inline std::string profile_save_dir(const std::string& root, const std::string& gameId) {
    std::string p; profile_save_lookup(root, gameId, p); return p;
}
} }
