// EmpireWars - shared constants, math helpers and unit statistics.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ew {

// ---------------------------------------------------------------- world ---
constexpr int   GRID  = 96;                    // tiles per side (world is square)
constexpr int   CELLS = GRID * GRID;
constexpr int   TILE  = 20;                    // pixels per tile
constexpr float WORLD = float(GRID * TILE);    // world side length in pixels
constexpr int   NUM_REGIONS = 16;              // provinces, each with a castle and a Lord (8 per empire)

// -------------------------------------------------------------- balance ---
constexpr float INCOME_PER_TILE  = 0.0021f;    // gold / second / controlled tile
constexpr float START_GOLD       = 250.f;
constexpr int   POP_CAP          = 90;         // base army limit (incl. queued units) per empire
constexpr int   MAX_QUEUE        = 5;          // training queue length per castle
constexpr float CONQUEST_LOCK    = 12.f;       // seconds a conquered castle cannot recruit
constexpr float BURN_DPS         = 4.f;        // damage / second while burning
constexpr float SLOW_FACTOR      = 0.55f;      // speed multiplier while slowed
constexpr float CAPTURE_SPEED    = 0.40f;      // tile progress / second / unit
constexpr float ABILITY_COOLDOWN = 30.f;
constexpr float UNIT_SPEED_MULT  = 1.0f;       // all unit speeds (the world is bigger, so units move faster)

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

// ------------------------------------------------------------- terrain ---
// Terrain never blocks movement (there is no pathfinding): it only changes how fast units move,
// how much damage they take and how far they shoot. Units steer locally towards faster ground.
enum class Terrain : uint8_t { Plain = 0, River, Ford, Bridge, Mountain };

inline float terrainSpeed(Terrain t) {
    switch (t) {
    case Terrain::River:    return 0.45f;
    case Terrain::Ford:     return 0.80f;
    case Terrain::Bridge:   return 1.10f;
    case Terrain::Mountain: return 0.55f;
    default:                return 1.0f;
    }
}
inline float terrainDefense(Terrain t) {        // multiplier on damage taken
    return t == Terrain::Mountain ? 0.80f : t == Terrain::River ? 1.10f : 1.0f;
}
inline float terrainRange(Terrain t) { return t == Terrain::Mountain ? 1.15f : 1.0f; }   // high ground shoots farther
inline const char* terrainName(Terrain t) {
    switch (t) {
    case Terrain::River:    return "RIVER";
    case Terrain::Ford:     return "FORD";
    case Terrain::Bridge:   return "BRIDGE";
    case Terrain::Mountain: return "MOUNTAIN";
    default:                return "PLAINS";
    }
}
inline const char* terrainEffect(Terrain t) {
    switch (t) {
    case Terrain::River:    return "SLOW (-55%), EXPOSED (+10% DAMAGE TAKEN)";
    case Terrain::Ford:     return "SHALLOW CROSSING, SLOW (-20%)";
    case Terrain::Bridge:   return "FAST ROAD (+10%)";
    case Terrain::Mountain: return "SLOW (-45%), -20% DAMAGE TAKEN, +15% RANGE";
    default:                return "";
    }
}

// ------------------------------------------------------- region traits ---
enum class Trait : uint8_t { None = 0, GoldMine, Barracks, Fortress, Shrine, Forge, Harbor };
constexpr int NUM_TRAITS = 7;

constexpr float GOLD_MINE_INCOME   = 1.6f;    // gold / second
constexpr float BARRACKS_TIME      = 0.70f;   // training time multiplier at a Barracks castle (it also trains two at a time)
constexpr float FORTRESS_LORD_HP   = 1.35f;
constexpr float FORTRESS_DEFENSE   = 0.60f;   // damage multiplier beside the castle (normal: 0.75)
constexpr float SHRINE_COOLDOWN    = 4.f;     // seconds off the Emperor power cooldown per Shrine
constexpr float SHRINE_MIN_COOLDOWN= 14.f;
constexpr float FORGE_DAMAGE       = 0.08f;   // +8% damage for all units per Forge
constexpr int   HARBOR_POP         = 10;      // extra army limit per Harbor

inline const char* traitName(Trait t) {
    switch (t) {
    case Trait::GoldMine: return "GOLD MINE";
    case Trait::Barracks: return "BARRACKS";
    case Trait::Fortress: return "FORTRESS";
    case Trait::Shrine:   return "SHRINE";
    case Trait::Forge:    return "FORGE";
    case Trait::Harbor:   return "HARBOR";
    default:              return "";
    }
}
inline const char* traitEffect(Trait t) {
    switch (t) {
    case Trait::GoldMine: return "+1.6 GOLD PER SECOND";
    case Trait::Barracks: return "TRAINS 2 AT ONCE AND 30% FASTER";
    case Trait::Fortress: return "STRONGER WALLS, LORD HAS +35% HEALTH";
    case Trait::Shrine:   return "EMPEROR POWER RECHARGES 4 SECONDS FASTER";
    case Trait::Forge:    return "ALL YOUR UNITS DEAL +8% DAMAGE";
    case Trait::Harbor:   return "ARMY LIMIT +10 UNITS";
    default:              return "";
    }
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
        {"Flame Blade",  "Fast melee, sets foes ablaze",    128, 14, 20, 0.7f, 62, 7.0f, 0, 1.0f, 2.0f, 0, 0, 50},
        {"Ember Archer", "Ranged flaming arrows",            74, 12, 125, 1.0f, 56, 6.5f, 0, 0.8f, 3.0f, 0, 0, 70},
        {"Pyromancer",   "Fireball, burns an area",          90, 24, 105, 1.8f, 46, 7.0f, 34, 0.8f, 3.0f, 0, 0, 120},
        {"Magma Titan",  "Heavy tank, ground slam",         490, 30, 26, 1.3f, 34, 11.f, 28, 1.5f, 2.5f, 0, 0, 220},
        {"Fire Emperor", "Ruler of the Fire Empire",       1500, 22, 140, 1.0f,  0, 16.f,  0, 0.0f, 3.0f, 0,    0,    0},
        {"Fire Lord",    "Governs a region of the Empire",  720, 20, 130, 1.1f,  0, 12.f,  0, 0.0f, 3.0f, 0,    0,    0},
    },
    // ------------------------------ Water: tough, slowing, healing --------
    {
        {"Tide Guard",   "Sturdy melee defender",           130, 11, 20, 0.8f, 58, 7.0f, 0, 1.0f, 0, 0, 0, 50},
        {"Frost Archer", "Ranged, chills and slows",         72, 10, 130, 1.0f, 56, 6.5f, 0, 0.8f, 0, 2.5f, 0, 70},
        {"Tide Priest",  "Heals allies, weak water bolt",    85,  7, 110, 1.5f, 46, 7.0f,  0, 0.8f, 0,    0,   22,  110},
        {"Kraken Guard", "Heavy tank, slowing sweep",       450, 22, 26, 1.4f, 32, 11.f, 26, 1.5f, 0, 2.0f, 0, 220},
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
