// EmpireWars - helpers shared by the renderer's source files.
#pragma once
#include "Config.hpp"
#include "Game.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace ew::rd {

constexpr float PI = 3.14159265f;

// minimap rectangle inside the HUD panel (panel-local UI units)
constexpr float MM_X = 10, MM_Y = 52, MM_S = 170;

struct Theme { SDL_Color body, dark, accent, glow; };
// Team colours: ember orange vs sky blue. They differ in hue by ~170 degrees, stay distinguishable for
// all common colour blindness, and neither is a saturated red next to a saturated blue.
inline const Theme FIRE_THEME  {{226, 108, 50, 255}, {72, 32, 20, 255},  {255, 208, 128, 255}, {255, 152, 72, 255}};
inline const Theme WATER_THEME {{58, 152, 228, 255}, {14, 46, 94, 255},  {196, 238, 255, 255}, {92, 200, 255, 255}};
inline const Theme& theme(Empire e) { return e == Empire::Fire ? FIRE_THEME : WATER_THEME; }

// Ground and interface palette (muted: colour and brightness are kept for what the player acts on)
namespace pal {
inline constexpr int FIRE_GROUND[3]  = {148, 108, 78};     // dry clay
inline constexpr int WATER_GROUND[3] = {36, 62, 88};     // deep slate
inline constexpr int PANEL[3]        = {20, 25, 34};
inline constexpr int TEXT[3]         = {232, 236, 242};
inline constexpr int MUTED[3]        = {140, 150, 168};
inline constexpr int GOLD[3]         = {244, 204, 108};
}

inline SDL_Color col(int r, int g, int b, int a = 255) {
    return SDL_Color{uint8_t(std::clamp(r, 0, 255)), uint8_t(std::clamp(g, 0, 255)), uint8_t(std::clamp(b, 0, 255)),
                     uint8_t(std::clamp(a, 0, 255))};
}
inline SDL_Color withAlpha(SDL_Color c, float a) { c.a = uint8_t(std::clamp(a, 0.f, 255.f)); return c; }
inline SDL_Color fromRGB(RGB c, float a = 255) { return SDL_Color{c.r, c.g, c.b, uint8_t(std::clamp(a, 0.f, 255.f))}; }
inline SDL_Color mix(SDL_Color a, SDL_Color b, float t) {
    auto m = [&](int x, int y) { return int(x + (y - x) * t); };
    return col(m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a));
}

inline Vec2 rot(Vec2 v, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}
inline Vec2 perp(Vec2 v) { return {-v.y, v.x}; }

inline SDL_Color traitColor(Trait t) {
    switch (t) {
    case Trait::GoldMine: return col(255, 214, 80);
    case Trait::Barracks: return col(235, 120, 90);
    case Trait::Fortress: return col(176, 190, 214);
    case Trait::Shrine:   return col(190, 150, 255);
    case Trait::Forge:    return col(255, 150, 60);
    case Trait::Harbor:   return col(90, 210, 220);
    default:              return col(200, 200, 200);
    }
}
// icon ids used by Renderer::drawIcon
inline int traitIcon(Trait t) {
    switch (t) {
    case Trait::GoldMine: return 0;
    case Trait::Barracks: return 9;
    case Trait::Fortress: return 6;
    case Trait::Shrine:   return 10;
    case Trait::Forge:    return 11;
    case Trait::Harbor:   return 12;
    default:              return 2;
    }
}

inline std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
inline std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}
inline std::string clockStr(float t) {
    int s = int(t);
    return fmt("%02d:%02d", s / 60, s % 60);
}

// ------------------------------------------------------------- noise ----
inline float hashf(int x, int y, int seed) {
    uint32_t h = hash32(uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(seed) * 83492791u);
    return float(h & 0xFFFFFF) / 16777215.f;
}
// value noise; `period` > 0 makes it tile seamlessly every `period` lattice cells
inline float vnoise(float x, float y, int seed, int period = 0) {
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float tx = x - xi, ty = y - yi;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    auto h = [&](int ix, int iy) {
        if (period > 0) { ix = ((ix % period) + period) % period; iy = ((iy % period) + period) % period; }
        return hashf(ix, iy, seed);
    };
    float a = h(xi, yi), b = h(xi + 1, yi), c = h(xi, yi + 1), d = h(xi + 1, yi + 1);
    return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty;
}
inline float fbm(float x, float y, int seed, int oct, int period = 0) {
    float a = 0.5f, s = 0, norm = 0, f = 1;
    for (int i = 0; i < oct; ++i) {
        s += a * vnoise(x * f, y * f, seed + i * 31, period > 0 ? int(period * f) : 0);
        norm += a;
        a *= 0.5f;
        f *= 2.f;
    }
    return s / norm;
}
inline uint32_t pack(int r, int g, int b, int a = 255) {
    return (uint32_t(std::clamp(a, 0, 255)) << 24) | (uint32_t(std::clamp(b, 0, 255)) << 16) |
           (uint32_t(std::clamp(g, 0, 255)) << 8) | uint32_t(std::clamp(r, 0, 255));
}
inline float smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

} // namespace ew::rd
