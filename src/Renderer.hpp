// EmpireWars - SDL2 renderer: camera, terrain, castles, units, effects, lighting, minimap, HUD and menus.
#pragma once
#include "Game.hpp"
#include "Settings.hpp"

#include <SDL.h>
#include <algorithm>
#include <string>
#include <vector>
#include <unordered_map>

namespace ew {

constexpr int PANEL_W = 360;      // HUD panel width in UI units

struct Camera {
    Vec2  center{WORLD / 2, WORLD / 2};
    float zoom = 1.f;
};

// ---- in-game HUD buttons ----
enum class Btn { Buy0, Buy1, Buy2, Buy3, OrderCapture, OrderAssault, OrderDefend, Ability, None };

// ---- menu buttons ----
enum class MenuBtn { Fire, Water, DiffLeft, DiffRight, Start, Settings, None };

enum class Overlay { None, Pause, Settings };
enum class PauseBtn { Resume, Settings, Menu, None };

struct HudState {
    Empire     player = Empire::Fire;
    Difficulty difficulty = Difficulty::Normal;
    bool       paused = false;
    bool       autoplay = false;
    int        speed = 1;
    Btn        hover = Btn::None;
    int        selected = 0;        // selected castle (region id)
    int        mouseX = -1, mouseY = -1;
    float      endTimer = 0;        // seconds since the game ended
    Overlay    overlay = Overlay::None;
    PauseBtn   pauseHover = PauseBtn::None;
    int        settingsHover = -1;  // SettingsRow index

    // squad control
    std::vector<int> squad;         // selected unit ids, kept sorted
    bool       boxActive = false;   // drag-selection rectangle (window pixels)
    int        boxX0 = 0, boxY0 = 0, boxX1 = 0, boxY1 = 0;
    bool       attackMoveArmed = false;
    int        groupCount[10] = {}; // units alive in each control group (0-9), for the HUD
    int        activeGroup = -1;    // group the current selection came from
};

struct MenuState {
    Empire     selected = Empire::Fire;
    Difficulty difficulty = Difficulty::Normal;
    MenuBtn    hover = MenuBtn::None;
    bool       settingsOpen = false;
    int        settingsHover = -1;
};

class Renderer {
public:
    Renderer(SDL_Renderer* r, Settings& s);
    ~Renderer();

    // ---- per-frame setup / teardown ----
    void layout();            // read the window size and recompute the layout (call every frame)
    void present();

    // ---- camera & hit testing (window pixel coordinates) ----
    Camera cam;
    bool  inMap(int px, int py) const;
    Vec2  screenToWorld(int px, int py) const;
    bool  minimapToWorld(int px, int py, Vec2& world) const;
    Vec2  worldToScreen(Vec2 w) const;       // window pixels
    Vec2  worldToMinimap(Vec2 w) const;      // window pixels
    void  panPixels(float dx, float dy);
    void  zoomAt(int px, int py, float factor);
    void  centerOn(Vec2 p);
    void  resetView(Vec2 focus);
    Btn      buttonAt(int px, int py) const;
    MenuBtn  menuButtonAt(int px, int py) const;
    PauseBtn pauseButtonAt(int px, int py) const;
    int      settingsRowAt(int px, int py, float* sliderFrac = nullptr) const;   // SettingsRow index or -1
    int      toastAt(int px, int py) const;                                    // region id or -1
    bool     logAt(int px, int py, const Game& g, Vec2& worldPos) const;
    int      windowW() const { return winW_; }
    int      windowH() const { return winH_; }
    float    uiScale() const { return ui_; }
    Vec2     viewHalfExtent() const { return {mapRect_.w / (2 * cam.zoom), mapRect_.h / (2 * cam.zoom)}; }

    // ---- screens ----
    void drawGame(const Game& g, const HudState& hud, double t);
    void drawMenu(const Game& preview, const MenuState& m, double t);
    void drawEndScreen(const Game& g, const HudState& hud, double t);
    bool saveScreenshot(const char* path);

    // ---- visual reactions to game events ----
    void handleEvents(const Game& g, const std::vector<GameEvent>& ev, const HudState& hud, double t);
    void resetEffects();
    void startCinematic(Vec2 focus, double t);
    bool cinematicActive() const { return cine_.active; }
    void markCommand(Vec2 p, int kind, double t);          // 0 move, 1 attack-move, 2 attack
    void notify(const std::string& text, Empire team);     // short banner at the top of the map

private:
    struct Xf { float s = 1, ox = 0, oy = 0; };
    struct LocalXf { bool on = false; float cx = 0, cy = 0, c = 1, s = 0, k = 1; };
    enum class Blend { Normal, Add, Mod };

