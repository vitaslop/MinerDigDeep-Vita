// FW: achievements. The 360 side of achievements the console drew itself: the "Achievement unlocked" notification, its sound and
// the Guide's achievement list. Layout, timing and wording are rebuilt from memory of the console (not measured); art, font
// (DejaVu) and chime are our own. Opt in with AchievementsUI::Enable; see docs/ACHIEVEMENTS.md.
// FW: COLLECTION-FEATURE-GATE. All of it shows only with the XNA Games Collection (<xna/collection_features.h>): while that says no, every
// call here does nothing (IsEnabled stays false, notifications are dropped) and unlocks are only saved.
#pragma once
#include <string>
#include <xna/achievements.h>
#include <xna/system_overlay.h>

namespace xna {

enum class NotificationPosition { BottomCenter, BottomLeft, BottomRight, Center, CenterLeft, CenterRight, TopCenter, TopLeft, TopRight };

// The Guide members that concern achievements (XNA: Microsoft.Xna.Framework.GamerServices.Guide).
// Deviation: Guide.NotificationPosition is a Get/Set pair; ShowAchievements was not in XNA (360 players opened the Guide).
struct Guide {
    static NotificationPosition GetNotificationPosition();
    static void SetNotificationPosition(NotificationPosition p);
    static bool IsVisible();  // the achievement list is open
    static void ShowAchievements(PlayerIndex i = PlayerIndex::One);  // enables the UI if needed; players 2-4 ignored
};

struct AchievementsUIOptions {
    bool sound = true;
    std::string soundName;        // a sound the game loaded; empty = built-in chime. A skin's own sound wins over both
    std::string backLabel = "B";  // button name shown on the list screen
    bool prewarm = true;          // one invisible draw on the first frame, so the first popup does not stall (nothing visible changes)
    // FW: ACH-ORIGINAL-SKIN. Look, layout and timing from a skin folder (docs/ACHIEVEMENTS_360.md "Skin folder"). Empty skinDir =
    // <skinRoot>/ach360/<era>. No such folder, or a bad one (one log line) = the built-in look, unchanged. Read on a worker thread;
    // popups wait until it is ready.
    std::string skinDir;
    std::string skinRoot = "ux0:data/xcc";
};

// What is on screen, for games and tests.
struct AchievementsUIState {
    bool popup = false;
    float popupAge = 0;  // seconds
    std::string popupText;
    std::string popupTitle;  // "Achievement unlocked", or the title passed to Notify
    float x = 0, y = 0, w = 0, h = 0;  // popup bounds this moment, back buffer pixels
    bool orbFace = false;   // the popup circle shows the orb (else the trophy or icon)
    float faceWidth = 0;    // 1 = flat on, towards 0 while it turns over
    bool list = false;
    int selected = 0, firstRow = 0;
    uint32_t drawMicros = 0;  // CPU time of the last overlay draw
};

class AchievementsUI {
public:
    // Registers itself as the system overlay, so xna::Game drives it. Games with their own loop call Update and Draw.
    static void Enable(const AchievementsUIOptions& o = AchievementsUIOptions());
    static void Disable();  // frees textures, releases the pad
    static bool IsEnabled();
    static void Update(double seconds);
    static void Draw();
    static void CloseList();
    static AchievementsUIState State();
    // Queues a custom notification in the same popup slot (same timeline, position and sound), e.g. "Avatar award unlocked".
    // Shown after any pending achievement popups, in call order. iconPath (DecodeImage file) is drawn in the circle instead of
    // the trophy; empty or unreadable = trophy. Queued even while disabled (shown once enabled); at most 32 wait, the oldest is
    // dropped. Disable clears the queue. Not in XNA (the 360 drew award notifications itself).
    static void Notify(const std::string& title, const std::string& line, const std::string& iconPath = std::string());
    // FW: REWARDS-LOAD-HITCH. Decodes + uploads a popup icon now (main/render thread, e.g. a loading screen) so the first popup that shows it
    // does not decode on its frame. Same cache as the popup (an unreadable file is remembered as "trophy"). Called while the UI is disabled:
    // the path is kept and loaded at Enable. Disable frees the cache (preload again after a re-Enable). Not in XNA.
    static void PreloadIcon(const std::string& iconPath);
};

}  // namespace xna
