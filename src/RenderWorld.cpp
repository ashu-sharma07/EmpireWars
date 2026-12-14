#include "FontData.hpp"
#include "RenderInternal.hpp"
#include "Renderer.hpp"

namespace ew {

using namespace rd;

namespace {
constexpr int TEXEL = 5;                 // terrain texture resolution: texels per tile
constexpr int TS = GRID * TEXEL;
constexpr int MINI = GRID * 2;           // minimap texture resolution
constexpr int CLOUD = 128;
constexpr float DAY_LENGTH = 420.f;      // seconds for a full day/night cycle
} // namespace

// ============================================================ terrain =====

// Static, procedurally generated ground for both empires, including biomes (ash plains and
// obsidian for Fire; shallows, deep water and ice for Water). Glowing veins are kept in separate
// 8-bit layers so they can be animated.
void Renderer::buildBaseTerrain() {
    fireBase_.resize(TS * TS);
    waterBase_.resize(TS * TS);
    fireVein_.resize(TS * TS);
    waterVein_.resize(TS * TS);
    rockBase_.resize(TS * TS);
    riverBase_.resize(TS * TS);
    for (int y = 0; y < TS; ++y) {
        for (int x = 0; x < TS; ++x) {
            const float u = (x + 0.5f) / TEXEL, v = (y + 0.5f) / TEXEL;   // tile units
            const float sp = (hashf(x, y, 5) - 0.5f);
            const int i = y * TS + x;

            // --- Fire: volcanic rock, ash plains and obsidian, with lava cracks ---
            {
                float n = fbm(u * 0.30f, v * 0.30f, 1, 4);
                float m = fbm(u * 1.5f, v * 1.5f, 7, 3);
                float biome = fbm(u * 0.10f + 7.f, v * 0.10f - 3.f, 3, 3);
                float r = 88 + n * 62 + (m - 0.5f) * 34 + sp * 10;
                float g = 26 + n * 22 + (m - 0.5f) * 12 + sp * 4;
                float b = 20 + n * 10 + (m - 0.5f) * 8;
                float ash = smooth(0.58f, 0.70f, biome), obs = smooth(0.40f, 0.28f, biome);
                r = r * (1 - ash) + (118 + n * 30 + (m - 0.5f) * 26 + sp * 8) * ash;
                g = g * (1 - ash) + (84 + n * 22 + (m - 0.5f) * 18 + sp * 6) * ash;
                b = b * (1 - ash) + (72 + n * 16 + (m - 0.5f) * 14) * ash;
                r = r * (1 - obs) + (38 + (m - 0.5f) * 22 + n * 14) * obs;
                g = g * (1 - obs) + (26 + (m - 0.5f) * 14) * obs;
                b = b * (1 - obs) + (40 + (m - 0.5f) * 26 + n * 24) * obs;
                float rr = fbm(u * 0.45f + 3.f, v * 0.45f - 2.f, 11, 3);
                float ridge = 1.f - std::abs(2.f * rr - 1.f);
                float vein = 0;
                if (ridge > 0.955f) vein = (ridge - 0.955f) / 0.045f * (1.f - 0.65f * ash);
                else if (ridge > 0.925f) {
                    float k = (ridge - 0.925f) / 0.03f;      // dark rim around the crack
                    r -= 34 * k; g -= 12 * k; b -= 6 * k;
                }
                fireBase_[i] = pack(int(r + 60 * vein), int(g + 20 * vein), int(b));
                fireVein_[i] = uint8_t(std::clamp(vein, 0.f, 1.f) * 255.f);
            }
            // --- Water: deep sea, shallows and ice floes, with caustic veins ---
            {
                float n = fbm(u * 0.28f, v * 0.28f, 21, 4);
                float m = fbm(u * 1.8f, v * 1.8f, 27, 3);
                float biome = fbm(u * 0.09f - 4.f, v * 0.09f + 9.f, 33, 3);
                float r = 20 + n * 20 + (m - 0.5f) * 12 + sp * 4;
                float g = 66 + n * 38 + (m - 0.5f) * 18 + sp * 6;
                float b = 142 + n * 38 + (m - 0.5f) * 18 + sp * 6;
                float shallow = smooth(0.60f, 0.72f, biome), deep = smooth(0.36f, 0.24f, biome);
                r = r * (1 - shallow) + (44 + n * 24 + (m - 0.5f) * 14) * shallow;
                g = g * (1 - shallow) + (138 + n * 40 + (m - 0.5f) * 20) * shallow;
                b = b * (1 - shallow) + (178 + n * 30 + (m - 0.5f) * 16) * shallow;
                r *= 1.f - 0.45f * deep; g *= 1.f - 0.38f * deep; b *= 1.f - 0.28f * deep;
                float ic = fbm(u * 0.22f + 11.f, v * 0.22f + 5.f, 41, 4);
                float ice = smooth(0.70f, 0.76f, ic) * 0.85f;
                r = r * (1 - ice) + (198 + (m - 0.5f) * 30) * ice;
                g = g * (1 - ice) + (224 + (m - 0.5f) * 20) * ice;
                b = b * (1 - ice) + (244 + (m - 0.5f) * 10) * ice;
                float rr = fbm(u * 0.65f - 5.f, v * 0.65f + 1.f, 31, 3);
                float ridge = 1.f - std::abs(2.f * rr - 1.f);
                float vein = ridge > 0.92f ? (ridge - 0.92f) / 0.08f * (1.f - ice) : 0.f;
                waterBase_[i] = pack(int(r + 14 * vein), int(g + 24 * vein), int(b + 20 * vein));
                waterVein_[i] = uint8_t(std::clamp(vein, 0.f, 1.f) * 255.f);
            }
            // --- Rock: grey mountain stone with darker strata ---
            {
                float n = fbm(u * 0.5f + 20.f, v * 0.5f + 8.f, 51, 3);
                float m = fbm(u * 2.2f, v * 2.2f, 57, 2);
                float strata = std::sin((u * 0.8f + v * 1.3f) * 3.2f + n * 6.f) * 0.5f + 0.5f;
                float r = 100 + n * 44 + (m - 0.5f) * 26 - strata * 16 + sp * 8;
                float g = 94 + n * 40 + (m - 0.5f) * 24 - strata * 14 + sp * 8;
                float b = 98 + n * 38 + (m - 0.5f) * 24 - strata * 10 + sp * 8;
                rockBase_[i] = pack(int(r), int(g), int(b));
            }
            // --- River: deep clear water ---
            {
                float n = fbm(u * 0.35f, v * 0.35f, 61, 3);
                float m = fbm(u * 1.4f, v * 1.4f, 67, 2);
                riverBase_[i] = pack(int(20 + n * 16 + (m - 0.5f) * 8), int(86 + n * 44 + (m - 0.5f) * 14), int(168 + n * 40 + (m - 0.5f) * 14));
            }
        }
    }
    pixels_.assign(TS * TS, 0);
    glowPixF_.assign(TS * TS, 0);
    glowPixW_.assign(TS * TS, 0);
    miniPixels_.assign(MINI * MINI, 0);
}

void Renderer::buildClouds() {
    std::vector<uint32_t> px(CLOUD * CLOUD);
    for (int y = 0; y < CLOUD; ++y)
        for (int x = 0; x < CLOUD; ++x) {
            float n = fbm(float(x) / CLOUD * 4.f, float(y) / CLOUD * 4.f, 77, 4, 4);   // tiles seamlessly
            float a = smooth(0.46f, 0.74f, n) * 120.f;
            px[y * CLOUD + x] = pack(4, 8, 24, int(a));
        }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    clouds_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, CLOUD, CLOUD);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    if (clouds_) {
        SDL_UpdateTexture(clouds_, nullptr, px.data(), CLOUD * 4);
        SDL_SetTextureBlendMode(clouds_, SDL_BLENDMODE_BLEND);
    }
}

