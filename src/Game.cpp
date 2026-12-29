#include "Game.hpp"

#include <algorithm>
#include <bitset>
#include <climits>
#include <numeric>

namespace ew {

namespace {
constexpr float TWO_PI = 6.2831853f;
constexpr float PI_F = 3.14159265f;
const RGB FIRE_COL  {255, 140, 40};
const RGB FIRE_HOT  {255, 220, 90};
const RGB WATER_COL {90, 190, 255};
const RGB WATER_LITE{200, 240, 255};

RGB teamColor(Empire e) { return e == Empire::Fire ? FIRE_COL : WATER_COL; }

const char* REGION_NAMES[NUM_REGIONS] = {
    "Ashmoor", "Stormvale", "Redcliff", "Bluehaven", "Ironhold", "Goldmere", "Highgate", "Dawnreach",
    "Duskwood", "Frostfen", "Sunspire", "Tidewatch", "Silverfall", "Stonehelm", "Wolfsrest", "Marrowgate"};

Vec2 rotv(Vec2 v, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

const int DX4[4] = {1, -1, 0, 0};
const int DY4[4] = {0, 0, 1, -1};
} // namespace

// ============================================================ construction ==

Game::Game(uint32_t seed, bool fx) : effects(fx), rng(seed), fxRng(seed ^ 0x9e3779b9u) {
    static uint32_t counter = 0;
    uid = ++counter;
    claim.fill(-1);
    progress.fill(0);
    flash.fill(0);
    for (auto& p : pressure) p = {0, 0};

    generateWorld();
    placeCastles();
    assignTraits();
    generateTerrain();

    // Emperors, Lords and starting garrisons
    for (Region& r : regions) {
        const Empire o = r.owner;
        UnitType type = r.capital ? UnitType::Emperor : UnitType::Lord;
        Unit& l = addUnit(o, type, r.pos, r.id);
        if (r.trait == Trait::Fortress) { l.maxHp *= FORTRESS_LORD_HP; l.hp = l.maxHp; }
        r.lordId = l.id;
        if (r.capital) {
            sides[idx(o)].emperorId = l.id;
            sides[idx(o)].capital = r.id;
        }
        r.order = r.capital ? Order::Capture : Order::Defend;
        r.rally = r.pos;
        const int garrison = r.capital ? 3 : 2;
        for (int i = 0; i < garrison; ++i) {
            Unit& s = addUnit(o, UnitType::Soldier, r.pos + polar(rand01() * TWO_PI, r.radius * 0.6f + 10.f), r.id);
            s.cooldown = rand01() * 0.5f;
        }
    }

    for (int c = 0; c < CELLS; ++c) {
        sides[owner[c]].tiles++;
        regions[regionOf[c]].held[owner[c]]++;
    }
    for (auto& s : sides) s.milestone = 50;
    updateTraitCache();
    compact();
}

// The world is carved into NUM_REGIONS provinces of near-equal size by growing them
// from jittered seeds. Half of the provinces go to each empire (random choice, with the
// tile counts balanced to exactly 50%).
void Game::generateWorld() {
    regionOf.fill(255);
    std::vector<std::vector<int>> front(NUM_REGIONS);
    std::vector<int> count(NUM_REGIONS, 0);

    auto claimTile = [&](int r, int c) {
        regionOf[c] = static_cast<uint8_t>(r);
        ++count[r];
        const int x = c % GRID, y = c / GRID;
        for (int k = 0; k < 4; ++k) {
            int nx = x + DX4[k], ny = y + DY4[k];
            if (nx < 0 || ny < 0 || nx >= GRID || ny >= GRID) continue;
            int nc = cellAt(nx, ny);
            if (regionOf[nc] == 255) front[r].push_back(nc);
        }
    };

    const int cols = 4, rows = 4;
    int rid = 0;
    for (int ry = 0; ry < rows; ++ry)
        for (int cx = 0; cx < cols; ++cx) {
            float fx = (cx + 0.5f) * GRID / cols + (rand01() - 0.5f) * (GRID / cols) * 0.5f;
            float fy = (ry + 0.5f) * GRID / rows + (rand01() - 0.5f) * (GRID / rows) * 0.5f;
            int x = std::clamp(int(fx), 3, GRID - 4), y = std::clamp(int(fy), 3, GRID - 4);
            claimTile(rid++, cellAt(x, y));
        }

    int remaining = CELLS - NUM_REGIONS;
    std::vector<int> order(NUM_REGIONS);
    std::iota(order.begin(), order.end(), 0);
    while (remaining > 0) {
        std::shuffle(order.begin(), order.end(), rng);
        bool grew = false;
        for (int r : order) {
            auto& f = front[r];
            while (!f.empty()) {
                size_t k = rng() % f.size();
                int c = f[k];
                f[k] = f.back();
                f.pop_back();
                if (regionOf[c] != 255) continue;
                claimTile(r, c);
                --remaining;
                grew = true;
                break;
            }
        }
        if (!grew) break;
    }
    for (int c = 0; c < CELLS; ++c)       // (cannot happen on a connected grid, but stay safe)
        if (regionOf[c] == 255) { regionOf[c] = 0; ++count[0]; }

    regions.assign(NUM_REGIONS, Region{});
    std::vector<int> nameOrder(NUM_REGIONS);
    std::iota(nameOrder.begin(), nameOrder.end(), 0);
    std::shuffle(nameOrder.begin(), nameOrder.end(), rng);
    for (int r = 0; r < NUM_REGIONS; ++r) {
        regions[r].id = r;
        regions[r].tiles = count[r];
        regions[r].name = REGION_NAMES[nameOrder[r]];
    }

    std::vector<Vec2> cent(NUM_REGIONS);
    {
        std::vector<Vec2> sum(NUM_REGIONS);
        for (int c = 0; c < CELLS; ++c) sum[regionOf[c]] += cellCenter(c);
        for (int r = 0; r < NUM_REGIONS; ++r) cent[r] = sum[r] / float(std::max(1, count[r]));
    }

    // ---- give half of the regions to each empire ----
    int bestDiff = INT_MAX;
    std::vector<std::pair<int, uint32_t>> cands;
    for (uint32_t mask = 0; mask < (1u << NUM_REGIONS); ++mask) {
        if (std::bitset<NUM_REGIONS>(mask).count() != NUM_REGIONS / 2) continue;
        int sum = 0;
        for (int r = 0; r < NUM_REGIONS; ++r)
            if (mask & (1u << r)) sum += count[r];
        int d = std::abs(sum - CELLS / 2);
        cands.push_back({d, mask});
        bestDiff = std::min(bestDiff, d);
    }
    std::vector<uint32_t> good;
    for (auto& c : cands)
        if (c.first <= bestDiff + 6) good.push_back(c.second);
    std::shuffle(good.begin(), good.end(), rng);

    // the empires start in opposite corners, randomly mirrored
    const float jx = (rand01() - 0.5f) * 0.15f * WORLD, jy = (rand01() - 0.5f) * 0.15f * WORLD;
    const Vec2 fireT{WORLD * 0.15f + jx, (rand01() < 0.5f ? 0.15f : 0.85f) * WORLD + jy};
    const Vec2 waterT{WORLD - fireT.x, WORLD - fireT.y};

    uint32_t chosen = good.front();
    int fireCap = -1, waterCap = -1;
    for (uint32_t mask : good) {
        int fc = -1, wc = -1;
        for (int r = 0; r < NUM_REGIONS; ++r) {
            const bool isFire = mask & (1u << r);
            if (isFire && (fc < 0 || dist(cent[r], fireT) < dist(cent[fc], fireT))) fc = r;
            if (!isFire && (wc < 0 || dist(cent[r], waterT) < dist(cent[wc], waterT))) wc = r;
        }
        chosen = mask; fireCap = fc; waterCap = wc;
        if (dist(cent[fc], cent[wc]) >= 0.55f * WORLD) break;
    }
    for (int r = 0; r < NUM_REGIONS; ++r)
        regions[r].owner = (chosen & (1u << r)) ? Empire::Fire : Empire::Water;
    regions[fireCap].capital = true;
    regions[waterCap].capital = true;
    regions[fireCap].name = "Emberthrone";
    regions[waterCap].name = "Tidecrown";

    // ---- make the split exactly 50%: hand border tiles to the neighbouring empire ----
    auto fireTiles = [&] {
        int n = 0;
        for (const Region& r : regions)
            if (r.owner == Empire::Fire) n += r.tiles;
        return n;
    };
    for (int guard = 0; guard < 200; ++guard) {
        int diff = fireTiles() - CELLS / 2;
        if (diff == 0) break;
        const Empire from = diff > 0 ? Empire::Fire : Empire::Water, to = opposite(from);
        std::vector<std::pair<int, int>> border;   // (tile, receiving region)
        for (int c = 0; c < CELLS; ++c) {
            const int r = regionOf[c];
            if (regions[r].owner != from || regions[r].tiles < 200) continue;
            const int x = c % GRID, y = c / GRID;
            for (int k = 0; k < 4; ++k) {
                int nx = x + DX4[k], ny = y + DY4[k];
                if (nx < 0 || ny < 0 || nx >= GRID || ny >= GRID) continue;
                int nr = regionOf[cellAt(nx, ny)];
                if (regions[nr].owner == to) { border.push_back({c, nr}); break; }
            }
        }
        if (border.empty()) break;
        auto pick = border[rng() % border.size()];
        --regions[regionOf[pick.first]].tiles;
        ++regions[pick.second].tiles;
        regionOf[pick.first] = static_cast<uint8_t>(pick.second);
    }

    for (int c = 0; c < CELLS; ++c) owner[c] = static_cast<uint8_t>(regions[regionOf[c]].owner);
}

void Game::placeCastles() {
    std::vector<std::vector<int>> cells(NUM_REGIONS);
    for (int c = 0; c < CELLS; ++c) cells[regionOf[c]].push_back(c);

    for (Region& r : regions) {
        Vec2 cen;
        for (int c : cells[r.id]) cen += cellCenter(c);
        cen = cen / float(std::max<size_t>(1, cells[r.id].size()));

        int best = -1;
        for (int margin = r.capital ? 3 : 2; margin >= 0 && best < 0; --margin) {
            float bestD = 1e18f;
            for (int c : cells[r.id]) {
                const int x = c % GRID, y = c / GRID;
                bool ok = true;
                for (int dy = -margin; dy <= margin && ok; ++dy)
                    for (int dx = -margin; dx <= margin; ++dx) {
                        int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= GRID || ny >= GRID || regionOf[cellAt(nx, ny)] != r.id) { ok = false; break; }
                    }
                if (!ok) continue;
                float d = distSq(cellCenter(c), cen);
                if (d < bestD) { bestD = d; best = c; }
            }
        }
        if (best < 0) best = cells[r.id][cells[r.id].size() / 2];
        r.pos = cellCenter(best);
        r.radius = r.capital ? 50.f : 30.f;
    }
}

// Every empire gets the same set of specialties (two Gold Mines and one each of the others) on
// its seven non-capital regions; only their positions differ.
void Game::assignTraits() {
    for (int e = 0; e < 2; ++e) {
        std::vector<int> mine;
        for (const Region& r : regions)
            if (r.owner == static_cast<Empire>(e) && !r.capital) mine.push_back(r.id);
        std::vector<Trait> set = {Trait::GoldMine, Trait::GoldMine, Trait::Barracks, Trait::Fortress, Trait::Shrine, Trait::Forge, Trait::Harbor};
        std::shuffle(set.begin(), set.end(), rng);
        for (size_t i = 0; i < mine.size() && i < set.size(); ++i) regions[mine[i]].trait = set[i];
    }
}

void Game::updateTraitCache() {
    for (auto& row : traitCount)
        for (int& v : row) v = 0;
    for (const Region& r : regions)
        if (r.trait != Trait::None && r.fortified()) traitCount[idx(r.owner)][int(r.trait)]++;
}

float Game::abilityCooldown(Empire e) const {
    return std::max(SHRINE_MIN_COOLDOWN, ABILITY_COOLDOWN - SHRINE_COOLDOWN * float(traitCount[idx(e)][int(Trait::Shrine)]));
}

// Geography: mountain ridges with passes and rivers with fords and bridges. None of it blocks
// movement (there is no pathfinding): it slows units, shields them or exposes them, and units
// steer locally towards the faster ground, so passes and crossings become the natural routes.
void Game::generateTerrain() {
    terrain.fill(uint8_t(Terrain::Plain));
    terrainDir.fill(0);
    rivers.clear();
    ridges.clear();
    crossings.clear();

    auto nearCastle = [&](int x, int y, float capTiles, float lordTiles) {
        for (const Region& r : regions) {
            float dx = (x + 0.5f) - r.pos.x / TILE, dy = (y + 0.5f) - r.pos.y / TILE;
            float rad = r.capital ? capTiles : lordTiles;
            if (dx * dx + dy * dy < rad * rad) return true;
        }
        return false;
    };
    auto stamp = [&](float cx, float cy, float rad, Terrain t, bool keepClear) {
        const int x0 = std::max(0, int(cx - rad - 1)), x1 = std::min(GRID - 1, int(cx + rad + 1));
        const int y0 = std::max(0, int(cy - rad - 1)), y1 = std::min(GRID - 1, int(cy + rad + 1));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                if (dx * dx + dy * dy > rad * rad) continue;
                if (keepClear ? nearCastle(x, y, 9.f, 7.f) : nearCastle(x, y, 5.5f, 3.6f)) continue;
                terrain[cellAt(x, y)] = uint8_t(t);
            }
    };

