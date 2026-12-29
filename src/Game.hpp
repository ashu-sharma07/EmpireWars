// EmpireWars - game simulation (no rendering, no SDL).
#pragma once
#include "Config.hpp"

#include <array>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace ew {

struct RGB { uint8_t r, g, b; };

// Direct orders given to individual units (squad control). A unit with no command follows the
// orders of the castle it came from.
enum class Cmd : uint8_t {
    None,         // follow the home castle's order
    Move,         // walk to a point ignoring enemies, then hold there
    AttackMove,   // walk to a point fighting whatever is met on the way, then hold there
    Attack,       // chase and kill one unit
    Siege,        // march on an enemy castle and kill its Lord
    Hold,         // stay here, fight what comes close, return afterwards
    Order         // follow Capture / Assault / Defend on its own (squad Q/W/E)
};

struct Unit {
    int      id = -1;
    Empire   team = Empire::Fire;
    UnitType type = UnitType::Soldier;
    int      home = 0;        // region whose castle this unit belongs to (its orders come from there)
    Vec2     pos;
    Vec2     face{1, 0};
    Vec2     slot;            // personal guard offset around the castle
    float    hp = 1, maxHp = 1;
    float    cooldown = 0;    // time until next attack
    float    retarget = 0;    // time until next target search
    float    burn = 0, slow = 0;
    float    flash = 0;       // hit flash (visual)
    float    anim = 0;        // attack animation timer (visual)
    float    phase = 0;       // animation phase (visual)
    int      target = -1;     // unit id
    int      cell = -1;       // tile being captured
    Cmd      cmd = Cmd::None;
    Vec2     cmdPos;          // Move / AttackMove / Hold destination
    int      cmdTarget = -1;  // Attack: unit id. Siege and Order(Assault): region id
    Order    cmdOrder = Order::Capture;
    float    steer = 0;       // current local steering offset (radians)
    bool     moving = false;  // (visual)
    bool     alive = true;

    const UnitStats& stats() const { return statsFor(team, type); }
    float radius() const { return stats().radius; }
};

struct HitInfo {
    Empire team;
    float  dmg = 0, splash = 0, burn = 0, slow = 0;
};

struct Projectile {
    Vec2     pos, aim;
    int      target = -1;
    Empire   team = Empire::Fire;
    UnitType type = UnitType::Archer;
    HitInfo  hit;
    float    speed = 250;
    bool     alive = true;
};

// ---- purely cosmetic effects ----
struct Particle { Vec2 pos, vel; float life, maxLife, size; RGB c; bool glow; };
struct Ring     { Vec2 pos; float radius, maxRadius, life, maxLife; RGB c; };
struct Beam     { Vec2 a, b; float life, maxLife; RGB c; float width; };
struct Ping     { Vec2 pos; float life, maxLife; Empire team; };

// Cosmetic geography: the shapes that were stamped into the terrain grid, kept so the renderer can
// draw rivers and ridges as smooth forms. Reading them never affects the simulation.
struct GeoPoint { Vec2 p; float r; };
struct Crossing { Vec2 pos; Vec2 flow; bool bridge; };

struct LogEntry { std::string text; Empire team; float time; Vec2 pos{-1, -1}; int region = -1; };

// Everything the audio and visual layers may want to react to. Emitted only when
// `Game::effects` is on, never touches the simulation's random numbers.
enum class EventType : uint8_t {
    Melee, Shoot, Impact, Splash, Heal, Hurt, Death, Spawn,
    LordAttacked, EmperorAttacked, LordFell, EmperorFell, RegionCaptured, Inferno, TidalSurge
};
struct GameEvent {
    EventType type;
    Empire    team;            // the unit's / actor's team (Hurt, Death: the victim's team)
    UnitType  unit;            // unit type involved
    Vec2      pos;             // where it happened
    Vec2      pos2;            // secondary point (target of a shot, facing of a death, ...)
    float     v = 0;           // damage, radius, ...
    int       region = -1;
};

struct QueueItem { UnitType type; float remaining; int paid; };

