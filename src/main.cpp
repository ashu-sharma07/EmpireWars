// EmpireWars - entry point: window, input, game loop and command line tools.
#include "AI.hpp"
#include "Audio.hpp"
#include "Game.hpp"
#include "Renderer.hpp"
#include "Settings.hpp"

#include <SDL.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

using namespace ew;

namespace {

constexpr float STEP = 1.f / 60.f;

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
    double clockT = 0;
    Overlay settingsReturn = Overlay::None;               // where "back" from the settings screen goes
    int   sliderDrag = -1;
    bool  settingsDirty = false;
    bool  persist = true;                                 // false in test / screenshot modes: never touch the user's settings file

    // mouse state
    bool  dragging = false, dragPan = false, miniDrag = false;
    int   downX = 0, downY = 0;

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
            if (shiftHeld()) game->setOrderAll(me, o); else game->setOrder(me, sel, o);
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

    // right-click: attack an enemy castle, otherwise set a rally point
    void commandAt(Vec2 world) {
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
        case SDLK_ESCAPE: hud.overlay = Overlay::Pause; hud.pauseHover = PauseBtn::None; sfx(Sfx::UiPause); break;
        case SDLK_p: hud.paused = !hud.paused; sfx(Sfx::UiPause); break;
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: hud.speed = std::min(4, hud.speed * 2); sfx(Sfx::UiSelect); break;
        case SDLK_MINUS: case SDLK_KP_MINUS: hud.speed = std::max(1, hud.speed / 2); sfx(Sfx::UiSelect); break;
        case SDLK_1: case SDLK_KP_1: doButton(Btn::Buy0); break;
        case SDLK_2: case SDLK_KP_2: doButton(Btn::Buy1); break;
        case SDLK_3: case SDLK_KP_3: doButton(Btn::Buy2); break;
        case SDLK_4: case SDLK_KP_4: doButton(Btn::Buy3); break;
        case SDLK_q: doButton(Btn::OrderCapture); break;
        case SDLK_w: doButton(Btn::OrderAssault); break;
        case SDLK_e: doButton(Btn::OrderDefend); break;
        case SDLK_SPACE: doButton(Btn::Ability); break;
        case SDLK_TAB: cycleCastle((k.keysym.mod & KMOD_SHIFT) ? -1 : +1); break;
        case SDLK_c: gfx->centerOn(game->regions[hud.selected].pos); break;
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
        } else if (dragging && !dragPan && (std::abs(x - downX) + std::abs(y - downY) > 6)) {
            dragPan = true;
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
            if (gfx->inMap(x, y)) { dragging = true; dragPan = false; downX = x; downY = y; }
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
            if (dragging && !dragPan && gfx->inMap(x, y) && !hud.autoplay) {      // a click, not a drag: select a castle
                int r = game->castleAt(gfx->screenToWorld(x, y), 8.f);
                if (r >= 0 && game->regions[r].owner == hud.player) { selectCastle(r, false); sfx(Sfx::UiSelect); }
            }
            miniDrag = false;
        }
        if (b.button == SDL_BUTTON_LEFT || b.button == SDL_BUTTON_MIDDLE) { dragging = false; dragPan = false; }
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
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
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
        key(SDLK_1);
        check(g.regions[cap].queue.size() == 1 && g.sides[0].gold == gold0 - 50, "key 1 queues a Flame Blade (50g) at the capital");
        g.sides[0].gold = 3000;
        key(SDLK_4);
        check(g.regions[cap].queue.size() == 2, "key 4 queues a Magma Titan at the capital");
        click(SDL_BUTTON_LEFT, gfx->worldToScreen(g.regions[cap].pos));
        check(hud.selected == cap, "left-click on own castle keeps it selected");

        key(SDLK_TAB);
        const int lordCastle = hud.selected;
        check(lordCastle != cap && g.regions[lordCastle].owner == Empire::Fire, "Tab selects another Fire castle");
        size_t q0 = g.regions[lordCastle].queue.size();
        key(SDLK_4);
        check(g.regions[lordCastle].queue.size() == q0, "a Lord castle cannot train Titans");
        key(SDLK_1);
        check(g.regions[lordCastle].queue.size() == q0 + 1, "a Lord castle can train soldiers (key 1)");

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
                if (!hud.paused && hud.overlay == Overlay::None) {
                    accumulator += frame * float(hud.speed);
                    int steps = 0;
                    while (accumulator >= STEP && steps < 16) { step(STEP); accumulator -= STEP; ++steps; }
                    if (steps == 16) accumulator = 0;
                }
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
            updateAudio(frame);
            render(clockT);
            gfx->present();

            if (fpsReport) {
                ++fpsFrames;
                fpsTime += frame;
                if (fpsTime >= 2.0) {
                    std::printf("fps %.1f (%dx%d)\n", fpsFrames / fpsTime, gfx->windowW(), gfx->windowH());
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
