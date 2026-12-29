#include "Renderer.hpp"

#include "FontData.hpp"
#include "FontTTF.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
#pragma GCC diagnostic pop
#include "RenderInternal.hpp"

namespace ew {

using namespace rd;

struct Renderer::Atlas {
    SDL_Texture* tex = nullptr;
    stbtt_bakedchar ch[96];
    float cap = 7.f;
    bool ok = false;
};


// ======================================================== construction ====

Renderer::Renderer(SDL_Renderer* r, Settings& s) : ren_(r), set_(s) {
    std::fill(std::begin(glyphIdx_), std::end(glyphIdx_), -1);
    const int cols = 16;
    const int numGlyphs = int(sizeof(GLYPHS) / sizeof(GLYPHS[0]));
    const int rows = (numGlyphs + cols - 1) / cols;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, cols * 6, rows * 8, 32, SDL_PIXELFORMAT_RGBA32);
    if (surf) {
        SDL_FillRect(surf, nullptr, SDL_MapRGBA(surf->format, 255, 255, 255, 0));
        const uint32_t white = SDL_MapRGBA(surf->format, 255, 255, 255, 255);
        for (int i = 0; i < numGlyphs; ++i) {
            glyphIdx_[uint8_t(GLYPHS[i].c)] = i;
            int ox = (i % cols) * 6, oy = (i / cols) * 8;
            for (int y = 0; y < 7; ++y)
                for (int x = 0; x < 5; ++x)
                    if (GLYPHS[i].rows[y] & (1 << (4 - x))) {
                        SDL_Rect px{ox + x, oy + y, 1, 1};
                        SDL_FillRect(surf, &px, white);
                    }
        }
        font_ = SDL_CreateTextureFromSurface(ren_, surf);
        if (font_) SDL_SetTextureBlendMode(font_, SDL_BLENDMODE_BLEND);
        SDL_FreeSurface(surf);
    }
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    buildBaseTerrain();
    buildClouds();
    layout();
    resetView({WORLD / 2, WORLD / 2});
}

Renderer::~Renderer() {
    for (auto& kv : atlases_) { if (kv.second->tex) SDL_DestroyTexture(kv.second->tex); delete kv.second; }
    for (SDL_Texture* t : {font_, terrain_, glowFire_, glowWater_, clouds_, mini_})
        if (t) SDL_DestroyTexture(t);
}

// ============================================================== layout ====

void Renderer::layout() {
    SDL_GetRendererOutputSize(ren_, &winW_, &winH_);
    ui_ = std::floor(float(winH_) / 800.f * 4.f) / 4.f;
    ui_ = std::clamp(ui_, 0.6f, 3.f);
    if (PANEL_W * ui_ > winW_ * 0.42f) ui_ = std::max(0.5f, winW_ * 0.42f / PANEL_W);
    panelX_ = float(winW_) - PANEL_W * ui_;
    mapRect_ = {0, 0, int(panelX_), winH_};

    const float s = std::min(float(winW_) / 1140.f, float(winH_) / 800.f);
    menuXf_ = {s, (winW_ - 1140.f * s) / 2, (winH_ - 800.f * s) / 2};
    clampCamera();
}

void Renderer::clampCamera() {
    const float minZoom = std::min(mapRect_.w / WORLD, mapRect_.h / WORLD) * 0.98f;
    cam.zoom = std::clamp(cam.zoom, minZoom, 3.5f);
    const float hw = mapRect_.w / (2 * cam.zoom), hh = mapRect_.h / (2 * cam.zoom);
    cam.center.x = 2 * hw >= WORLD ? WORLD / 2 : std::clamp(cam.center.x, hw, WORLD - hw);
    cam.center.y = 2 * hh >= WORLD ? WORLD / 2 : std::clamp(cam.center.y, hh, WORLD - hh);
}

void Renderer::resetView(Vec2 focus) {
    layout();
    cam.zoom = float(mapRect_.h) / 900.f;
    cam.center = focus;
    clampCamera();
    cine_.active = false;
}

void Renderer::centerOn(Vec2 p) { cam.center = p; clampCamera(); }

void Renderer::panPixels(float dx, float dy) {
    cam.center.x += dx / cam.zoom;
    cam.center.y += dy / cam.zoom;
    clampCamera();
}