// A province: a fixed patch of tiles with one castle and one Lord (the Emperor in the capital).
struct Region {
    int         id = 0;
    std::string name;
    Empire      owner = Empire::Fire;
    bool        capital = false;
    Vec2        pos;                 // castle centre
    float       radius = 30;         // castle half-size in pixels
    Trait       trait = Trait::None;
    int         lordId = -1;
    int         tiles = 0;           // total tiles in the region
    int         held[2] = {0, 0};    // tiles currently controlled by each empire

    // orders for every unit recruited here
    Order       order = Order::Defend;
    Vec2        rally;
    int         assaultTarget = -1;  // region id

    std::vector<QueueItem> queue;    // training queue
    float       lock = 0;            // seconds left before a conquered castle can recruit
    float       lastAlert = -100.f;

    int   lanes() const { return capital || trait == Trait::Barracks ? 2 : 1; }
    float control() const { return tiles ? float(held[idx(owner)]) / tiles : 1.f; }
    bool  fortified() const { return control() >= 0.5f; }   // owner still holds most of the land
};

struct Side {
    float gold = START_GOLD;
    float abilityCd = 0;
    int   emperorId = -1;
    int   capital = 0;        // region id of the Emperor's castle
    int   units = 0;          // living non-static units
    int   tiles = 0;
    int   kills = 0;
    int   milestone = 50;
    float incomeMult = 1.f;
    float income = 0;         // gold per second (for HUD)
    float lastAlert = -100.f;
};

enum class EndReason { None, Domination, EmperorSlain };

class Game {
public:
    explicit Game(uint32_t seed, bool effects = true);

    // advance the simulation
    void update(float dt);

    // ---- commands (used by the player and by the AI) ----
    bool canBuy(Empire e, UnitType t, int region) const;
    bool buy(Empire e, UnitType t, int region);                 // queue a unit at a castle
    void setOrder(Empire e, int region, Order o);
    void setOrderAll(Empire e, Order o);
    void setRally(Empire e, int region, Vec2 p);
    void setAssault(Empire e, int region, int targetRegion);
    bool useAbility(Empire e);

    // ---- squad commands: direct orders for individual units ----
    void commandMove(Empire e, const std::vector<int>& ids, Vec2 p, bool attackMove);
    void commandAttackUnit(Empire e, const std::vector<int>& ids, int target);
    void commandAttackCastle(Empire e, const std::vector<int>& ids, int region);
    void commandStop(Empire e, const std::vector<int>& ids);       // hold position
    void commandRelease(Empire e, const std::vector<int>& ids);    // back to the castle's orders
    void commandOrder(Empire e, const std::vector<int>& ids, Order o);

    // ---- queries ----
    Unit*       getUnit(int id);
    const Unit* getUnit(int id) const;
    const Unit* emperor(Empire e) const { return getUnit(sides[idx(e)].emperorId); }
    const Unit* lord(int region) const { return getUnit(regions[region].lordId); }
    float       tilePercent(Empire e) const { return 100.f * sides[idx(e)].tiles / CELLS; }
    int         queued(Empire e) const;
    int         regionCount(Empire e) const;
    int         castleAt(Vec2 p, float pad = 0.f) const;       // region whose castle covers p, or -1
    Terrain     terrainAt(Vec2 p) const { return static_cast<Terrain>(terrain[cellOf(p)]); }
    int         popCap(Empire e) const { return POP_CAP + HARBOR_POP * traitCount[idx(e)][int(Trait::Harbor)]; }
    float       abilityCooldown(Empire e) const;
    int         goldMines(Empire e) const { return traitCount[idx(e)][int(Trait::GoldMine)]; }
    float       forgeBonus(Empire e) const { return FORGE_DAMAGE * std::min(2, traitCount[idx(e)][int(Trait::Forge)]); }