void Renderer::rebuildTerrain(const Game& g) {
    static float own[CELLS], rivM[CELLS], fordM[CELLS], mtnM[CELLS], brM[CELLS];
    for (int c = 0; c < CELLS; ++c) {
        own[c] = g.owner[c] == idx(Empire::Water) ? 1.f : 0.f;
        const Terrain tt = static_cast<Terrain>(g.terrain[c]);
        rivM[c] = (tt == Terrain::River || tt == Terrain::Ford || tt == Terrain::Bridge) ? 1.f : 0.f;
        fordM[c] = (tt == Terrain::Ford || tt == Terrain::Bridge) ? 1.f : 0.f;
        mtnM[c] = tt == Terrain::Mountain ? 1.f : 0.f;
        brM[c] = tt == Terrain::Bridge ? 1.f : 0.f;
    }
    static int   xi0[TS], xi1[TS];
    static float xt[TS];
    for (int x = 0; x < TS; ++x) {
        float u = (x + 0.5f) / TEXEL - 0.5f;
        int i = int(std::floor(u));
        xt[x] = u - i;
        xi0[x] = std::clamp(i, 0, GRID - 1);
        xi1[x] = std::clamp(i + 1, 0, GRID - 1);
    }
    const float W = 0.07f, EDGE = 0.10f;
    for (int y = 0; y < TS; ++y) {
        float v = (y + 0.5f) / TEXEL - 0.5f;
        int j = int(std::floor(v));
        float ty = v - j;
        int y0 = std::clamp(j, 0, GRID - 1), y1 = std::clamp(j + 1, 0, GRID - 1);
        for (int x = 0; x < TS; ++x) {
            float a = own[y0 * GRID + xi0[x]], b = own[y0 * GRID + xi1[x]];
            float c = own[y1 * GRID + xi0[x]], d = own[y1 * GRID + xi1[x]];
            float f = (a * (1 - xt[x]) + b * xt[x]) * (1 - ty) + (c * (1 - xt[x]) + d * xt[x]) * ty;
            float s = smooth(0.5f - W, 0.5f + W, f);
            const int i = y * TS + x;
            uint32_t fp = fireBase_[i], wp = waterBase_[i];
            float r = (fp & 255) * (1 - s) + (wp & 255) * s;
            float gg = ((fp >> 8) & 255) * (1 - s) + ((wp >> 8) & 255) * s;
            float bb = ((fp >> 16) & 255) * (1 - s) + ((wp >> 16) & 255) * s;
            // geography masks, sampled with the same bilinear weights
            auto bil = [&](const float* A) {
                float aa = A[y0 * GRID + xi0[x]], bb2 = A[y0 * GRID + xi1[x]], cc = A[y1 * GRID + xi0[x]], dd = A[y1 * GRID + xi1[x]];
                return (aa * (1 - xt[x]) + bb2 * xt[x]) * (1 - ty) + (cc * (1 - xt[x]) + dd * xt[x]) * ty;
            };
            const float rm = bil(rivM), fm = bil(fordM), mm = bil(mtnM), bm = bil(brM);
            const float s3 = smooth(0.38f, 0.62f, rm), s2 = smooth(0.40f, 0.60f, mm);

            float e = std::abs(f - 0.5f);
            if (e < EDGE) {                         // glowing frontier line between the empires
                float k = 1.f - e / EDGE;
                k = k * k * 0.7f * (1.f - 0.8f * std::max(s3, s2));
                r += (255 - r) * k; gg += (236 - gg) * k; bb += (190 - bb) * k;
            }
            if (mm > 0.02f) {                       // mountains: bare rock, darker foothills around them
                uint32_t rp = rockBase_[i];
                float foot = smooth(0.08f, 0.42f, mm) * (1.f - s2) * 0.38f;
                r *= 1.f - foot; gg *= 1.f - foot; bb *= 1.f - foot;
                r = r * (1 - s2) + (rp & 255) * s2;
                gg = gg * (1 - s2) + ((rp >> 8) & 255) * s2;
                bb = bb * (1 - s2) + ((rp >> 16) & 255) * s2;
            }
            if (rm > 0.02f) {                       // rivers: muddy banks, deep water, pale shallows at fords
                float bank = smooth(0.10f, 0.40f, rm) * (1.f - s3) * 0.6f;
                r = r * (1 - bank) + 92 * bank; gg = gg * (1 - bank) + 80 * bank; bb = bb * (1 - bank) + 60 * bank;
                uint32_t wp = riverBase_[i];
                float shallow = fm * s3 * 0.75f;
                float wr = (wp & 255) * (1 - shallow) + 110 * shallow;
                float wg = ((wp >> 8) & 255) * (1 - shallow) + 188 * shallow;
                float wb = ((wp >> 16) & 255) * (1 - shallow) + 206 * shallow;
                r = r * (1 - s3) + wr * s3; gg = gg * (1 - s3) + wg * s3; bb = bb * (1 - s3) + wb * s3;
            }
            pixels_[i] = pack(int(r), int(gg), int(bb));

            // animated glow layers (additive): lava cracks over Fire land, caustics over Water and rivers
            float lv = fireVein_[i] * (1.f - s) * (1.f - s3) * (1.f - s2) * (1.f / 255.f);
            float cv = waterVein_[i] * (s * (1.f - s3) + s3 * 1.25f) * (1.f - s2) * (1.f - smooth(0.2f, 0.6f, bm)) * (1.f / 255.f);
            glowPixF_[i] = pack(int(255 * lv), int(120 * lv), int(36 * lv));
            glowPixW_[i] = pack(int(40 * cv), int(95 * cv), int(165 * cv));
        }
    }
    auto upload = [&](SDL_Texture*& tex, std::vector<uint32_t>& px, bool additive) {
        if (!tex) {
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
            tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, TS, TS);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
            if (tex) SDL_SetTextureBlendMode(tex, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_NONE);
        }
        if (tex) SDL_UpdateTexture(tex, nullptr, px.data(), TS * 4);
    };
    upload(terrain_, pixels_, false);
    upload(glowFire_, glowPixF_, true);
    upload(glowWater_, glowPixW_, true);
}

void Renderer::rebuildMinimap(const Game& g) {
    for (int y = 0; y < MINI; ++y)
        for (int x = 0; x < MINI; ++x) {
            const int tx = x / 2, ty = y / 2, c = cellAt(tx, ty);
            const bool fire = g.owner[c] == idx(Empire::Fire);
            float r = fire ? 205 : 46, gg = fire ? 74 : 118, b = fire ? 44 : 214;
            const int nx = tx + ((x & 1) ? 1 : -1), ny = ty + ((y & 1) ? 1 : -1);
            bool edge = (nx >= 0 && nx < GRID && g.regionOf[cellAt(nx, ty)] != g.regionOf[c]) ||
                        (ny >= 0 && ny < GRID && g.regionOf[cellAt(tx, ny)] != g.regionOf[c]);
            switch (static_cast<Terrain>(g.terrain[c])) {
            case Terrain::River:    r = 70;  gg = 170; b = 235; break;
            case Terrain::Ford:     r = 150; gg = 205; b = 220; break;
            case Terrain::Bridge:   r = 190; gg = 150; b = 90;  break;
            case Terrain::Mountain: r = r * 0.35f + 92; gg = gg * 0.35f + 92; b = b * 0.35f + 100; break;
            default: break;
            }
            if (edge) { r *= 0.45f; gg *= 0.45f; b *= 0.45f; }
            miniPixels_[y * MINI + x] = pack(int(r), int(gg), int(b));
        }
    if (!mini_) mini_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, MINI, MINI);
    if (mini_) SDL_UpdateTexture(mini_, nullptr, miniPixels_.data(), MINI * 4);
}

void Renderer::updateTerrain(const Game& g, double t) {
    const bool fresh = terrainUid_ != g.uid;
    if (fresh || (terrainVer_ != g.mapVersion && t - lastTerrainBuild_ > 0.2)) {
        rebuildTerrain(g);
        rebuildMinimap(g);
        if (fresh) resetEffects();
        terrainUid_ = g.uid;
        terrainVer_ = g.mapVersion;
        lastTerrainBuild_ = t;
    }
}

// ===================================================== day/night, lights ==

SDL_Color Renderer::dayTint(const Game& g) const {
    if (set_.dayNight == 0) return col(255, 255, 255);
    struct Key { float p; int r, g, b; };
    static const Key keys[] = {{0.00f, 255, 255, 255}, {0.36f, 255, 255, 255}, {0.50f, 255, 206, 168}, {0.64f, 152, 168, 226},
                               {0.84f, 148, 164, 224}, {0.94f, 232, 208, 206}, {1.00f, 255, 255, 255}};
    float p = std::fmod(g.time / DAY_LENGTH, 1.f);
    for (size_t i = 0; i + 1 < sizeof(keys) / sizeof(keys[0]); ++i)
        if (p <= keys[i + 1].p) {
            float k = (p - keys[i].p) / (keys[i + 1].p - keys[i].p);
            k = k * k * (3 - 2 * k);
            return col(int(keys[i].r + (keys[i + 1].r - keys[i].r) * k), int(keys[i].g + (keys[i + 1].g - keys[i].g) * k),
                       int(keys[i].b + (keys[i + 1].b - keys[i].b) * k));
        }
    return col(255, 255, 255);
}

void Renderer::addLight(Vec2 p, float r, SDL_Color c, float k) {
    if (lights_.size() < 700) lights_.push_back({p, r, c, k});
}

void Renderer::applyLighting(const Game& g, double) {
    flush();
    const SDL_Color tint = dayTint(g);
    const float lum = (tint.r * 0.3f + tint.g * 0.55f + tint.b * 0.15f) / 255.f;
    if (lum < 0.985f) {   // darken everything, then add the lights back on top
        SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_MOD);
        SDL_SetRenderDrawColor(ren_, tint.r, tint.g, tint.b, 255);
        SDL_Rect r = mapRect_;
        SDL_RenderFillRect(ren_, &r);
        SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    }
    if (set_.quality == 0) { lights_.clear(); return; }
    const float strength = 0.35f + 1.1f * (1.f - lum);
    setBlend(Blend::Add);
    for (const Light& L : lights_) {
        if (!vis(L.pos, L.r)) continue;
        glowDisc(L.pos.x, L.pos.y, L.r, withAlpha(L.c, std::min(255.f, L.c.a * L.k * strength)));
    }
    setBlend(Blend::Normal);
    lights_.clear();
}

// =============================================================== world ====

