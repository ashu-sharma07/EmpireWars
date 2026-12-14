// EmpireWars - entry point: window, input, game loop and command line tools.
#include "AI.hpp"
#include "Audio.hpp"
#include "Game.hpp"
#include "Renderer.hpp"
#include "Settings.hpp"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

using namespace ew;

namespace {

constexpr float STEP = 1.f / 60.f;

std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

struct Options {
    bool simulate = false;
    int  simGames = 100;
    bool simVerbose = false;
    bool autoplay = false;
    bool fullscreen = false;
    bool noAudio = false;
    const char* screenshot = nullptr;
    const char* menuShot = nullptr;
    const char* exportAudio = nullptr;
    bool selftest = false;
    float shotAt = 60.f;
    float shotZoom = 1.f;          // relative to the default zoom; <= 0 fits the whole world
    int   shotFocus = -1;          // region id to centre on (default: the player's capital)
    bool  cast = false;            // screenshot: both Emperors use their power just before the shot
    bool  demoSquad = false;       // screenshot: select the army near the focus and give it orders
    const char* overlay = nullptr; // screenshot: "pause" or "settings"
    int   width = 1280, height = 800;
    uint32_t seed = 0;
    bool seedGiven = false;
    Empire empire = Empire::Fire;
    bool empireGiven = false;
    Difficulty diff = Difficulty::Normal;
};

void usage() {
    std::printf(
        "EmpireWars - Fire vs Water real-time strategy\n\n"
        "Usage: EmpireWars [options]\n"
        "  --empire fire|water     skip the menu and start as this empire\n"
        "  --difficulty easy|normal|hard\n"
        "  --seed N                world seed\n"
        "  --fullscreen            start in fullscreen\n"
        "  --size WxH              window size (default 1280x800)\n"
        "  --no-audio              run without sound\n"
        "  --autoplay              the computer plays both sides (demo mode)\n"
        "  --simulate N            headless AI-vs-AI test, N games, prints a summary\n"
        "  --verbose               with --simulate: print every game\n"
        "  --selftest              drive the input handlers with synthetic events and check the results\n"
        "  --export-audio DIR      write every sound and music loop to WAV files and print level statistics\n"
        "  --screenshot FILE.bmp   autoplay for --at seconds, save a screenshot, exit\n"
        "  --at SECONDS            game time for --screenshot (default 60)\n"
        "  --zoom Z                screenshot zoom relative to default (0 = whole world)\n"
        "  --focus REGION          screenshot: centre on this region id (0-11)\n"
        "  --cast                  screenshot: both Emperors cast their power just before the shot\n"
        "  --demo-squad            screenshot: select the army near the focus and give it a move order\n"
        "  --overlay pause|settings   screenshot with that menu open\n"
        "  --menu-shot FILE.bmp    save a screenshot of the menu, exit\n"
        "  -h, --help\n"
        "\nSettings are stored in %s\n", Settings::path().c_str());
}

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "-h" || a == "--help") { usage(); std::exit(0); }
        else if (a == "--simulate") { o.simulate = true; if (const char* v = next()) o.simGames = std::max(1, std::atoi(v)); }
        else if (a == "--verbose") o.simVerbose = true;
        else if (a == "--autoplay") o.autoplay = true;
        else if (a == "--fullscreen") o.fullscreen = true;
        else if (a == "--no-audio") o.noAudio = true;
        else if (a == "--selftest") o.selftest = true;
        else if (a == "--cast") o.cast = true;
        else if (a == "--demo-squad") o.demoSquad = true;
        else if (a == "--overlay") o.overlay = next();
        else if (a == "--export-audio") o.exportAudio = next();
        else if (a == "--screenshot") { o.screenshot = next(); o.autoplay = true; }
        else if (a == "--menu-shot") o.menuShot = next();
        else if (a == "--at") { if (const char* v = next()) o.shotAt = float(std::atof(v)); }
        else if (a == "--zoom") { if (const char* v = next()) o.shotZoom = float(std::atof(v)); }
        else if (a == "--focus") { if (const char* v = next()) o.shotFocus = std::atoi(v); }
        else if (a == "--size") {
            if (const char* v = next()) { int w = 0, h = 0; if (std::sscanf(v, "%dx%d", &w, &h) == 2 && w >= 640 && h >= 400) { o.width = w; o.height = h; } }
        }
        else if (a == "--seed") { if (const char* v = next()) { o.seed = uint32_t(std::strtoul(v, nullptr, 10)); o.seedGiven = true; } }
        else if (a == "--empire") {
            const char* v = next();
            if (!v) return false;
            o.empire = std::string(v) == "water" ? Empire::Water : Empire::Fire;
            o.empireGiven = true;
        } else if (a == "--difficulty") {
            const char* v = next();
            if (!v) return false;
            std::string d = v;
            o.diff = d == "easy" ? Difficulty::Easy : d == "hard" ? Difficulty::Hard : Difficulty::Normal;
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", a.c_str());
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// headless AI-vs-AI simulation (used for balance testing)
// ---------------------------------------------------------------------------
int runSimulation(const Options& o) {
    int wins[2] = {0, 0}, unfinished = 0, emperorKills = 0, domination = 0;
    double totalTime = 0, longest = 0;
    uint32_t base = o.seedGiven ? o.seed : 1;
    for (int i = 0; i < o.simGames; ++i) {
        uint32_t seed = base + uint32_t(i);
        Game g(seed, false);
        g.sides[1].incomeMult = difficultyIncome(o.diff);
        AI fire(Empire::Fire, Difficulty::Normal, seed * 3 + 1);
        AI water(Empire::Water, o.diff, seed * 5 + 2);
        while (!g.over && g.time < 3600.f) {
            fire.update(g, STEP);
            water.update(g, STEP);
            g.update(STEP);
        }
        if (g.over) {
            wins[idx(g.winner)]++;
            (g.reason == EndReason::EmperorSlain ? emperorKills : domination)++;
        } else {
            unfinished++;
        }
        totalTime += g.time;
        longest = std::max<double>(longest, g.time);
        if (o.simVerbose)
            std::printf("seed %4u  winner %-12s %s  t=%6.1fs  fire %.1f%% (%d regions)  water %.1f%% (%d regions)  kills %d/%d\n", seed,
                        g.over ? empireName(g.winner) : "(none)",
                        g.reason == EndReason::EmperorSlain ? "emperor" : g.reason == EndReason::Domination ? "domination" : "-",
                        g.time, g.tilePercent(Empire::Fire), g.regionCount(Empire::Fire), g.tilePercent(Empire::Water),
                        g.regionCount(Empire::Water), g.sides[0].kills, g.sides[1].kills);
    }
    std::printf("games %d | Fire wins %d | Water wins %d | unfinished %d | emperor kills %d | domination %d\n"
                "average length %.0fs | longest %.0fs\n",
                o.simGames, wins[0], wins[1], unfinished, emperorKills, domination, totalTime / o.simGames, longest);
    return unfinished == 0 ? 0 : 2;
}

// ---------------------------------------------------------------------------
// audio export: every sound and music loop as WAV, with level statistics
// ---------------------------------------------------------------------------
int runAudioExport(const Options& o) {
    Settings st;
    Audio a;
    a.init(st, false);
    std::printf("%-12s %3s %7s %7s %7s\n", "sound", "var", "secs", "peak", "rms");
    int bad = 0;
    for (int s = 0; s < int(Sfx::COUNT); ++s)
        for (int v = 0; v < a.variants(Sfx(s)); ++v) {
            const auto& b = a.sample(Sfx(s), v);
            float pk = 0, sq = 0;
            for (float x : b) { pk = std::max(pk, std::abs(x)); sq += x * x; }
            if (pk > 0.99f || pk < 0.2f || std::isnan(sq)) ++bad;
            std::printf("%-12s %3d %7.2f %7.3f %7.3f\n", Audio::name(Sfx(s)), v, b.size() / 44100.f, pk, std::sqrt(sq / b.size()));
            std::vector<float> stereo;
            for (float x : b) { stereo.push_back(x); stereo.push_back(x); }
            char path[512];
            std::snprintf(path, sizeof path, "%s/sfx_%02d_%s_%d.wav", o.exportAudio, s, Audio::name(Sfx(s)), v);
            if (!writeWav(path, stereo)) { std::fprintf(stderr, "cannot write %s\n", path); return 1; }
        }
    struct Case { const char* name; Theme th; float I; float fire, water, battle; };
    const Case cases[] = {{"music_fire_calm", Theme::Fire, 0.15f, 0.7f, 0, 0}, {"music_fire_battle", Theme::Fire, 1.f, 0.7f, 0, 1},
                          {"music_water_calm", Theme::Water, 0.15f, 0, 0.7f, 0}, {"music_water_battle", Theme::Water, 1.f, 0, 0.7f, 1},
                          {"music_menu", Theme::Menu, 0.4f, 0.3f, 0.3f, 0}};
    for (const Case& c : cases) {
        Audio m;
        m.init(st, false);
        m.setMusic(c.th, c.I);
        m.setAmbience(c.fire, c.water, c.battle);
        std::vector<float> out(size_t(44100 * 24) * 2);
        for (size_t f = 0; f < out.size() / 2; f += 1024) m.mix(&out[f * 2], int(std::min<size_t>(1024, out.size() / 2 - f)));
        float pk = 0;
        for (float x : out) pk = std::max(pk, std::abs(x));
        std::printf("%-20s 24.0s peak %.3f\n", c.name, pk);
        writeWav(std::string(o.exportAudio) + "/" + c.name + ".wav", out);
    }
    std::printf("%s (%d sounds outside the 0.2..0.99 peak range)\n", bad ? "CHECK LEVELS" : "all levels fine", bad);
    return bad ? 1 : 0;
}

// ---------------------------------------------------------------------------
// interactive application
// ---------------------------------------------------------------------------
enum class Screen { Menu, Playing };

struct App {
    Options opt;
    Settings settings;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    std::unique_ptr<Renderer> gfx;
    Audio audio;
    Screen screen = Screen::Menu;
    MenuState menu;
    HudState hud;
    std::unique_ptr<Game> game, preview;
    std::unique_ptr<AI> enemyAI, playerAI, pvFire, pvWater;
    bool running = true;
    bool fullscreen = false;
    float accumulator = 0;
    bool  fpsReport = std::getenv("EW_FPS") != nullptr;   // set EW_FPS=1 to print the frame rate
    int   fpsFrames = 0;
    double fpsTime = 0;
    double worstFrame = 0, worstAt = 0;
    bool   softPace = false;                // set when vsync present() blocked for too long: pace frames ourselves
    int    slowPresents = 0;
    double tSim = 0, tDraw = 0, tPresent = 0, worstSim = 0, worstDraw = 0, worstPresent = 0;
    static double nowMs() { return double(SDL_GetPerformanceCounter()) * 1000.0 / double(SDL_GetPerformanceFrequency()); }
    double clockT = 0;
    Overlay settingsReturn = Overlay::None;               // where "back" from the settings screen goes
    int   sliderDrag = -1;
    bool  settingsDirty = false;
    bool  persist = true;                                 // false in test / screenshot modes: never touch the user's settings file

    // mouse state
    bool  dragging = false, dragPan = false, miniDrag = false;     // middle-button camera drag, minimap drag
    bool  selecting = false;                                       // left button held on the map: click or box select
    int   downX = 0, downY = 0;

    // squad control
    std::vector<int> groups[10];
    int    lastGroupKey = -1;
    double lastGroupTime = -10;

    // game over / audio state
    bool  endHandled = false;
    float battleRate = 0, battleBoost = 0;
    Vec2  lastFall{-1, -1};
    float previewOverTimer = 0;
    float pvAcc = 0;

    static uint32_t freshSeed() {
        return uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff) | 1u;
    }

    int  playerIdx() const { return hud.autoplay ? -1 : idx(hud.player); }
    void sfx(Sfx s, float g = 1.f) { audio.play(s, g); }

    void newPreview() {
        const uint32_t seed = freshSeed();
        preview = std::make_unique<Game>(seed, true);
        pvFire = std::make_unique<AI>(Empire::Fire, Difficulty::Normal, seed * 3 + 1);
        pvWater = std::make_unique<AI>(Empire::Water, Difficulty::Normal, seed * 5 + 2);
        for (int i = 0; i < 60 * 45; ++i) {         // let the armies get into position
            pvFire->update(*preview, STEP);
            pvWater->update(*preview, STEP);
            preview->update(STEP);
            preview->events.clear();
        }
        previewOverTimer = 0;
        gfx->resetEffects();
    }

    // window coordinates -> renderer pixels (differs on high-DPI displays)
    void toPixels(int& x, int& y) const {
        int ww = 1, wh = 1, rw = 1, rh = 1;
        SDL_GetWindowSize(win, &ww, &wh);
        SDL_GetRendererOutputSize(ren, &rw, &rh);
        x = int(x * float(rw) / float(ww));
        y = int(y * float(rh) / float(wh));
    }

    void setFullscreen(bool on) {
        fullscreen = on;
        settings.fullscreen = on;
        SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }

    void start(Empire player, Difficulty diff, uint32_t seed) {
        game = std::make_unique<Game>(seed, true);
        const Empire foe = opposite(player);
        game->sides[idx(foe)].incomeMult = difficultyIncome(diff);
        enemyAI = std::make_unique<AI>(foe, diff, seed * 7 + 1);
        playerAI = opt.autoplay ? std::make_unique<AI>(player, Difficulty::Normal, seed * 11 + 3) : nullptr;
        hud = HudState{};
        hud.player = player;
        hud.difficulty = diff;
        hud.autoplay = opt.autoplay;
        if (const char* sp = std::getenv("EW_SPEED")) hud.speed = std::clamp(std::atoi(sp), 1, 4);   // developer option: start fast
        hud.selected = game->sides[idx(player)].capital;
        for (auto& gr : groups) gr.clear();
        selecting = false;
        accumulator = 0;
        endHandled = false;
        battleRate = battleBoost = 0;
        lastFall = {-1, -1};
        screen = Screen::Playing;
        gfx->resetEffects();
        gfx->resetView(game->regions[hud.selected].pos);
    }

    void toMenu() {
        screen = Screen::Menu;
        menu.selected = hud.player;
        menu.difficulty = hud.difficulty;
        menu.settingsOpen = false;
        newPreview();
    }

    void step(float dt) {
        if (playerAI) playerAI->update(*game, dt);
        enemyAI->update(*game, dt);
        game->update(dt);
    }

    bool shiftHeld() const { return (SDL_GetModState() & KMOD_SHIFT) != 0; }

    void selectCastle(int region, bool center) {
        if (region < 0 || region >= int(game->regions.size())) return;
        hud.selected = region;
        if (center) gfx->centerOn(game->regions[region].pos);
    }

    void cycleCastle(int dir) {
        const int n = int(game->regions.size());
        int r = hud.selected;
        for (int i = 0; i < n; ++i) {
            r = (r + dir + n) % n;
            if (game->regions[r].owner == hud.player) { selectCastle(r, true); sfx(Sfx::UiSelect); return; }
        }
    }

    bool doButton(Btn b) {
        if (!game || game->over || hud.autoplay) return false;
        const Empire me = hud.player;
        const int sel = hud.selected;
        auto order = [&](Order o) {
            if (!hud.squad.empty()) game->commandOrder(me, hud.squad, o);      // units selected: the order is for them
            else if (shiftHeld()) game->setOrderAll(me, o);
            else game->setOrder(me, sel, o);
            sfx(Sfx::UiOrder);
        };
        switch (b) {
        case Btn::Buy0: case Btn::Buy1: case Btn::Buy2: case Btn::Buy3: {
            bool ok = game->buy(me, static_cast<UnitType>(int(b) - int(Btn::Buy0)), sel);
            sfx(ok ? Sfx::UiBuy : Sfx::UiError);
            return ok;
        }
        case Btn::OrderCapture: order(Order::Capture); break;
        case Btn::OrderAssault: order(Order::Assault); break;
        case Btn::OrderDefend:  order(Order::Defend); break;
        case Btn::Ability:
            if (!game->useAbility(me)) sfx(Sfx::UiError);
            break;
        case Btn::None: return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- squad control
    void setSquad(std::vector<int> ids, int fromGroup = -1) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        hud.squad = std::move(ids);
        hud.activeGroup = fromGroup;
    }

    bool mine(const Unit& u) const { return u.alive && u.team == hud.player && !isStatic(u.type); }

    // drop dead units from the selection and the groups; keep the HUD's group counts current
    void pruneSquad() {
        auto dead = [&](int id) { const Unit* u = game->getUnit(id); return !u || u->team != hud.player; };
        hud.squad.erase(std::remove_if(hud.squad.begin(), hud.squad.end(), dead), hud.squad.end());
        for (int k = 0; k < 10; ++k) {
            groups[k].erase(std::remove_if(groups[k].begin(), groups[k].end(), dead), groups[k].end());
            hud.groupCount[k] = int(groups[k].size());
        }
        if (hud.squad.empty()) hud.attackMoveArmed = false;
    }

    int ownUnitAt(Vec2 w) const {
        int best = -1;
        float bestD = 1e9f;
        for (const Unit& u : game->units) {
            if (!mine(u)) continue;
            float d = dist(u.pos, w);
            if (d < u.radius() + 6.f && d < bestD) { bestD = d; best = u.id; }
        }
        return best;
    }

    int enemyUnitAt(Vec2 w) const {
        int best = -1;
        float bestD = 1e9f;
        for (const Unit& u : game->units) {
            if (!u.alive || u.team == hud.player) continue;
            float d = dist(u.pos, w);
            if (d < u.radius() + 8.f && d < bestD) { bestD = d; best = u.id; }
        }
        return best;
    }

    void selectInBox(int x0, int y0, int x1, int y1, bool add) {
        Vec2 a = gfx->screenToWorld(std::min(x0, x1), std::min(y0, y1)), b = gfx->screenToWorld(std::max(x0, x1), std::max(y0, y1));
        std::vector<int> ids = add ? hud.squad : std::vector<int>();
        for (const Unit& u : game->units)
            if (mine(u) && u.pos.x >= a.x - u.radius() && u.pos.x <= b.x + u.radius() && u.pos.y >= a.y - u.radius() && u.pos.y <= b.y + u.radius()) ids.push_back(u.id);
        setSquad(ids);
        if (!hud.squad.empty()) sfx(Sfx::UiSelect);
    }

    void selectSameType(int id) {      // double-click: every unit of that type that is on screen
        const Unit* u0 = game->getUnit(id);
        if (!u0) return;
        std::vector<int> ids;
        Vec2 a = gfx->screenToWorld(0, 0), b = gfx->screenToWorld(gfx->windowW(), gfx->windowH());
        for (const Unit& u : game->units)
            if (mine(u) && u.type == u0->type && u.pos.x >= a.x && u.pos.x <= b.x && u.pos.y >= a.y && u.pos.y <= b.y) ids.push_back(u.id);
        setSquad(ids);
    }

    void selectAllArmy() {
        std::vector<int> ids;
        for (const Unit& u : game->units) if (mine(u)) ids.push_back(u.id);
        setSquad(ids);
        sfx(Sfx::UiSelect);
    }

    void groupKey(int n, Uint16 mod) {
        if (hud.autoplay || n < 0 || n > 9) return;
        if (mod & KMOD_CTRL) {                       // assign
            if (hud.squad.empty()) { sfx(Sfx::UiError); return; }
            groups[n] = hud.squad;
            hud.activeGroup = n;
            gfx->notify(fmt("GROUP %d: %d UNITS", n, int(groups[n].size())), hud.player);
            sfx(Sfx::UiBuy, 0.7f);
        } else if (mod & KMOD_SHIFT) {               // add the selection to the group
            if (hud.squad.empty()) { sfx(Sfx::UiError); return; }
            groups[n].insert(groups[n].end(), hud.squad.begin(), hud.squad.end());
            std::sort(groups[n].begin(), groups[n].end());
            groups[n].erase(std::unique(groups[n].begin(), groups[n].end()), groups[n].end());
            gfx->notify(fmt("GROUP %d: %d UNITS", n, int(groups[n].size())), hud.player);
            sfx(Sfx::UiBuy, 0.7f);
        } else {                                     // recall; pressing it twice quickly jumps the camera there
            pruneSquad();
            if (groups[n].empty()) { sfx(Sfx::UiError, 0.6f); return; }
            setSquad(groups[n], n);
            sfx(Sfx::UiSelect);
            if (lastGroupKey == n && clockT - lastGroupTime < 0.45) {
                Vec2 c;
                int cnt = 0;
                for (int id : groups[n]) if (const Unit* u = game->getUnit(id)) { c += u->pos; ++cnt; }
                if (cnt) gfx->centerOn(c / float(cnt));
            }
            lastGroupKey = n;
            lastGroupTime = clockT;
        }
    }

    // right-click with units selected: attack what is under the cursor, otherwise walk there
    void squadCommandAt(Vec2 world, bool attackMove) {
        const Empire me = hud.player;
        int enemy = enemyUnitAt(world);
        int castle = game->castleAt(world, 12.f);
        if (enemy >= 0) {
            game->commandAttackUnit(me, hud.squad, enemy);
            if (const Unit* u = game->getUnit(enemy)) gfx->markCommand(u->pos, 2, clockT);
        } else if (castle >= 0 && game->regions[castle].owner != me) {
            game->commandAttackCastle(me, hud.squad, castle);
            gfx->markCommand(game->regions[castle].pos, 2, clockT);
        } else {
            game->commandMove(me, hud.squad, world, attackMove);
            gfx->markCommand(world, attackMove ? 1 : 0, clockT);
        }
        sfx(Sfx::UiOrder);
    }

    // right-click with no units selected: attack an enemy castle, otherwise set a rally point
    void commandAt(Vec2 world) {
        if (!hud.squad.empty()) { squadCommandAt(world, shiftHeld()); return; }
        const Empire me = hud.player;
        int target = game->castleAt(world, 12.f);
        auto each = [&](auto fn) {
            if (shiftHeld()) { for (const Region& r : game->regions) if (r.owner == me) fn(r.id); }
            else fn(hud.selected);
        };
        if (target >= 0 && game->regions[target].owner != me) each([&](int r) { game->setAssault(me, r, target); });
        else each([&](int r) { game->setRally(me, r, world); });
        sfx(Sfx::UiOrder);
    }

    void cycleDifficulty(int d) {
        int v = (int(menu.difficulty) + d + 3) % 3;
        menu.difficulty = static_cast<Difficulty>(v);
        sfx(Sfx::UiSelect);
    }

    // ---------------------------------------------------------------- settings
    void closeSettings() {
        if (settingsDirty && persist) settings.save();
        settingsDirty = false;
        menu.settingsOpen = false;
        hud.overlay = settingsReturn;
        sliderDrag = -1;
        sfx(Sfx::UiClick);
    }

    // change one row; `frac` >= 0 sets a slider to that position (mouse), otherwise `dir` is +1/-1
    void adjustSetting(int row, int dir, float frac = -1.f) {
        float* slider = nullptr;
        switch (static_cast<SettingsRow>(row)) {
        case SettingsRow::Master:   slider = &settings.master; break;
        case SettingsRow::Sfx:      slider = &settings.sfx; break;
        case SettingsRow::Music:    slider = &settings.music; break;
        case SettingsRow::Ambience: slider = &settings.ambience; break;
        case SettingsRow::Shake:    settings.shake = !settings.shake; break;
        case SettingsRow::DamageNumbers: settings.damageNumbers = !settings.damageNumbers; break;
        case SettingsRow::DayNight: settings.dayNight = 1 - settings.dayNight; break;
        case SettingsRow::Quality:  settings.quality = (settings.quality + (dir >= 0 ? 1 : 2)) % 3; break;
        case SettingsRow::Fullscreen: setFullscreen(!fullscreen); break;
        case SettingsRow::Back: closeSettings(); return;
        default: return;
        }
        if (slider) *slider = frac >= 0 ? std::clamp(frac, 0.f, 1.f) : std::clamp(*slider + 0.05f * float(dir), 0.f, 1.f);
        audio.applySettings(settings);
        settingsDirty = true;
        if (!slider) sfx(Sfx::UiClick);
    }

    void openSettings(Overlay returnTo) {
        settingsReturn = returnTo;
        if (screen == Screen::Menu) menu.settingsOpen = true;
        else hud.overlay = Overlay::Settings;
        sfx(Sfx::UiClick);
    }

    bool settingsOpen() const { return screen == Screen::Menu ? menu.settingsOpen : hud.overlay == Overlay::Settings; }
    int& settingsHover() { return screen == Screen::Menu ? menu.settingsHover : hud.settingsHover; }

    void pauseAction(PauseBtn b) {
        switch (b) {
        case PauseBtn::Resume: hud.overlay = Overlay::None; sfx(Sfx::UiPause); break;
        case PauseBtn::Settings: openSettings(Overlay::Pause); break;
        case PauseBtn::Menu: sfx(Sfx::UiClick); toMenu(); break;
        case PauseBtn::None: break;
        }
    }

    // ---------------------------------------------------------------- input
    void onKey(const SDL_KeyboardEvent& k) {
        const SDL_Keycode key = k.keysym.sym;
        if (key == SDLK_F11 || key == SDLK_f || (key == SDLK_RETURN && (k.keysym.mod & KMOD_ALT))) {
            setFullscreen(!fullscreen);
            settingsDirty = true;
            return;
        }
        if (key == SDLK_m) {
            audio.setMuted(!audio.muted());
            if (!audio.muted()) sfx(Sfx::UiClick);
            return;
        }

        // ---- settings screen (menu or in game) ----
        if (settingsOpen()) {
            int& hv = settingsHover();
            const int n = int(SettingsRow::COUNT);
            switch (key) {
            case SDLK_ESCAPE: closeSettings(); break;
            case SDLK_UP: hv = hv <= 0 ? n - 1 : hv - 1; sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_DOWN: hv = hv < 0 || hv >= n - 1 ? 0 : hv + 1; sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_LEFT: if (hv >= 0) adjustSetting(hv, -1); if (hv >= 0 && hv <= 3) sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_RIGHT: if (hv >= 0) adjustSetting(hv, +1); if (hv >= 0 && hv <= 3) sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (hv >= 0) adjustSetting(hv, +1); break;
            default: break;
            }
            return;
        }

        if (screen == Screen::Menu) {
            switch (key) {
            case SDLK_ESCAPE: running = false; break;
            case SDLK_LEFT: case SDLK_a: case SDLK_1: if (menu.selected != Empire::Fire) sfx(Sfx::UiSelect); menu.selected = Empire::Fire; break;
            case SDLK_RIGHT: case SDLK_d: case SDLK_2: if (menu.selected != Empire::Water) sfx(Sfx::UiSelect); menu.selected = Empire::Water; break;
            case SDLK_UP: cycleDifficulty(-1); break;
            case SDLK_DOWN: cycleDifficulty(+1); break;
            case SDLK_s: openSettings(Overlay::None); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: sfx(Sfx::UiOrder); start(menu.selected, menu.difficulty, freshSeed()); break;
            default: break;
            }
            return;
        }

        // ---- in game ----
        if (game->over) {
            if (hud.endTimer < kEndDelay) return;
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { sfx(Sfx::UiClick); toMenu(); }
            else if (key == SDLK_r) { sfx(Sfx::UiOrder); start(hud.player, hud.difficulty, freshSeed()); }
            else if (key == SDLK_ESCAPE) running = false;
            return;
        }
        if (hud.overlay == Overlay::Pause) {
            int cur = hud.pauseHover == PauseBtn::None ? -1 : int(hud.pauseHover);
            switch (key) {
            case SDLK_ESCAPE: case SDLK_p: pauseAction(PauseBtn::Resume); break;
            case SDLK_UP: cur = cur <= 0 ? 2 : cur - 1; hud.pauseHover = static_cast<PauseBtn>(cur); sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_DOWN: cur = cur < 0 || cur >= 2 ? 0 : cur + 1; hud.pauseHover = static_cast<PauseBtn>(cur); sfx(Sfx::UiSelect, 0.6f); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: if (cur >= 0) pauseAction(static_cast<PauseBtn>(cur)); break;
            default: break;
            }
            return;
        }
        switch (key) {
        case SDLK_ESCAPE:
            if (hud.attackMoveArmed) { hud.attackMoveArmed = false; break; }
            hud.overlay = Overlay::Pause; hud.pauseHover = PauseBtn::None; sfx(Sfx::UiPause); break;
        case SDLK_p: hud.paused = !hud.paused; sfx(Sfx::UiPause); break;
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: hud.speed = std::min(4, hud.speed * 2); sfx(Sfx::UiSelect); break;
        case SDLK_MINUS: case SDLK_KP_MINUS: hud.speed = std::max(1, hud.speed / 2); sfx(Sfx::UiSelect); break;
        case SDLK_z: doButton(Btn::Buy0); break;
        case SDLK_x: doButton(Btn::Buy1); break;
        case SDLK_c: doButton(Btn::Buy2); break;
        case SDLK_v: doButton(Btn::Buy3); break;
        case SDLK_0: case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4:
        case SDLK_5: case SDLK_6: case SDLK_7: case SDLK_8: case SDLK_9:
            groupKey(key - SDLK_0, k.keysym.mod); break;
        case SDLK_KP_0: case SDLK_KP_1: case SDLK_KP_2: case SDLK_KP_3: case SDLK_KP_4:
        case SDLK_KP_5: case SDLK_KP_6: case SDLK_KP_7: case SDLK_KP_8: case SDLK_KP_9:
            groupKey(key == SDLK_KP_0 ? 0 : int(key - SDLK_KP_1) + 1, k.keysym.mod); break;
        case SDLK_a:
            if (k.keysym.mod & KMOD_CTRL) selectAllArmy();
            else if (!hud.squad.empty()) { hud.attackMoveArmed = !hud.attackMoveArmed; sfx(Sfx::UiSelect, 0.6f); }
            break;
        case SDLK_s:
            if (!hud.squad.empty()) { game->commandStop(hud.player, hud.squad); sfx(Sfx::UiOrder); }
            break;
        case SDLK_r:
            if (!hud.squad.empty()) { game->commandRelease(hud.player, hud.squad); sfx(Sfx::UiOrder); gfx->notify("SQUAD RELEASED TO CASTLE ORDERS", hud.player); }
            break;
        case SDLK_q: doButton(Btn::OrderCapture); break;
        case SDLK_w: doButton(Btn::OrderAssault); break;
        case SDLK_e: doButton(Btn::OrderDefend); break;
        case SDLK_SPACE: doButton(Btn::Ability); break;
        case SDLK_TAB: cycleCastle((k.keysym.mod & KMOD_SHIFT) ? -1 : +1); break;
        case SDLK_HOME: selectCastle(game->sides[idx(hud.player)].capital, true); break;
        case SDLK_PAGEUP: gfx->zoomAt(gfx->windowW() / 3, gfx->windowH() / 2, 1.25f); break;
        case SDLK_PAGEDOWN: gfx->zoomAt(gfx->windowW() / 3, gfx->windowH() / 2, 0.8f); break;
        default: break;
        }
    }

    void onMouseMove(int x, int y) {
        toPixels(x, y);
        if (settingsOpen()) {
            float frac = 0;
            int row = gfx->settingsRowAt(x, y, &frac);
            settingsHover() = row;
            if (sliderDrag >= 0) adjustSetting(sliderDrag, 0, frac);
            return;
        }
        if (screen == Screen::Menu) { menu.hover = gfx->menuButtonAt(x, y); return; }
        hud.hover = gfx->buttonAt(x, y);
        hud.mouseX = x;
        hud.mouseY = y;
        if (hud.overlay == Overlay::Pause) { hud.pauseHover = gfx->pauseButtonAt(x, y); return; }
        if (miniDrag) {
            Vec2 w;
            if (gfx->minimapToWorld(x, y, w)) gfx->centerOn(w);
        } else if (selecting) {
            if (!hud.boxActive && std::abs(x - downX) + std::abs(y - downY) > 6) hud.boxActive = true;
            hud.boxX0 = downX; hud.boxY0 = downY; hud.boxX1 = x; hud.boxY1 = y;
        }
    }

    void onMouseMotion(const SDL_MouseMotionEvent& m) {
        int x = m.x, y = m.y;
        onMouseMove(x, y);
        if (screen == Screen::Playing && dragging && dragPan && !settingsOpen() && hud.overlay == Overlay::None) {
            int ww = 1, wh = 1, rw = 1, rh = 1;
            SDL_GetWindowSize(win, &ww, &wh);
            SDL_GetRendererOutputSize(ren, &rw, &rh);
            gfx->panPixels(-float(m.xrel) * float(rw) / float(ww), -float(m.yrel) * float(rh) / float(wh));
        }
    }

    void onMouseDown(const SDL_MouseButtonEvent& b) {
        int x = b.x, y = b.y;
        toPixels(x, y);

        if (settingsOpen()) {
            if (b.button != SDL_BUTTON_LEFT) return;
            float frac = 0;
            int row = gfx->settingsRowAt(x, y, &frac);
            if (row < 0) return;
            settingsHover() = row;
            if (row <= 3) { sliderDrag = row; adjustSetting(row, 0, frac); }
            else adjustSetting(row, +1);
            return;
        }
        if (screen == Screen::Menu) {
            if (b.button != SDL_BUTTON_LEFT) return;
            switch (gfx->menuButtonAt(x, y)) {
            case MenuBtn::Fire:  if (menu.selected == Empire::Fire) { sfx(Sfx::UiOrder); start(menu.selected, menu.difficulty, freshSeed()); } else { menu.selected = Empire::Fire; sfx(Sfx::UiSelect); } break;
            case MenuBtn::Water: if (menu.selected == Empire::Water) { sfx(Sfx::UiOrder); start(menu.selected, menu.difficulty, freshSeed()); } else { menu.selected = Empire::Water; sfx(Sfx::UiSelect); } break;
            case MenuBtn::DiffLeft:  cycleDifficulty(-1); break;
            case MenuBtn::DiffRight: cycleDifficulty(+1); break;
            case MenuBtn::Start:     sfx(Sfx::UiOrder); start(menu.selected, menu.difficulty, freshSeed()); break;
            case MenuBtn::Settings:  openSettings(Overlay::None); break;
            case MenuBtn::None: break;
            }
            return;
        }
        if (game->over) return;
        if (hud.overlay == Overlay::Pause) {
            if (b.button == SDL_BUTTON_LEFT) pauseAction(gfx->pauseButtonAt(x, y));
            return;
        }
        if (hud.paused) return;

        Vec2 w;
        if (b.button == SDL_BUTTON_LEFT) {
            if (gfx->minimapToWorld(x, y, w)) { miniDrag = true; gfx->centerOn(w); return; }
            int tr = gfx->toastAt(x, y);
            if (tr >= 0) {                                            // click an alert: look at it
                gfx->centerOn(game->regions[tr].pos);
                if (game->regions[tr].owner == hud.player && !hud.autoplay) hud.selected = tr;
                sfx(Sfx::UiSelect);
                return;
            }
            if (gfx->logAt(x, y, *game, w)) { gfx->centerOn(w); sfx(Sfx::UiSelect); return; }
            Btn btn = gfx->buttonAt(x, y);
            if (btn != Btn::None) { doButton(btn); return; }
            if (gfx->inMap(x, y) && !hud.autoplay) {
                if (hud.attackMoveArmed && !hud.squad.empty()) {          // A + click: walk there fighting on the way
                    Vec2 world = gfx->screenToWorld(x, y);
                    game->commandMove(hud.player, hud.squad, world, true);
                    gfx->markCommand(world, 1, clockT);
                    hud.attackMoveArmed = false;
                    sfx(Sfx::UiOrder);
                    return;
                }
                selecting = true; hud.boxActive = false; downX = x; downY = y;
            }
        } else if (b.button == SDL_BUTTON_MIDDLE) {
            if (gfx->inMap(x, y)) { dragging = true; dragPan = true; downX = x; downY = y; }
        } else if (b.button == SDL_BUTTON_RIGHT && !hud.autoplay) {
            if (gfx->minimapToWorld(x, y, w)) commandAt(w);
            else if (gfx->inMap(x, y)) commandAt(gfx->screenToWorld(x, y));
        }
    }

    void onMouseUp(const SDL_MouseButtonEvent& b) {
        int x = b.x, y = b.y;
        toPixels(x, y);
        if (sliderDrag >= 0 && b.button == SDL_BUTTON_LEFT) {
            if (sliderDrag <= 1) sfx(Sfx::UiClick);
            sliderDrag = -1;
            return;
        }
        if (screen != Screen::Playing) return;
        if (b.button == SDL_BUTTON_LEFT) {
            if (selecting && !hud.autoplay) {
                const bool add = shiftHeld();
                if (hud.boxActive) {
                    selectInBox(downX, downY, x, y, add);
                } else {                                                  // a plain click
                    Vec2 w = gfx->screenToWorld(x, y);
                    int uid = ownUnitAt(w);
                    int r = game->castleAt(w, 8.f);
                    if (uid >= 0) {
                        if (b.clicks >= 2) selectSameType(uid);
                        else if (add) {
                            std::vector<int> ids = hud.squad;
                            auto it = std::find(ids.begin(), ids.end(), uid);
                            if (it != ids.end()) ids.erase(it); else ids.push_back(uid);
                            setSquad(ids);
                        } else setSquad({uid});
                        sfx(Sfx::UiSelect);
                    } else if (r >= 0 && game->regions[r].owner == hud.player) {
                        selectCastle(r, false);
                        setSquad({});
                        sfx(Sfx::UiSelect);
                    } else if (!add) {
                        setSquad({});
                    }
                }
            }
            selecting = false;
            hud.boxActive = false;
            miniDrag = false;
        }
        if (b.button == SDL_BUTTON_MIDDLE) { dragging = false; dragPan = false; }
    }

    // continuous camera input: arrow keys and (in fullscreen) edge scrolling
    void updateCamera(float dt) {
        if (screen != Screen::Playing || hud.overlay != Overlay::None || gfx->cinematicActive()) return;
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        float dx = 0, dy = 0;
        const float speed = 900.f * dt;
        if (ks[SDL_SCANCODE_LEFT])  dx -= speed;
        if (ks[SDL_SCANCODE_RIGHT]) dx += speed;
        if (ks[SDL_SCANCODE_UP])    dy -= speed;
        if (ks[SDL_SCANCODE_DOWN])  dy += speed;
        if (fullscreen && !dragging && (SDL_GetWindowFlags(win) & SDL_WINDOW_MOUSE_FOCUS)) {
            int mx, my;
            SDL_GetMouseState(&mx, &my);
            toPixels(mx, my);
            const int edge = 3;
            if (mx <= edge) dx -= speed;
            if (my <= edge) dy -= speed;
            if (my >= gfx->windowH() - 1 - edge) dy += speed;
            if (mx >= gfx->windowW() - 1 - edge) dx += speed;
        }
        if (dx != 0 || dy != 0) gfx->panPixels(dx, dy);
    }

    // ---------------------------------------------------------------- audio / events
    static constexpr float kEndDelay = 3.6f;      // seconds of cinematic before the result screen

    void routeEvents(float frameDt) {
        // visual reactions and sound for everything the simulation reported
        std::vector<GameEvent>& ev = game->events;
        Vec2 half = gfx->viewHalfExtent();
        audio.setListener(gfx->cam.center, half.x, half.y, gfx->cam.zoom);
        int hits = 0;
        for (const GameEvent& e : ev) {
            audio.handleEvent(e, playerIdx());
            if (e.type == EventType::Melee || e.type == EventType::Impact || e.type == EventType::Splash || e.type == EventType::Shoot) ++hits;
            if (e.type == EventType::EmperorAttacked) battleBoost = std::max(battleBoost, 0.45f);
            if (e.type == EventType::LordAttacked || e.type == EventType::RegionCaptured) battleBoost = std::max(battleBoost, 0.3f);
            if (e.type == EventType::Inferno || e.type == EventType::TidalSurge) battleBoost = std::max(battleBoost, 0.5f);
            if (e.type == EventType::EmperorFell) lastFall = e.pos;
        }
        gfx->handleEvents(*game, ev, hud, clockT);
        ev.clear();

        const float dt = std::max(frameDt, 1e-3f);
        battleRate += (float(hits) / dt - battleRate) * (1.f - std::exp(-dt / 2.0f));
        battleBoost *= std::exp(-dt / 6.f);
    }

    void updateAudio(float frameDt) {
        if (screen == Screen::Menu) {
            audio.setMusic(Theme::Menu, 0.45f);
            audio.setAmbience(0.25f, 0.25f, 0.f);
            return;
        }
        const bool fire = hud.autoplay ? true : hud.player == Empire::Fire;
        float intensity = 0.12f + std::clamp(battleRate / 12.f, 0.f, 0.85f) + battleBoost;
        if (game->over) intensity = 0.05f;
        else if (hud.overlay != Overlay::None) intensity = std::min(intensity, 0.25f);
        audio.setMusic(fire ? Theme::Fire : Theme::Water, std::clamp(intensity, 0.f, 1.f));

        // ambience follows the ground under the camera
        int nf = 0, nw = 0;
        for (int iy = 0; iy < 6; ++iy)
            for (int ix = 0; ix < 6; ++ix) {
                Vec2 p = gfx->screenToWorld(int((ix + 0.5f) * gfx->windowW() * 0.7f / 6.f), int((iy + 0.5f) * gfx->windowH() / 6.f));
                if (p.x < 0 || p.y < 0 || p.x >= WORLD || p.y >= WORLD) continue;
                (game->owner[cellOf(p)] == idx(Empire::Fire) ? nf : nw)++;
            }
        float tot = float(std::max(1, nf + nw));
        float z = std::clamp(gfx->cam.zoom * 1.2f, 0.5f, 1.f);
        audio.setAmbience(float(nf) / tot * z, float(nw) / tot * z, std::clamp(battleRate / 14.f, 0.f, 1.f));
        (void)frameDt;
    }

    void handleGameOver() {
        if (endHandled || !game->over) return;
        endHandled = true;
        const bool won = hud.autoplay || game->winner == hud.player;
        audio.play(won ? Sfx::Victory : Sfx::Defeat, 1.f);
        Vec2 focus = lastFall.x >= 0 ? lastFall : game->regions[game->sides[idx(opposite(game->winner))].capital].pos;
        gfx->startCinematic(focus, clockT);
    }

    void render(double t) {
        if (screen == Screen::Menu) {
            gfx->drawMenu(*preview, menu, t);
        } else {
            if (game->regions[hud.selected].owner != hud.player && !hud.autoplay) hud.selected = game->sides[idx(hud.player)].capital;
            gfx->drawGame(*game, hud, t);
            if (game->over && hud.endTimer > kEndDelay) {
                HudState h = hud;
                h.endTimer = hud.endTimer - kEndDelay;
                gfx->drawEndScreen(*game, h, t);
            }
        }
    }

    bool init() {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
            return false;
        }
        persist = !(opt.screenshot || opt.menuShot || opt.selftest);
        if (persist) settings.load();
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
        Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN;
        win = SDL_CreateWindow("Empire Wars", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, opt.width, opt.height, flags);
        if (!win) { std::fprintf(stderr, "Window failed: %s\n", SDL_GetError()); return false; }
        const bool vsync = !std::getenv("EW_NOVSYNC");      // developer option: measure without vsync
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | (vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
        if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
        if (!ren) { std::fprintf(stderr, "Renderer failed: %s\n", SDL_GetError()); return false; }
        gfx = std::make_unique<Renderer>(ren, settings);
        const bool realDevice = !opt.noAudio && !opt.screenshot && !opt.menuShot && !opt.selftest;
        if (!audio.init(settings, realDevice) && realDevice) std::fprintf(stderr, "(continuing without sound)\n");
        if (persist && (opt.fullscreen || settings.fullscreen)) setFullscreen(true);
        else if (opt.fullscreen) setFullscreen(true);
        return true;
    }

    void shutdown() {
        if (persist && (settingsDirty || fullscreen != settings.fullscreen)) settings.save();
        audio.shutdown();
        gfx.reset();
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
    }

    // ------------------------------------------------------------------ screenshot
    int runScreenshot() {
        if (opt.menuShot) {
            newPreview();
            render(30.0);
            if (opt.overlay && std::string(opt.overlay) == "settings") { menu.settingsOpen = true; render(30.0); }
            gfx->present();
            return gfx->saveScreenshot(opt.menuShot) ? 0 : 1;
        }
        start(opt.empire, opt.diff, opt.seedGiven ? opt.seed : 12345);
        gfx->layout();
        gfx->resetView(game->regions[hud.selected].pos);
        bool cast = false;
        while (!game->over && game->time < opt.shotAt) {
            if (opt.cast && !cast && game->time >= opt.shotAt - 0.45f) {
                cast = true;
                game->useAbility(Empire::Fire);
                game->useAbility(Empire::Water);
            }
            step(STEP);
            if (!game->events.empty()) {
                for (const GameEvent& e : game->events) if (e.type == EventType::EmperorFell) lastFall = e.pos;
                gfx->handleEvents(*game, game->events, hud, game->time);
                game->events.clear();
            }
        }
        double t = game->time;
        for (int i = 0; i < 24 && game->over; ++i) { game->update(STEP); t += STEP; }
        if (game->over) {
            gfx->startCinematic(lastFall.x >= 0 ? lastFall : game->regions[game->sides[idx(opposite(game->winner))].capital].pos, t);
            t += 3.6;
            hud.endTimer = 6.f;
        }

        Vec2 focus = opt.shotFocus >= 0 && opt.shotFocus < NUM_REGIONS ? game->regions[opt.shotFocus].pos : game->regions[hud.selected].pos;
        if (!game->over) {
            gfx->resetView(focus);
            if (opt.shotZoom <= 0) gfx->cam.zoom = 0.01f;                // clamped up to "fit the whole world"
            else gfx->cam.zoom *= opt.shotZoom;
            gfx->centerOn(focus);
        }
        if (opt.shotFocus >= 0 && opt.shotFocus < NUM_REGIONS && game->regions[opt.shotFocus].owner == hud.player) hud.selected = opt.shotFocus;
        if (opt.overlay && std::string(opt.overlay) == "pause") hud.overlay = Overlay::Pause;
        if (opt.overlay && std::string(opt.overlay) == "settings") hud.overlay = Overlay::Settings;

        if (opt.demoSquad) {
            std::vector<int> ids;
            for (const Unit& u : game->units)
                if (u.alive && u.team == hud.player && !isStatic(u.type) && dist(u.pos, focus) < 520.f) ids.push_back(u.id);
            setSquad(ids, 1);
            groups[1] = hud.squad;
            if (!ids.empty()) {
                game->commandMove(hud.player, hud.squad, focus + Vec2{150.f, 40.f}, false);
                gfx->markCommand(focus + Vec2{150.f, 40.f}, 0, t);
            }
            pruneSquad();
        }
        render(t);
        if (game->over) gfx->drawEndScreen(*game, hud, t);
        gfx->present();
        bool ok = gfx->saveScreenshot(opt.screenshot);
        std::printf("screenshot %s (game time %.1fs, fire %.1f%% / %d regions, water %.1f%% / %d regions, units %d/%d, window %dx%d)\n",
                    ok ? "saved" : "FAILED", game->time, game->tilePercent(Empire::Fire), game->regionCount(Empire::Fire),
                    game->tilePercent(Empire::Water), game->regionCount(Empire::Water), game->sides[0].units,
                    game->sides[1].units, gfx->windowW(), gfx->windowH());
        return ok ? 0 : 1;
    }

    // ------------------------------------------------------------------ self test
    int failures = 0;
    void check(bool ok, const char* what) {
        std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    }
    void key(SDL_Keycode k, Uint16 mod = 0) {
        SDL_KeyboardEvent e{};
        e.type = SDL_KEYDOWN;
        e.keysym.sym = k;
        e.keysym.mod = mod;
        SDL_SetModState(SDL_Keymod(mod));
        onKey(e);
        SDL_SetModState(KMOD_NONE);
    }
    void click(int button, Vec2 px, Uint16 mod = 0) {
        SDL_MouseButtonEvent e{};
        e.button = static_cast<Uint8>(button);
        e.x = int(px.x);
        e.y = int(px.y);
        SDL_SetModState(SDL_Keymod(mod));
        e.type = SDL_MOUSEBUTTONDOWN;
        onMouseDown(e);
        e.type = SDL_MOUSEBUTTONUP;
        onMouseUp(e);
        SDL_SetModState(KMOD_NONE);
    }
    void mouseDown(int button, Vec2 px, Uint16 mod = 0, int clicks = 1) {
        SDL_MouseButtonEvent e{};
        e.type = SDL_MOUSEBUTTONDOWN; e.button = static_cast<Uint8>(button); e.clicks = static_cast<Uint8>(clicks);
        e.x = int(px.x); e.y = int(px.y);
        SDL_SetModState(SDL_Keymod(mod));
        onMouseDown(e);
        SDL_SetModState(KMOD_NONE);
    }
    void mouseUp(int button, Vec2 px, Uint16 mod = 0, int clicks = 1) {
        SDL_MouseButtonEvent e{};
        e.type = SDL_MOUSEBUTTONUP; e.button = static_cast<Uint8>(button); e.clicks = static_cast<Uint8>(clicks);
        e.x = int(px.x); e.y = int(px.y);
        SDL_SetModState(SDL_Keymod(mod));
        onMouseUp(e);
        SDL_SetModState(KMOD_NONE);
    }
    void move(Vec2 px) {
        SDL_MouseMotionEvent m{};
        m.x = int(px.x);
        m.y = int(px.y);
        onMouseMotion(m);
    }
    void run(float seconds) {
        for (float t = 0; t < seconds; t += STEP) {
            step(STEP);
            routeEvents(STEP);
            clockT += STEP;
        }
    }
    float mixLoudness(int frames) {
        std::vector<float> buf(size_t(frames) * 2);
        audio.mix(buf.data(), frames);
        float pk = 0;
        for (float v : buf) pk = std::max(pk, std::abs(v));
        return pk;
    }

    int runSelfTest() {
        std::printf("input and audio self-test\n");
        opt.autoplay = false;
        settings = Settings();       // do not depend on (or touch) the user's saved settings
        settings.dayNight = 1;
        start(Empire::Fire, Difficulty::Normal, 3);
        gfx->layout();
        Game& g = *game;
        const int cap = g.sides[0].capital;
        check(hud.selected == cap, "capital is selected when the game starts");

        float gold0 = g.sides[0].gold;
        key(SDLK_z);
        check(g.regions[cap].queue.size() == 1 && g.sides[0].gold == gold0 - 50, "key Z queues a Flame Blade (50g) at the capital");
        g.sides[0].gold = 3000;
        key(SDLK_v);
        check(g.regions[cap].queue.size() == 2, "key V queues a Magma Titan at the capital");
        click(SDL_BUTTON_LEFT, gfx->worldToScreen(g.regions[cap].pos));
        check(hud.selected == cap, "left-click on own castle keeps it selected");

        key(SDLK_TAB);
        const int lordCastle = hud.selected;
        check(lordCastle != cap && g.regions[lordCastle].owner == Empire::Fire, "Tab selects another Fire castle");
        size_t q0 = g.regions[lordCastle].queue.size();
        key(SDLK_v);
        check(g.regions[lordCastle].queue.size() == q0, "a Lord castle cannot train Titans");
        key(SDLK_z);
        check(g.regions[lordCastle].queue.size() == q0 + 1, "a Lord castle can train soldiers (key Z)");

        key(SDLK_w);
        check(g.regions[lordCastle].order == Order::Assault && g.regions[cap].order != Order::Assault, "W sets Assault for the selected castle only");
        key(SDLK_e);
        check(g.regions[lordCastle].order == Order::Defend, "E sets Defend");
        key(SDLK_q, KMOD_LSHIFT);
        bool all = true;
        for (const Region& r : g.regions) if (r.owner == Empire::Fire && r.order != Order::Capture) all = false;
        check(all, "Shift+Q sets Capture for every castle");

        int enemy = -1;
        for (const Region& r : g.regions) if (r.owner == Empire::Water) { enemy = r.id; break; }
        gfx->centerOn(g.regions[enemy].pos);
        click(SDL_BUTTON_RIGHT, gfx->worldToScreen(g.regions[enemy].pos));
        check(g.regions[lordCastle].order == Order::Assault && g.regions[lordCastle].assaultTarget == enemy,
              "right-click on an enemy castle orders an assault on it");
        gfx->centerOn(g.regions[lordCastle].pos);
        Vec2 spot = g.regions[lordCastle].pos + Vec2{110, 70};
        click(SDL_BUTTON_RIGHT, gfx->worldToScreen(spot));
        check(g.regions[lordCastle].order == Order::Rally && dist(g.regions[lordCastle].rally, spot) < 3.f,
              "right-click on empty ground sets a rally point");

        gfx->centerOn(g.regions[cap].pos);
        click(SDL_BUTTON_LEFT, gfx->worldToScreen(g.regions[cap].pos));
        check(hud.selected == cap, "left-click on a castle selects it");

        Vec2 target = g.regions[enemy].pos;
        click(SDL_BUTTON_LEFT, gfx->worldToMinimap(target));
        {
            Vec2 sp = gfx->worldToScreen(target);
            check(sp.x > 0 && sp.y > 0 && sp.x < gfx->windowW() && sp.y < gfx->windowH() && gfx->inMap(int(sp.x), int(sp.y)),
                  "clicking the minimap brings that castle into view");
        }

        gfx->centerOn({WORLD / 2, WORLD / 2});
        Vec2 anchor = gfx->screenToWorld(300, 300);
        float z0 = gfx->cam.zoom;
        gfx->zoomAt(300, 300, 1.5f);
        Vec2 after = gfx->screenToWorld(300, 300);
        check(gfx->cam.zoom > z0 && dist(anchor, after) < 2.f, "mouse-wheel zoom keeps the point under the cursor fixed");

        key(SDLK_e, KMOD_LSHIFT);
        int before = g.sides[0].units;
        const size_t queuedNow = g.regions[cap].queue.size() + g.regions[lordCastle].queue.size();
        run(14.f);
        check(g.sides[0].units >= before + int(queuedNow), "queued units are trained and appear after the training time");
        check(g.regions[cap].queue.empty() && g.regions[lordCastle].queue.empty(), "training queues drain");

        // ---------------- squad control
        {
            hud.selected = cap;
            const Vec2 base = g.regions[cap].pos + Vec2{-160.f, 190.f};
            int placed = 0;
            for (auto& u : g.units)
                if (u.alive && u.team == Empire::Fire && !isStatic(u.type) && placed < 6) { u.pos = base + Vec2{float(placed % 3) * 22.f, float(placed / 3) * 22.f}; u.cmd = Cmd::None; ++placed; }
            check(placed == 6, "six Fire units placed for the squad tests");
            gfx->centerOn(base + Vec2{40.f, 10.f});
            hud.squad.clear();

            const Vec2 pa = gfx->worldToScreen(base + Vec2{-30.f, -30.f}), pb = gfx->worldToScreen(base + Vec2{100.f, 60.f});
            mouseDown(SDL_BUTTON_LEFT, pa);
            move({(pa.x + pb.x) / 2, (pa.y + pb.y) / 2});
            check(hud.boxActive, "dragging with the left button starts a selection box");
            move(pb);
            mouseUp(SDL_BUTTON_LEFT, pb);
            check(!hud.boxActive && hud.squad.size() >= 6, "releasing the button selects every unit inside the box");

            key(SDLK_1, KMOD_LCTRL);
            check(groups[1].size() >= 6 && hud.activeGroup == 1, "Ctrl+1 saves the selection as control group 1");
            click(SDL_BUTTON_LEFT, gfx->worldToScreen(base + Vec2{-120.f, 150.f}));
            check(hud.squad.empty(), "clicking empty ground clears the selection");
            key(SDLK_1);
            check(hud.squad.size() >= 6 && hud.activeGroup == 1, "pressing 1 recalls control group 1");
            key(SDLK_1);
            check(dist(gfx->cam.center, base) < 200.f, "pressing 1 twice centres the camera on the group");

            const Vec2 dest = base + Vec2{200.f, 40.f};
            click(SDL_BUTTON_RIGHT, gfx->worldToScreen(dest));
            int moving = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::Move) ++moving;
            check(moving >= 6, "right-click gives the squad a Move order");
            const Order capOrder = g.regions[cap].order;

            key(SDLK_s);
            int holding = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::Hold) ++holding;
            check(holding >= 6, "S stops the squad and holds position");

            key(SDLK_a);
            check(hud.attackMoveArmed, "A arms attack-move");
            click(SDL_BUTTON_LEFT, gfx->worldToScreen(dest));
            int am = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::AttackMove) ++am;
            check(am >= 6 && !hud.attackMoveArmed, "clicking after A sends the squad on an attack-move");

            key(SDLK_q);
            int ord = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::Order && g.getUnit(id)->cmdOrder == Order::Capture) ++ord;
            check(ord >= 6 && g.regions[cap].order == capOrder, "Q with a squad selected orders the squad, not the castle");

            key(SDLK_r);
            int none = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::None) ++none;
            check(none >= 6, "R releases the squad back to its castle's orders");

            Unit* foe = nullptr; for (auto& u : g.units) if (u.alive && u.team == Empire::Water && !isStatic(u.type)) { foe = &u; break; }
            foe->pos = base + Vec2{140.f, 120.f};
            gfx->centerOn(foe->pos);
            click(SDL_BUTTON_RIGHT, gfx->worldToScreen(foe->pos));
            int atk = 0; for (int id : hud.squad) if (g.getUnit(id) && g.getUnit(id)->cmd == Cmd::Attack && g.getUnit(id)->cmdTarget == foe->id) ++atk;
            check(atk >= 6, "right-clicking an enemy unit orders the squad to attack it");

            key(SDLK_a, KMOD_LCTRL);
            check(hud.squad.size() >= size_t(g.sides[0].units) - 2, "Ctrl+A selects the whole army");
            gfx->centerOn(g.regions[cap].pos);
            click(SDL_BUTTON_LEFT, gfx->worldToScreen(g.regions[cap].pos));
            check(hud.squad.empty() && hud.selected == cap, "clicking a castle selects it and clears the unit selection");
            for (int id : groups[1]) if (Unit* u = g.getUnit(id)) u->alive = false;
            g.update(1.f / 60);
            pruneSquad();
            check(groups[1].empty() && hud.groupCount[1] == 0, "dead units leave their control group");
            hud.squad.clear();
        }

        // ---------------- pause menu and settings
        key(SDLK_ESCAPE);
        check(hud.overlay == Overlay::Pause, "Esc opens the pause menu instead of quitting to the menu");
        float gt = g.time;
        for (int i = 0; i < 30; ++i) if (hud.overlay == Overlay::None && !hud.paused) step(STEP);
        check(g.time == gt, "the game is frozen while the pause menu is open");
        key(SDLK_DOWN); key(SDLK_DOWN); key(SDLK_RETURN);     // first Down highlights Resume, second Settings
        check(hud.overlay == Overlay::Settings, "pause menu -> Settings opens the settings screen");
        const float mv0 = settings.music;
        hud.settingsHover = int(SettingsRow::Music);
        key(SDLK_LEFT);
        check(settings.music < mv0, "Left lowers the music volume");
        const bool shk = settings.shake;
        hud.settingsHover = int(SettingsRow::Shake);
        key(SDLK_RETURN);
        check(settings.shake != shk, "Enter toggles screen shake");
        const int q = settings.quality;
        hud.settingsHover = int(SettingsRow::Quality);
        key(SDLK_RIGHT);
        check(settings.quality != q, "Right cycles the graphics quality");
        click(SDL_BUTTON_LEFT, {gfx->windowW() / 2.f, gfx->windowH() / 2.f});    // click somewhere harmless
        key(SDLK_ESCAPE);
        check(hud.overlay == Overlay::Pause, "Esc leaves settings and returns to the pause menu");
        key(SDLK_ESCAPE);
        check(hud.overlay == Overlay::None, "Esc closes the pause menu");

        key(SDLK_p);
        check(hud.paused, "P pauses");
        key(SDLK_p);
        key(SDLK_PLUS);
        check(hud.speed == 2, "+ doubles the game speed");

        // ---------------- audio
        {
            audio.setMuted(false);
            audio.mix(std::vector<float>(2048 * 2).data(), 2048);
            audio.peakSinceReset();
            audio.play(Sfx::UiBuy);
            float pk = mixLoudness(4096);
            check(pk > 0.02f && pk < 1.0f, "a UI click is audible and within range");
            key(SDLK_m);
            audio.play(Sfx::Inferno);
            float pk2 = mixLoudness(4096);
            check(audio.muted() && pk2 < 1e-4f, "M mutes everything");
            key(SDLK_m);
            check(!audio.muted(), "M un-mutes");
        }
        {
            GameEvent e{EventType::Melee, Empire::Fire, UnitType::Soldier, g.regions[cap].pos, {}, 0, -1};
            gfx->centerOn(g.regions[cap].pos);
            Vec2 half = gfx->viewHalfExtent();
            audio.setListener(gfx->cam.center, half.x, half.y, gfx->cam.zoom);
            audio.handleEvent(e, 0);
            check(audio.activeVoices() > 0, "a melee event on screen plays a sound");
            for (int i = 0; i < 8; ++i) mixLoudness(44100);       // let every earlier sound finish (the Inferno rings for 3 s)
            GameEvent far = e;
            far.pos = {50.f, 50.f};
            gfx->centerOn({WORLD - 200, WORLD - 200});
            half = gfx->viewHalfExtent();
            audio.setListener(gfx->cam.center, half.x, half.y, gfx->cam.zoom);
            audio.handleEvent(far, 0);
            check(audio.activeVoices() == 0, "a fight far off screen stays silent");
        }

        // ---------------- region falls, selection moves, visuals react
        int victim = -1;
        for (const Region& r : g.regions) if (r.owner == Empire::Fire && !r.capital) { victim = r.id; break; }
        hud.selected = victim;
        const int lordId = g.regions[victim].lordId;
        g.getUnit(lordId)->hp = 0.5f;
        int sent = 0;
        for (auto& u : g.units)
            if (u.alive && u.team == Empire::Water && u.type == UnitType::Soldier && sent < 3) {
                u.pos = g.regions[victim].pos + Vec2{28.f, float(sent) * 9.f};
                u.target = lordId;
                u.retarget = 5.f;
                ++sent;
            }
        check(sent == 3, "three Water soldiers available for the strike");
        run(4.f);
        check(g.regions[victim].owner == Empire::Water, "killing the Lord flips the whole region to the enemy");
        check(g.getUnit(g.regions[victim].lordId) && g.getUnit(g.regions[victim].lordId)->team == Empire::Water, "the conqueror installs a new Lord");
        check(g.regions[victim].held[idx(Empire::Water)] == g.regions[victim].tiles, "every tile of the region changed hands");
        check(g.regions[victim].lock > 0, "the conquered castle is locked for a while");
        render(clockT);
        check(g.regions[hud.selected].owner == hud.player, "selection falls back to an owned castle after the region is lost");

        std::printf("%s (%d failed)\n", failures ? "SELF-TEST FAILED" : "SELF-TEST OK", failures);
        return failures ? 1 : 0;
    }

    // ------------------------------------------------------------------ main loop
    int run() {
        if (opt.selftest) return runSelfTest();
        if (opt.screenshot || opt.menuShot) return runScreenshot();

        newPreview();
        menu.difficulty = opt.diff;
        menu.selected = opt.empire;
        if (opt.autoplay || opt.empireGiven) start(opt.empire, opt.diff, opt.seedGiven ? opt.seed : freshSeed());

        Uint64 prev = SDL_GetPerformanceCounter();
        const double freq = double(SDL_GetPerformanceFrequency());
        while (running) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                case SDL_QUIT: running = false; break;
                case SDL_KEYDOWN: onKey(e.key); break;
                case SDL_MOUSEMOTION: onMouseMotion(e.motion); break;
                case SDL_MOUSEBUTTONDOWN: onMouseDown(e.button); break;
                case SDL_MOUSEBUTTONUP: onMouseUp(e.button); break;
                case SDL_MOUSEWHEEL:
                    if (screen == Screen::Playing && e.wheel.y != 0 && hud.overlay == Overlay::None) {
                        int mx, my;
                        SDL_GetMouseState(&mx, &my);
                        toPixels(mx, my);
                        if (gfx->inMap(mx, my)) gfx->zoomAt(mx, my, std::pow(1.15f, float(e.wheel.y)));
                    }
                    break;
                default: break;
                }
            }
            Uint64 now = SDL_GetPerformanceCounter();
            float frame = std::min(0.1f, float(double(now - prev) / freq));
            prev = now;
            clockT += frame;

            if (screen == Screen::Playing) {
                updateCamera(frame);
                const double s0 = nowMs();
                if (!hud.paused && hud.overlay == Overlay::None) {
                    accumulator += frame * float(hud.speed);
                    int steps = 0;
                    while (accumulator >= STEP && steps < 16) { step(STEP); accumulator -= STEP; ++steps; }
                    if (steps == 16) accumulator = 0;
                }
                if (fpsReport) { double d = nowMs() - s0; tSim += d; worstSim = std::max(worstSim, d); }
                routeEvents(frame);
                handleGameOver();
                if (game->over) hud.endTimer += frame;
            } else {
                // the menu background is a live AI-vs-AI battle (silent, only the music plays)
                int steps = 0;
                pvAcc += frame;
                while (pvAcc >= STEP && steps < 4 && !preview->over) {
                    pvFire->update(*preview, STEP);
                    pvWater->update(*preview, STEP);
                    preview->update(STEP);
                    pvAcc -= STEP;
                    ++steps;
                }
                if (steps == 4) pvAcc = 0;
                HudState none;
                none.autoplay = true;
                gfx->handleEvents(*preview, preview->events, none, clockT);
                preview->events.clear();
                if (preview->over && (previewOverTimer += frame) > 4.f) newPreview();
            }
            if (screen == Screen::Playing) pruneSquad();
            updateAudio(frame);
            const double d0 = nowMs();
            render(clockT);
            const double d1 = nowMs();
            gfx->present();
            const double presentMs = nowMs() - d1;
            if (!softPace && presentMs > 250.0 && ++slowPresents >= 2) {
                // The compositor is holding frames back (a window that is covered or without a frame callback
                // can stall vsync for a full second). Switch vsync off and pace the frames ourselves instead.
                SDL_RenderSetVSync(ren, 0);
                softPace = true;
                if (fpsReport) std::printf("vsync present blocked for %.0f ms: switching to software frame pacing\n", presentMs);
            }
            if (softPace) {
                const double target = 1000.0 / 90.0, spent = nowMs() - d0;
                if (spent < target) SDL_Delay(Uint32(target - spent));
            }
            if (fpsReport) { double dd = d1 - d0, dp = nowMs() - d1; tDraw += dd; tPresent += dp; worstDraw = std::max(worstDraw, dd); worstPresent = std::max(worstPresent, dp); }

            if (fpsReport) {
                ++fpsFrames;
                fpsTime += frame;
                if (frame > worstFrame) { worstFrame = frame; worstAt = screen == Screen::Playing ? game->time : 0; }
                if (fpsTime >= 2.0) {
                    std::printf("fps %.1f (%dx%d) worst frame %.0f ms at game time %.0fs | avg ms sim %.2f draw %.2f present %.2f | worst ms sim %.0f draw %.0f present %.0f\n", fpsFrames / fpsTime, gfx->windowW(), gfx->windowH(), worstFrame * 1000, worstAt, tSim / fpsFrames, tDraw / fpsFrames, tPresent / fpsFrames, worstSim, worstDraw, worstPresent);
                    worstFrame = 0; tSim = tDraw = tPresent = 0; worstSim = worstDraw = worstPresent = 0;
                    std::fflush(stdout);
                    fpsFrames = 0;
                    fpsTime = 0;
                }
            }
        }
        return 0;
    }
};

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parseArgs(argc, argv, opt)) { usage(); return 1; }
    if (opt.simulate) return runSimulation(opt);
    if (opt.exportAudio) return runAudioExport(opt);

    App app;
    app.opt = opt;
    if (!app.init()) return 1;
    int rc = app.run();
    app.shutdown();
    return rc;
}
