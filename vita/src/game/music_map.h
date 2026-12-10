// Music selection (card G9): same behaviour as MusicController of the original. Pure logic: only audio.h is called.
// Above ground: above_ground_music_0 loops. Below ground: one of three tracks (no loop) after a 2-18 s gap. Changing
// side fades the track out (0.5 s; returning sooner fades it back in) and then starts the other side's music. Menus do
// not stop it; changing the volume ends the gap timer. Cave-ins do not change the music in the original
// (CaveInAudio only plays an SFX loop), so that flag is accepted but unused.
#pragma once

namespace mdd {

void music_reset(unsigned seed = 1);   // new game / leave mine: forget current track and gap timers
// Call once per frame. aboveGround = Character.IsAboveGround. paused is ignored: the original never sets
// AudioListener.pause, so its MusicController runs unchanged under menus.
void music_update(bool aboveGround, bool caveInActive, bool paused, float dt);
// Test/diagnostic: 0 none, 1 above-ground track chosen, 2 below-ground track chosen (waiting or playing).
int music_mode(void);
int music_below_index(void);           // last chosen BelowGround index 0..2, -1 none

} // namespace mdd
