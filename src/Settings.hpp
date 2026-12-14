// EmpireWars - user settings (audio volumes, visual options), stored in a small ini file.
#pragma once
#include <string>

namespace ew {

struct Settings {
    // audio
    float master = 0.8f;
    float sfx = 1.0f;
    float music = 0.6f;
    float ambience = 0.7f;
    // visuals
    bool shake = true;            // screen shake on big impacts
    bool damageNumbers = false;   // floating damage numbers
    int  dayNight = 1;            // 0 = off (always day), 1 = slow day/night cycle
    int  quality = 2;             // 0 low, 1 medium, 2 high (particles, lights, decorations)
    bool fullscreen = false;

    bool load();                  // returns false if there was no file
    bool save() const;
    static std::string path();
};

// Rows of the settings screen, shared by the renderer (drawing) and main (input).
enum class SettingsRow { Master, Sfx, Music, Ambience, Shake, DamageNumbers, DayNight, Quality, Fullscreen, Back, COUNT };

} // namespace ew
