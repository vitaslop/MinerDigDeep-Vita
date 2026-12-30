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
    std::string skinDir;                            // FW: ACH-ORIGINAL-SKIN. empty = <collectionRoot>/ach360/<era>, see AchievementsUIOptions

    // FW: COLLECTION-FEATURE-GATE. -1 = look (popup, sound and list only with the collection, <xna/collection_features.h>). 1 / 0 = on / off
    // without looking: host tests and the framework's own samples only (config key collectionFeatures).
    int collectionFeatures = -1;
};

// Call once at load, after the backend is up and before the game builds its menu. Returns true when unlocks are tracked and saved: hook
// up the gameplay events then. The "Achievements" menu entry (Guide::ShowAchievements()) only when AchievementsUI::IsEnabled(): standalone
// games normally track without showing anything.
bool SetupAchievements(const AchievementPort& p);

// "<collectionRoot>/profiles/pN/achievements" for the collection's signed-in profile; empty = default profile (shared folder).
std::string CollectionAchievementsDir(const std::string& collectionRoot);  // (in achievements.cpp)
std::string DefaultProfileDir();  // the shared folder every game adds its gamerscore to

}  // namespace xna

// FW: GUIDE-ACH-JUMP. The two pop-ups (achievements_ui.cpp, achievements_c.cpp) set it; modules/guide reads it.
extern "C" void xna_ach_popup_key_set(const char* key);
extern "C" const char* xna_ach_popup_key(void);