    // transform helpers
    SDL_FPoint P(float x, float y) const {
        if (lt_.on) {
            float dx = (x - lt_.cx) * lt_.k, dy = (y - lt_.cy) * lt_.k;
            x = lt_.cx + dx * lt_.c - dy * lt_.s;
            y = lt_.cy + dx * lt_.s + dy * lt_.c;
        }
        return {x * xf_.s + xf_.ox, y * xf_.s + xf_.oy};
    }
    SDL_FPoint P(Vec2 v) const { return P(v.x, v.y); }
    float scaleNow() const { return xf_.s * (lt_.on ? lt_.k : 1.f); }
    SDL_Color A(SDL_Color c) const { if (alphaMul_ < 0.999f) c.a = uint8_t(c.a * alphaMul_); return c; }
    bool vis(Vec2 p, float r) const;
    void clampCamera();
    void setWorldXf();
    void setPanelXf();
    void setCenteredXf();
    void setLocal(Vec2 center, float angle, float scale) { lt_ = {true, center.x, center.y, std::cos(angle), std::sin(angle), scale}; }
    void clearLocal() { lt_.on = false; }

    // batched primitives (all coordinates in the current transform's space)
    void flush();
    void setBlend(Blend b);
    void setAdditive(bool on) { setBlend(on ? Blend::Add : Blend::Normal); }
    void rect(float x, float y, float w, float h, SDL_Color c);
    void rectGrad(float x, float y, float w, float h, SDL_Color top, SDL_Color bottom);
    void rectGradH(float x, float y, float w, float h, SDL_Color left, SDL_Color right);
    void rectOutline(float x, float y, float w, float h, SDL_Color c, float thick = 1.f);
    void arc(float x, float y, float r, float thick, float a0, float a1, SDL_Color c);
    void dashedLine(Vec2 a, Vec2 b, float thick, float dash, SDL_Color c);
    void line(Vec2 a, Vec2 b, float thick, SDL_Color c);
    void circle(float x, float y, float r, SDL_Color c);
    void ellipse(float x, float y, float rx, float ry, SDL_Color c);
    void glowDisc(float x, float y, float r, SDL_Color c);   // soft round glow: bright centre fading to nothing
    void circleOutline(float x, float y, float r, float thick, SDL_Color c);
    void tri(Vec2 a, Vec2 b, Vec2 c, SDL_Color col);
    void quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, SDL_Color col);
    void text(float x, float y, const std::string& s, float scale, SDL_Color c, int align = 0, bool shadow = true);
    void textPx(float sx, float sy, const std::string& s, float pxScale, SDL_Color c, int align, bool shadow);
    void roundRect(float x, float y, float w, float h, float r, SDL_Color c);
    void labelPlate(Vec2 p, const std::string& s, float scale, SDL_Color text, SDL_Color edge, float yOffPx, int icon = -1, SDL_Color iconCol = {0,0,0,0});
    void worldLabel(Vec2 p, const std::string& s, float scale, SDL_Color c, float yOffsetPx = 0);
    // width of a string at a text scale, in the current local units (matches what text() draws)
    float textWidth(const std::string& s, float scale) const;
    float measure(const std::string& s, float px) const;      // width in screen pixels at pixel scale px

    // textures
    void buildBaseTerrain();
    void updateTerrain(const Game& g, double t);
    void rebuildTerrain(const Game& g);
    void rebuildMinimap(const Game& g);
    void buildContours(const Game& g, bool regions);
    void buildGeometry(const Game& g);
    void drawBorders(const Game& g, double t);
    void drawRivers(const Game& g, double t);
    void drawCrossings(const Game& g, double t);
    void drawPeaks(double t);
    void ribbon(const std::vector<GeoPoint>& pts, float widen, SDL_Color edge, SDL_Color centre);
    void quadBox(Vec2 c, Vec2 axisA, float halfA, float halfB, SDL_Color col);   // rotated rectangle: axisA is a unit vector
    void buildClouds();

    // world pass
    void drawWorld(const Game& g, const HudState& hud, double t);
    void drawTerrain(const Game& g, double t);
    void drawDecor(const Game& g, int x0, int y0, int x1, int y1, double t);
    void drawFeatures(const Game& g, int x0, int y0, int x1, int y1, double t);   // mountains, bridges, fords
    void drawTraitProp(const Region& r, double t);
    void drawSelection(const Game& g, const HudState& hud, double t);
    void ellipseOutline(float x, float y, float rx, float ry, float thick, SDL_Color c);
    bool isSelected(int id) const { return selFlag_ && std::binary_search(selFlag_->begin(), selFlag_->end(), id); }
    void drawCastle(const Game& g, const Region& r, const HudState& hud, double t);
    void drawOrdersMarkers(const Game& g, const HudState& hud, double t);
    void drawDecals(double t);
    void drawCorpses(double t);
    void drawUnit(const Unit& u, double t);
    void drawUnitFull(const Unit& u, double t);
    void drawProjectile(const Projectile& p);
    void drawEffects(const Game& g, double t);
    void drawAmbient(const Game& g, double t);
    void applyLighting(const Game& g, double t);
    void addLight(Vec2 p, float r, SDL_Color c, float k);
    SDL_Color dayTint(const Game& g) const;
    void updateShake(double t);
    void spawnMote(int kind, Vec2 pos, double t);