    // ---- mountain ridges, with gaps (passes) every so often ----
    const int ridgeCount = 8;
    for (int i = 0; i < ridgeCount; ++i) {
        float x = 8 + rand01() * (GRID - 16), y = 8 + rand01() * (GRID - 16), h = rand01() * TWO_PI;
        const int len = 26 + int(rand01() * 26);
        int sinceGap = 0, gapLeft = 0;
        std::vector<GeoPoint> stretch;
        auto closeStretch = [&] { if (stretch.size() > 1) ridges.push_back(stretch); stretch.clear(); };
        for (int st = 0; st < len; ++st) {
            h += (rand01() - 0.5f) * 0.5f;
            x += std::cos(h) * 0.9f;
            y += std::sin(h) * 0.9f;
            if (x < 3 || y < 3 || x > GRID - 4 || y > GRID - 4) break;
            ++sinceGap;
            if (gapLeft > 0) { --gapLeft; continue; }
            if (sinceGap > 11 + int(rand01() * 6)) { gapLeft = 3 + int(rand01() * 2); sinceGap = 0; closeStretch(); continue; }
            const float rad = std::max(1.1f, 1.5f + 0.8f * std::sin(st * 0.25f + i));
            stamp(x, y, rad, Terrain::Mountain, true);
            stretch.push_back({Vec2{x * TILE, y * TILE}, rad * TILE});
        }
        closeStretch();
    }