void Renderer::zoomAt(int px, int py, float factor) {
    Vec2 before = screenToWorld(px, py);
    cam.zoom *= factor;
    clampCamera();
    Vec2 after = screenToWorld(px, py);   // keep the world point under the cursor fixed
    cam.center += before - after;
    clampCamera();
}

bool Renderer::inMap(int px, int py) const { return px >= 0 && py >= 0 && px < mapRect_.w && py < mapRect_.h; }

Vec2 Renderer::screenToWorld(int px, int py) const {
    return {cam.center.x + (px - mapRect_.w / 2.f) / cam.zoom, cam.center.y + (py - mapRect_.h / 2.f) / cam.zoom};
}

Vec2 Renderer::worldToScreen(Vec2 w) const {
    return {(w.x - cam.center.x) * cam.zoom + mapRect_.w / 2.f, (w.y - cam.center.y) * cam.zoom + mapRect_.h / 2.f};
}

void Renderer::setWorldXf() {
    xf_.s = cam.zoom;
    xf_.ox = mapRect_.w / 2.f - cam.center.x * cam.zoom;
    xf_.oy = mapRect_.h / 2.f - cam.center.y * cam.zoom;
}
void Renderer::setPanelXf() { xf_ = {ui_, panelX_, 0}; }
void Renderer::setCenteredXf() { xf_ = menuXf_; }

bool Renderer::vis(Vec2 p, float r) const {
    SDL_FPoint s = P(p);
    float m = r * xf_.s + 4;
    return s.x >= -m && s.y >= -m && s.x <= mapRect_.w + m && s.y <= mapRect_.h + m;
}

// ========================================================== primitives ====

void Renderer::flush() {
    if (vb_.empty()) return;
    SDL_RenderGeometry(ren_, nullptr, vb_.data(), int(vb_.size()), nullptr, 0);
    vb_.clear();
}

void Renderer::setBlend(Blend b) {
    if (b == blend_) return;
    flush();
    SDL_BlendMode m = b == Blend::Add ? SDL_BLENDMODE_ADD : b == Blend::Mod ? SDL_BLENDMODE_MOD : SDL_BLENDMODE_BLEND;
    SDL_SetRenderDrawBlendMode(ren_, m);
    blend_ = b;
}

void Renderer::present() {
    flush();
    setBlend(Blend::Normal);
    SDL_RenderPresent(ren_);
}

void Renderer::tri(Vec2 a, Vec2 b, Vec2 c, SDL_Color k) {
    k = A(k);
    vb_.push_back({P(a), k, {0, 0}});
    vb_.push_back({P(b), k, {0, 0}});
    vb_.push_back({P(c), k, {0, 0}});
    if (vb_.size() > 60000) flush();
}

void Renderer::quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, SDL_Color k) {
    tri(a, b, c, k);
    tri(a, c, d, k);
}

void Renderer::rect(float x, float y, float w, float h, SDL_Color c) {
    quad({x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}, c);
}

void Renderer::rectGrad(float x, float y, float w, float h, SDL_Color t, SDL_Color b) {
    t = A(t); b = A(b);
    SDL_FPoint a = P(x, y), bb = P(x + w, y), c = P(x + w, y + h), d = P(x, y + h);
    vb_.push_back({a, t, {0, 0}}); vb_.push_back({bb, t, {0, 0}}); vb_.push_back({c, b, {0, 0}});
    vb_.push_back({a, t, {0, 0}}); vb_.push_back({c, b, {0, 0}});  vb_.push_back({d, b, {0, 0}});
}

void Renderer::rectGradH(float x, float y, float w, float h, SDL_Color l, SDL_Color r) {
    l = A(l); r = A(r);
    SDL_FPoint a = P(x, y), bb = P(x + w, y), c = P(x + w, y + h), d = P(x, y + h);
    vb_.push_back({a, l, {0, 0}}); vb_.push_back({bb, r, {0, 0}}); vb_.push_back({c, r, {0, 0}});
    vb_.push_back({a, l, {0, 0}}); vb_.push_back({c, r, {0, 0}});  vb_.push_back({d, l, {0, 0}});
}

void Renderer::rectOutline(float x, float y, float w, float h, SDL_Color c, float t) {
    rect(x, y, w, t, c);
    rect(x, y + h - t, w, t, c);
    rect(x, y + t, t, h - 2 * t, c);
    rect(x + w - t, y + t, t, h - 2 * t, c);
}