void Renderer::drawWorld(const Game& g, const HudState& hud, double t) {
    setWorldXf();
    xf_.ox += shakeOff_.x;
    xf_.oy += shakeOff_.y;
    SDL_RenderSetClipRect(ren_, &mapRect_);
    lights_.clear();

    // dimmed, stretched copy of the terrain fills the area around the world when zoomed out
    if (terrain_) {
        flush();
        float side = float(std::max(mapRect_.w, mapRect_.h)) * 1.3f;
        SDL_FRect dst{(mapRect_.w - side) / 2, (mapRect_.h - side) / 2, side, side};
        SDL_RenderCopyF(ren_, terrain_, nullptr, &dst);
        Xf keep = xf_;
        xf_ = {1, 0, 0};
        rect(0, 0, float(mapRect_.w), float(mapRect_.h), col(4, 6, 14, 190));
        xf_ = keep;
    }
    drawTerrain(g, t);
    rectOutline(-3, -3, WORLD + 6, WORLD + 6, col(255, 236, 190, 150), 3.f);
    drawDecals(t);
    drawOrdersMarkers(g, hud, t);
    for (const Region& r : g.regions) drawCastle(g, r, hud, t);
    selFlag_ = hud.squad.empty() ? nullptr : &hud.squad;
    drawSelection(g, hud, t);
    drawCorpses(t);

    sorted_.clear();
    for (const auto& u : g.units)
        if (u.alive && vis(u.pos, 40)) sorted_.push_back(&u);
    std::sort(sorted_.begin(), sorted_.end(), [](const Unit* a, const Unit* b) { return a->pos.y < b->pos.y; });
    for (const Unit* u : sorted_) drawUnit(*u, t);

    for (int e = 0; e < 2; ++e)
        if (const Unit* em = g.emperor(static_cast<Empire>(e)); em && cam.zoom > 0.45f) {
            bool mine = static_cast<Empire>(e) == hud.player;
            const char* tag = hud.autoplay ? (e == 0 ? "FIRE" : "WATER") : (mine ? "YOU" : "ENEMY");
            worldLabel(em->pos, tag, 1.5f, mine ? col(255, 255, 255) : col(255, 230, 160), (em->radius() + 6) * cam.zoom);
        }
    for (const auto& p : g.projectiles)
        if (vis(p.pos, 20)) {
            drawProjectile(p);
            addLight(p.pos, p.type == UnitType::Archer ? 22.f : 38.f, p.team == Empire::Fire ? col(255, 150, 50, 150) : col(110, 190, 255, 150), 1.f);
        }

    selFlag_ = nullptr;

    // night tint and dynamic lights, then everything that glows by itself
    applyLighting(g, t);
    drawGlowLayers(t);
    drawEffects(g, t);
    drawAmbient(g, t);

    // floating damage numbers
    for (size_t i = 0; i < floats_.size();) {
        const FloatTxt& f = floats_[i];
        float age = float(t - f.born);
        if (age > 1.1f) { floats_.erase(floats_.begin() + long(i)); continue; }
        if (vis(f.pos, 10)) {
            alphaMul_ = std::clamp(1.4f - age, 0.f, 1.f);
            SDL_Color c = f.mine ? col(255, 120, 100) : col(255, 240, 200);
            worldLabel({f.pos.x, f.pos.y}, fmt("%d", int(f.value + 0.5f)), f.value > 40 ? 3.f : 2.f, c, (-16.f - age * 28.f) * std::max(0.6f, cam.zoom));
            alphaMul_ = 1.f;
        }
        ++i;
    }

    // screen flash
    if (flashPeak_ > 0 && t - flashStart_ < 0.9) {
        float a = flashPeak_ * std::exp(-float(t - flashStart_) / 0.22f);
        flush();
        Xf keep = xf_;
        xf_ = {1, 0, 0};
        setBlend(Blend::Add);
        rect(0, 0, float(mapRect_.w), float(mapRect_.h), withAlpha(flashColor_, a * 255.f));
        setBlend(Blend::Normal);
        xf_ = keep;
    }

    // vignette and cinematic bars (screen space)
    xf_ = {1, 0, 0};
    {
        const float m = 70.f, w = float(mapRect_.w), h = float(mapRect_.h);
        const SDL_Color dark = col(0, 0, 8, 105), clear = col(0, 0, 8, 0);
        rectGrad(0, 0, w, m, dark, clear);
        rectGrad(0, h - m, w, m, clear, dark);
        rectGradH(0, 0, m, h, dark, clear);
        rectGradH(w - m, 0, m, h, clear, dark);
        if (cine_.active) {
            float k = std::clamp(float(t - cine_.start) / 0.9f, 0.f, 1.f);
            float bar = k * h * 0.085f;
            rect(0, 0, w, bar, col(0, 0, 0));
            rect(0, h - bar, w, bar, col(0, 0, 0));
        }
    }
    flush();
    SDL_RenderSetClipRect(ren_, nullptr);
}

void Renderer::drawClouds(double t) {
    if (!clouds_ || set_.quality == 0) return;
    flush();
    const float tile = 1700.f;
    const float ox = std::fmod(float(t) * 7.f, tile), oy = std::fmod(float(t) * 3.f, tile);
    SDL_SetTextureAlphaMod(clouds_, set_.quality == 1 ? 170 : 255);
    for (int iy = -1; iy <= 1; ++iy)
        for (int ix = -1; ix <= 1; ++ix) {
            float wx = ix * tile + ox, wy = iy * tile + oy;
            SDL_FPoint a = P(wx, wy), b = P(wx + tile, wy + tile);
            if (b.x < 0 || b.y < 0 || a.x > mapRect_.w || a.y > mapRect_.h) continue;
            SDL_FRect dst{a.x, a.y, b.x - a.x, b.y - a.y};
            SDL_RenderCopyF(ren_, clouds_, nullptr, &dst);
        }
}

void Renderer::drawTerrain(const Game& g, double t) {
    flush();
    if (terrain_) {
        SDL_FPoint a = P(0, 0), b = P(WORLD, WORLD);
        SDL_FRect dst{a.x, a.y, b.x - a.x, b.y - a.y};
        SDL_RenderCopyF(ren_, terrain_, nullptr, &dst);
    }
    drawClouds(t);

    Vec2 tl = screenToWorld(0, 0), br = screenToWorld(mapRect_.w, mapRect_.h);
    const int x0 = std::clamp(int(tl.x / TILE) - 1, 0, GRID - 1), x1 = std::clamp(int(br.x / TILE) + 1, 0, GRID - 1);
    const int y0 = std::clamp(int(tl.y / TILE) - 1, 0, GRID - 1), y1 = std::clamp(int(br.y / TILE) + 1, 0, GRID - 1);
    const float T = float(TILE);

    for (int ty = y0; ty <= y1; ++ty)
        for (int tx = x0; tx <= x1; ++tx) {
            const int c = cellAt(tx, ty);
            const float x = tx * T, y = ty * T;
            // region borders
            if (tx + 1 < GRID && g.regionOf[c] != g.regionOf[c + 1]) line({x + T, y}, {x + T, y + T}, 2.2f, col(0, 0, 0, 105));
            if (ty + 1 < GRID && g.regionOf[c] != g.regionOf[c + GRID]) line({x, y + T}, {x + T, y + T}, 2.2f, col(0, 0, 0, 105));
            // capture progress and flip flashes
            if (g.progress[c] > 0.03f) {
                Empire att = opposite(static_cast<Empire>(g.owner[c]));
                float s = T * (0.3f + 0.65f * std::min(1.f, g.progress[c]));
                float o = (T - s) * 0.5f;
                rect(x + o, y + o, s, s, withAlpha(theme(att).glow, 90 + 110 * g.progress[c]));
            }
            if (g.flash[c] > 0.01f) rect(x, y, T, T, col(255, 255, 255, int(150 * g.flash[c])));
        }
    if (cam.zoom > 0.3f) drawFeatures(g, x0, y0, x1, y1, t);
    if (cam.zoom > 0.55f && set_.quality > 0) drawDecor(g, x0, y0, x1, y1, t);
}

// Scenery: purely visual, placed by hashing the tile number so it is stable.
void Renderer::drawDecor(const Game& g, int x0, int y0, int x1, int y1, double t) {
    const float T = float(TILE);
    const bool rich = set_.quality >= 2;
    for (int ty = y0; ty <= y1; ++ty)
        for (int tx = x0; tx <= x1; ++tx) {
            const int c = cellAt(tx, ty);
            const uint32_t h = hash32(uint32_t(c) * 2654435761u + 17u);
            const float x = tx * T, y = ty * T;
            // keep the ground around castles clear
            bool nearCastle = false;
            for (const Region& r : g.regions)
                if (std::abs(x + T / 2 - r.pos.x) < r.radius + 26 && std::abs(y + T / 2 - r.pos.y) < r.radius + 26) { nearCastle = true; break; }
            if (nearCastle || g.terrain[c] != uint8_t(Terrain::Plain)) continue;
            const bool fire = g.owner[c] == idx(Empire::Fire);
            const uint32_t pick = (h >> 12) % 64;
            const float ox = x + 4 + float((h >> 20) % 12), oy = y + 6 + float((h >> 24) % 10);
            if (fire) {
                if (pick < 6) {                       // glowing embers
                    float a = 0.5f + 0.5f * std::sin(float(t) * 2.5f + float(h & 63));
                    setAdditive(true);
                    circle(ox, oy, 1.5f, col(255, 170, 60, int(80 + 150 * a)));
                    circle(ox, oy, 4.f, col(255, 110, 30, int(18 + 30 * a)));
                    setAdditive(false);
                } else if (pick < 11) {               // volcanic rocks
                    circle(ox + 0.8f, oy + 1.4f, 3.8f, col(0, 0, 0, 70));
                    circle(ox, oy, 3.5f, col(46, 26, 24));
                    circle(ox - 0.8f, oy - 0.9f, 1.9f, col(88, 54, 48));
                } else if (rich && pick < 14) {       // charred tree
                    line({ox, oy + 5}, {ox + 0.5f, oy - 7}, 2.2f, col(26, 16, 14));
                    line({ox + 0.3f, oy - 2}, {ox + 5, oy - 8}, 1.4f, col(30, 18, 16));
                    line({ox + 0.3f, oy - 4}, {ox - 4, oy - 10}, 1.3f, col(30, 18, 16));
                    line({ox + 0.5f, oy - 7}, {ox + 2, oy - 11}, 1.1f, col(34, 20, 18));
                    setAdditive(true);
                    float f = 0.6f + 0.4f * std::sin(float(t) * 7 + float(h & 31));
                    circle(ox + 5, oy - 8, 1.8f * f, col(255, 140, 40, 200));
                    setAdditive(false);
                } else if (rich && pick < 15) {       // lava vent
                    float a = 0.5f + 0.5f * std::sin(float(t) * 1.7f + float(h & 15));
                    circle(ox, oy, 5.5f, col(24, 10, 8));
                    setAdditive(true);
                    circle(ox, oy, 3.4f, col(255, 120, 30, int(120 + 100 * a)));
                    circle(ox, oy, 8.f, col(255, 90, 20, int(24 + 26 * a)));
                    setAdditive(false);
                }
            } else {
                if (pick < 16 && (pick & 1) == 0) {   // ripples
                    float y0r = y + 5 + float((h >> 20) % 10);
                    float ph = float(t) * 1.6f + float(h & 31);
                    float d1 = std::sin(ph) * 1.1f, d2 = std::sin(ph + 1.5f) * 1.1f;
                    SDL_Color k = col(215, 238, 255, 62);
                    line({x + 3, y0r + d1}, {x + 8, y0r - 1.4f + d2}, 1.2f, k);
                    line({x + 8, y0r - 1.4f + d2}, {x + 13, y0r + d1}, 1.2f, k);
                    line({x + 13, y0r + d1}, {x + 17, y0r - 1.f + d2}, 1.2f, k);
                } else if (rich && pick >= 16 && pick < 20) {   // reeds
                    for (int k = 0; k < 4; ++k) {
                        float bx = ox + k * 2.2f - 3, sway = std::sin(float(t) * 1.8f + k * 0.8f + float(h & 15)) * 1.6f;
                        line({bx, oy + 5}, {bx + sway, oy - 6 - (k % 2) * 2}, 1.2f, col(70 + k * 8, 150, 120));
                    }
                } else if (rich && pick >= 20 && pick < 22) {   // coral
                    circle(ox, oy + 1, 3.6f, col(224, 96, 120));
                    circle(ox + 3, oy - 1, 2.8f, col(240, 140, 90));
                    circle(ox - 2.5f, oy - 1.5f, 2.4f, col(190, 90, 170));
                    circle(ox - 0.7f, oy - 0.6f, 1.2f, col(255, 200, 200, 190));
                } else if (rich && pick == 22) {                // drifting ice shard
                    float bob = std::sin(float(t) * 0.9f + float(h & 31)) * 0.8f;
                    tri({ox - 3, oy + 3 + bob}, {ox + 3, oy + 3 + bob}, {ox, oy - 6 + bob}, col(215, 240, 255, 230));
                    tri({ox, oy + 3 + bob}, {ox + 3, oy + 3 + bob}, {ox, oy - 6 + bob}, col(150, 200, 235, 230));
                }
            }
        }
}