    // ---- rivers crossing the whole map, with a few fords and bridges ----
    const int riverCount = 3;
    for (int i = 0; i < riverCount; ++i) {
        const bool horizontal = (i % 2 == 0);
        float x = horizontal ? 0.f : GRID * (0.2f + 0.6f * rand01());
        float y = horizontal ? GRID * (0.2f + 0.6f * rand01()) : 0.f;
        const float baseH = (horizontal ? 0.f : PI_F / 2) + (rand01() - 0.5f) * 0.35f;
        const float phase = rand01() * 6.f, amp = 0.45f + rand01() * 0.35f;
        std::vector<Vec2> path;
        std::vector<GeoPoint> centre;
        for (int st = 0; st < GRID * 3; ++st) {
            float h = baseH + std::sin(st * 0.06f + phase) * amp + std::sin(st * 0.17f + phase * 2) * 0.18f;
            x += std::cos(h) * 0.9f;
            y += std::sin(h) * 0.9f;
            if (x < -1 || y < -1 || x > GRID + 1 || y > GRID + 1) break;
            path.push_back({x, y});
            const float rad = 1.35f + 0.3f * std::sin(st * 0.2f + i);
            stamp(x, y, rad, Terrain::River, false);
            centre.push_back({Vec2{x * TILE, y * TILE}, rad * TILE});
        }
        rivers.push_back(centre);
        int at = 12 + int(rand01() * 10);
        while (at + 2 < int(path.size())) {
            const bool bridge = rand01() < 0.5f;
            const Vec2 c = path[at];
            Vec2 flow = path[at + 2] - path[at - 1];
            const bool flowHoriz = std::abs(flow.x) > std::abs(flow.y);
            crossings.push_back({c * float(TILE), flow.normalized(), bridge});
            const int x0 = std::max(0, int(c.x - 2.5f)), x1 = std::min(GRID - 1, int(c.x + 2.5f));
            const int y0 = std::max(0, int(c.y - 2.5f)), y1 = std::min(GRID - 1, int(c.y + 2.5f));
            for (int yy = y0; yy <= y1; ++yy)
                for (int xx = x0; xx <= x1; ++xx) {
                    float dx = xx + 0.5f - c.x, dy = yy + 0.5f - c.y;
                    // a short crossing: narrow along the river, long enough to span it
                    float along = flowHoriz ? dx : dy, across = flowHoriz ? dy : dx;
                    if (std::abs(along) > 1.6f || std::abs(across) > 2.6f) continue;
                    int c2 = cellAt(xx, yy);
                    if (terrain[c2] != uint8_t(Terrain::River)) continue;
                    terrain[c2] = uint8_t(bridge ? Terrain::Bridge : Terrain::Ford);
                    terrainDir[c2] = flowHoriz ? 1 : 0;
                }
            at += 24 + int(rand01() * 10);
        }
    }
}

Order Game::effectiveOrder(const Unit& u) const { return u.cmd == Cmd::Order ? u.cmdOrder : regions[u.home].order; }

int Game::nearestEnemyRegion(Vec2 p, Empire team) const {
    int best = -1;
    float bestD = 1e18f;
    for (const Region& r : regions) {
        if (r.owner == team) continue;
        float d = distSq(p, r.pos);
        if (d < bestD) { bestD = d; best = r.id; }
    }
    return best;
}

Unit& Game::addUnit(Empire t, UnitType type, Vec2 pos, int home) {
    Unit u;
    u.id = nextId++;
    u.team = t;
    u.type = type;
    u.home = home;
    u.pos = pos;
    u.hp = u.maxHp = statsFor(t, type).hp;
    u.slot = polar(rand01() * TWO_PI, 45.f + rand01() * 60.f);
    u.phase = rand01() * 10.f;
    u.face = t == Empire::Fire ? Vec2{1, 0} : Vec2{-1, 0};
    index.resize(nextId, -1);
    index[u.id] = int(units.size());
    units.push_back(u);
    return units.back();
}

Unit* Game::getUnit(int id) {
    if (id < 0 || id >= int(index.size())) return nullptr;
    int i = index[id];
    if (i < 0) return nullptr;
    Unit& u = units[i];
    return u.alive ? &u : nullptr;
}
const Unit* Game::getUnit(int id) const { return const_cast<Game*>(this)->getUnit(id); }

int Game::queued(Empire e) const {
    int n = 0;
    for (const Region& r : regions)
        if (r.owner == e) n += int(r.queue.size());
    return n;
}

int Game::regionCount(Empire e) const {
    int n = 0;
    for (const Region& r : regions) n += r.owner == e;
    return n;
}

int Game::castleAt(Vec2 p, float pad) const {
    for (const Region& r : regions)
        if (std::abs(p.x - r.pos.x) <= r.radius + pad && std::abs(p.y - r.pos.y) <= r.radius + pad) return r.id;
    return -1;
}

// ================================================================ commands ==

bool Game::canBuy(Empire e, UnitType t, int region) const {
    if (over || region < 0 || region >= int(regions.size()) || int(t) >= NUM_BUYABLE) return false;
    const Region& r = regions[region];
    const Side& s = sides[idx(e)];
    return r.owner == e && r.lock <= 0 && trainableAt(t, r.capital) && int(r.queue.size()) < MAX_QUEUE &&
           s.gold >= statsFor(e, t).cost && s.units + queued(e) < popCap(e) && getUnit(r.lordId);
}

bool Game::buy(Empire e, UnitType t, int region) {
    if (!canBuy(e, t, region)) return false;
    const int cost = statsFor(e, t).cost;
    sides[idx(e)].gold -= cost;
    const float time = trainTime(t) * (regions[region].trait == Trait::Barracks ? BARRACKS_TIME : 1.f);
    regions[region].queue.push_back({t, time, cost});
    return true;
}