void Renderer::line(Vec2 a, Vec2 b, float thick, SDL_Color c) {
    Vec2 d = b - a;
    float L = d.length();
    if (L < 1e-4f) return;
    float th = std::max(thick, 0.9f / std::max(0.01f, scaleNow()));    // keep very thin lines visible
    Vec2 n = perp(d / L) * (th * 0.5f);
    quad(a + n, a - n, b - n, b + n, c);
}

void Renderer::dashedLine(Vec2 a, Vec2 b, float thick, float dash, SDL_Color c) {
    Vec2 d = b - a;
    float L = d.length();
    if (L < 1e-3f) return;
    Vec2 u = d / L;
    for (float s = 0; s < L; s += dash * 2) line(a + u * s, a + u * std::min(L, s + dash), thick, c);
}

void Renderer::circle(float x, float y, float r, SDL_Color c) {
    const float rs = r * scaleNow();
    if (rs <= 0.2f) return;
    c = A(c);
    const int seg = std::clamp(int(rs * 0.9f) + 8, 8, 40);
    SDL_FPoint ctr = P(x, y);
    SDL_FPoint prev{ctr.x + rs, ctr.y};
    for (int i = 1; i <= seg; ++i) {
        float a = i * 2.f * PI / seg;
        SDL_FPoint cur{ctr.x + std::cos(a) * rs, ctr.y + std::sin(a) * rs};
        vb_.push_back({ctr, c, {0, 0}});
        vb_.push_back({prev, c, {0, 0}});
        vb_.push_back({cur, c, {0, 0}});
        prev = cur;
    }
    if (vb_.size() > 60000) flush();
}

void Renderer::ellipse(float x, float y, float rx, float ry, SDL_Color c) {
    const float sx = rx * scaleNow(), sy = ry * scaleNow();
    if (std::max(sx, sy) <= 0.2f) return;
    c = A(c);
    const int seg = std::clamp(int(std::max(sx, sy) * 0.9f) + 8, 8, 36);
    SDL_FPoint ctr = P(x, y);
    SDL_FPoint prev{ctr.x + sx, ctr.y};
    for (int i = 1; i <= seg; ++i) {
        float a = i * 2.f * PI / seg;
        SDL_FPoint cur{ctr.x + std::cos(a) * sx, ctr.y + std::sin(a) * sy};
        vb_.push_back({ctr, c, {0, 0}});
        vb_.push_back({prev, c, {0, 0}});
        vb_.push_back({cur, c, {0, 0}});
        prev = cur;
    }
}

// Soft round glow: opaque-ish centre fading smoothly to nothing. Meant for additive blending.
void Renderer::glowDisc(float x, float y, float r, SDL_Color c) {
    const float rs = r * scaleNow();
    if (rs < 1.f) return;
    const int seg = std::clamp(int(rs * 0.4f) + 10, 12, 26);
    const SDL_FPoint ctr = P(x, y);
    SDL_Color c0 = A(c), c1 = c0, c2 = c0;
    c1.a = uint8_t(c0.a * 0.36f);
    c2.a = 0;
    const float r1 = rs * 0.42f;
    for (int i = 0; i < seg; ++i) {
        float a0 = i * 2.f * PI / seg, a1 = (i + 1) * 2.f * PI / seg;
        float ca0 = std::cos(a0), sa0 = std::sin(a0), ca1 = std::cos(a1), sa1 = std::sin(a1);
        SDL_FPoint i0{ctr.x + ca0 * r1, ctr.y + sa0 * r1}, i1{ctr.x + ca1 * r1, ctr.y + sa1 * r1};
        SDL_FPoint o0{ctr.x + ca0 * rs, ctr.y + sa0 * rs}, o1{ctr.x + ca1 * rs, ctr.y + sa1 * rs};
        vb_.push_back({ctr, c0, {0, 0}}); vb_.push_back({i0, c1, {0, 0}}); vb_.push_back({i1, c1, {0, 0}});
        vb_.push_back({i0, c1, {0, 0}}); vb_.push_back({o0, c2, {0, 0}}); vb_.push_back({o1, c2, {0, 0}});
        vb_.push_back({i0, c1, {0, 0}}); vb_.push_back({o1, c2, {0, 0}}); vb_.push_back({i1, c1, {0, 0}});
    }
    if (vb_.size() > 60000) flush();
}