    // ---- state (public: read by renderer/AI) ----
    std::array<uint8_t, CELLS> owner{};          // Empire per tile (who controls it right now)
    std::array<uint8_t, CELLS> regionOf{};       // region id per tile (fixed)
    std::array<uint8_t, CELLS> terrain{};        // Terrain per tile (fixed geography)
    std::array<uint8_t, CELLS> terrainDir{};     // bridges: 1 = planks run north-south, 0 = east-west
    int traitCount[2][NUM_TRAITS] = {};          // traits each empire currently benefits from
    std::vector<std::vector<GeoPoint>> rivers;   // river centre lines (point, radius), in pixels
    std::vector<std::vector<GeoPoint>> ridges;   // continuous mountain stretches; a pass starts a new stretch
    std::vector<Crossing> crossings;             // fords and bridges
    std::array<float, CELLS>   progress{};       // capture progress 0..1
    std::array<float, CELLS>   flash{};          // flip flash (visual)
    std::array<int, CELLS>     claim{};          // unit id heading for this tile
    std::array<std::array<float, 2>, CELLS> pressure{};
    uint32_t mapVersion = 1;                     // bumped whenever a tile changes hands
    uint32_t uid = 0;                            // unique per Game instance (lets the renderer cache terrain)

    std::vector<Region>     regions;
    std::vector<Unit>       units;
    std::vector<Projectile> projectiles;
    std::vector<Particle>   particles;
    std::vector<Ring>       rings;
    std::vector<Beam>       beams;
    std::vector<Ping>       pings;
    std::deque<LogEntry>    log;
    std::vector<GameEvent>  events;               // consumed (and cleared) by the caller every frame
    Side sides[2];

    float     time = 0;
    bool      over = false;
    Empire    winner = Empire::Fire;
    EndReason reason = EndReason::None;
    bool      effects;

private:
    struct PendingFlip { int region; Empire newOwner; };

    void generateWorld();
    void placeCastles();
    void assignTraits();
    void generateTerrain();
    void updateTraitCache();
    Order effectiveOrder(const Unit& u) const;
    int  nearestEnemyRegion(Vec2 p, Empire team) const;
    Vec2 steerDir(Unit& u, Vec2 dir);
    Unit& addUnit(Empire t, UnitType type, Vec2 pos, int home);
    void  updateCastles(float dt);
    void  updateUnit(Unit& u, float dt);
    void  acquireTarget(Unit& u);
    void  orderMovement(Unit& u, Vec2& goal, float& stop, bool& move);
    int   resolveAssault(Region& h, Empire team);
    int   pickCaptureCell(const Unit& u);
    void  moveToward(Unit& u, Vec2 goal, float stop, float dt);
    void  doAttack(Unit& u, Unit& tgt);
    HitInfo makeHit(const Unit& u) const;
    void  resolveHit(const HitInfo& h, Unit* direct, Vec2 point, UnitType srcType);
    void  applyHit(Unit& t, float dmg, const HitInfo& h);
    void  damage(Unit& t, float dmg, Empire attacker, bool direct = true);
    void  separate();
    void  updateProjectiles(float dt);
    void  updateTiles(float dt);
    void  processFlips();
    void  flipRegion(int region, Empire newOwner);
    void  compact();
    void  updateFx(float dt);
    void  checkWin();
    void  endGame(Empire w, EndReason r);
    void  addLog(const std::string& s, Empire team, Vec2 pos = {-1, -1}, int region = -1);
    void  emit(EventType t, Empire team, UnitType unit, Vec2 pos, Vec2 pos2 = {}, float v = 0, int region = -1);

    // fx helpers (no-ops when effects are disabled)
    void burst(Vec2 p, int n, RGB c, float speed, float life, float size, bool glow = true);
    void addRing(Vec2 p, float maxR, float life, RGB c);
    void addBeam(Vec2 a, Vec2 b, float life, RGB c, float width = 2.f);
    void addPing(Vec2 p, Empire team);

    float rand01() { return std::uniform_real_distribution<float>(0.f, 1.f)(rng); }
    float fxRand() { return std::uniform_real_distribution<float>(0.f, 1.f)(fxRng); }

    std::mt19937 rng;
    std::mt19937 fxRng;          // cosmetic randomness, keeps the simulation deterministic
    std::vector<int> index;      // unit id -> position in `units` (-1 = gone)
    std::vector<PendingFlip> pendingFlips_;
    int nextId = 0;
};

} // namespace ew