void Game::setOrder(Empire e, int region, Order o) {
    if (region < 0 || region >= int(regions.size())) return;
    Region& r = regions[region];
    if (r.owner != e || r.order == o) return;
    r.order = o;
    for (auto& u : units)
        if (u.team == e && u.home == region) u.cell = -1;
}

void Game::setOrderAll(Empire e, Order o) {
    for (const Region& r : regions)
        if (r.owner == e) setOrder(e, r.id, o);
}

void Game::setRally(Empire e, int region, Vec2 p) {
    if (region < 0 || region >= int(regions.size()) || regions[region].owner != e) return;
    regions[region].rally = {std::clamp(p.x, 0.f, WORLD), std::clamp(p.y, 0.f, WORLD)};
    if (regions[region].order != Order::Rally) setOrder(e, region, Order::Rally);
}

void Game::setAssault(Empire e, int region, int targetRegion) {
    if (region < 0 || region >= int(regions.size()) || regions[region].owner != e) return;
    if (targetRegion < 0 || targetRegion >= int(regions.size()) || regions[targetRegion].owner == e) return;
    regions[region].assaultTarget = targetRegion;
    if (regions[region].order != Order::Assault) setOrder(e, region, Order::Assault);
}

bool Game::useAbility(Empire e) {
    Side& s = sides[idx(e)];
    Unit* em = getUnit(s.emperorId);
    if (over || !em || s.abilityCd > 0) return false;
    s.abilityCd = abilityCooldown(e);
    const float R = abilityRadius(e);
    if (e == Empire::Fire) {
        HitInfo h{e, 90.f, 0, 4.f, 0};
        for (auto& t : units)
            if (t.alive && t.team != e && dist(t.pos, em->pos) <= R + t.radius() * 0.5f) applyHit(t, h.dmg, h);
        addRing(em->pos, R, 0.7f, FIRE_HOT);
        addRing(em->pos, R * 0.7f, 0.5f, FIRE_COL);
        burst(em->pos, 90, FIRE_COL, 170, 0.9f, 4.f);
        burst(em->pos, 40, FIRE_HOT, 110, 0.7f, 3.f);
        addLog("Fire Emperor unleashes INFERNO!", e, em->pos, s.capital);
        emit(EventType::Inferno, e, UnitType::Emperor, em->pos, {}, R);
    } else {
        HitInfo h{e, 45.f, 0, 0, 4.f};
        for (auto& t : units) {
            if (!t.alive || dist(t.pos, em->pos) > R + t.radius() * 0.5f) continue;
            if (t.team != e) applyHit(t, h.dmg, h);
            else t.hp = std::min(t.maxHp, t.hp + 80.f);
        }
        addRing(em->pos, R, 0.8f, WATER_LITE);
        addRing(em->pos, R * 0.7f, 0.6f, WATER_COL);
        burst(em->pos, 90, WATER_COL, 150, 0.9f, 4.f);
        burst(em->pos, 40, WATER_LITE, 100, 0.7f, 3.f);
        addLog("Water Emperor summons TIDAL SURGE!", e, em->pos, s.capital);
        emit(EventType::TidalSurge, e, UnitType::Emperor, em->pos, {}, R);
    }
    return true;
}

// ============================================================ squad commands ==

namespace {
std::vector<Unit*> collect(std::vector<Unit>& units, const std::vector<int>& ids, Empire e, const std::vector<int>& index) {
    std::vector<Unit*> out;
    for (int id : ids) {
        if (id < 0 || id >= int(index.size()) || index[id] < 0) continue;
        Unit& u = units[size_t(index[id])];
        if (u.alive && u.team == e && !isStatic(u.type)) out.push_back(&u);
    }
    return out;
}
} // namespace

void Game::commandMove(Empire e, const std::vector<int>& ids, Vec2 p, bool attackMove) {
    auto us = collect(units, ids, e, index);
    if (us.empty()) return;
    // spread the squad around the target (sunflower spiral) so it does not pile up on one spot
    const float spacing = 16.f;
    for (size_t k = 0; k < us.size(); ++k) {
        Unit& u = *us[k];
        float a = float(k) * 2.39996f, r = spacing * std::sqrt(float(k));
        Vec2 q = p + polar(a, r);
        q.x = std::clamp(q.x, 6.f, WORLD - 6.f);
        q.y = std::clamp(q.y, 6.f, WORLD - 6.f);
        u.cmd = attackMove ? Cmd::AttackMove : Cmd::Move;
        u.cmdPos = q;
        u.target = -1;
        u.cell = -1;
        u.steer = 0;
    }
}

void Game::commandAttackUnit(Empire e, const std::vector<int>& ids, int target) {
    const Unit* t = getUnit(target);
    if (!t || t->team == e) return;
    for (Unit* u : collect(units, ids, e, index)) { u->cmd = Cmd::Attack; u->cmdTarget = target; u->target = target; u->cell = -1; }
}

void Game::commandAttackCastle(Empire e, const std::vector<int>& ids, int region) {
    if (region < 0 || region >= int(regions.size()) || regions[region].owner == e) return;
    for (Unit* u : collect(units, ids, e, index)) { u->cmd = Cmd::Siege; u->cmdTarget = region; u->target = -1; u->cell = -1; }
}

void Game::commandStop(Empire e, const std::vector<int>& ids) {
    for (Unit* u : collect(units, ids, e, index)) { u->cmd = Cmd::Hold; u->cmdPos = u->pos; u->target = -1; u->cell = -1; }
}

void Game::commandRelease(Empire e, const std::vector<int>& ids) {
    for (Unit* u : collect(units, ids, e, index)) { u->cmd = Cmd::None; u->cell = -1; u->target = -1; }
}

void Game::commandOrder(Empire e, const std::vector<int>& ids, Order o) {
    for (Unit* u : collect(units, ids, e, index)) {
        u->cmd = Cmd::Order;
        u->cmdOrder = o;
        u->cmdTarget = -1;
        u->cell = -1;
        u->target = -1;
    }
}

// ================================================================== update ==

void Game::update(float dt) {
    if (over) { updateFx(dt); return; }
    time += dt;

    updateTraitCache();
    for (int e = 0; e < 2; ++e) {
        Side& s = sides[e];
        s.income = (s.tiles * INCOME_PER_TILE + GOLD_MINE_INCOME * float(traitCount[e][int(Trait::GoldMine)])) * s.incomeMult;
        s.gold += s.income * dt;
        s.abilityCd = std::max(0.f, s.abilityCd - dt);
    }

    updateCastles(dt);

    for (auto& p : pressure) p = {0, 0};
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].alive) updateUnit(units[i], dt);

    separate();
    updateProjectiles(dt);
    updateTiles(dt);
    processFlips();
    compact();
    updateFx(dt);
    checkWin();
}