void Renderer::arc(float x, float y, float r, float thick, float a0, float a1, SDL_Color c) {
    if (a1 <= a0) return;
    const float rs = r * scaleNow();
    const int seg = std::max(2, int((a1 - a0) / (2 * PI) * std::clamp(int(rs * 0.9f) + 12, 16, 96)) + 1);
    const float r0 = std::max(0.f, r - thick * 0.5f), r1 = r + thick * 0.5f;
    Vec2 p0 = {x + std::cos(a0) * r0, y + std::sin(a0) * r0}, p1 = {x + std::cos(a0) * r1, y + std::sin(a0) * r1};
    for (int i = 1; i <= seg; ++i) {
        float a = a0 + (a1 - a0) * i / seg;
        Vec2 q0 = {x + std::cos(a) * r0, y + std::sin(a) * r0}, q1 = {x + std::cos(a) * r1, y + std::sin(a) * r1};
        quad(p0, p1, q1, q0, c);
        p0 = q0; p1 = q1;
    }
}

void Renderer::circleOutline(float x, float y, float r, float thick, SDL_Color c) { arc(x, y, r, thick, 0, 2 * PI, c); }

// align: 0 left, 1 centre, 2 right
void Renderer::text(float x, float y, const std::string& s, float scale, SDL_Color c, int align, bool shadow) {
    SDL_FPoint p = P(x, y);
    float px = std::max(1.f, std::floor(scale * xf_.s + 0.25f));
    textPx(p.x, p.y, s, px, c, align, shadow);
}

// Bakes Rajdhani at a size whose capital letters are 7*px tall, which is what the old pixel font used.
Renderer::Atlas* Renderer::atlasFor(float px) const {
    const int key = int(px * 4.f + 0.5f);
    auto it = atlases_.find(key);
    if (it != atlases_.end()) return it->second;
    Atlas* a = new Atlas();
    atlases_[key] = a;
    static stbtt_fontinfo info;
    static bool inited = false;
    if (!inited) { inited = stbtt_InitFont(&info, kFontTTF, 0) != 0; ttfOk_ = inited; }
    if (!inited) return a;
    // cap height in font units -> pixel size that gives 7*px
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(&info, 'H', 1.f, 1.f, &x0, &y0, &x1, &y1);
    const float capUnits = float(y1 - y0);
    const float scale = 7.f * px / (capUnits > 0 ? capUnits : 1.f);        // scale factor font-unit -> pixel
    const float pxHeight = scale / stbtt_ScaleForPixelHeight(&info, 1.f);    // equivalent pixel height for BakeFontBitmap
    int W = 512;
    std::vector<unsigned char> alpha;
    for (; W <= 2048; W *= 2) {
        alpha.assign(size_t(W) * W, 0);
        if (stbtt_BakeFontBitmap(kFontTTF, 0, pxHeight, alpha.data(), W, W, 32, 96, a->ch) > 0) { a->ok = true; break; }
    }
    if (!a->ok) return a;
    a->cap = 7.f * px;
    std::vector<uint32_t> rgba(size_t(W) * W);
    for (size_t k = 0; k < rgba.size(); ++k) rgba[k] = (uint32_t(alpha[k]) << 24) | 0x00FFFFFFu;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    a->tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, W, W);
    if (a->tex) {
        SDL_UpdateTexture(a->tex, nullptr, rgba.data(), W * 4);
        SDL_SetTextureBlendMode(a->tex, SDL_BLENDMODE_BLEND);
    } else a->ok = false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    return a;
}

float Renderer::measure(const std::string& s, float px) const {
    Atlas* a = atlasFor(px);
    if (!a->ok) return (float(s.size()) * 6.f - 1.f) * px;
    float w = 0;
    for (unsigned char ch : s) {
        int c = std::toupper(ch);
        if (c >= 32 && c < 128) w += a->ch[c - 32].xadvance + px * 0.5f;
    }
    return w;
}

float Renderer::textWidth(const std::string& s, float scale) const {
    const float px = std::max(1.f, std::floor(scale * xf_.s + 0.25f));
    return measure(s, px) / std::max(0.01f, xf_.s);
}

