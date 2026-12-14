// EmpireWars - shared constants, math helpers and unit statistics.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ew {

// ---------------------------------------------------------------- world ---
constexpr int   GRID  = 64;                    // tiles per side (world is square)
constexpr int   CELLS = GRID * GRID;
constexpr int   TILE  = 20;                    // pixels per tile
constexpr float WORLD = float(GRID * TILE);    // world side length in pixels
constexpr int   NUM_REGIONS = 12;              // provinces, each with a castle and a Lord (6 per empire)

// -------------------------------------------------------------- balance ---
constexpr float INCOME_PER_TILE  = 0.0047f;    // gold / second / controlled tile
constexpr float START_GOLD       = 250.f;
constexpr int   POP_CAP          = 90;         // max soldiers (incl. queued) per empire
constexpr int   MAX_QUEUE        = 5;          // training queue length per castle
constexpr float CONQUEST_LOCK    = 12.f;       // seconds a conquered castle cannot recruit
constexpr float BURN_DPS         = 4.f;        // damage / second while burning
constexpr float SLOW_FACTOR      = 0.55f;      // speed multiplier while slowed
constexpr float CAPTURE_SPEED    = 0.40f;      // tile progress / second / unit
constexpr float ABILITY_COOLDOWN = 30.f;

// ----------------------------------------------------------------- math ---
struct Vec2 {
    float x = 0, y = 0;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    float length() const { return std::sqrt(x * x + y * y); }
    float lengthSq() const { return x * x + y * y; }
    Vec2 normalized() const { float l = length(); return l > 1e-6f ? Vec2{x / l, y / l} : Vec2{1, 0}; }
};
inline float dist(Vec2 a, Vec2 b) { return (a - b).length(); }
inline float distSq(Vec2 a, Vec2 b) { return (a - b).lengthSq(); }
inline Vec2  polar(float angle, float r) { return {std::cos(angle) * r, std::sin(angle) * r}; }

// -------------------------------------------------------------- enums ---
enum class Empire : uint8_t { Fire = 0, Water = 1 };
inline Empire opposite(Empire e) { return e == Empire::Fire ? Empire::Water : Empire::Fire; }
inline int    idx(Empire e) { return static_cast<int>(e); }
inline const char* empireName(Empire e) { return e == Empire::Fire ? "Fire Empire" : "Water Empire"; }

enum class UnitType : uint8_t { Soldier = 0, Archer, Mage, Titan, Emperor, Lord };
constexpr int NUM_BUYABLE = 4;
constexpr int NUM_TYPES   = 6;

// seconds a castle needs to train one unit
inline float trainTime(UnitType t) {
    switch (t) {
    case UnitType::Soldier: return 3.f;
    case UnitType::Archer:  return 4.f;
    case UnitType::Mage:    return 6.f;
    case UnitType::Titan:   return 10.f;
    default:                return 0.f;
    }
}
// Titans are heavy: only the Emperor's castle can build them
inline bool trainableAt(UnitType t, bool capital) { return capital || t != UnitType::Titan; }
// Emperors and Lords never move
inline bool isStatic(UnitType t) { return t == UnitType::Emperor || t == UnitType::Lord; }

enum class Order : uint8_t { Capture, Assault, Defend, Rally };
enum class Difficulty : uint8_t { Easy, Normal, Hard };

inline const char* difficultyName(Difficulty d) {
    return d == Difficulty::Easy ? "Easy" : d == Difficulty::Normal ? "Normal" : "Hard";
}
inline float difficultyIncome(Difficulty d) {
    return d == Difficulty::Easy ? 0.80f : d == Difficulty::Normal ? 1.0f : 1.25f;
}

// -------------------------------------------------------------- stats ---
struct UnitStats {
    const char* name;
    const char* role;
    float hp, damage, range, cooldown, speed, radius;
    float splash;    // splash radius for area attacks (0 = single target)
    float capture;   // tile capture strength
    float burn;      // seconds of burning applied on hit
    float slow;      // seconds of slow applied on hit
    float heal;      // hit points restored to allies per attack
    int   cost;
    bool  melee() const { return range <= 40.f; }
};

// [empire][unit type]
inline const UnitStats UNIT_STATS[2][NUM_TYPES] = {
    // ------------------------------ Fire: high damage, burning, fragile ---
    {
        {"Flame Blade",  "Fast melee, sets foes ablaze",    100, 14,  20, 0.7f, 62, 7.0f,  0, 1.0f, 2.0f, 0,    0,   50},
        {"Ember Archer", "Ranged flaming arrows",            58, 12, 125, 1.0f, 56, 6.5f,  0, 0.8f, 3.0f, 0,    0,   70},
        {"Pyromancer",   "Fireball, burns an area",          70, 24, 105, 1.8f, 46, 7.0f, 34, 0.8f, 3.0f, 0,    0,  120},
        {"Magma Titan",  "Heavy tank, ground slam",         380, 30,  26, 1.3f, 34, 11.f, 28, 1.5f, 2.5f, 0,    0,  220},
        {"Fire Emperor", "Ruler of the Fire Empire",       1400, 22, 140, 1.0f,  0, 16.f,  0, 0.0f, 3.0f, 0,    0,    0},
        {"Fire Lord",    "Governs a region of the Empire",  720, 20, 130, 1.1f,  0, 12.f,  0, 0.0f, 3.0f, 0,    0,    0},
    },
    // ------------------------------ Water: tough, slowing, healing --------
    {
        {"Tide Guard",   "Sturdy melee defender",           138, 12,  20, 0.8f, 58, 7.0f,  0, 1.0f, 0,    0,    0,   50},
        {"Frost Archer", "Ranged, chills and slows",         74, 10.5f, 130, 1.0f, 56, 6.5f,  0, 0.8f, 0,    2.5f, 0,   70},
        {"Tide Priest",  "Heals allies, weak water bolt",    85,  7, 110, 1.5f, 46, 7.0f,  0, 0.8f, 0,    0,   22,  110},
        {"Kraken Guard", "Heavy tank, slowing sweep",       480, 23,  26, 1.4f, 32, 11.f, 26, 1.5f, 0,    2.0f, 0,  220},
        {"Water Emperor","Ruler of the Water Empire",      1700, 16, 140, 1.0f,  0, 16.f,  0, 0.0f, 0,    0,    0,    0},
        {"Water Lord",   "Governs a region of the Empire",  740, 12, 135, 1.1f,  0, 12.f,  0, 0.0f, 0,    1.5f, 0,    0},
    },
};

inline const UnitStats& statsFor(Empire e, UnitType t) { return UNIT_STATS[idx(e)][static_cast<int>(t)]; }

inline const char* abilityName(Empire e) { return e == Empire::Fire ? "Inferno" : "Tidal Surge"; }
inline float abilityRadius(Empire e) { return e == Empire::Fire ? 140.f : 150.f; }

// ---------------------------------------------------------- grid helpers ---
inline int cellAt(int cx, int cy) { return cy * GRID + cx; }
inline int cellOf(Vec2 p) {
    int cx = std::clamp(int(p.x / TILE), 0, GRID - 1);
    int cy = std::clamp(int(p.y / TILE), 0, GRID - 1);
    return cellAt(cx, cy);
}
inline Vec2 cellCenter(int c) { return {(c % GRID + 0.5f) * TILE, (c / GRID + 0.5f) * TILE}; }

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

} // namespace ew