void Renderer::drawGlowLayers(double t) {
    flush();
    const SDL_FPoint a = P(0, 0), b = P(WORLD, WORLD);
    SDL_FRect dst{a.x, a.y, b.x - a.x, b.y - a.y};
    if (glowFire_) {
        float pulse = 0.62f + 0.38f * std::sin(float(t) * 1.6f);
        SDL_SetTextureAlphaMod(glowFire_, uint8_t(255 * pulse));
        SDL_RenderCopyF(ren_, glowFire_, nullptr, &dst);
    }
    if (glowWater_) {
        for (int k = 0; k < (set_.quality >= 1 ? 2 : 1); ++k) {   // two drifting copies make the caustics shimmer
            float ph = float(t) * (0.22f + 0.07f * k) + k * 2.1f;
            SDL_FRect d2{dst.x + std::sin(ph) * 5.f * cam.zoom, dst.y + std::cos(ph * 1.3f) * 4.f * cam.zoom, dst.w, dst.h};
            SDL_SetTextureAlphaMod(glowWater_, uint8_t(k == 0 ? 150 : 90));
            SDL_RenderCopyF(ren_, glowWater_, nullptr, &d2);
        }
    }
}

// ======================================================== castles, orders ==

void Renderer::drawCastle(const Game& g, const Region& r, const HudState& hud, double t) {
    const float S = r.radius;
    const Vec2 p = r.pos;
    if (!vis(p, S * 2.6f)) return;

    const bool fire = r.owner == Empire::Fire;
    const bool cap = r.capital;
    const Theme& th = theme(r.owner);
    const SDL_Color stone   = fire ? col(92, 56, 52)   : col(122, 154, 186);
    const SDL_Color stoneLt = fire ? col(142, 94, 82)  : col(182, 212, 236);
    const SDL_Color stoneDk = fire ? col(52, 30, 30)   : col(66, 92, 124);
    const SDL_Color roof    = fire ? col(214, 70, 32)  : col(46, 112, 208);
    const SDL_Color roofDk  = fire ? col(146, 38, 22)  : col(28, 72, 148);
    const SDL_Color trim    = fire ? col(255, 204, 84) : col(214, 246, 255);
    const float wt = S * 0.15f;                       // wall thickness
    const float tr = cap ? 13.f : 9.f;                // tower radius

    // how battered is the castle? (health of its Lord)
    const Unit* lord = g.lord(r.id);
    const float hpf = lord ? std::clamp(lord->hp / lord->maxHp, 0.f, 1.f) : 1.f;
    const int damage = hpf < 0.25f ? 2 : hpf < 0.5f ? 1 : 0;

    // ground shadow and glow
    setAdditive(true);
    circle(p.x, p.y, S * 1.8f, withAlpha(th.glow, 20));
    setAdditive(false);
    rect(p.x - S + 5, p.y - S + 8, 2 * S, 2 * S, col(0, 0, 0, 85));
    drawTraitProp(r, t);
    if (r.trait == Trait::Fortress) {   // an extra outer wall with spikes
        const float R = S + 13.f;
        rect(p.x - R + 3, p.y - R + 5, 2 * R, 2 * R, col(0, 0, 0, 55));
        rectOutline(p.x - R, p.y - R, 2 * R, 2 * R, stoneDk, 6.f);
        rectOutline(p.x - R + 1, p.y - R + 1, 2 * R - 2, 2 * R - 2, stone, 3.f);
        for (int k = 0; k <= 8; ++k) {
            float f = -R + 2 * R * k / 8.f;
            tri({p.x + f - 2.5f, p.y - R}, {p.x + f + 2.5f, p.y - R}, {p.x + f, p.y - R - 6}, stoneLt);
            tri({p.x + f - 2.5f, p.y + R}, {p.x + f + 2.5f, p.y + R}, {p.x + f, p.y + R + 5}, stoneDk);
            tri({p.x - R, p.y + f - 2.5f}, {p.x - R, p.y + f + 2.5f}, {p.x - R - 6, p.y + f}, stoneLt);
            tri({p.x + R, p.y + f - 2.5f}, {p.x + R, p.y + f + 2.5f}, {p.x + R + 6, p.y + f}, stoneDk);
        }
    }

    // courtyard and walls
    rect(p.x - S, p.y - S, 2 * S, 2 * S, stoneDk);
    rect(p.x - S + wt, p.y - S + wt, 2 * S - 2 * wt, 2 * S - 2 * wt, mix(stoneDk, stone, 0.45f));
    for (int k = 1; k < 4; ++k) {
        float f = -S + (2 * S) * k / 4.f;
        line({p.x + f, p.y - S + wt}, {p.x + f, p.y + S - wt}, 0.8f, col(0, 0, 0, 28));
        line({p.x - S + wt, p.y + f}, {p.x + S - wt, p.y + f}, 0.8f, col(0, 0, 0, 28));
    }
    rect(p.x - S, p.y - S, 2 * S, wt, stone);
    rect(p.x - S, p.y + S - wt, 2 * S, wt, stone);
    rect(p.x - S, p.y - S, wt, 2 * S, stone);
    rect(p.x + S - wt, p.y - S, wt, 2 * S, stone);
    rect(p.x - S, p.y - S, 2 * S, wt * 0.35f, stoneLt);
    rect(p.x - S, p.y - S, wt * 0.35f, 2 * S, stoneLt);
    const int merlons = std::max(4, int(2 * S / 12));
    for (int k = 0; k < merlons; ++k) {
        float f = -S + (k + 0.5f) * (2 * S / merlons) - 2.5f;
        bool missing = damage > 0 && ((hash32(uint32_t(r.id * 31 + k)) & 3) == 0);   // broken battlements
        if (!missing) rect(p.x + f, p.y - S - 3.5f, 5, 4.f, stoneLt);
        rect(p.x + f, p.y + S - 1.f, 5, 4.f, stoneDk);
        rect(p.x - S - 3.5f, p.y + f, 4.f, 5, stoneLt);
        rect(p.x + S - 0.5f, p.y + f, 4.f, 5, stoneDk);
    }
    if (damage > 0) {       // cracks in the walls
        SDL_Color crack = col(20, 12, 12, 190);
        line({p.x - S * 0.5f, p.y - S + 1}, {p.x - S * 0.4f, p.y - S + wt}, 1.4f, crack);
        line({p.x + S * 0.3f, p.y + S - wt}, {p.x + S * 0.36f, p.y + S - 1}, 1.4f, crack);
        if (damage > 1) line({p.x - S + 1, p.y + S * 0.2f}, {p.x - S + wt, p.y + S * 0.34f}, 1.4f, crack);
    }

    // corner towers with conical roofs
    int towerIdx = 0;
    for (int sy = -1; sy <= 1; sy += 2)
        for (int sx = -1; sx <= 1; sx += 2, ++towerIdx) {
            Vec2 c{p.x + sx * S, p.y + sy * S};
            circle(c.x + 1.5f, c.y + 2.f, tr + 1.5f, col(0, 0, 0, 70));
            circle(c.x, c.y, tr + 1.5f, stoneDk);
            circle(c.x, c.y, tr, stone);
            circle(c.x - tr * 0.25f, c.y - tr * 0.25f, tr * 0.55f, stoneLt);
            const bool wrecked = damage == 2 && towerIdx == 1;
            if (!wrecked) {
                tri({c.x - tr * 1.08f, c.y - tr * 0.1f}, {c.x + tr * 1.08f, c.y - tr * 0.1f}, {c.x, c.y - tr * 2.35f}, roof);
                tri({c.x, c.y - tr * 0.1f}, {c.x + tr * 1.08f, c.y - tr * 0.1f}, {c.x, c.y - tr * 2.35f}, roofDk);
                circle(c.x, c.y - tr * 2.4f, 1.8f, trim);
            } else {   // roof burnt away
                tri({c.x - tr * 0.9f, c.y - tr * 0.1f}, {c.x + tr * 0.4f, c.y - tr * 0.1f}, {c.x - tr * 0.2f, c.y - tr * 1.2f}, col(30, 20, 20));
            }
            // fire and smoke on a damaged castle
            if (damage > 0 && (towerIdx % 2 == 0 || damage == 2)) {
                float fl = 0.6f + 0.4f * std::sin(float(t) * 9.f + towerIdx * 2.f + p.x);
                setAdditive(true);
                circle(c.x, c.y - tr * 1.4f, tr * 0.7f * fl, col(255, 120, 30, 200));
                circle(c.x, c.y - tr * 1.6f, tr * 0.38f * fl, col(255, 230, 130, 230));
                setAdditive(false);
                addLight(Vec2{c.x, c.y - tr}, 46.f, col(255, 130, 40, 180), 1.f);
                if (set_.quality > 0 && rnd() < 0.05f) spawnMote(2, {c.x, c.y - tr * 1.8f}, t);
            }
        }

    // gate and torches
    {
        const float gw = S * 0.46f, gh = S * 0.36f;
        const float gx = p.x - gw / 2, gy = p.y + S - gh;
        rect(gx - 2, gy - 2, gw + 4, gh + 2 + wt * 0.5f, stoneDk);
        rect(gx, gy, gw, gh + wt * 0.5f, col(26, 16, 16));
        circle(p.x, gy, gw / 2, col(26, 16, 16));
        for (int k = 1; k < 4; ++k) line({gx + gw * k / 4.f, gy - 2}, {gx + gw * k / 4.f, gy + gh}, 1.1f, withAlpha(trim, 90));
        for (int sx = -1; sx <= 1; sx += 2) {
            float fl = 0.7f + 0.3f * std::sin(float(t) * 9 + sx * 2.f + p.x);
            Vec2 b{p.x + sx * (gw / 2 + 6), p.y + S - 3};
            line(b, {b.x, b.y - 4}, 1.6f, col(70, 50, 40));
            circle(b.x, b.y - 5, 2.6f * fl, fire ? col(255, 214, 110) : col(214, 244, 255));
            addLight({b.x, b.y - 5}, 34.f, fire ? col(255, 150, 60, 190) : col(130, 200, 255, 170), fl);
        }
    }

    // keep
    float apexY;
    {
        const float kw = S * (cap ? 1.0f : 0.8f), kh = S * (cap ? 0.62f : 0.55f);
        const float ky = p.y - S * 0.40f;
        rect(p.x - kw / 2 + 2, ky - kh / 2 + 3, kw, kh, col(0, 0, 0, 60));
        rect(p.x - kw / 2, ky - kh / 2, kw, kh, stone);
        rect(p.x - kw / 2, ky - kh / 2, kw, kh * 0.18f, stoneLt);
        rectOutline(p.x - kw / 2, ky - kh / 2, kw, kh, stoneDk, 1.3f);
        const int wins = cap ? 3 : 2;
        for (int k = 0; k < wins; ++k) {
            float wx = p.x - kw / 2 + kw * (k + 1) / (wins + 1);
            rect(wx - 1.6f, ky - 1, 3.2f, 6, fire ? col(255, 200, 90) : col(200, 238, 255));
            addLight({wx, ky + 2}, 18.f, fire ? col(255, 180, 80, 160) : col(170, 225, 255, 150), 1.f);
        }
        apexY = ky - kh / 2 - kw * (cap ? 0.8f : 0.7f);
        tri({p.x - kw * 0.62f, ky - kh / 2 + 2}, {p.x + kw * 0.62f, ky - kh / 2 + 2}, {p.x, apexY}, roof);
        tri({p.x, ky - kh / 2 + 2}, {p.x + kw * 0.62f, ky - kh / 2 + 2}, {p.x, apexY}, roofDk);
        if (cap) tri({p.x - kw * 0.22f, apexY + 8}, {p.x + kw * 0.22f, apexY + 8}, {p.x, apexY - 14}, trim);
    }

    // banner (lowered and raised in the new colours when the region changes hands)
    {
        const Vec2 top{p.x, apexY - (cap ? 14.f : 0.f)};
        const float pole = cap ? 26.f : 18.f;
        line(top, {top.x, top.y - pole}, 1.6f, col(230, 230, 235));
        const float L = cap ? 24.f : 16.f, H = cap ? 13.f : 9.f;
        float drop = 0;
        Empire flagTeam = r.owner;
        const float age = float(t - banners_[r.id].born);
        if (age >= 0 && age < 2.6f) {
            if (age < 1.1f) { drop = (age / 1.1f) * 0.8f * pole; flagTeam = banners_[r.id].from; }
            else drop = (1.f - (age - 1.1f) / 1.5f) * 0.8f * pole;
        }
        const Theme& ft = theme(flagTeam);
        const int N = 5;
        for (int i = 0; i < N; ++i) {
            float x0 = L * i / N, x1 = L * (i + 1) / N;
            float w0 = std::sin(float(t) * 4.f + i * 0.9f + p.x) * 2.2f * (float(i) / N);
            float w1 = std::sin(float(t) * 4.f + (i + 1) * 0.9f + p.x) * 2.2f * (float(i + 1) / N);
            Vec2 a{top.x + x0, top.y - pole + drop + w0}, b{top.x + x1, top.y - pole + drop + w1};
            quad(a, b, {b.x, b.y + H * (1 - 0.08f * (i + 1))}, {a.x, a.y + H * (1 - 0.08f * i)}, ft.body);
            quad({a.x, a.y + H * 0.38f}, {b.x, b.y + H * 0.38f}, {b.x, b.y + H * 0.62f}, {a.x, a.y + H * 0.62f}, ft.accent);
        }
    }

    // region control ring
    {
        const float ctrl = std::clamp(r.control(), 0.f, 1.f);
        const float R = S + (cap ? 20.f : 15.f);
        const float a0 = -PI / 2;
        arc(p.x, p.y, R, 3.f, a0, a0 + ctrl * 2 * PI, withAlpha(th.glow, ctrl < 0.999f ? 220 : 120));
        if (ctrl < 0.999f) arc(p.x, p.y, R, 3.f, a0 + ctrl * 2 * PI, a0 + 2 * PI, withAlpha(theme(opposite(r.owner)).glow, 220));
    }

    // selection brackets
    if (hud.selected == r.id && r.owner == hud.player && !hud.autoplay) {
        const float R = S + 24 + 2.5f * std::sin(float(t) * 4.f), L = S * 0.5f;
        const SDL_Color gold = col(255, 224, 110);
        for (int sy = -1; sy <= 1; sy += 2)
            for (int sx = -1; sx <= 1; sx += 2) {
                Vec2 c{p.x + sx * R, p.y + sy * R};
                line(c, {c.x - sx * L, c.y}, 2.6f, gold);
                line(c, {c.x, c.y - sy * L}, 2.6f, gold);
            }
    }

    // training progress
    if (!r.queue.empty() && cam.zoom > 0.5f) {
        const float w = S * 1.3f, y = p.y + S + (cap ? 30.f : 24.f);
        const float fr = 1.f - r.queue.front().remaining / std::max(0.1f, trainTime(r.queue.front().type));
        rect(p.x - w / 2 - 1, y - 1, w + 2, 6, col(0, 0, 0, 170));
        rect(p.x - w / 2, y, w * std::clamp(fr, 0.f, 1.f), 4, th.glow);
        for (size_t i = 1; i < r.queue.size() && i < 6; ++i) circle(p.x - w / 2 + 3 + float(i - 1) * 6.f, y + 10, 2.2f, th.accent);
    }

    // labels
    if (cam.zoom > 0.45f) {
        const float labelY = -(S + tr * 2.4f + (cap ? 52.f : 34.f)) * cam.zoom;
        std::string name = r.name;
        for (auto& ch : name) ch = char(std::toupper(ch));
        worldLabel(p, name, 2, mix(th.accent, th.glow, 0.5f), labelY);
        if (r.trait != Trait::None) {        // specialty badge beside the name
            const float px = std::max(1.f, std::floor(2 * ui_ + 0.25f));
            const float half = (float(name.size()) * 6.f - 1.f) * px * 0.5f;
            const float k = 1.f / cam.zoom;
            drawIcon(traitIcon(r.trait), p.x - (half + 11.f * ui_) * k, p.y + (labelY + 4.f * px) * k, 15.f * ui_ * k, traitColor(r.trait));
        }
        if (r.lock > 0) worldLabel(p, fmt("OCCUPIED %.0fS", r.lock), 2, col(255, 120, 100), (S + 40) * cam.zoom);
    }
}

