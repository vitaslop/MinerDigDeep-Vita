// Card L2f: the PC game's splash, loading fade and the screens F1a left out (decomp/MainAssembly SplashController,
// LoadingScreen, TutorialCleanupScreen, LunarNewYearIntroPopup, PopupStatistics). Host-testable (DrawList only);
// ui_draw_splash / ui_draw_loading_* in ui_gl.cpp do the GL part. main.cpp hooks: objectives/L2f_report.md.
#pragma once
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>
#include "ui_core.h"

namespace mdd_ui {

// ---------- LoadingScreen.cs ----------
// Two black layers: "under UI" (FollowCamera.SetFadeToBlack when the camera is > 15 units from its destination, max
// 0.66, with an 80 px spinner) and "over everything" (BeginLoadingFadeIn at a load / new game, gone 0.2 s later).
// FW: fade-to-black state of a loading screen (mixed with game logic: the 0.2 s / 0.5 s / 0.66 constants)
class LoadingFade {
public:
    void begin_loading_fade_in() { load_ = 1; spinT_ = 0; }   // BeginLoadingFadeIn (also restarts the spinner clip)
    void set_fade_to_black(bool black) { dest_ = black ? 1.0f : 0.0f; }
    void clear_loading_screen() { load_ = 0; }
    void update(float dt, bool sessionReady);                    // Update: nothing while GameController.Session == null
    float under_alpha() const;   // _underUIFadeBlackOverlay.color.a
    bool under_active() const;   // _underUILoadingObject active
    float over_alpha() const;    // _fadeBlackOverlay.color.a
    bool over_active() const;    // _loadingObject active
    float spinner_alpha() const; // _loadingSpinner.color.a (over layer only)
    float spinner_angle() const; // loading_spinner_spin clip, degrees (z, counterclockwise)
    void draw_under(Ui& ui, DrawList& out) const;   // appends canvas quads
    void draw_over(Ui& ui, DrawList& out) const;
    float raw_load() const { return load_; }
    float raw_fade() const { return fade_; }
private:
    float load_ = 0, fade_ = 0, dest_ = 0, spinT_ = 0;
};
LoadingFade& ui_loading();
void ui_draw_loading_under();   // GL: after the world, before the HUD (FadeBlackUnderUI is the canvas' first child)
void ui_draw_loading_over();    // GL: after the menus (FadeBlackOverlay is the last child)

// ---------- SplashController.cs + splash.unity ----------
// Phases: LOADING (spinner; the game calls set_loaded() once its session is ready), READY ("Press [START] to begin."),
// ACCEPTED (one fade frame), DONE. BeginGame is <Gamepad>/start (InputsConfiguration.asset).
// GAME: splash scene layout and intro animation (splash_intro.anim)
class Splash {
public:
    enum Phase { LOADING, READY, ACCEPTED, DONE };
    void start(const std::string& version);   // version for "version label" ({version})
    bool needs_load() const { return phase_ == LOADING && frames_ >= 1 && !loaded_; }   // after one drawn frame
    void set_loaded() { loaded_ = true; }
    void update(uint32_t pressed, float dt);    // BTN_* pressed this frame
    void draw(Ui& ui, DrawList& out) const;
    Phase phase() const { return phase_; }
    bool done() const { return phase_ == DONE; }
    bool active() const { return started_ && phase_ != DONE; }
    float fade_alpha() const;                   // _fadeToBlack alpha (ring-buffer average of the load progress)
    float time() const { return t_; }
private:
    bool started_ = false, loaded_ = false;
    Phase phase_ = DONE;
    float t_ = 0;
    int frames_ = 0, fadeFrames_ = 0;
    std::string version_;
};
Splash& ui_splash();
void ui_draw_splash();   // GL: the whole frame (the splash scene has its own camera)

// ---------- TutorialCleanupScreen.cs ----------
// The game side the coroutine drives (World, FollowCamera). Positions in world units, y up.
// GAME: tutorial cleanup hooks into World / FollowCamera
struct TutorialCleanupHost {
    std::function<void()> create_tutorial_light;            // World.CreateTutorialLight
    std::function<void()> clear_tutorial_light;             // World.ClearTutorialLight
    std::function<void()> clear_tutorial_stones;            // World.ClearTutorialStones
    std::function<void(bool, float, float)> camera_override;   // FollowCamera.DestinationOverride (false = null)
    std::function<void(float*, float*)> camera_position;    // FollowCamera.Position
    std::function<void(float*, float*)> character_position; // PlatformerCharacter.Position
    std::function<void(float, float)> tutorial_light;       // light offset y and scale factor of its initial size
    std::function<void()> start_tutorial_light_shrink;      // called when the shrink loop (CAM_BACK) starts
};
// Opens the screen (GameScreen.OnOpenShop when World.WillShopKeeperClearStones()).
void ui_open_tutorial_cleanup(const TutorialCleanupHost& host);
// Per frame while the screen is open: advances the coroutine. True = the screen is open (the camera must keep
// moving: TutorialCleanupScreen unpauses FollowCamera while the game itself stays paused).
bool ui_tutorial_cleanup_tick(float dt);
Screen* make_tutorial_cleanup_screen(const TutorialCleanupHost& host);

// ---------- LunarNewYearIntroPopup.cs ----------
// PendingFeatures.LunarNewYear2021 = false in the shipped game and nothing constructs the popup: it never shows. The
// gate keeps that (featureOn false); a test switch may pass true to see the screen.
const bool kLunarNewYear2021 = false;
Screen* make_lunar_new_year_intro_popup();
// GAME: true when the intro should open now; getAndSet is Tutorial.GetAndSet(LunarNewYear2021FirstShopOpen).
bool lunar_new_year_intro_gate(bool featureOn, const std::function<bool()>& getAndSet);
void ui_open_lunar_new_year_intro();

// ---------- PopupStatistics.cs ----------
struct UiStatistics {
    int64_t totalPlayTimeTicks = 0;    // SessionStorage.totalPlayTime
    int mineType = MINE_ORIGINAL;
    int64_t totalMoneyEarned = 0;
    std::vector<int> resourceSoldCounts;   // by Resources value
};
// The two columns PopupStatistics.ViewPrepared builds (labels, values).
void statistics_columns(const Ui& ui, const UiStatistics& s, std::string* labels, std::string* values);
Screen* make_popup_statistics(const UiStatistics& s);
void ui_show_statistics(const UiStatistics& s);   // GameScreen.OnViewStatistics: OpenOverlayAsync

// FW: draw a caller-built canvas DrawList with the UI's projection (ui_gl.cpp)
void ui_draw_list(const DrawList& dl);

} // namespace mdd_ui