void Game::updateCastles(float dt) {
    for (Region& r : regions) {
        r.lock = std::max(0.f, r.lock - dt);
        size_t lanes = std::min<size_t>(r.lanes(), r.queue.size());
        for (size_t i = 0; i < lanes;) {
            QueueItem& q = r.queue[i];
            q.remaining -= dt;
            if (q.remaining > 0) { ++i; continue; }
            const UnitType type = q.type;
            r.queue.erase(r.queue.begin() + long(i));
            lanes = std::min<size_t>(r.lanes(), r.queue.size());
            Vec2 p = r.pos + polar(rand01() * TWO_PI, r.radius + 6.f + rand01() * 14.f);
            p.x = std::clamp(p.x, 8.f, WORLD - 8.f);
            p.y = std::clamp(p.y, 8.f, WORLD - 8.f);
            Unit& u = addUnit(r.owner, type, p, r.id);
            u.cooldown = rand01() * 0.5f;
            sides[idx(r.owner)].units++;
            burst(p, 8, teamColor(r.owner), 40, 0.5f, 2.5f);
            emit(EventType::Spawn, r.owner, type, p, r.pos, 0, r.id);
        }
    }
}

void Game::updateUnit(Unit& u, float dt) {
    const UnitStats& st = u.stats();

    u.cooldown = std::max(0.f, u.cooldown - dt);
    u.anim     = std::max(0.f, u.anim - dt);
    u.flash    = std::max(0.f, u.flash - dt);
    u.phase   += dt;
    u.moving   = false;
    if (u.slow > 0) u.slow -= dt;
    if (u.burn > 0) {
        u.burn -= dt;
        damage(u, BURN_DPS * dt, opposite(u.team), false);
        if (!u.alive) return;
        if (effects && fxRand() < 0.35f) burst(u.pos, 1, FIRE_COL, 25, 0.5f, 2.5f);
    }
    if (u.type == UnitType::Emperor && u.team == Empire::Water)
        u.hp = std::min(u.maxHp, u.hp + 3.f * dt);                 // Water Emperor slowly regenerates
    if (u.type == UnitType::Lord) {
        const Region& hr = regions[u.home];
        if (hr.fortified()) u.hp = std::min(u.maxHp, u.hp + (hr.trait == Trait::Fortress ? 3.5f : 2.f) * dt);   // Lords recover while their land is held
    }
    const float range = st.range * terrainRange(terrainAt(u.pos));   // units on mountains shoot farther

    // ---- direct commands that end by themselves ----
    if (u.cmd == Cmd::Attack) {
        const Unit* t = getUnit(u.cmdTarget);
        if (!t || t->team == u.team) { u.cmd = Cmd::Hold; u.cmdPos = u.pos; }
    } else if (u.cmd == Cmd::Siege) {
        if (u.cmdTarget < 0 || regions[u.cmdTarget].owner == u.team) { u.cmd = Cmd::Hold; u.cmdPos = u.pos; }
    }

    // ---- target selection ----
    u.retarget -= dt;
    Unit* tgt = getUnit(u.target);
    if (tgt && tgt->team == u.team && tgt->hp >= tgt->maxHp) tgt = nullptr;  // ally already healed
    if (u.cmd == Cmd::Move) {                                                // walking: ignore enemies
        tgt = nullptr;
        u.target = -1;
    } else if (u.cmd == Cmd::Attack) {                                       // chasing one unit
        tgt = getUnit(u.cmdTarget);
        u.target = tgt ? tgt->id : -1;
    } else if (!tgt || u.retarget <= 0) {
        acquireTarget(u);
        tgt = getUnit(u.target);
        u.retarget = 0.2f + 0.15f * rand01();
    }

    // ---- emperors and lords never move ----
    if (isStatic(u.type)) {
        if (tgt && tgt->team != u.team) {
            Vec2 to = tgt->pos - u.pos;
            if (to.length() - tgt->radius() <= range) {
                u.face = to.normalized();
                if (u.cooldown <= 0) doAttack(u, *tgt);
            }
        }
        return;
    }

    // ---- act ----
    Vec2 goal;
    float stop = 0;
    bool move = false;
    if (tgt) {
        Vec2 to = tgt->pos - u.pos;
        float gap = to.length() - tgt->radius();
        if (gap <= range) {
            u.face = to.normalized();
            if (u.cooldown <= 0) doAttack(u, *tgt);
        } else {
            goal = tgt->pos;
            stop = range * 0.85f + tgt->radius();
            move = true;
        }
    } else {
        orderMovement(u, goal, stop, move);
    }
    if (move) moveToward(u, goal, stop, dt);

    pressure[cellOf(u.pos)][idx(u.team)] += st.capture;
}

void Game::acquireTarget(Unit& u) {
    const UnitStats& st = u.stats();
    const bool stat = isStatic(u.type);
    const float aggro = stat ? st.range : std::max(110.f, st.range + 30.f);
    const Region& home = regions[u.home];

    // how this unit is allowed to roam: a leash around a point, and whether it hunts castles first
    Vec2 leashC;
    float leashR = 0;
    bool preferStatic = false;
    if (!stat) {
        if (u.cmd == Cmd::Hold) { leashC = u.cmdPos; leashR = 170.f; }
        else if (u.cmd == Cmd::Siege) preferStatic = true;
        else if (u.cmd == Cmd::None || u.cmd == Cmd::Order) {
            const Order o = effectiveOrder(u);
            if (o == Order::Defend) { leashC = home.pos; leashR = 240.f; }
            if (o == Order::Assault) preferStatic = true;
        }
    }

    u.target = -1;

    // healers look for wounded friends first
    if (st.heal > 0) {
        float bestScore = 1e9f;
        for (auto& a : units) {
            if (!a.alive || a.id == u.id || a.team != u.team || a.hp >= a.maxHp * 0.9f) continue;
            float d = dist(a.pos, u.pos);
            if (d > st.range + 50.f) continue;
            float score = a.hp / a.maxHp * 100.f + d * 0.2f;
            if (score < bestScore) { bestScore = score; u.target = a.id; }
        }
        if (u.target >= 0) return;
    }

    const int siegeLord = (u.cmd == Cmd::Siege && u.cmdTarget >= 0) ? regions[u.cmdTarget].lordId : -1;
    float bestScore = 1e9f;
    for (auto& e : units) {
        if (!e.alive || e.team == u.team) continue;
        float d = dist(e.pos, u.pos) - e.radius();
        if (d > aggro) continue;
        if (leashR > 0 && dist(e.pos, leashC) > leashR) continue;
        float score = d;
        if (preferStatic && isStatic(e.type)) score -= 60.f;
        if (e.id == siegeLord) score -= 120.f;
        if (score < bestScore) { bestScore = score; u.target = e.id; }
    }
}

// Picks the enemy castle an Assault order marches on (the player can choose it explicitly).
int Game::resolveAssault(Region& h, Empire team) {
    int t = h.assaultTarget;
    if (t >= 0 && regions[t].owner != team) return t;
    const Vec2 from = t >= 0 ? regions[t].pos : h.pos;   // the target just fell: continue with its neighbour
    int best = -1;
    float bestD = 1e18f;
    for (const Region& r : regions) {
        if (r.owner == team) continue;
        float d = distSq(from, r.pos);
        if (d < bestD) { bestD = d; best = r.id; }
    }
    h.assaultTarget = best;
    return best;
}

