// In-game HUD (card G10): HUD.prefab layout drawn with the pack's UI sprites and fonts, driven like
// HUDMainViewInterface / HUDSignViewInterface / HUDControlHint / HUDMultiBall / GameScreen.OnInputContextChange.
// The game fills a HudFrame each frame (no game types here); the HUD keeps its own animation state (sign queue,
// sell summary, use-item slide, hint fade). Host-testable (draws into a DrawList).
#pragma once
#include <string>
#include <vector>
#include "ui_core.h"

namespace mdd_ui {

// Vita buttons for the hint key icons (GUI gamepad sprites, InputControlPresentationData).
enum HudButton { HB_NONE, HB_SQUARE, HB_CROSS, HB_CIRCLE, HB_TRIANGLE, HB_L, HB_R, HB_SELECT, HB_START, HB_DPAD_UP,
                 HB_DPAD_DOWN, HB_DPAD_LEFT, HB_DPAD_RIGHT,
                 HB_LSTICK, HB_LS_UP, HB_LS_DOWN, HB_LS_LEFT, HB_LS_RIGHT, HB_RS_UP, HB_RS_DOWN, HB_RS_LEFT, HB_RS_RIGHT };
enum HudLoc { HL_ORIGINAL, HL_SCREEN, HL_WORLD };   // HUDControlHint.LocationType

struct HudHint {
    bool visible = false;
    std::string key;           // string table key of the label
    int button = HB_NONE;      // HB_NONE = label only
    int action = -1;           // H6: ACT_* of input.h; >= 0 = show its current binding instead of `button`
    int loc = HL_ORIGINAL;
    float x = 0, y = 0;        // HL_SCREEN: anchor 0..1 (y up); HL_WORLD: screen px (y down) of the world point
};

struct HudItem { bool valid = false; int type = 0, level = 0, variation = 0; };

struct HudFrame {
    int depth = 0;
    bool aboveGround = true;          // DigControlIcon hidden above ground
    HudItem bag; int bagUsed = 0, bagCap = 0;
    HudItem dig; int digCount = 0; bool digIsStack = false;   // current dig item (Drill / PickAxe / Hammer)
    int hammerHealth = 0;             // CalculateHammerAmount health (0..3); digCount = hammers for the hammer
    int drillFuel = 0, drillFuelCap = 0, drillFuelCapLevel0 = 1; HudItem drillTank;
    HudItem use; bool useEnabled = false;   // CurrentItemIgnoreEnabled / CurrentItem.HasValue
    HudHint hint1;                    // InputControlHint (context / tutorial)
    HudHint hint3;                    // InputControlHint3 (put away / take out)
    bool multiBall = false; float multiBallX = 0, multiBallY = 0; bool multiBallUp = false;   // tutorialJumpClimp
    bool rescue = false;              // StuckInMineHelp
    int liftRemaining = 0;            // LiftExtension: shown when != 0
};

class Hud {
public:
    void reset();                     // new game / load: queue, summary, transitions cleared
    // HUDSignViewInterface.ShowSign: sprite index (ui assets) and text (already translated, may be empty).
    void show_sign(int sprite, const std::string& text, bool urgent);
    void clear_signs();
    void show_sell_summary(const std::string& text);   // SellSummaryAnim "show"
    void update(const HudFrame& f, float dt);           // dt 0 = paused
    void draw(Ui& ui, DrawList& out) const;   // appends (does not clear) canvas-unit quads
    // diagnostics / tests
    bool sign_visible() const { return signT_ >= 0 && signT_ < 1.8333334f; }
    int queued_signs() const { return (int)queue_.size(); }
private:
    struct Sign { int sprite; std::string text; };
    HudFrame f_;
    std::vector<Sign> queue_;
    float signCooldown_ = 0, signT_ = -1, sellT_ = -1, time_ = 0, useT_ = -1;
    Sign cur_;
    std::string sell_;
    float hintAlpha_ = 1, hintLastX_ = -1e9f, hintLastY_ = -1e9f; int hintLastLoc_ = -1;
};

const char* hud_button_sprite(int button);
// FW: input glyph presentation (UIInputControlDisplay): button of a raw pad bit / of an action's current binding,
// string key of the glyph's localized label (0 = none), and the sprite rotation in degrees counterclockwise.
int hud_button_for_mask(uint32_t rawBit);
int hud_button_for_action(int act);                 // HB_NONE when act < 0
const char* hud_button_label_key(int button);
float hud_button_rotation(int button);
// FW: label text size that keeps a glyph label inside its icon area (CJK labels are wider than "LS")
float hud_button_label_size(const Ui& ui, int button, const std::string& label, float maxW);
// FindForDisplay: icon sprite of an item (level or variation as the item type uses), -1 if none.
int hud_item_icon(const Ui& ui, const HudItem& it);

} // namespace mdd_ui
