// Port of MusicController.Update/PlayMusic (decomp/MainAssembly/Granite/MusicController.cs).
// Unity pitch 1.189 on the above-ground track is not applied (audio.h music has no pitch).
#include "music_map.h"
#include "../audio/audio.h"
#include <stddef.h>

namespace mdd {

static const char* const ABOVE = "above_ground_music_0";
// BelowGround[0..2] of the Music object (docs/REF_save_audio_i18n.md); prefix match finds the *_fadeout oggs.
static const char* const BELOW[3] = {"music_under_3", "music_under_7", "music_under_2"};

static int g_mode = 0;          // clip kind: 0 none, 1 above, 2 below
static int g_last = -1;         // _lastBelowGroundIndex
static int g_cur = -1;          // chosen below index
static bool g_playing = false;  // source "isPlaying" (a delayed start counts as playing, as in Unity)
static bool g_started = false;  // the audio call for the current clip was made
static float g_cooldown = 0, g_delay = 0, g_fade = 1;
static unsigned g_rng = 1;
static int g_lastVol = -1;      // volume seen last frame (-1 none)

static int rnd(int lo, int hi) {  // [lo,hi)
    g_rng = g_rng * 1664525u + 1013904223u;
    return lo + (int)((g_rng >> 8) % (unsigned)(hi - lo));
}

void music_reset(unsigned seed) {
    g_mode = 0; g_last = -1; g_cur = -1; g_playing = false; g_started = false;
    g_cooldown = 0; g_delay = 0; g_fade = 1; g_rng = seed ? seed : 1; g_lastVol = -1;
    audio_stop_music(0);
    audio_set_music_fade(1.0f);
}
int music_mode(void) { return g_mode; }
int music_below_index(void) { return g_last; }

static void play_music(bool above) {
    audio_set_crossfade_ms(0);         // the original has no crossfade: music_update fades by gain
    if (above) {
        g_mode = 1; g_cooldown = 0; g_playing = true; g_started = true; g_delay = 0;
        audio_set_music_pitch(1.189f);   // Music above-ground AudioSource pitch (G11)
        audio_play_music(ABOVE, 1);
        return;
    }
    int n = rnd(0, 2);                 // Random.Next(Length - 1): indices 0..1, 2 only via the repeat bump
    if (n == g_last) n = (n + 1) % 3;
    g_mode = 2; g_cur = n; g_last = n;
    g_cooldown = (float)rnd(3, 20);
    g_delay = g_cooldown - 1.0f;       // PlayDelayed(cooldown - 1)
    g_playing = true; g_started = false;
}

void music_update(bool aboveGround, bool caveInActive, bool paused, float dt) {
    (void)caveInActive;
    (void)paused;                      // AudioListener.pause is never set by the original
    g_cooldown -= dt;
    if (g_cooldown < 0) g_cooldown = -1;
    const int vol = audio_get_music_volume();
    if (g_lastVol >= 0 && vol != g_lastVol) g_cooldown = -1;   // SetMusicVolume zeroes the cooldown
    g_lastVol = vol;
    if (vol == 0) {                    // original stops the source and returns
        if (g_playing) audio_stop_music(0);
        g_playing = false; g_started = false;
        return;
    }
    // a started track that ended on its own (audio keeps no "ended" flag for non-loop tracks beyond NULL current)
    if (g_playing && g_started && g_mode == 2 && audio_current_music() == NULL) g_playing = false;
    // delayed start of a below-ground track
    if (g_playing && !g_started && g_mode == 2) {
        g_delay -= dt;
        if (g_delay <= 0) { audio_set_music_pitch(1.0f); audio_play_music(BELOW[g_cur], 0); g_started = true; }
    }
    bool clipIsAbove = g_mode == 1;
    if (clipIsAbove != aboveGround) {  // fade the running track; stop only once silent, so a quick return keeps it
        g_fade -= dt * 2;
        if (g_fade <= 0) {
            g_fade = 0;
            if (g_playing) audio_stop_music(0);
            g_playing = false; g_started = false;
        }
    } else if (g_fade < 1) {
        g_fade += dt * 2;
        if (g_fade > 1) g_fade = 1;
    }
    audio_set_music_fade(g_fade);
    if (!g_playing && g_cooldown < 0) play_music(aboveGround);
}

} // namespace mdd
