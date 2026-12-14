// EmpireWars - procedural audio: synthesised sound effects, ambience and adaptive music.
// Nothing is loaded from disk; every sound is generated in code.
#pragma once
#include "Game.hpp"
#include "Settings.hpp"

#include <SDL.h>
#include <string>
#include <vector>

namespace ew {

enum class Sfx : uint8_t {
    SwordHit, ArrowShoot, ArrowHit, FireCast, FireBlast, IceShoot, IceHit, WaterCast, WaterSplash,
    Heal, TitanSlam, DeathFire, DeathWater, UnitReady,
    UiClick, UiSelect, UiBuy, UiError, UiOrder, UiPause,
    AlertHorn, CaptureWin, CaptureLose, LordFall, EmperorFall, Inferno, TidalSurge, Victory, Defeat,
    COUNT
};

enum class Theme : uint8_t { Menu, Fire, Water };

class Audio {
public:
    Audio();
    ~Audio();

    // Builds the sound bank and (optionally) opens the audio device. Returns false when no
    // device is available; the game then simply runs silent.
    bool init(const Settings& s, bool openDevice = true);
    void shutdown();
    bool deviceOpen() const { return dev_ != 0; }

    void applySettings(const Settings& s);
    void setMuted(bool m);
    bool muted() const { return muted_; }

    // where the camera looks (world units); used to pan and attenuate positional sounds
    void setListener(Vec2 center, float halfW, float halfH, float zoom);

    // UI / global sounds
    void play(Sfx s, float gain = 1.f, float pan = 0.f, float pitch = 1.f, int variant = -1);
    // positional sounds (pan and volume follow the camera)
    void playAt(Sfx s, Vec2 pos, float gain = 1.f, float pitch = 1.f);
    // translate a game event into sound. `player` is the empire the human controls (-1: spectator)
    void handleEvent(const GameEvent& e, int player);

    void setMusic(Theme t, float intensity);                 // target theme and battle intensity 0..1
    void setAmbience(float fire, float water, float battle); // 0..1 each
    void duck(float amount, float seconds);                  // briefly lower the music/ambience

    // ---- offline use (tests, export) ----
    void mix(float* interleavedStereo, int frames);          // the same mixer the device calls
    int  variants(Sfx s) const;
    const std::vector<float>& sample(Sfx s, int variant) const;
    static const char* name(Sfx s);
    float peakSinceReset();
    uint64_t framesMixed() const;      // total frames produced so far (tells whether the device callback runs)
    int   activeVoices() const;

    struct Impl;
private:
    Impl* d_ = nullptr;
    SDL_AudioDeviceID dev_ = 0;
    bool muted_ = false;
};

// writes a 16-bit stereo WAV; returns false on failure
bool writeWav(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate = 44100);

} // namespace ew
