// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sound.h (copied; includes rewritten to <xna/...>).
// SoundEffect / SoundEffectInstance / Song / MediaPlayer over the Backend audio calls (the Vita backend maps them to the mixer).
// XNA pitch is -1..1 octaves: playback ratio = 2^pitch. Pan -1..1 (the mixer has no pan yet: see the K6 report).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <xna/backend.h>

namespace xna {

class SoundEffectInstance;
class SoundEffect {
public:
    SoundEffect(const std::string& stem, int durationMs, bool hasLoop) : stem_(stem), durationMs_(durationMs), hasLoop_(hasLoop) {}
    // Fire-and-forget (volume 0..1, pitch -1..1, pan -1..1). Returns false if nothing was started.
    bool Play(float volume = 1.0f, float pitch = 0.0f, float pan = 0.0f) const;
    // FW: EZM-SFX-PLAY4: XNA 3.0 Play(volume,pitch,pan,loop) returning the playing instance (caller owns it; destroying it stops the voice). Null if nothing started.
    std::unique_ptr<SoundEffectInstance> PlayInstance(float volume, float pitch, float pan, bool loop) const;
    const std::string& Stem() const { return stem_; }
    int DurationMs() const { return durationMs_; }
    bool HasLoopRegion() const { return hasLoop_; }
    static float MasterVolume;  // 0..1, multiplies every Play
    static float PitchToRatio(float pitch);
private:
    std::string stem_;
    int durationMs_;
    bool hasLoop_;
};

enum class SoundState { Playing, Paused, Stopped };

class SoundEffectInstance {
public:
    explicit SoundEffectInstance(const SoundEffect* fx) : fx_(fx) {}
    ~SoundEffectInstance() { Stop(); }
    SoundEffectInstance(const SoundEffectInstance&) = delete;
    SoundEffectInstance& operator=(const SoundEffectInstance&) = delete;
    void Play();
    void Stop();
    SoundState State() const;
    bool IsLooped = false;  // set before Play
    void SetVolume(float v);
    void SetPitch(float p);
    void SetPan(float p);
    float Volume() const { return volume_; }
    float Pitch() const { return pitch_; }
    float Pan() const { return pan_; }
private:
    void apply();
    const SoundEffect* fx_;
    uint32_t voice_ = 0;
    float volume_ = 1, pitch_ = 0, pan_ = 0;
};

class Song {
public:
    explicit Song(const std::string& stem) : stem_(stem) {}
    const std::string& Stem() const { return stem_; }
private:
    std::string stem_;
};

class MediaPlayer {
public:
    static void Play(const Song* s);  // crossfades like the audio module does; repeats if IsRepeating
    static void Stop(int fadeMs = 0);
    static bool IsPlaying();
    static void Pause();   // XNA MediaPlayer.Pause: keeps the position (the Vita drains its small buffer, then silence)
    static void Resume();
    static bool IsPaused() { return paused_; }
    static void SetVolume(float v);
    static float Volume() { return volume_; }
    static bool IsRepeating;
private:
    static float volume_;
    static bool paused_;
};

// K25 (port setting, not in the 360 game): the player's music and sound-effect volumes, multiplied on top of the game's own
// levels in the mixer (1, 1 = the original mix). Music 0..2 (the game plays music at 0.5, so 2 = full scale), sfx 0..1.
void SetUserVolumes(float music, float sfx);
float UserMusicVolume();
float UserSfxVolume();
extern void (*UserVolumeHook)(float music, float sfx);  // main360: audio_set_user_gains; null on host

}  // namespace xna