    // HUD / menus
    void drawTooltip(const Game& g, const HudState& hud);
    void drawMinimap(const Game& g, const HudState& hud, double t);
    void drawHud(const Game& g, const HudState& hud, double t);
    void drawToasts(const Game& g, const HudState& hud, double t);
    void drawPauseMenu(const HudState& hud);
    void drawSettingsPanel(int hoverRow);
    void drawButtonBox(float x, float y, float w, float h, SDL_Color fill, SDL_Color border);
    void drawMenuUnitIcon(Empire e, UnitType ut, float x, float y, double t);
    void drawIcon(int id, float x, float y, float size, SDL_Color c);

    SDL_Renderer* ren_;
    Settings&     set_;
    SDL_Texture*  font_ = nullptr;
    SDL_Texture*  terrain_ = nullptr;
    SDL_Texture*  glowFire_ = nullptr;
    SDL_Texture*  glowWater_ = nullptr;
    SDL_Texture*  clouds_ = nullptr;
    SDL_Texture*  mini_ = nullptr;
    int           glyphIdx_[256];
    struct Atlas;                                        // baked TrueType glyphs for one pixel size
    mutable std::unordered_map<int, Atlas*> atlases_;
    Atlas* atlasFor(float px) const;
    mutable bool ttfOk_ = false;

    // layout
    int   winW_ = 1280, winH_ = 800;
    float ui_ = 1.f;
    SDL_Rect mapRect_{0, 0, 920, 800};
    float panelX_ = 920;
    Xf    xf_;
    Xf    menuXf_;
    LocalXf lt_;
    float alphaMul_ = 1.f;

    // batching
    std::vector<SDL_Vertex> vb_;
    Blend blend_ = Blend::Normal;

    // terrain cache
    std::vector<uint32_t> fireBase_, waterBase_, pixels_, miniPixels_;
    struct Seg { Vec2 a, b, n; };                   // line segment, n = unit normal pointing to the Water side
    std::vector<Seg> frontier_;                     // contour of the Fire / Water frontier (rebuilt when ownership changes)
    std::vector<Seg> regionLines_;                  // contours between regions (fixed per world)
    uint32_t regionUid_ = 0, geoUid_ = 0;
    struct Peak { Vec2 pos; float size; uint32_t seed; };
    std::vector<Peak> peaks_;                       // mountain peaks sorted back to front
    std::vector<float> crossR_;                     // river half-width at each crossing
    const std::vector<int>* selFlag_ = nullptr;     // selected unit ids for the current frame (sorted)
    std::vector<uint8_t>  nearCastle_;
    uint32_t terrainUid_ = 0, terrainVer_ = 0;
    double   lastTerrainBuild_ = -10;

    // ---- visual effects owned by the renderer ----
    struct Corpse   { Vec2 pos, face; UnitType type; Empire team; double born; };
    struct Decal    { Vec2 pos; float radius; double born; float life; int kind; float rot; };
    struct FloatTxt { Vec2 pos; float value; Empire team; bool mine; double born; };
    struct Toast    { std::string text; Empire team; int region; Vec2 pos; double born; };
    struct Wave     { Vec2 pos; float maxR; double born; bool fire; };
    struct Impulse  { double born; float mag; };
    struct Mote     { Vec2 pos, vel; float size; double born; float life; int kind; };   // 0 ember,1 bubble,2 smoke,3 flame,4 spark,5 droplet
    struct Banner   { double born = -100; Empire from = Empire::Fire; };
    struct Marker   { Vec2 pos; int kind; double born; };
    struct Cine     { bool active = false; double start = 0; Vec2 from, focus; float zoomFrom = 1, zoomTo = 2; };
    std::vector<Corpse>   corpses_;
    std::vector<Decal>    decals_;
    std::vector<FloatTxt> floats_;
    std::vector<Toast>    toasts_;
    std::vector<Wave>     waves_;
    std::vector<Impulse>  impulses_;
    std::vector<Mote>     motes_;
    std::vector<Marker>   markers_;
    Banner  banners_[NUM_REGIONS];
    Cine    cine_;
    Vec2    shakeOff_;
    double  flashStart_ = -10;
    SDL_Color flashColor_{255, 255, 255, 255};
    float   flashPeak_ = 0.f;
    double  now_ = 0;                 // renderer clock (seconds), set by every draw call
    double  lastMote_ = 0;
    uint32_t rng_ = 0x1234567u;
    float rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return float(rng_ >> 8) * (1.f / 16777216.f); }
    void drawGlowLayers(double t);
    void drawMotes(double t);
    void drawClouds(double t);

    struct Light { Vec2 pos; float r; SDL_Color c; float k; };
    std::vector<Light> lights_;
    std::vector<const Unit*> sorted_;
};

} // namespace ew
