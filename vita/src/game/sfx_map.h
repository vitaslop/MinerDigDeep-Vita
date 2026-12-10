// Game sound effects (card G4): maps the per-frame sim events + loop state to audio calls, as SoundsPlayer / Sounds /
// SoundsGUI of the original. Pure logic: only audio.h is called, so the host test stubs the audio API.
#pragma once
#include "physics_common.h"
#include "../ui/ui_model.h"

namespace mdd {

// Same values as phys::LoopClip (physics_player.h).
enum { SFX_LOOP_NONE = 0, SFX_LOOP_DRILL = 1, SFX_LOOP_GRABHOOK = 2 };

// Loop state the events cannot carry (copy from sim each frame). Unused fields stay 0.
struct SfxState {
    int loopClip = 0;            // phys::LoopClip of the player presentation (drill / grabhook working)
    bool loopPlaying = false;    // PlayerPresentation.loopPlaying
    float loopPitch = 1, loopVolume = 1;
    int liftCount = 0;           // up to 8 entries; fill with sfx_add_lift
    int liftId[8] = {};          // which lift each entry is (index in the mine)
    float liftVelocity[8] = {};  // LiftModel.platformVelocity
    bool liftSilent[8] = {};     // LiftDescriber.IsSeekingSilently
    float listenerX = 0, listenerY = 0;   // GAME: H7 AudioListener = the camera (z -10)
};

// GAME: LiftObject motor loop condition
inline bool sfx_lift_audible(float velocity, bool silent) { return (velocity > 1.6f || velocity < -1.6f) && !silent; }
// GAME: every lift has its own AudioSource in the original, so offer all of them: only audible ones take an entry
inline void sfx_add_lift(SfxState& st, int id, float velocity, bool silent) {
    if (st.liftCount >= 8 || !sfx_lift_audible(velocity, silent)) return;
    st.liftId[st.liftCount] = id; st.liftVelocity[st.liftCount] = velocity; st.liftSilent[st.liftCount] = false;
    st.liftCount++;
}

// GAME: H7 CaveInAudio "Audio source.prefab": logarithmic rolloff 6..25 and 3D pan, from the camera at z = -10
void sfx_cave_gain(float srcX, float srcY, float lisX, float lisY, float* gain, float* pan);
void sfx_set_paused(bool paused);                  // L2p: silence gameplay loops while a menu pauses the game
void sfx_reset(void);                       // stop loops, forget cave-in areas (new game / leave mine)
void sfx_set_resource_dug(int resource);    // Tutorial.HasResourceBeenDug restore from the save
// Call once per frame with sim.events (n entries) and the frame dt; st may be NULL (no loops).
void sfx_dispatch(const phys::SimEvent* events, int n, float dt, const SfxState* st = 0);
void sfx_ui(mdd_ui::UiSound s);                     // UI sounds (SoundsGUI)
void sfx_clear_resources_dug(void);                 // new save: no resource seen yet
// GameScreen one-shots without a sim event (card G6).
void sfx_equip(void);                               // Sounds.EquipItem (dig swap / usable item change)
void sfx_rock_impact(float volume);                 // ImpactOfFallingRock.prefab AudioSource (fall_thud_3)
void sfx_new_discovery(void);                       // Sounds.ResourceNewDiscovery (first blueprint)
void sfx_bag_full_warning(void);                    // Sounds.BagFullWarning
void sfx_sell_cart(int resourcesSold);              // SoundsGUI.ShopSellSingle / ShopSellMultiple (n > 1)

} // namespace mdd