void Renderer::drawOrdersMarkers(const Game& g, const HudState& hud, double t) {
    if (hud.autoplay) return;
    for (const Region& r : g.regions) {
        if (r.owner != hud.player) continue;
        const bool sel = r.id == hud.selected;
        const Theme& th = theme(hud.player);
        const float a = sel ? 200.f : 70.f;
        if (r.order == Order::Rally) {
            Vec2 q = r.rally;
            dashedLine(r.pos, q, sel ? 2.2f : 1.4f, 7, withAlpha(th.accent, a));
            if (!vis(q, 40)) continue;
            float pulse = 0.5f + 0.5f * std::sin(float(t) * 4);
            circleOutline(q.x, q.y, 14 + 4 * pulse, 2.2f, withAlpha(th.glow, sel ? 200 : 90));
            line(q, {q.x, q.y - 26}, 2.2f, withAlpha(col(235, 235, 235), sel ? 255 : 120));
            tri({q.x, q.y - 26}, {q.x + 16, q.y - 20}, {q.x, q.y - 14}, withAlpha(th.body, sel ? 255 : 130));
        } else if (r.order == Order::Assault && r.assaultTarget >= 0) {
            const Region& tr = g.regions[r.assaultTarget];
            dashedLine(r.pos, tr.pos, sel ? 2.6f : 1.6f, 9, withAlpha(col(255, 90, 70), a));
            if (!vis(tr.pos, 100)) continue;
            float pulse = 0.5f + 0.5f * std::sin(float(t) * 5);
            float R = tr.radius + 30 + 5 * pulse;
            circleOutline(tr.pos.x, tr.pos.y, R, 2.6f, withAlpha(col(255, 80, 60), sel ? 230 : 110));
            for (int k = 0; k < 4; ++k) {
                Vec2 d = polar(k * PI / 2 + PI / 4, 1);
                line(tr.pos + d * (R - 7), tr.pos + d * (R + 8), 2.6f, withAlpha(col(255, 80, 60), sel ? 230 : 110));
            }
        }
    }
}