void Game::orderMovement(Unit& u, Vec2& goal, float& stop, bool& move) {
    Region& h = regions[u.home];
    const UnitStats& st = u.stats();

    // direct commands first
    switch (u.cmd) {
    case Cmd::Move:
    case Cmd::AttackMove:
        if (distSq(u.pos, u.cmdPos) <= 64.f) { u.cmd = Cmd::Hold; return; }      // arrived
        goal = u.cmdPos; stop = 5.f; move = true;
        return;
    case Cmd::Hold:
        if (distSq(u.pos, u.cmdPos) > 100.f) { goal = u.cmdPos; stop = 4.f; move = true; }
        return;
    case Cmd::Siege:
        goal = regions[u.cmdTarget].pos;
        stop = st.range * 0.8f + 14.f;
        move = true;
        return;
    default:
        break;
    }

    // otherwise: the unit's own Q/W/E order, or its castle's order
    const Order ord = u.cmd == Cmd::Order ? u.cmdOrder : h.order;
    switch (ord) {
    case Order::Capture:
        if (u.cell < 0 || owner[u.cell] == idx(u.team)) {
            u.cell = pickCaptureCell(u);
            if (u.cell >= 0) claim[u.cell] = u.id;
        }
        if (u.cell >= 0) { goal = cellCenter(u.cell); stop = 1.5f; move = true; }
        break;
    case Order::Assault: {
        int t;
        if (u.cmd == Cmd::Order) {
            if (u.cmdTarget < 0 || regions[u.cmdTarget].owner == u.team) u.cmdTarget = nearestEnemyRegion(u.pos, u.team);
            t = u.cmdTarget;
        } else {
            t = resolveAssault(h, u.team);
        }
        if (t >= 0) {
            goal = regions[t].pos;
            stop = st.range * 0.8f + 14.f;
            move = true;
        }
        break;
    }
    case Order::Defend:
        goal = h.pos + u.slot * (h.capital ? 1.f : 0.7f);
        stop = 6.f;
        move = true;
        break;
    case Order::Rally:
        goal = h.rally + u.slot * 0.5f;
        stop = 4.f;
        move = true;
        break;
    }
}

int Game::pickCaptureCell(const Unit& u) {
    int best = -1;
    float bestD = 1e18f;
    const float claimPenalty = 45.f * 45.f;
    for (int c = 0; c < CELLS; ++c) {
        if (owner[c] == idx(u.team)) continue;
        float d = distSq(u.pos, cellCenter(c));
        int cl = claim[c];
        if (cl >= 0 && cl != u.id) {
            const Unit* o = getUnit(cl);
            if (o && o->cell == c) d += claimPenalty;
        }
        d += float(hash32(uint32_t(c) * 7919u + uint32_t(u.id)) & 255) * 4.f;  // tie-breaking jitter
        if (d < bestD) { bestD = d; best = c; }
    }
    return best;
}

// Local steering, not pathfinding: look a little way ahead in a few directions and lean towards
// the one that is both faster ground and closer to the goal. Terrain never blocks, so a unit
// can always still walk straight through if nothing better is nearby.
Vec2 Game::steerDir(Unit& u, Vec2 dir) {
    static const float angs[5] = {0.f, 0.55f, -0.55f, 1.05f, -1.05f};
    const Vec2 p = u.pos;
    auto speedAt = [&](Vec2 q) {
        q.x = std::clamp(q.x, 0.f, WORLD - 1.f);
        q.y = std::clamp(q.y, 0.f, WORLD - 1.f);
        return terrainSpeed(terrainAt(q));
    };
    // quick exit on open ground
    if (speedAt(p) >= 0.999f && speedAt(p + dir * 26.f) >= 0.999f && speedAt(p + dir * 52.f) >= 0.999f && std::abs(u.steer) < 0.01f) return dir;
    float best = -1.f, bestA = 0.f;
    for (float a : angs) {
        Vec2 d = rotv(dir, a);
        float score = (0.55f * speedAt(p + d * 26.f) + 0.45f * speedAt(p + d * 52.f)) * std::cos(a);
        if (std::abs(a - u.steer) < 0.01f) score *= 1.12f;       // hysteresis: avoid dithering
        if (score > best) { best = score; bestA = a; }
    }
    u.steer = bestA;
    return rotv(dir, bestA);
}

void Game::moveToward(Unit& u, Vec2 goal, float stop, float dt) {
    Vec2 d = goal - u.pos;
    float L = d.length();
    if (L <= stop + 0.01f) return;
    Vec2 dir = d / L;
    if (L > 40.f) dir = steerDir(u, dir);
    else u.steer = 0;
    u.face = dir;
    u.moving = true;
    float sp = u.stats().speed * UNIT_SPEED_MULT * (u.slow > 0 ? SLOW_FACTOR : 1.f) * terrainSpeed(terrainAt(u.pos)) * dt;
    u.pos += dir * std::min(sp, L - stop);
}

HitInfo Game::makeHit(const Unit& u) const {
    const UnitStats& st = u.stats();
    const float boost = 1.f + forgeBonus(u.team);
    return HitInfo{u.team, st.damage * boost, st.splash, st.burn, st.slow};
}

void Game::doAttack(Unit& u, Unit& tgt) {
    const UnitStats& st = u.stats();
    u.cooldown = st.cooldown;
    u.anim = 0.22f;

    if (tgt.team == u.team) {  // healing
        tgt.hp = std::min(tgt.maxHp, tgt.hp + st.heal);
        addBeam(u.pos, tgt.pos, 0.35f, {120, 255, 170}, 2.5f);
        burst(tgt.pos, 3, {140, 255, 180}, 25, 0.6f, 2.f);
        emit(EventType::Heal, u.team, u.type, tgt.pos, u.pos, st.heal);
        return;
    }

    HitInfo h = makeHit(u);
    if (st.melee()) {
        resolveHit(h, &tgt, tgt.pos, u.type);
        Vec2 dir = (tgt.pos - u.pos).normalized();
        addBeam(u.pos + dir * (u.radius() + 2), tgt.pos, 0.12f, {255, 255, 255}, 3.f);
        burst(tgt.pos, 3, teamColor(u.team), 50, 0.3f, 2.f);
        emit(EventType::Melee, u.team, u.type, tgt.pos, u.pos, st.splash);
        return;
    }
    emit(EventType::Shoot, u.team, u.type, u.pos, tgt.pos);

    Projectile p;
    p.pos = u.pos + u.face * u.radius();
    p.aim = tgt.pos;
    p.target = tgt.id;
    p.team = u.team;
    p.type = u.type;
    p.hit = h;
    p.speed = u.type == UnitType::Archer ? 330.f : u.type == UnitType::Mage ? 210.f : 250.f;
    projectiles.push_back(p);
}

