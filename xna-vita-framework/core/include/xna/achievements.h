// FW: achievements. Stand-in for Xbox 360 achievements (XNA 4.0 Microsoft.Xna.Framework.GamerServices names).
// Indie (XBLIG) titles had none, so a port opts in and supplies its own list (JSON, see docs/ACHIEVEMENTS.md).
// Deviations: no exceptions (a missing key gives an empty Achievement, AwardAchievement returns false); Achievements::Initialize
// replaces the XDK title registration; EarnedDateTime is Unix seconds UTC; GetPicture returns the icon file bytes, not a Stream;
// async calls finish at once and run their callback on the next Achievements::Update; everything is stored locally.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <xna/gamepad.h>

namespace xna {

struct Achievement {
    std::string Key, Name, Description, HowToEarn;
    int GamerScore = 0;
    int Target = 0;                   // JSON "target": AddProgress / SetProgress unlock it on reaching this (0 = none)
    bool DisplayBeforeEarned = true;  // false = secret until earned
    bool IsEarned = false;
    bool EarnedOnline = false;        // always false: there is no service
    int64_t EarnedDateTime = 0;       // Unix seconds UTC, 0 = not earned
    std::string IconPath;             // 64x64 image; empty = built-in trophy
    std::vector<uint8_t> GetPicture() const;
};

// XNA order: earned first (newest first), then unearned visible, then unearned secret, each in definition order.
class AchievementCollection {
public:
    int Count() const { return (int)items.size(); }
    const Achievement& operator[](int i) const;
    const Achievement* Find(const std::string& key) const;  // nullptr = no such key
    const Achievement& operator[](const std::string& key) const;
    std::vector<Achievement>::const_iterator begin() const { return items.begin(); }
    std::vector<Achievement>::const_iterator end() const { return items.end(); }
    std::vector<Achievement> items;
};

struct AsyncResult {
    bool IsCompleted = true, CompletedSynchronously = true, Succeeded = false;
    void* AsyncState = nullptr;
};
typedef std::shared_ptr<AsyncResult> IAsyncResult;
typedef std::function<void(IAsyncResult)> AsyncCallback;

struct GamerProfile {
    int GamerScore = 0;         // summed over every title sharing the profile folder
    int TotalAchievements = 0;  // earned, all titles
    int TitlesPlayed = 0;
};

// One local profile, always player one.
class SignedInGamer {
public:
    std::string Gamertag = "Player";
    PlayerIndex Index = PlayerIndex::One;
    bool AwardAchievement(const std::string& key);  // false = unknown key or not initialized; re-award changes nothing
    IAsyncResult BeginAwardAchievement(const std::string& key, AsyncCallback callback = AsyncCallback(), void* state = nullptr);
    bool EndAwardAchievement(const IAsyncResult& r);
    AchievementCollection GetAchievements() const;
    IAsyncResult BeginGetAchievements(AsyncCallback callback = AsyncCallback(), void* state = nullptr);
    AchievementCollection EndGetAchievements(const IAsyncResult& r) const;
    GamerProfile GetProfile() const;
};

// Gamer.SignedInGamers[PlayerIndex.One] in XNA: xna::Gamer::SignedInGamers(xna::PlayerIndex::One) (nullptr for other players).
struct Gamer {
    static SignedInGamer* SignedInGamers(PlayerIndex i = PlayerIndex::One);
};

struct AchievementConfig {
    std::string titleId;      // file name: letters, digits, - _ . only
    std::string titleName;    // shown on the list screen
    std::string profileDir;   // empty = Backend::ProfileDir(), shared by all games so gamerscore adds up
    bool popups = true;       // queue unlock notifications for the overlay
    bool asyncSave = true;    // write the files on a background thread
    std::function<int64_t()> clock;  // Unix seconds; empty = time()
    std::function<void(const char*)> log;  // one line per new unlock
};

class Achievements {
public:
    static bool Initialize(const AchievementConfig& c, const std::vector<Achievement>& definitions);
    // {"achievements":[{"key","name","description","howToEarn","gamerScore","displayBeforeEarned","icon"}]}
    static bool InitializeFromJson(const AchievementConfig& c, const std::string& json);
    // Relative icon paths are taken from the file's folder.
    static bool InitializeFromFile(const AchievementConfig& c, const std::string& path);
    static void Shutdown();  // finishes pending saves and forgets everything
    static bool IsInitialized();
    static const std::string& LastError();
    static const AchievementConfig& Config();
    static AchievementCollection List();
    static bool Award(const std::string& key);
    // Gameplay side (not XNA). Safe to call every frame; no-ops when achievements are off.
    static bool Unlock(const std::string& key);  // true only when this call unlocked it
    static bool IsUnlocked(const std::string& key);
    // Persistent counter per key; reaching the list's "target" unlocks. True only when this call unlocked it. Counters are written
    // with the next unlock, every few seconds (Update) and on Flush.
    static bool AddProgress(const std::string& key, int amount = 1);
    static bool SetProgress(const std::string& key, int value);  // keeps the highest value (e.g. a best score)
    static int Progress(const std::string& key);
    static void WriteDashboardFiles();  // <folder>/lists/<titleId>.json + titles.txt line, read by the collection dashboard
    static void ResetEarned();  // forget this title's unlocks (testing)
    static GamerProfile Profile();
    static void Flush();        // wait until saves are on disk
    static int SaveFailures();
    static void Update();       // run completed async callbacks (the overlay calls it)
    static bool PopUnlocked(Achievement* out);  // next unlock to announce
};

}  // namespace xna