void Renderer::textPx(float sx, float sy, const std::string& s, float px, SDL_Color c, int align, bool shadow) {
    if (s.empty()) return;
    Atlas* a = atlasFor(px);
    if (!a->ok || !a->tex) return;
    flush();
    c = A(c);
    const float w = measure(s, px);
    if (align == 1) sx -= w / 2.f;
    else if (align == 2) sx -= w;
    const float base = std::floor(sy + a->cap + 0.5f);
    const float off = std::max(1.f, std::floor(px * 0.5f));
    for (int pass = shadow ? 0 : 1; pass < 2; ++pass) {
        const SDL_Color k = pass == 0 ? SDL_Color{6, 8, 14, uint8_t(c.a * 0.8f)} : c;
        SDL_SetTextureColorMod(a->tex, k.r, k.g, k.b);
        SDL_SetTextureAlphaMod(a->tex, k.a);
        float cx = std::floor(sx + 0.5f) + (pass == 0 ? off : 0.f);
        const float by = base + (pass == 0 ? off : 0.f);
        for (unsigned char chr : s) {
            const int cc = std::toupper(chr);
            if (cc < 32 || cc >= 128) continue;
            stbtt_aligned_quad q;
            float xp = 0, yp = 0;
            const stbtt_bakedchar& b = a->ch[cc - 32];
            int tw = 0, th = 0;
            SDL_QueryTexture(a->tex, nullptr, nullptr, &tw, &th);
            stbtt_GetBakedQuad(a->ch, tw, th, cc - 32, &xp, &yp, &q, 1);
            SDL_Rect src{int(q.s0 * tw + 0.5f), int(q.t0 * th + 0.5f), int((q.s1 - q.s0) * tw + 0.5f), int((q.t1 - q.t0) * th + 0.5f)};
            SDL_FRect dst{cx + q.x0, by + q.y0, q.x1 - q.x0, q.y1 - q.y0};
            if (src.w > 0 && src.h > 0) SDL_RenderCopyF(ren_, a->tex, &src, &dst);
            cx += b.xadvance + px * 0.5f;
        }
    }
}

void Renderer::worldLabel(Vec2 p, const std::string& s, float scale, SDL_Color c, float yOff) {
    SDL_FPoint sp = P(p);
    float px = std::max(1.f, std::floor(scale * ui_ + 0.25f));
    textPx(sp.x, sp.y + yOff, s, px, c, 1, true);
}

// Rounded rectangle in current coordinates (r is clamped to half the shorter side).
void Renderer::roundRect(float x, float y, float w, float h, float r, SDL_Color c) {
    r = std::min(r, std::min(w, h) * 0.5f);
    if (r < 0.5f) { rect(x, y, w, h, c); return; }
    rect(x + r, y, w - 2 * r, h, c);
    rect(x, y + r, r, h - 2 * r, c);
    rect(x + w - r, y + r, r, h - 2 * r, c);
    circle(x + r, y + r, r, c); circle(x + w - r, y + r, r, c);
    circle(x + r, y + h - r, r, c); circle(x + w - r, y + h - r, r, c);
}

// Dark rounded plate under a world label so text stays readable over terrain, peaks and borders.
void Renderer::labelPlate(Vec2 p, const std::string& s, float scale, SDL_Color text, SDL_Color edge, float yOffPx, int icon, SDL_Color iconCol) {
    const float px = std::max(1.f, std::floor(scale * ui_ + 0.25f)), k = 1.f / std::max(0.01f, cam.zoom);
    const float tw = measure(s, px), th = 7.f * px, pad = 4.f * px, ih = icon >= 0 ? th * 1.25f + pad * 0.5f : 0.f;
    const float W = tw + pad * 2 + ih, H = th + pad * 1.2f;
    const float left = -W * 0.5f, top = yOffPx - pad * 0.6f;
    const float x = p.x + left * k, y = p.y + top * k, w = W * k, hh = H * k, rr = H * 0.5f * k;
    roundRect(x - k, y - k, w + 2 * k, hh + 2 * k, rr + k, withAlpha(edge, 150));
    roundRect(x, y, w, hh, rr, col(20, 25, 34, 215));
    if (icon >= 0) drawIcon(icon, p.x + (left + pad + ih * 0.5f) * k, p.y + (top + H * 0.5f) * k, th * 1.25f * k, iconCol);
    SDL_FPoint sp = P(p);
    textPx(sp.x + ih * 0.5f, sp.y + yOffPx, s, px, text, 1, false);
}