// ===================================================== decals and corpses ==

void Renderer::drawDecals(double t) {
    for (size_t i = 0; i < decals_.size();) {
        const Decal& d = decals_[i];
        float age = float(t - d.born);
        if (age > d.life) { decals_.erase(decals_.begin() + long(i)); continue; }
        ++i;
        if (!vis(d.pos, d.radius * 1.5f)) continue;
        float a = std::pow(std::clamp(1.f - age / d.life, 0.f, 1.f), 1.3f);
        const float R = d.radius;
        switch (d.kind) {
        case 0:   // scorch where a Fire unit fell
            ellipse(d.pos.x, d.pos.y, R, R * 0.62f, col(18, 8, 5, int(125 * a)));
            ellipse(d.pos.x, d.pos.y, R * 0.55f, R * 0.34f, col(64, 22, 8, int(70 * a)));
            break;
        case 1:   // wet patch where a Water unit fell
            ellipse(d.pos.x, d.pos.y, R, R * 0.62f, col(8, 30, 84, int(100 * a)));
            ellipse(d.pos.x, d.pos.y, R * 0.65f, R * 0.4f, col(130, 190, 240, int(50 * a)));
            break;
        case 2:   // blast scorch
            circle(d.pos.x, d.pos.y, R, col(14, 8, 6, int(110 * a)));
            for (int k = 0; k < 5; ++k) {
                Vec2 o = polar(d.rot + k * 1.26f, R * 0.8f);
                ellipse(d.pos.x + o.x, d.pos.y + o.y, R * 0.35f, R * 0.22f, col(14, 8, 6, int(80 * a)));
            }
            break;
        case 3:   // Inferno: big scorched ground with a glowing rim
            circle(d.pos.x, d.pos.y, R, col(12, 5, 3, int(130 * a)));
            circleOutline(d.pos.x, d.pos.y, R * 0.94f, 5.f, col(255, 110, 30, int(70 * a * a)));
            break;
        case 4:   // Tidal Surge: foamy wet ground
            circle(d.pos.x, d.pos.y, R, col(120, 190, 255, int(46 * a)));
            circleOutline(d.pos.x, d.pos.y, R * 0.94f, 5.f, col(225, 247, 255, int(90 * a)));
            break;
        default:  // Titan crater
            circle(d.pos.x, d.pos.y, R, col(26, 12, 8, int(120 * a)));
            for (int k = 0; k < 5; ++k) {
                Vec2 dir = polar(d.rot + k * 1.26f, 1.f);
                line(d.pos + dir * (R * 0.4f), d.pos + dir * (R * 1.05f), 1.6f, col(255, 120, 40, int(70 * a)));
            }
            break;
        }
    }
}

void Renderer::drawCorpses(double t) {
    for (size_t i = 0; i < corpses_.size();) {
        const Corpse& c = corpses_[i];
        float age = float(t - c.born);
        if (age > 1.0f) { corpses_.erase(corpses_.begin() + long(i)); continue; }
        ++i;
        if (!vis(c.pos, 24) || cam.zoom < 0.35f) continue;
        Unit u;
        u.team = c.team; u.type = c.type; u.pos = c.pos; u.face = c.face;
        u.hp = u.maxHp = 1; u.id = -1; u.phase = age;
        float fall = std::min(age / 0.38f, 1.f);
        float dir = (hash32(uint32_t(c.pos.x * 31 + c.pos.y)) & 1) ? 1.f : -1.f;
        setLocal(c.pos, dir * 1.35f * fall, 1.f - 0.3f * fall);
        alphaMul_ = std::clamp(1.f - (age - 0.35f) / 0.6f, 0.f, 1.f);
        drawUnitFull(u, t);
        alphaMul_ = 1.f;
        clearLocal();
    }
}

// ================================================================ effects ===

void Renderer::spawnMote(int kind, Vec2 pos, double t) {
    const size_t cap = set_.quality == 0 ? 60 : set_.quality == 1 ? 160 : 320;
    if (motes_.size() >= cap) return;
    Mote m{pos, {0, 0}, 1.f, t, 2.f, kind};
    switch (kind) {
    case 0: m.vel = {(rnd() - 0.5f) * 14.f, -(14.f + rnd() * 22.f)}; m.size = 1.1f + rnd() * 1.4f; m.life = 3.f + rnd() * 3.f; break;
    case 1: m.vel = {(rnd() - 0.5f) * 5.f, -(5.f + rnd() * 9.f)}; m.size = 1.2f + rnd() * 2.0f; m.life = 3.f + rnd() * 3.f; break;
    case 2: m.vel = {(rnd() - 0.5f) * 8.f + 4.f, -(14.f + rnd() * 10.f)}; m.size = 3.f + rnd() * 3.f; m.life = 2.2f + rnd() * 1.4f; break;
    default: break;
    }
    motes_.push_back(m);
}

void Renderer::drawAmbient(const Game& g, double t) {
    if (set_.quality == 0) return;
    const double dt = std::clamp(t - lastMote_, 0.0, 0.1);
    lastMote_ = t;
    // new floating specks anywhere in view, matching the ground below (embers over Fire, bubbles over Water)
    const float rate = (set_.quality == 1 ? 14.f : 30.f) * (mapRect_.w * mapRect_.h) / (1000.f * 800.f);
    float want = rate * float(dt);
    while (want > 0) {
        if (rnd() < want) {
            Vec2 p = screenToWorld(int(rnd() * mapRect_.w), int(rnd() * mapRect_.h));
            if (p.x > 0 && p.y > 0 && p.x < WORLD && p.y < WORLD)
                spawnMote(g.owner[cellOf(p)] == idx(Empire::Fire) ? 0 : 1, p, t);
        }
        want -= 1.f;
    }
    drawMotes(t);
}

void Renderer::drawMotes(double t) {
    setAdditive(true);
    for (size_t i = 0; i < motes_.size();) {
        const Mote& m = motes_[i];
        float age = float(t - m.born);
        if (age > m.life) { motes_[i] = motes_.back(); motes_.pop_back(); continue; }
        ++i;
        float k = age / m.life;
        Vec2 p = m.pos + m.vel * age;
        p.x += std::sin(age * 2.1f + m.pos.x) * 3.f;
        if (!vis(p, 10)) continue;
        float fade = std::sin(PI * k);
        switch (m.kind) {
        case 0:   // ember
            glowDisc(p.x, p.y, m.size * 4.f, col(255, 120, 30, int(80 * fade)));
            circle(p.x, p.y, m.size * (1.f - 0.4f * k), col(255, 200, 100, int(210 * fade)));
            break;
        case 1:   // bubble / mote of light
            circleOutline(p.x, p.y, m.size, 0.8f, col(190, 235, 255, int(110 * fade)));
            break;
        case 2:   // smoke (normal blend, drawn dark)
            setAdditive(false);
            circle(p.x, p.y, m.size * (1.f + 1.6f * k), col(36, 32, 34, int(80 * (1.f - k))));
            setAdditive(true);
            break;
        default: break;
        }
    }
    setAdditive(false);
}

