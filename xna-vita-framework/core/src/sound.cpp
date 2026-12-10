// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sound.cpp (copied; includes rewritten to <xna/...>).
#include <xna/sound.h>
#include <cmath>

namespace xna {

float SoundEffect::MasterVolume = 1.0f;
bool MediaPlayer::IsRepeating = false;
float MediaPlayer::volume_ = 1.0f;
bool MediaPlayer::paused_ = false;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

float SoundEffect::PitchToRatio(float pitch) { return (float)std::pow(2.0, (double)clampf(pitch, -1.0f, 1.0f)); }

bool SoundEffect::Play(float volume, float pitch, float pan) const {
    return GetBackend()->PlaySfx(stem_, clampf(volume, 0, 1) * MasterVolume, PitchToRatio(pitch), clampf(pan, -1, 1), false) != 0;
}

std::unique_ptr<SoundEffectInstance> SoundEffect::PlayInstance(float volume, float pitch, float pan, bool loop) const {
    auto i = std::make_unique<SoundEffectInstance>(this);
    i->IsLooped = loop; i->SetVolume(volume); i->SetPitch(pitch); i->SetPan(pan); i->Play();
    if (i->State() != SoundState::Playing) return nullptr;
    return i;
}

void SoundEffectInstance::apply() {
    if (voice_) GetBackend()->SetSfx(voice_, volume_ * SoundEffect::MasterVolume, SoundEffect::PitchToRatio(pitch_), pan_);
}

void SoundEffectInstance::Play() {
    if (State() == SoundState::Playing) return;
    voice_ = GetBackend()->PlaySfx(fx_->Stem(), volume_ * SoundEffect::MasterVolume, SoundEffect::PitchToRatio(pitch_), pan_, IsLooped);
}

void SoundEffectInstance::Stop() {
    if (voice_) GetBackend()->StopSfx(voice_);
    voice_ = 0;
}

SoundState SoundEffectInstance::State() const {
    if (voice_ && GetBackend()->SfxActive(voice_)) return SoundState::Playing;
    return SoundState::Stopped;
}

void SoundEffectInstance::SetVolume(float v) { volume_ = clampf(v, 0, 1); apply(); }
void SoundEffectInstance::SetPitch(float p) { pitch_ = clampf(p, -1, 1); apply(); }
void SoundEffectInstance::SetPan(float p) { pan_ = clampf(p, -1, 1); apply(); }

void MediaPlayer::Play(const Song* s) {
    if (!s) return;
    GetBackend()->SetMusicVolume(volume_);
    GetBackend()->PlayMusic(s->Stem(), IsRepeating);
    paused_ = false;  // FW: XNA Play after Pause is playing again (the backend's pause outlived the old song)
    GetBackend()->PauseMusic(false);
}
void MediaPlayer::Stop(int fadeMs) { paused_ = false; GetBackend()->PauseMusic(false); GetBackend()->StopMusic(fadeMs); }
void MediaPlayer::Pause() { paused_ = true; GetBackend()->PauseMusic(true); }
void MediaPlayer::Resume() { paused_ = false; GetBackend()->PauseMusic(false); }
bool MediaPlayer::IsPlaying() { return GetBackend()->MusicPlaying(); }
void MediaPlayer::SetVolume(float v) { volume_ = clampf(v, 0, 1); GetBackend()->SetMusicVolume(volume_); }

static float g_userMusic = 1.0f, g_userSfx = 1.0f;
void (*UserVolumeHook)(float, float) = nullptr;
void SetUserVolumes(float music, float sfx) {
    g_userMusic = clampf(music, 0, 2);
    g_userSfx = clampf(sfx, 0, 1);
    if (UserVolumeHook) UserVolumeHook(g_userMusic, g_userSfx);
}
float UserMusicVolume() { return g_userMusic; }
float UserSfxVolume() { return g_userSfx; }

}  // namespace xna