bool Renderer::saveScreenshot(const char* path) {
    flush();
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(ren_, &w, &h);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return false;
    bool ok = SDL_RenderReadPixels(ren_, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0 &&
              SDL_SaveBMP(s, path) == 0;
    SDL_FreeSurface(s);
    return ok;
}

// =================================================== reacting to events ====

void Renderer::resetEffects() {
    corpses_.clear(); decals_.clear(); floats_.clear(); toasts_.clear(); waves_.clear(); impulses_.clear(); motes_.clear();
    for (auto& b : banners_) b = Banner();
    cine_.active = false;
    flashStart_ = -10;
    shakeOff_ = {};
}

void Renderer::startCinematic(Vec2 focus, double t) {
    cine_.active = true;
    cine_.start = t;
    cine_.from = cam.center;
    cine_.zoomFrom = cam.zoom;
    cine_.focus = focus;
    cine_.zoomTo = std::clamp(float(mapRect_.h) / 520.f, 1.2f, 3.2f);
}

void Renderer::handleEvents(const Game& g, const std::vector<GameEvent>& ev, const HudState& hud, double t) {
    now_ = t;
    const Vec2 half = viewHalfExtent();
    auto nearView = [&](Vec2 p) {   // 1 inside the view, fading to 0 about one view away
        float dx = std::abs(p.x - cam.center.x) / half.x, dy = std::abs(p.y - cam.center.y) / half.y;
        float d = std::max(dx, dy);
        return d <= 1.f ? 1.f : std::max(0.f, 1.f - (d - 1.f));
    };
    auto shake = [&](Vec2 p, float mag) {
        float k = nearView(p);
        if (k > 0.05f && impulses_.size() < 12) impulses_.push_back({t, mag * k});
    };
    auto flash = [&](SDL_Color c, float peak) {
        flashStart_ = t; flashColor_ = c; flashPeak_ = peak;
    };
    auto addDecal = [&](Vec2 p, float r, float life, int kind) {
        if (set_.quality == 0 && kind < 2) return;
        if (decals_.size() >= 320) decals_.erase(decals_.begin());
        decals_.push_back({p, r, t, life, kind, float((hash32(uint32_t(p.x * 7 + p.y * 13)) & 255)) / 255.f * 6.28f});
    };

    for (const GameEvent& e : ev) {
        switch (e.type) {
        case EventType::Death:
            if (corpses_.size() < 120) corpses_.push_back({e.pos, e.pos2, e.unit, e.team, t});
            if (!isStatic(e.unit)) addDecal(e.pos, e.unit == UnitType::Titan ? 15.f : 8.f, 16.f, e.team == Empire::Fire ? 0 : 1);
            if (e.unit == UnitType::Titan) shake(e.pos, 3.f);
            break;
        case EventType::Splash:
            addDecal(e.pos, e.v * 0.55f, 12.f, 2);
            break;
        case EventType::Melee:
            if (e.unit == UnitType::Titan) {
                waves_.push_back({e.pos, e.v > 0 ? e.v * 1.4f : 34.f, t, e.team == Empire::Fire});
                if (waves_.size() > 60) waves_.erase(waves_.begin());
                addDecal(e.pos, 11.f, 18.f, 5);
                shake(e.pos, 2.4f);
            }
            break;
        case EventType::Inferno:
            waves_.push_back({e.pos, e.v, t, true});
            addDecal(e.pos, e.v * 0.8f, 26.f, 3);
            shake(e.pos, 9.f);
            flash(col(255, 150, 50), 0.38f);
            break;
        case EventType::TidalSurge:
            waves_.push_back({e.pos, e.v, t, false});
            addDecal(e.pos, e.v * 0.8f, 18.f, 4);
            shake(e.pos, 6.f);
            flash(col(110, 190, 255), 0.32f);
            break;
        case EventType::LordFell:
            shake(e.pos, 7.f);
            flash(col(255, 255, 255), 0.18f);
            addDecal(e.pos, 36.f, 24.f, 2);
            break;
        case EventType::EmperorFell:
            shake(e.pos, 15.f);
            flash(col(255, 255, 255), 0.55f);
            addDecal(e.pos, 70.f, 60.f, 2);
            break;
        case EventType::RegionCaptured: {
            Banner& b = banners_[e.region];
            b.born = t;
            b.from = static_cast<Empire>(int(e.v));
            shake(e.pos, 3.f);
            toasts_.push_back({fmt("%s captured %s!", e.team == Empire::Fire ? "FIRE" : "WATER", g.regions[e.region].name.c_str()),
                               e.team, e.region, e.pos, t});
            break;
        }
        case EventType::LordAttacked:
        case EventType::EmperorAttacked:
            if (!hud.autoplay && int(e.team) == int(hud.player))
                toasts_.push_back({e.type == EventType::EmperorAttacked ? std::string("YOUR EMPEROR IS UNDER ATTACK!")
                                                                       : fmt("LORD OF %s IS UNDER ATTACK!", g.regions[e.region].name.c_str()),
                                   e.team, e.region, e.pos, t});
            break;
        case EventType::Hurt:
            if (set_.damageNumbers && floats_.size() < 160 && e.v >= 1.f && nearView(e.pos) > 0.9f)
                floats_.push_back({e.pos, e.v, e.team, !hud.autoplay && e.team == hud.player, t});
            break;
        default: break;
        }
    }
    while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

void Renderer::updateShake(double t) {
    float sum = 0;
    for (auto& i : impulses_) sum += i.mag * std::exp(-float(t - i.born) / 0.32f);
    impulses_.erase(std::remove_if(impulses_.begin(), impulses_.end(), [&](const Impulse& i) { return t - i.born > 1.6; }), impulses_.end());
    if (!set_.shake || sum < 0.05f) { shakeOff_ = {}; return; }
    sum = std::min(sum, 16.f);
    shakeOff_ = {std::sin(float(t) * 61.f) * sum, std::cos(float(t) * 47.f + 1.3f) * sum};
}

// ================================================================ screens ==

void Renderer::drawGame(const Game& g, const HudState& hud, double t) {
    layout();
    now_ = t;
    flush();
    blend_ = Blend::Normal;
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren_, 6, 8, 14, 255);
    SDL_RenderClear(ren_);
    updateTerrain(g, t);

    if (cine_.active) {   // slow push-in on the fallen Emperor
        float k = std::clamp(float(t - cine_.start) / 3.2f, 0.f, 1.f);
        k = k * k * (3 - 2 * k);
        cam.center = cine_.from + (cine_.focus - cine_.from) * k;
        cam.zoom = cine_.zoomFrom + (cine_.zoomTo - cine_.zoomFrom) * k;
        clampCamera();
    }
    updateShake(t);
    drawWorld(g, hud, t);

    // drag-selection rectangle
    if (hud.boxActive) {
        flush();
        xf_ = {1, 0, 0};
        const float x0 = float(std::min(hud.boxX0, hud.boxX1)), y0 = float(std::min(hud.boxY0, hud.boxY1));
        const float x1 = float(std::min(std::max(hud.boxX0, hud.boxX1), mapRect_.w)), y1 = float(std::max(hud.boxY0, hud.boxY1));
        rect(x0, y0, x1 - x0, y1 - y0, col(90, 255, 130, 36));
        rectOutline(x0, y0, x1 - x0, y1 - y0, col(140, 255, 170, 230), 1.5f);
    }
    if (hud.attackMoveArmed) {
        xf_ = {ui_, 0, 0};
        text(hud.mouseX / ui_ + 14, hud.mouseY / ui_ + 12, "ATTACK-MOVE: CLICK A TARGET", 1.5f, col(255, 200, 100));
    }

    // pause banner
    if (hud.paused && hud.overlay == Overlay::None) {
        xf_ = {ui_, 0, 0};
        float cx = mapRect_.w / ui_ / 2, cy = winH_ / ui_ / 2;
        rect(0, cy - 44, mapRect_.w / ui_, 88, col(0, 0, 0, 150));
        text(cx, cy - 26, "PAUSED", 5, col(255, 255, 255), 1);
        text(cx, cy + 20, "PRESS P TO RESUME", 2, col(200, 200, 210), 1);
    }

    setPanelXf();
    drawHud(g, hud, t);
    drawToasts(g, hud, t);
    drawTooltip(g, hud);

    if (hud.overlay == Overlay::Pause) drawPauseMenu(hud);
    if (hud.overlay == Overlay::Settings) drawSettingsPanel(hud.settingsHover);
    flush();
}

} // namespace ew