void Renderer::drawEffects(const Game& g, double t) {
    setAdditive(true);
    for (const auto& r : g.rings) {
        if (!vis(r.pos, r.maxRadius)) continue;
        float a = std::clamp(r.life / r.maxLife, 0.f, 1.f);
        circle(r.pos.x, r.pos.y, r.radius, fromRGB(r.c, 28 * a));
        circleOutline(r.pos.x, r.pos.y, r.radius, 2.f + 3.f * a, fromRGB(r.c, 230 * a));
    }
    for (const auto& b : g.beams) {
        float a = std::clamp(b.life / b.maxLife, 0.f, 1.f);
        line(b.a, b.b, b.width, fromRGB(b.c, 230 * a));
        if (b.width > 2.f) glowDisc(b.b.x, b.b.y, 12.f, fromRGB(b.c, 140 * a));
    }
    for (const auto& p : g.particles) {
        if (!vis(p.pos, 8)) continue;
        float a = std::clamp(p.life / p.maxLife, 0.f, 1.f);
        if (p.glow && set_.quality > 0) glowDisc(p.pos.x, p.pos.y, p.size * 3.2f, fromRGB(p.c, 90 * a));
        circle(p.pos.x, p.pos.y, p.size * (0.4f + 0.6f * a), fromRGB(p.c, 230 * a));
    }
    for (const auto& pg : g.pings) {
        float k = 1.f - pg.life / pg.maxLife;
        float ph = std::fmod(k * 4.f, 1.f);
        circleOutline(pg.pos.x, pg.pos.y, 20 + 70 * ph, 3.f, col(255, 255, 255, int(190 * (1 - ph))));
    }
    // shock waves from Titans and Emperor powers
    for (size_t i = 0; i < waves_.size();) {
        const Wave& w = waves_[i];
        float age = float(t - w.born);
        float dur = w.maxR > 80 ? 1.3f : 0.7f;
        if (age > dur) { waves_.erase(waves_.begin() + long(i)); continue; }
        ++i;
        if (!vis(w.pos, w.maxR)) continue;
        float k = age / dur, e = 1.f - (1.f - k) * (1.f - k);
        float R = w.maxR * e, a = 1.f - k;
        SDL_Color c1 = w.fire ? col(255, 150, 50) : col(150, 215, 255), c2 = w.fire ? col(255, 235, 150) : col(240, 252, 255);
        glowDisc(w.pos.x, w.pos.y, R * 1.05f, withAlpha(c1, 70 * a));
        circleOutline(w.pos.x, w.pos.y, R, 3.f + 9.f * a, withAlpha(c1, 190 * a));
        circleOutline(w.pos.x, w.pos.y, R * 0.97f, 2.f + 2.f * a, withAlpha(c2, 220 * a));
        if (w.maxR > 80 && set_.quality > 0) {   // ragged flames / spray along the front
            for (int s = 0; s < 22; ++s) {
                float ang = s * 0.2856f + float(hash32(uint32_t(s) * 977u + uint32_t(w.pos.x)) & 63) * 0.01f;
                Vec2 dir = polar(ang, 1.f);
                float len = (10.f + float(hash32(uint32_t(s) * 31u) & 15)) * (1.f - 0.4f * k);
                line(w.pos + dir * (R - 2.f), w.pos + dir * (R + len), 3.f * a + 1.f, withAlpha(c2, 200 * a));
            }
        }
    }
    setAdditive(false);
    (void)g;
}

// ============================================== geography, props, selection ==

void Renderer::ellipseOutline(float x, float y, float rx, float ry, float thick, SDL_Color c) {
    const int seg = std::clamp(int(std::max(rx, ry) * scaleNow() * 0.8f) + 12, 14, 48);
    Vec2 prevO{x + rx + thick * 0.5f, y}, prevI{x + rx - thick * 0.5f, y};
    for (int i = 1; i <= seg; ++i) {
        float a = i * 2.f * PI / seg, ca = std::cos(a), sa = std::sin(a);
        Vec2 o{x + ca * (rx + thick * 0.5f), y + sa * (ry + thick * 0.5f)}, in{x + ca * (rx - thick * 0.5f), y + sa * (ry - thick * 0.5f)};
        quad(prevI, prevO, o, in, c);
        prevO = o; prevI = in;
    }
}

// Mountains, bridges, fords and river currents. Drawn row by row so lower peaks overlap higher ones.
void Renderer::drawFeatures(const Game& g, int x0, int y0, int x1, int y1, double t) {
    const float T = float(TILE);
    auto isMtn = [&](int x, int y) { return x >= 0 && y >= 0 && x < GRID && y < GRID && g.terrain[cellAt(x, y)] == uint8_t(Terrain::Mountain); };
    for (int ty = std::max(0, y0 - 1); ty <= std::min(GRID - 1, y1 + 2); ++ty)
        for (int tx = x0; tx <= x1; ++tx) {
            const int c = cellAt(tx, ty);
            const Terrain tt = static_cast<Terrain>(g.terrain[c]);
            if (tt == Terrain::Plain) continue;
            const uint32_t h = hash32(uint32_t(c) * 2246822519u + 99u);
            const float x = tx * T, y = ty * T;

            if (tt == Terrain::Mountain) {
                int nb = 0;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) if ((dx || dy) && isMtn(tx + dx, ty + dy)) ++nb;
                const int peaks = (h & 3) == 0 && nb >= 5 ? 2 : 1;
                for (int k = 0; k < peaks; ++k) {
                    const uint32_t hh = hash32(h + uint32_t(k) * 7919u);
                    float sz = 9.f + float(hh % 6) + (nb >= 6 ? 3.f : 0.f) - float(k) * 3.f;
                    float px = x + 4.f + float((hh >> 8) % 12) + (k ? 8.f : 0.f), base = y + 13.f + float((hh >> 12) % 6) + (k ? -3.f : 0.f);
                    const float H = sz * 1.55f;
                    Vec2 apex{px, base - H}, bl{px - sz, base}, br{px + sz, base}, mid{px + sz * 0.12f, base + sz * 0.3f};
                    ellipse(px + 2.f, base + 2.f, sz * 1.15f, sz * 0.38f, col(0, 0, 0, 70));
                    tri(apex, bl, mid, col(84, 80, 92));
                    tri(apex, mid, br, col(138, 134, 148));
                    line(apex, mid, 1.f, col(210, 206, 220, 120));
                    if (sz >= 11.f) {      // snow cap
                        Vec2 a1{px - sz * 0.40f, base - H * 0.62f}, a2{px + sz * 0.40f, base - H * 0.60f}, a3{px + sz * 0.02f, base - H * 0.66f};
                        tri(apex, a1, a3, col(206, 216, 234));
                        tri(apex, a3, a2, col(244, 248, 255));
                    }
                }
            } else if (tt == Terrain::Bridge) {
                const bool vertical = g.terrainDir[c] == 1;        // planks run north-south
                const float bx = vertical ? x + 2.5f : x - 1.f, by = vertical ? y - 1.f : y + 2.5f;
                const float bw = vertical ? T - 5.f : T + 2.f, bh = vertical ? T + 2.f : T - 5.f;
                rect(bx + 1.5f, by + 2.f, bw, bh, col(0, 0, 0, 70));
                rect(bx, by, bw, bh, col(152, 110, 66));
                for (int k = 0; k < 6; ++k) {
                    if (vertical) rect(bx, by + 1.f + k * (bh / 6.f), bw, 1.1f, col(96, 66, 38, 190));
                    else rect(bx + 1.f + k * (bw / 6.f), by, 1.1f, bh, col(96, 66, 38, 190));
                }
                SDL_Color rail = col(72, 48, 30);
                if (vertical) { rect(bx - 1.5f, by, 2.2f, bh, rail); rect(bx + bw - 0.7f, by, 2.2f, bh, rail); }
                else { rect(bx, by - 1.5f, bw, 2.2f, rail); rect(bx, by + bh - 0.7f, bw, 2.2f, rail); }
            } else if (tt == Terrain::Ford) {
                for (int k = 0; k < 3; ++k) {
                    const uint32_t hh = hash32(h + uint32_t(k) * 31u);
                    float sx = x + 3.f + float(hh % 14), sy = y + 3.f + float((hh >> 6) % 14);
                    circleOutline(sx, sy, 4.6f + std::sin(float(t) * 2 + k) * 0.5f, 0.9f, col(230, 246, 255, 70));
                    circle(sx + 0.6f, sy + 0.9f, 3.2f, col(0, 0, 0, 60));
                    circle(sx, sy, 3.1f, col(122, 120, 128));
                    circle(sx - 0.7f, sy - 0.8f, 1.7f, col(176, 174, 182));
                }
            } else if (tt == Terrain::River && (h & 3) == 0 && set_.quality > 0) {
                float ph = std::fmod(float(t) * 9.f + float(h & 15), T);
                float yy = y + 4.f + float((h >> 4) % 11);
                line({x + ph - 5.f, yy}, {x + ph, yy}, 1.1f, col(225, 244, 255, 70));
                line({x + std::fmod(ph + 9.f, T) - 4.f, yy + 5.f}, {x + std::fmod(ph + 9.f, T), yy + 5.f}, 1.f, col(225, 244, 255, 50));
            }
        }
}