void Game::resolveHit(const HitInfo& h, Unit* direct, Vec2 point, UnitType srcType) {
    if (h.splash > 0) {
        for (auto& e : units) {
            if (!e.alive || e.team == h.team) continue;
            if (dist(e.pos, point) - e.radius() * 0.5f > h.splash) continue;
            applyHit(e, &e == direct ? h.dmg : h.dmg * 0.6f, h);
        }
        if (srcType != UnitType::Titan) emit(EventType::Splash, h.team, srcType, point, {}, h.splash);
        addRing(point, h.splash, 0.3f, teamColor(h.team));
        burst(point, 14, teamColor(h.team), 90, 0.5f, 3.f);
        burst(point, 5, h.team == Empire::Fire ? FIRE_HOT : WATER_LITE, 60, 0.4f, 2.f);
    } else if (direct && direct->alive) {
        applyHit(*direct, h.dmg, h);
        if (srcType != UnitType::Soldier) {
            burst(direct->pos, 4, teamColor(h.team), 60, 0.3f, 2.f);
            emit(EventType::Impact, h.team, srcType, direct->pos);
        }
    }
}

void Game::applyHit(Unit& t, float dmg, const HitInfo& h) {
    damage(t, dmg, h.team);
    if (!t.alive) return;
    if (h.burn > 0) t.burn = std::max(t.burn, h.burn);
    if (h.slow > 0) t.slow = std::max(t.slow, h.slow);
}

void Game::damage(Unit& t, float dmg, Empire attacker, bool direct) {
    if (!t.alive) return;

    // defenders fighting beside their own castle take less damage (while they hold most of the region)
    if (direct) {
        for (const Region& r : regions)
            if (r.owner == t.team && r.fortified() && distSq(t.pos, r.pos) <= r.radius * r.radius * 2.9f) {
                dmg *= r.capital ? 0.65f : (r.trait == Trait::Fortress ? FORTRESS_DEFENSE : 0.75f);
                break;
            }
        dmg *= terrainDefense(terrainAt(t.pos));            // mountains protect, rivers expose
    }

    t.hp -= dmg;
    if (direct) {
        t.flash = 0.12f;
        emit(EventType::Hurt, t.team, t.type, t.pos, {}, dmg);
    }

    if (isStatic(t.type) && attacker != t.team && t.hp > 0) {
        if (t.type == UnitType::Emperor) {
            Side& s = sides[idx(t.team)];
            if (time - s.lastAlert > 15.f) {
                s.lastAlert = time;
                addLog(std::string(t.team == Empire::Fire ? "Fire" : "Water") + " Emperor is under attack!", t.team, t.pos, s.capital);
                addPing(t.pos, t.team);
                emit(EventType::EmperorAttacked, t.team, t.type, t.pos, {}, 0, s.capital);
            }
        } else {
            Region& r = regions[t.home];
            if (time - r.lastAlert > 20.f) {
                r.lastAlert = time;
                addLog("Lord of " + r.name + " is under attack!", t.team, t.pos, r.id);
                addPing(t.pos, t.team);
                emit(EventType::LordAttacked, t.team, t.type, t.pos, {}, 0, r.id);
            }
        }
    }
    if (t.hp > 0) return;

    t.alive = false;
    if (attacker != t.team) sides[idx(attacker)].kills++;
    const bool big = t.type == UnitType::Emperor || t.type == UnitType::Titan || t.type == UnitType::Lord;
    burst(t.pos, big ? 60 : 14, teamColor(t.team), big ? 160.f : 80.f, big ? 1.0f : 0.6f, big ? 4.f : 3.f);
    emit(EventType::Death, t.team, t.type, t.pos, t.face, 0, t.home);
    if (t.type == UnitType::Emperor) {
        emit(EventType::EmperorFell, t.team, t.type, t.pos, {}, 0, t.home);
        addRing(t.pos, 160.f, 1.0f, {255, 255, 255});
        endGame(opposite(t.team), EndReason::EmperorSlain);
    } else if (t.type == UnitType::Lord) {
        emit(EventType::LordFell, t.team, t.type, t.pos, {}, 0, t.home);
        addRing(t.pos, 100.f, 0.8f, {255, 255, 255});
        pendingFlips_.push_back({t.home, opposite(t.team)});
    }
}

void Game::separate() {
    static thread_local std::vector<Vec2> push;
    const size_t n = units.size();
    push.assign(n, Vec2{0, 0});
    for (size_t i = 0; i < n; ++i) {
        const Unit& a = units[i];
        if (!a.alive) continue;
        for (size_t j = i + 1; j < n; ++j) {
            const Unit& b = units[j];
            if (!b.alive) continue;
            Vec2 d = b.pos - a.pos;
            float minD = (a.radius() + b.radius()) * 0.85f;
            if (std::abs(d.x) >= minD || std::abs(d.y) >= minD) continue;
            float dd = d.lengthSq();
            if (dd >= minD * minD) continue;
            float L = std::sqrt(dd);
            Vec2 dir = L > 1e-4f ? d / L : polar(float((i * 31 + j * 17) % 628) / 100.f, 1.f);
            float wa = isStatic(a.type) ? 0.f : 1.f;
            float wb = isStatic(b.type) ? 0.f : 1.f;
            if (wa + wb == 0.f) continue;
            float overlap = (minD - L) * 0.6f;
            push[i] -= dir * (overlap * wa / (wa + wb));
            push[j] += dir * (overlap * wb / (wa + wb));
        }
    }
    for (size_t i = 0; i < n; ++i) {
        Unit& u = units[i];
        if (!u.alive) continue;
        u.pos += push[i];
        u.pos.x = std::clamp(u.pos.x, u.radius(), WORLD - u.radius());
        u.pos.y = std::clamp(u.pos.y, u.radius(), WORLD - u.radius());
    }
}

void Game::updateProjectiles(float dt) {
    for (auto& p : projectiles) {
        Unit* t = getUnit(p.target);
        if (t && t->team == p.team) t = nullptr;
        if (t) p.aim = t->pos;
        Vec2 d = p.aim - p.pos;
        float L = d.length();
        float step = p.speed * dt;
        float hitR = t ? t->radius() * 0.6f : 3.f;
        if (L <= step + hitR) {
            resolveHit(p.hit, t, p.aim, p.type);
            p.alive = false;
        } else {
            p.pos += d / L * step;
            if (effects && fxRand() < 0.5f) {
                RGB c = p.team == Empire::Fire ? FIRE_COL : WATER_LITE;
                burst(p.pos, 1, c, 12, 0.25f, p.type == UnitType::Archer ? 1.5f : 2.5f);
            }
        }
    }
    projectiles.erase(std::remove_if(projectiles.begin(), projectiles.end(),
                                     [](const Projectile& p) { return !p.alive; }),
                      projectiles.end());
}

