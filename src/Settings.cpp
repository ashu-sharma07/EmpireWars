#include "Settings.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ew {

std::string Settings::path() {
    namespace fs = std::filesystem;
    fs::path base;
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) base = x;
    else if (const char* h = std::getenv("HOME"); h && *h) base = fs::path(h) / ".config";
    else return "empirewars.ini";
    return (base / "EmpireWars" / "settings.ini").string();
}

bool Settings::load() {
    std::ifstream in(path());
    if (!in) return false;
    std::string line;
    auto clamp01 = [](float v) { return std::clamp(v, 0.f, 1.f); };
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        try {
            if (k == "master") master = clamp01(std::stof(v));
            else if (k == "sfx") sfx = clamp01(std::stof(v));
            else if (k == "music") music = clamp01(std::stof(v));
            else if (k == "ambience") ambience = clamp01(std::stof(v));
            else if (k == "shake") shake = std::stoi(v) != 0;
            else if (k == "damage_numbers") damageNumbers = std::stoi(v) != 0;
            else if (k == "day_night") dayNight = std::clamp(std::stoi(v), 0, 1);
            else if (k == "quality") quality = std::clamp(std::stoi(v), 0, 2);
            else if (k == "fullscreen") fullscreen = std::stoi(v) != 0;
        } catch (...) {   // ignore malformed values, keep defaults
        }
    }
    return true;
}

bool Settings::save() const {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path()).parent_path(), ec);
    std::ofstream out(path());
    if (!out) return false;
    out << "# Empire Wars settings\n"
        << "master=" << master << "\nsfx=" << sfx << "\nmusic=" << music << "\nambience=" << ambience << "\n"
        << "shake=" << shake << "\ndamage_numbers=" << damageNumbers << "\nday_night=" << dayNight << "\n"
        << "quality=" << quality << "\nfullscreen=" << fullscreen << "\n";
    return bool(out);
}

} // namespace ew