// A small scene beside each specialised castle, so a region's trait can be read at a glance.
void Renderer::drawTraitProp(const Region& r, double t) {
    if (r.trait == Trait::None || r.trait == Trait::Fortress) return;
    const float S = r.radius;
    const Theme& th = theme(r.owner);
    const float ax = r.pos.x + S + 42.f, ay = r.pos.y + S * 0.25f;
    const float tm = float(t);
    switch (r.trait) {
    case Trait::GoldMine: {
        ellipse(ax + 2.f, ay + 8.f, 24.f, 9.f, col(0, 0, 0, 70));
        circle(ax, ay, 17.f, col(86, 68, 52));
        circle(ax - 3.f, ay - 3.f, 11.f, col(116, 94, 72));
        circle(ax, ay + 5.f, 7.f, col(22, 14, 10));                           // mine entrance
        rect(ax - 7.f, ay - 2.f, 2.f, 12.f, col(120, 84, 48)); rect(ax + 5.f, ay - 2.f, 2.f, 12.f, col(120, 84, 48));
        rect(ax - 8.f, ay - 3.f, 16.f, 2.5f, col(140, 98, 56));
        for (int k = 0; k < 5; ++k) {                                         // gold pile
            float gx = ax + 15.f + (k % 3) * 4.f - (k / 3) * 2.f, gy = ay + 9.f - (k / 3) * 4.f;
            circle(gx, gy, 3.6f, col(255, 205, 60)); circle(gx - 0.8f, gy - 0.9f, 1.7f, col(255, 244, 170));
        }
        setAdditive(true);
        for (int k = 0; k < 3; ++k) {
            float a = 0.5f + 0.5f * std::sin(tm * 3.f + k * 2.1f);
            glowDisc(ax + 10.f + k * 5.f, ay + 4.f - k * 3.f, 7.f * a, col(255, 224, 120, int(190 * a)));
        }
        setAdditive(false);
        addLight({ax + 14.f, ay + 6.f}, 34.f, col(255, 205, 80, 120), 1.f);
        break;
    }
    case Trait::Barracks: {
        const SDL_Color canvas = mix(th.body, col(235, 225, 205), 0.55f);
        for (int k = 0; k < 2; ++k) {
            float tx = ax - 12.f + k * 22.f, ty = ay + 8.f;
            ellipse(tx + 2.f, ty + 3.f, 14.f, 4.f, col(0, 0, 0, 70));
            tri({tx - 12.f, ty}, {tx + 12.f, ty}, {tx, ty - 20.f}, canvas);
            tri({tx, ty}, {tx + 12.f, ty}, {tx, ty - 20.f}, mix(canvas, col(0, 0, 0), 0.25f));
            tri({tx - 3.5f, ty}, {tx + 3.5f, ty}, {tx, ty - 9.f}, col(30, 20, 18));
            line({tx, ty - 20.f}, {tx, ty - 28.f}, 1.2f, col(220, 220, 225));
            float w = std::sin(tm * 5.f + k) * 1.5f;
            tri({tx, ty - 28.f}, {tx + 8.f, ty - 25.f + w}, {tx, ty - 22.f}, th.body);
        }
        for (int k = 0; k < 4; ++k) line({ax - 24.f + k * 3.5f, ay + 16.f}, {ax - 22.f + k * 3.5f, ay + 5.f}, 1.2f, col(200, 205, 215));   // weapon rack
        line({ax - 26.f, ay + 14.f}, {ax - 10.f, ay + 14.f}, 1.6f, col(110, 76, 44));
        break;
    }
    case Trait::Shrine: {
        const SDL_Color glow = col(180, 140, 255);
        ellipse(ax, ay + 6.f, 28.f, 12.f, col(0, 0, 0, 60));
        ellipseOutline(ax, ay + 4.f, 24.f, 10.f, 2.2f, withAlpha(glow, 200));
        for (int k = 0; k < 4; ++k) {
            float a = k * PI / 2 + 0.78f;
            float px = ax + std::cos(a) * 21.f, py = ay + 4.f + std::sin(a) * 9.f;
            rect(px - 2.f, py - 12.f, 4.f, 13.f, col(150, 148, 166));
            rect(px - 3.f, py - 13.f, 6.f, 2.f, col(196, 194, 210));
        }
        float bob = std::sin(tm * 2.f) * 2.f;
        setAdditive(true);
        rectGrad(ax - 5.f, ay - 44.f, 10.f, 46.f, withAlpha(glow, 0), withAlpha(glow, 110 + 40 * std::sin(tm * 3.f)));   // light beam
        glowDisc(ax, ay - 14.f + bob, 18.f, withAlpha(glow, 170));
        setAdditive(false);
        tri({ax - 4.f, ay - 14.f + bob}, {ax + 4.f, ay - 14.f + bob}, {ax, ay - 25.f + bob}, col(230, 214, 255));
        tri({ax - 4.f, ay - 14.f + bob}, {ax + 4.f, ay - 14.f + bob}, {ax, ay - 3.f + bob}, col(170, 130, 240));
        addLight({ax, ay - 12.f}, 56.f, col(190, 150, 255, 170), 1.f);
        break;
    }
    case Trait::Forge: {
        ellipse(ax + 2.f, ay + 12.f, 26.f, 7.f, col(0, 0, 0, 70));
        rect(ax - 18.f, ay - 6.f, 26.f, 18.f, col(70, 58, 56));
        rect(ax - 18.f, ay - 6.f, 26.f, 3.f, col(110, 94, 90));
        tri({ax - 21.f, ay - 6.f}, {ax + 11.f, ay - 6.f}, {ax - 5.f, ay - 18.f}, col(120, 52, 36));
        rect(ax + 2.f, ay - 22.f, 5.f, 12.f, col(60, 50, 50));                 // chimney
        float f = 0.7f + 0.3f * std::sin(tm * 9.f + r.pos.x);
        rect(ax - 12.f, ay + 1.f, 11.f, 11.f, col(24, 14, 12));
        setAdditive(true);
        rect(ax - 11.f, ay + 3.f, 9.f, 9.f, col(255, int(150 * f), 40, 220));
        glowDisc(ax - 6.f, ay + 8.f, 22.f, col(255, 120, 40, int(130 * f)));
        setAdditive(false);
        quad({ax + 12.f, ay + 8.f}, {ax + 22.f, ay + 8.f}, {ax + 20.f, ay + 12.f}, {ax + 14.f, ay + 12.f}, col(36, 34, 40));   // anvil
        rect(ax + 14.f, ay + 12.f, 6.f, 3.f, col(60, 44, 34));
        addLight({ax - 6.f, ay + 6.f}, 44.f, col(255, 130, 50, 190), f);
        if (set_.quality > 0 && rnd() < 0.03f) spawnMote(2, {ax + 4.5f, ay - 24.f}, t);
        break;
    }
    case Trait::Harbor: {
        ellipse(ax, ay + 6.f, 31.f, 15.f, col(120, 100, 70));
        ellipse(ax, ay + 6.f, 28.f, 12.f, col(34, 110, 180));
        float bob = std::sin(tm * 1.7f) * 1.5f;
        quad({ax - 14.f, ay + 3.f + bob}, {ax + 14.f, ay + 3.f + bob}, {ax + 9.f, ay + 11.f + bob}, {ax - 9.f, ay + 11.f + bob}, col(120, 78, 44));
        rect(ax - 14.f, ay + 3.f + bob, 28.f, 2.f, col(160, 112, 66));
        line({ax, ay + 3.f + bob}, {ax, ay - 20.f + bob}, 1.6f, col(86, 60, 36));
        tri({ax + 1.f, ay - 19.f + bob}, {ax + 14.f, ay - 2.f + bob}, {ax + 1.f, ay - 2.f + bob}, col(246, 244, 236));
        tri({ax - 1.f, ay - 15.f + bob}, {ax - 10.f, ay - 3.f + bob}, {ax - 1.f, ay - 3.f + bob}, col(220, 218, 210));
        float w = std::sin(tm * 5.f) * 1.2f;
        tri({ax, ay - 20.f + bob}, {ax + 7.f, ay - 18.f + w + bob}, {ax, ay - 16.f + bob}, th.body);
        circleOutline(ax, ay + 6.f, 22.f + std::fmod(tm * 6.f, 6.f), 0.9f, col(220, 244, 255, 70));
        break;
    }
    default: break;
    }
}

void Renderer::drawSelection(const Game& g, const HudState& hud, double t) {
    // rings under selected units, plus a faint line to wherever each is heading
    int shown = 0;
    for (int id : hud.squad) {
        const Unit* u = g.getUnit(id);
        if (!u || !vis(u->pos, 24)) continue;
        const float r = u->radius();
        const float pulse = 0.5f + 0.5f * std::sin(float(t) * 5.f + float(id));
        ellipse(u->pos.x, u->pos.y + r * 0.72f, r * 1.2f, r * 0.46f, col(90, 255, 130, 40));
        ellipseOutline(u->pos.x, u->pos.y + r * 0.72f, r * 1.25f, r * 0.5f, 1.5f, col(130, 255, 160, int(190 + 50 * pulse)));
        if (shown++ < 40 && cam.zoom > 0.4f) {
            Vec2 to{-1, -1};
            SDL_Color lc = col(120, 255, 150, 90);
            if (u->cmd == Cmd::Move || u->cmd == Cmd::AttackMove) { to = u->cmdPos; if (u->cmd == Cmd::AttackMove) lc = col(255, 190, 90, 100); }
            else if (u->cmd == Cmd::Attack) { if (const Unit* tg = g.getUnit(u->cmdTarget)) { to = tg->pos; lc = col(255, 100, 90, 110); } }
            else if (u->cmd == Cmd::Siege && u->cmdTarget >= 0) { to = g.regions[u->cmdTarget].pos; lc = col(255, 100, 90, 110); }
            if (to.x >= 0) dashedLine(u->pos, to, 1.0f, 5.f, lc);
        }
    }

    // command markers
    setAdditive(true);
    for (size_t i = 0; i < markers_.size();) {
        const Marker& m = markers_[i];
        float age = float(t - m.born);
        if (age > 0.9f) { markers_.erase(markers_.begin() + long(i)); continue; }
        ++i;
        float k = age / 0.9f, a = 1.f - k;
        SDL_Color c = m.kind == 0 ? col(110, 255, 150) : m.kind == 1 ? col(255, 190, 80) : col(255, 90, 80);
        float R = m.kind == 2 ? 26.f - 14.f * k : 6.f + 20.f * k;
        circleOutline(m.pos.x, m.pos.y, R, 2.2f, withAlpha(c, 230 * a));
        if (m.kind == 2) for (int q = 0; q < 4; ++q) { Vec2 d = polar(q * PI / 2 + PI / 4, 1.f); line(m.pos + d * (R - 6), m.pos + d * (R + 5), 2.2f, withAlpha(c, 230 * a)); }
        else glowDisc(m.pos.x, m.pos.y, 16.f * a + 4.f, withAlpha(c, 110 * a));
    }
    setAdditive(false);
}

void Renderer::markCommand(Vec2 p, int kind, double t) {
    if (markers_.size() > 24) markers_.erase(markers_.begin());
    markers_.push_back({p, kind, t});
}

void Renderer::notify(const std::string& text, Empire team) {
    toasts_.push_back({text, team, -1, {-1, -1}, now_});
    while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

} // namespace ew