void Game::updateTiles(float dt) {
    for (int c = 0; c < CELLS; ++c) {
        flash[c] = std::max(0.f, flash[c] - dt * 2.f);
        const int o = owner[c];
        const int a = 1 - o;
        const float att = pressure[c][a], def = pressure[c][o];
        if (att > 0 || def > 0) {
            float delta = att - def * 1.5f;
            progress[c] = std::max(0.f, progress[c] + delta * CAPTURE_SPEED * dt);
        } else {
            progress[c] = std::max(0.f, progress[c] - 0.25f * dt);
        }
        if (progress[c] >= 1.f) {
            owner[c] = static_cast<uint8_t>(a);
            progress[c] = 0;
            flash[c] = 1.f;
            sides[o].tiles--;
            sides[a].tiles++;
            Region& r = regions[regionOf[c]];
            r.held[o]--;
            r.held[a]++;
            ++mapVersion;
            if (effects && particles.size() < 1500)
                burst(cellCenter(c), 4, teamColor(static_cast<Empire>(a)), 45, 0.5f, 2.f);
        }
    }

    static const int thresholds[] = {60, 70, 80, 90};
    for (int e = 0; e < 2; ++e) {
        Side& s = sides[e];
        int pct = s.tiles * 100 / CELLS;
        for (int th : thresholds)
            if (pct >= th && s.milestone < th) {
                s.milestone = th;
                addLog(std::string(empireName(static_cast<Empire>(e))) + " controls " + std::to_string(th) + "% of the world", static_cast<Empire>(e));
            }
    }
}

// A fallen Lord hands the whole region to the enemy.
void Game::processFlips() {
    if (pendingFlips_.empty()) return;
    auto flips = std::move(pendingFlips_);
    pendingFlips_.clear();
    for (const PendingFlip& f : flips) {
        Region& r = regions[f.region];
        if (r.owner == f.newOwner || getUnit(r.lordId)) continue;
        flipRegion(f.region, f.newOwner);
    }
}

void Game::flipRegion(int rid, Empire newOwner) {
    Region& r = regions[rid];
    const Empire old = r.owner;

    for (const QueueItem& q : r.queue) sides[idx(old)].gold += float(q.paid);   // refund
    r.queue.clear();
    r.owner = newOwner;

    for (int c = 0; c < CELLS; ++c) {
        if (regionOf[c] != rid) continue;
        if (owner[c] != idx(newOwner)) {
            sides[owner[c]].tiles--;
            sides[idx(newOwner)].tiles++;
            owner[c] = static_cast<uint8_t>(newOwner);
        }
        progress[c] = 0;
        flash[c] = 1.f;
    }
    r.held[idx(newOwner)] = r.tiles;
    r.held[idx(old)] = 0;
    ++mapVersion;

    // surviving defenders now belong to the capital's army
    for (auto& u : units)
        if (u.alive && u.team == old && u.home == rid) { u.home = sides[idx(old)].capital; u.cell = -1; }

    // the conqueror installs a (weakened) governor
    Unit& l = addUnit(newOwner, UnitType::Lord, r.pos, rid);
    if (r.trait == Trait::Fortress) l.maxHp *= FORTRESS_LORD_HP;
    l.hp = l.maxHp * 0.6f;
    r.lordId = l.id;
    r.lock = CONQUEST_LOCK;
    r.order = Order::Defend;
    r.rally = r.pos;
    r.assaultTarget = -1;
    r.lastAlert = time;
    updateTraitCache();

    addRing(r.pos, 160.f, 0.9f, teamColor(newOwner));
    burst(r.pos, 40, teamColor(newOwner), 140, 0.9f, 3.5f);
    addPing(r.pos, old);
    addLog(std::string(empireName(newOwner)) + " captured " + r.name + "!", newOwner, r.pos, rid);
    emit(EventType::RegionCaptured, newOwner, UnitType::Lord, r.pos, {}, float(idx(old)), rid);
}

void Game::compact() {
    size_t w = 0;
    for (size_t r = 0; r < units.size(); ++r) {
        if (units[r].alive) {
            if (w != r) units[w] = units[r];
            index[units[w].id] = int(w);
            ++w;
        } else {
            index[units[r].id] = -1;
        }
    }
    units.resize(w);
    for (auto& s : sides) s.units = 0;
    for (auto& u : units)
        if (!isStatic(u.type)) sides[idx(u.team)].units++;
}

void Game::checkWin() {
    for (int e = 0; e < 2; ++e)
        if (sides[e].tiles >= CELLS) endGame(static_cast<Empire>(e), EndReason::Domination);
}

void Game::endGame(Empire w, EndReason r) {
    if (over) return;
    over = true;
    winner = w;
    reason = r;
    addLog(r == EndReason::Domination ? std::string(empireName(w)) + " conquered the world!"
                                      : std::string(empireName(opposite(w))) + " Emperor has fallen!", w);
}

void Game::emit(EventType t, Empire team, UnitType unit, Vec2 pos, Vec2 pos2, float v, int region) {
    if (!effects || events.size() > 4096) return;
    events.push_back({t, team, unit, pos, pos2, v, region});
}

void Game::addLog(const std::string& s, Empire team, Vec2 pos, int region) {
    log.push_back({s, team, time, pos, region});
    while (log.size() > 8) log.pop_front();
}

// ==================================================================== fx ====

void Game::burst(Vec2 p, int n, RGB c, float speed, float life, float size, bool glow) {
    if (!effects) return;
    for (int i = 0; i < n && particles.size() < 2500; ++i) {
        float a = fxRand() * TWO_PI;
        float s = speed * (0.3f + 0.7f * fxRand());
        float l = life * (0.5f + 0.5f * fxRand());
        particles.push_back({p, polar(a, s), l, l, size * (0.6f + 0.6f * fxRand()), c, glow});
    }
}

void Game::addRing(Vec2 p, float maxR, float life, RGB c) {
    if (effects) rings.push_back({p, 0, maxR, life, life, c});
}

void Game::addBeam(Vec2 a, Vec2 b, float life, RGB c, float width) {
    if (effects) beams.push_back({a, b, life, life, c, width});
}

void Game::addPing(Vec2 p, Empire team) {
    if (effects) pings.push_back({p, 4.f, 4.f, team});
}

void Game::updateFx(float dt) {
    if (!effects) return;
    for (auto& p : particles) {
        p.pos += p.vel * dt;
        p.vel = p.vel * (1.f - 2.5f * dt);
        p.life -= dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(),
                                   [](const Particle& p) { return p.life <= 0; }), particles.end());
    for (auto& r : rings) {
        r.life -= dt;
        float t = 1.f - r.life / r.maxLife;
        r.radius = r.maxRadius * (1.f - (1.f - t) * (1.f - t));
    }
    rings.erase(std::remove_if(rings.begin(), rings.end(), [](const Ring& r) { return r.life <= 0; }), rings.end());
    for (auto& b : beams) b.life -= dt;
    beams.erase(std::remove_if(beams.begin(), beams.end(), [](const Beam& b) { return b.life <= 0; }), beams.end());
    for (auto& p : pings) p.life -= dt;
    pings.erase(std::remove_if(pings.begin(), pings.end(), [](const Ping& p) { return p.life <= 0; }), pings.end());
}

} // namespace ew
