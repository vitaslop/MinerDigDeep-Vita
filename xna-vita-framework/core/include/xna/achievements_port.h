// FW: achievements. Everything a port needs around the achievement list, in one call: profile folder (also the XNA Games Collection's
// per-profile folders), on/off setting, popup and list screen, collection dashboard files, safe test switches. A port supplies its
// list file and calls Achievements::Unlock / AddProgress from gameplay. Adoption: docs/ACHIEVEMENTS.md. Not XNA.
#pragma once
#include <functional>
#include <string>

namespace xna {

struct AchievementPort {
    std::string titleId;                            // file name: letters, digits, - _ .
    std::string titleName;
    std::string listFile = "app0:achievements.json";
    std::string collectionId;                       // the game's id inside the XNA Games Collection (app0:<id>.self); empty = never
    bool enabled = true;                            // the port's on/off setting; false = nothing is loaded, Unlock does nothing
    std::string backLabel = "O";
    std::function<void(const char*)> log;           // setup result and every new unlock

    // Test switches (default off). Any of them moves to the test folder (<profile folder>_test): the player's unlocks are never
    // read or written. Also set test for hands-free / autoplay runs.
    bool test = false;
    bool testReset = false;                         // forget the test folder's unlocks and progress first
    std::string testUnlock;                         // comma separated keys unlocked at once (popups)
    bool testList = false;                          // open the list screen

    std::string collectionRoot = "ux0:data/xcc";    // changed by host tests only
    std::string appDir = "app0:";                   // "
};

// Call once at load, after the backend is up and before the game builds its menu. Returns true when achievements are on; the port
// shows its "Achievements" menu entry (Guide::ShowAchievements()) only then (also Achievements::IsInitialized()).
bool SetupAchievements(const AchievementPort& p);

// "<collectionRoot>/profiles/pN/achievements" for the collection's signed-in profile; empty = default profile (shared folder).
std::string CollectionAchievementsDir(const std::string& collectionRoot);  // (in achievements.cpp)
std::string DefaultProfileDir();  // the shared folder every game adds its gamerscore to

}  // namespace xna
