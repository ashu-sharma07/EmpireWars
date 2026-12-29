#include "RenderInternal.hpp"
#include "Renderer.hpp"

namespace ew {

using namespace rd;

namespace {

// ---- HUD button geometry (panel-local UI units) ----
struct BtnRect { Btn id; float x, y, w, h; };
const std::vector<BtnRect>& btnRects() {
    static const std::vector<BtnRect> v = [] {
        std::vector<BtnRect> r;
        for (int i = 0; i < 4; ++i) r.push_back({static_cast<Btn>(int(Btn::Buy0) + i), 10, 374.f + i * 45, 340, 42});
        for (int i = 0; i < 3; ++i) r.push_back({static_cast<Btn>(int(Btn::OrderCapture) + i), 10, 557.f + i * 27, 340, 24});
        r.push_back({Btn::Ability, 10, 652, 340, 40});
        return r;
    }();
    return v;
}
constexpr float LOG_Y0 = 712, LOG_DY = 13;

// ---- menu geometry (design space 1140 x 800) ----
struct MRect { float x, y, w, h; };
const MRect FIRE_PANEL  {40, 160, 500, 480};
const MRect WATER_PANEL {600, 160, 500, 480};
const MRect DIFF_LEFT   {400, 660, 40, 40};
const MRect DIFF_RIGHT  {700, 660, 40, 40};
const MRect START_BTN   {400, 722, 260, 56};
const MRect SETTINGS_BTN{680, 722, 180, 56};
const MRect PAUSE_BOX   {370, 210, 400, 380};
const MRect SET_BOX     {300, 90, 540, 620};
constexpr float SET_ROW_Y = 160, SET_ROW_DY = 46, SLIDER_X = 570, SLIDER_W = 180;

bool inside(const MRect& r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
MRect pauseButton(int i) { return {PAUSE_BOX.x + 40, PAUSE_BOX.y + 110 + i * 78.f, PAUSE_BOX.w - 80, 56}; }

const char* SETTING_LABELS[int(SettingsRow::COUNT)] = {"MASTER VOLUME", "SOUND EFFECTS", "MUSIC", "AMBIENCE", "SCREEN SHAKE",
                                                        "DAMAGE NUMBERS", "DAY / NIGHT CYCLE", "GRAPHICS QUALITY", "FULLSCREEN", "BACK"};

struct ToastBox { float x, y, w, h; };
ToastBox toastBox(float ui, int mapW, int i, float textW) {
    float w = textW + 56 * ui, h = 28 * ui;
    return {(mapW - w) / 2, (14 + i * 34) * ui, w, h};
}

} // namespace

// ============================================================ hit testing ==

bool Renderer::minimapToWorld(int px, int py, Vec2& w) const {
    float lx = (px - panelX_) / ui_, ly = py / ui_;
    if (lx < MM_X || ly < MM_Y || lx >= MM_X + MM_S || ly >= MM_Y + MM_S) return false;
    w = {(lx - MM_X) / MM_S * WORLD, (ly - MM_Y) / MM_S * WORLD};
    return true;
}

Vec2 Renderer::worldToMinimap(Vec2 w) const {
    return {panelX_ + (MM_X + w.x / WORLD * MM_S) * ui_, (MM_Y + w.y / WORLD * MM_S) * ui_};
}

Btn Renderer::buttonAt(int px, int py) const {
    float lx = (px - panelX_) / ui_, ly = py / ui_;
    if (lx < 0) return Btn::None;
    for (const auto& b : btnRects())
        if (lx >= b.x && ly >= b.y && lx < b.x + b.w && ly < b.y + b.h) return b.id;
    return Btn::None;
}

bool Renderer::logAt(int px, int py, const Game& g, Vec2& world) const {
    float lx = (px - panelX_) / ui_, ly = py / ui_;
    if (lx < 8 || lx > PANEL_W - 8 || ly < LOG_Y0 - 2) return false;
    const float UIH = winH_ / ui_;
    const int rows = std::max(2, int((UIH - 38 - LOG_Y0) / LOG_DY));
    int row = int((ly - (LOG_Y0 - 2)) / LOG_DY);
    if (row < 0 || row >= rows) return false;
    int k = 0;
    for (auto it = g.log.rbegin(); it != g.log.rend(); ++it, ++k)
        if (k == row) {
            if (it->pos.x < 0) return false;
            world = it->pos;
            return true;
        }
    return false;
}

int Renderer::toastAt(int px, int py) const {
    for (size_t i = 0; i < toasts_.size(); ++i) {
        ToastBox b = toastBox(ui_, mapRect_.w, int(i), measure(toasts_[i].text, std::max(1.f, std::floor(2 * ui_ + 0.25f))));
        if (px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h) return toasts_[i].region;
    }
    return -1;
}

MenuBtn Renderer::menuButtonAt(int px, int py) const {
    float x = (px - menuXf_.ox) / menuXf_.s, y = (py - menuXf_.oy) / menuXf_.s;
    if (inside(FIRE_PANEL, x, y)) return MenuBtn::Fire;
    if (inside(WATER_PANEL, x, y)) return MenuBtn::Water;
    if (inside(DIFF_LEFT, x, y)) return MenuBtn::DiffLeft;
    if (inside(DIFF_RIGHT, x, y)) return MenuBtn::DiffRight;
    if (inside(START_BTN, x, y)) return MenuBtn::Start;
    if (inside(SETTINGS_BTN, x, y)) return MenuBtn::Settings;
    return MenuBtn::None;
}

PauseBtn Renderer::pauseButtonAt(int px, int py) const {
    float x = (px - menuXf_.ox) / menuXf_.s, y = (py - menuXf_.oy) / menuXf_.s;
    for (int i = 0; i < 3; ++i)
        if (inside(pauseButton(i), x, y)) return static_cast<PauseBtn>(i);
    return PauseBtn::None;
}

int Renderer::settingsRowAt(int px, int py, float* frac) const {
    float x = (px - menuXf_.ox) / menuXf_.s, y = (py - menuXf_.oy) / menuXf_.s;
    if (!inside(SET_BOX, x, y)) return -1;
    int row = int(std::floor((y - (SET_ROW_Y - 8)) / SET_ROW_DY));
    if (row < 0 || row >= int(SettingsRow::COUNT)) return -1;
    if (frac) *frac = std::clamp((x - SLIDER_X) / SLIDER_W, 0.f, 1.f);
    return row;
}

// ================================================================ icons ====

// 0 coin, 1 army, 2 castle, 3 skull, 4 flag, 5 swords, 6 shield, 7 burst, 8 alert
void Renderer::drawIcon(int id, float x, float y, float s, SDL_Color c) {
    const SDL_Color dk = mix(c, col(0, 0, 0), 0.55f);
    switch (id) {
    case 0:
        circle(x, y, s * 0.5f, dk);
        circle(x, y, s * 0.44f, c);
        circleOutline(x, y, s * 0.28f, s * 0.08f, dk);
        break;
    case 1:
        circle(x, y + s * 0.05f, s * 0.42f, dk);
        circle(x, y + s * 0.05f, s * 0.36f, c);
        rect(x - s * 0.4f, y + s * 0.05f, s * 0.8f, s * 0.12f, dk);
        tri({x - s * 0.08f, y - s * 0.3f}, {x + s * 0.08f, y - s * 0.3f}, {x, y - s * 0.62f}, c);
        break;
    case 2:
        rect(x - s * 0.45f, y - s * 0.1f, s * 0.9f, s * 0.55f, c);
        for (int k = -1; k <= 1; ++k) rect(x + k * s * 0.3f - s * 0.1f, y - s * 0.32f, s * 0.2f, s * 0.24f, c);
        rect(x - s * 0.1f, y + s * 0.15f, s * 0.2f, s * 0.3f, dk);
        break;
    case 3:
        circle(x, y - s * 0.05f, s * 0.4f, c);
        rect(x - s * 0.2f, y + s * 0.2f, s * 0.4f, s * 0.22f, c);
        circle(x - s * 0.15f, y - s * 0.08f, s * 0.1f, dk);
        circle(x + s * 0.15f, y - s * 0.08f, s * 0.1f, dk);
        break;
    case 4:
        line({x - s * 0.25f, y + s * 0.45f}, {x - s * 0.25f, y - s * 0.45f}, s * 0.12f, mix(c, col(255, 255, 255), 0.5f));
        tri({x - s * 0.2f, y - s * 0.45f}, {x + s * 0.5f, y - s * 0.2f}, {x - s * 0.2f, y + s * 0.05f}, c);
        break;
    case 5:
        line({x - s * 0.4f, y + s * 0.4f}, {x + s * 0.4f, y - s * 0.4f}, s * 0.14f, c);
        line({x + s * 0.4f, y + s * 0.4f}, {x - s * 0.4f, y - s * 0.4f}, s * 0.14f, c);
        line({x - s * 0.3f, y + s * 0.1f}, {x - s * 0.1f, y + s * 0.3f}, s * 0.12f, dk);
        line({x + s * 0.3f, y + s * 0.1f}, {x + s * 0.1f, y + s * 0.3f}, s * 0.12f, dk);
        break;
    case 6:
        quad({x - s * 0.4f, y - s * 0.4f}, {x + s * 0.4f, y - s * 0.4f}, {x + s * 0.4f, y + s * 0.05f}, {x - s * 0.4f, y + s * 0.05f}, c);
        tri({x - s * 0.4f, y + s * 0.05f}, {x + s * 0.4f, y + s * 0.05f}, {x, y + s * 0.5f}, c);
        line({x, y - s * 0.3f}, {x, y + s * 0.3f}, s * 0.1f, dk);
        break;
    case 7:
        for (int k = 0; k < 8; ++k) {
            float a = k * PI / 4.f;
            line({x + std::cos(a) * s * 0.15f, y + std::sin(a) * s * 0.15f}, {x + std::cos(a) * s * 0.5f, y + std::sin(a) * s * 0.5f}, s * 0.14f, c);
        }
        circle(x, y, s * 0.22f, mix(c, col(255, 255, 255), 0.5f));
        break;
    case 9:   // barracks: a tent
        tri({x - s * 0.5f, y + s * 0.4f}, {x + s * 0.5f, y + s * 0.4f}, {x, y - s * 0.45f}, c);
        tri({x - s * 0.12f, y + s * 0.4f}, {x + s * 0.12f, y + s * 0.4f}, {x, y - s * 0.05f}, dk);
        break;
    case 10:  // shrine: a crystal
        tri({x - s * 0.3f, y}, {x + s * 0.3f, y}, {x, y - s * 0.5f}, mix(c, col(255, 255, 255), 0.5f));
        tri({x - s * 0.3f, y}, {x + s * 0.3f, y}, {x, y + s * 0.5f}, c);
        break;
    case 11:  // forge: an anvil
        quad({x - s * 0.5f, y - s * 0.15f}, {x + s * 0.5f, y - s * 0.15f}, {x + s * 0.28f, y + s * 0.08f}, {x - s * 0.28f, y + s * 0.08f}, c);
        rect(x - s * 0.18f, y + s * 0.08f, s * 0.36f, s * 0.3f, dk);
        rect(x - s * 0.34f, y + s * 0.32f, s * 0.68f, s * 0.14f, c);
        break;
    case 12:  // harbor: an anchor
        circleOutline(x, y - s * 0.32f, s * 0.14f, s * 0.1f, c);
        line({x, y - s * 0.2f}, {x, y + s * 0.38f}, s * 0.12f, c);
        line({x - s * 0.22f, y - s * 0.05f}, {x + s * 0.22f, y - s * 0.05f}, s * 0.1f, c);
        arc(x, y + s * 0.12f, s * 0.36f, s * 0.12f, 0.15f, PI - 0.15f, c);
        break;
    default:
        tri({x - s * 0.5f, y + s * 0.42f}, {x + s * 0.5f, y + s * 0.42f}, {x, y - s * 0.5f}, c);
        rect(x - s * 0.06f, y - s * 0.18f, s * 0.12f, s * 0.34f, dk);
        circle(x, y + s * 0.28f, s * 0.07f, dk);
        break;
    }
}

void Renderer::drawButtonBox(float x, float y, float w, float h, SDL_Color fill, SDL_Color border) {
    rect(x, y, w, h, fill);
    rectOutline(x, y, w, h, border, 1.f);
}

void Renderer::drawMenuUnitIcon(Empire e, UnitType ut, float x, float y, double t) {
    Unit icon;
    icon.team = e;
    icon.type = ut;
    icon.pos = {x, y};
    icon.hp = icon.maxHp = 1;
    icon.phase = float(t);
    drawUnitFull(icon, t);
}

// ================================================================ minimap ==

void Renderer::drawMinimap(const Game& g, const HudState& hud, double) {
    const float x = MM_X, y = MM_Y, S = MM_S;
    rect(x - 2, y - 2, S + 4, S + 4, col(0, 0, 0, 255));
    flush();
    if (mini_) {
        SDL_FPoint a = P(x, y), b = P(x + S, y + S);
        SDL_FRect dst{a.x, a.y, b.x - a.x, b.y - a.y};
        SDL_RenderCopyF(ren_, mini_, nullptr, &dst);
    }
    rectOutline(x - 2, y - 2, S + 4, S + 4, withAlpha(theme(hud.player).glow, 200), 1.5f);

    const float k = S / WORLD;
    for (const auto& u : g.units) {
        if (!u.alive || isStatic(u.type)) continue;
        const bool sel = !hud.squad.empty() && std::binary_search(hud.squad.begin(), hud.squad.end(), u.id);
        if (sel) rect(x + u.pos.x * k - 1.5f, y + u.pos.y * k - 1.5f, 3, 3, col(120, 255, 150));
        else rect(x + u.pos.x * k - 1, y + u.pos.y * k - 1, 2, 2, u.team == Empire::Fire ? col(255, 215, 120) : col(210, 245, 255));
    }
    for (const Region& r : g.regions) {
        float sz = r.capital ? 9.f : 6.f;
        float cx = x + r.pos.x * k, cy = y + r.pos.y * k;
        SDL_Color c = r.owner == Empire::Fire ? col(255, 90, 40) : col(70, 160, 255);
        rect(cx - sz / 2 - 1, cy - sz / 2 - 1, sz + 2, sz + 2, col(255, 255, 255, r.id == hud.selected && r.owner == hud.player && !hud.autoplay ? 255 : 150));
        rect(cx - sz / 2, cy - sz / 2, sz, sz, c);
        if (r.capital) rect(cx - 1.5f, cy - 1.5f, 3, 3, col(255, 225, 90));
    }
    for (const auto& pg : g.pings) {
        float ph = std::fmod((1.f - pg.life / pg.maxLife) * 3.f, 1.f);
        circleOutline(x + pg.pos.x * k, y + pg.pos.y * k, 3 + 14 * ph, 1.5f, col(255, 255, 255, int(220 * (1 - ph))));
    }
    Vec2 tl = screenToWorld(0, 0), br = screenToWorld(mapRect_.w, mapRect_.h);
    float rx0 = x + std::clamp(tl.x, 0.f, WORLD) * k, ry0 = y + std::clamp(tl.y, 0.f, WORLD) * k;
    float rx1 = x + std::clamp(br.x, 0.f, WORLD) * k, ry1 = y + std::clamp(br.y, 0.f, WORLD) * k;
    rectOutline(rx0, ry0, rx1 - rx0, ry1 - ry0, col(255, 255, 255, 230), 1.2f);
}

// =================================================================== HUD ====

void Renderer::drawHud(const Game& g, const HudState& hud, double t) {
    const Empire me = hud.player, foe = opposite(me);
    const Side& ms = g.sides[idx(me)];
    const Side& fs = g.sides[idx(foe)];
    const Theme& th = theme(me);
    const SDL_Color white = col(240, 240, 245), grey = col(150, 156, 175), gold = col(255, 215, 80);
    const float UIH = winH_ / ui_;

    rectGrad(0, 0, PANEL_W, UIH, col(22, 25, 38), col(12, 14, 22));
    rect(0, 0, 3, UIH, withAlpha(th.glow, 220));

    text(10, 6, "EMPIRE WARS", 3, white);
    text(PANEL_W - 10, 8, clockStr(g.time), 2, white, 2);
    text(10, 32, fmt("%s - %s", hud.autoplay ? "AUTOPLAY" : (me == Empire::Fire ? "FIRE EMPIRE" : "WATER EMPIRE"),
                    difficultyName(hud.difficulty)), 2, th.glow);
    if (hud.speed > 1) text(PANEL_W - 10, 34, fmt("SPEED X%d", hud.speed), 1, gold, 2);

    drawMinimap(g, hud, t);

    // --- stats beside the minimap ---
    const float cx = MM_X + MM_S + 12;
    drawIcon(0, cx + 4, 58, 9, gold);
    text(cx + 12, 54, "GOLD", 1, grey);
    text(cx, 64, fmt("%d", int(ms.gold)), 3, gold);
    text(cx, 88, fmt("+%.1f/S", ms.income), 2, col(200, 180, 90));
    drawIcon(1, cx + 4, 116, 9, white);
    text(cx + 12, 112, "ARMY", 1, grey);
    text(cx, 122, fmt("%d/%d", ms.units, g.popCap(me)), 2, white);
    text(cx, 140, fmt("%d TRAINING", g.queued(me)), 1, col(170, 175, 195));
    drawIcon(2, cx + 4, 162, 9, white);
    text(cx + 12, 158, "REGIONS", 1, grey);
    text(cx, 168, fmt("%d VS %d", g.regionCount(me), g.regionCount(foe)), 2, white);
    drawIcon(3, cx + 4, 192, 9, white);
    text(cx + 12, 188, "KILLS", 1, grey);
    text(cx, 198, fmt("%d", ms.kills), 2, white);
    text(cx + 66, 188, "ENEMY ARMY", 1, grey);
    text(cx + 66, 198, fmt("%d", fs.units), 2, col(220, 150, 140));

    // --- territory bar ---
    {
        const float y = 230, w = PANEL_W - 20;
        const float fireFrac = float(g.sides[0].tiles) / CELLS;
        rect(10, y, w, 20, col(0, 0, 0));
        rectGradH(11, y + 1, (w - 2) * fireFrac, 18, col(220, 70, 34), col(190, 52, 28));
        rectGradH(11 + (w - 2) * fireFrac, y + 1, (w - 2) * (1 - fireFrac), 18, col(46, 110, 205), col(60, 130, 225));
        rect(10 + w / 2 - 1, y - 2, 2, 24, col(255, 255, 255, 120));
        text(16, y + 5, fmt("FIRE %.1f%%", g.tilePercent(Empire::Fire)), 1.5f, white);
        text(10 + w - 6, y + 5, fmt("WATER %.1f%%", g.tilePercent(Empire::Water)), 1.5f, white, 2);
    }

    // --- emperor health ---
    auto hpBar = [&](float y, Empire e, const char* label) {
        const Unit* em = g.emperor(e);
        float hp = em ? em->hp : 0, mx = em ? em->maxHp : statsFor(e, UnitType::Emperor).hp;
        float fr = std::clamp(hp / mx, 0.f, 1.f);
        rect(10, y, PANEL_W - 20, 13, col(0, 0, 0));
        rect(11, y + 1, (PANEL_W - 22) * fr, 11, theme(e).body);
        text(15, y + 3, fmt("%s %d/%d", label, int(hp), int(mx)), 1, white);
    };
    hpBar(254, me, hud.autoplay ? "FIRE EMPEROR" : "YOUR EMPEROR");
    hpBar(270, foe, hud.autoplay ? "WATER EMPEROR" : "ENEMY EMPEROR");

    // --- selected castle ---
    const Region& sel = g.regions[std::clamp(hud.selected, 0, int(g.regions.size()) - 1)];
    {
        const float y = 290;
        drawButtonBox(10, y, PANEL_W - 20, 52, col(26, 30, 46), withAlpha(theme(sel.owner).glow, 140));
        drawIcon(2, 22, y + 11, 14, theme(sel.owner).accent);
        std::string title = sel.capital ? fmt("%s - CAPITAL", sel.name.c_str()) : fmt("LORD OF %s", sel.name.c_str());
        text(34, y + 5, title, 2, theme(sel.owner).accent);
        if (sel.trait != Trait::None) {
            drawIcon(traitIcon(sel.trait), PANEL_W - 20, y + 11, 13, traitColor(sel.trait));
            text(PANEL_W - 31, y + 8, traitName(sel.trait), 1, traitColor(sel.trait), 2);
        }
        if (const Unit* l = g.lord(sel.id)) {
            float fr = std::clamp(l->hp / l->maxHp, 0.f, 1.f);
            rect(16, y + 24, 150, 8, col(0, 0, 0));
            rect(17, y + 25, 148 * fr, 6, fr > 0.5f ? col(90, 220, 90) : fr > 0.25f ? col(240, 200, 60) : col(235, 70, 60));
            text(172, y + 24, fmt("%d/%d", int(l->hp), int(l->maxHp)), 1, white);
        }
        text(PANEL_W - 16, y + 24, fmt("CONTROL %d%%", int(sel.control() * 100 + 0.5f)), 1, sel.fortified() ? col(150, 230, 150) : col(255, 140, 110), 2);
        std::string st;
        if (sel.lock > 0) st = fmt("OCCUPIED: RECRUITING IN %.0fS", sel.lock);
        else if (!sel.queue.empty()) {
            st = fmt("TRAINING %s %.0fS", statsFor(sel.owner, sel.queue.front().type).name, std::max(0.f, sel.queue.front().remaining));
            if (sel.queue.size() > 1) st += fmt("  (+%d QUEUED)", int(sel.queue.size()) - 1);
        } else st = sel.trait != Trait::None ? traitEffect(sel.trait) : "IDLE - READY TO RECRUIT";
        text(16, y + 38, st, 1, sel.queue.empty() && sel.lock <= 0 && sel.trait != Trait::None ? traitColor(sel.trait) : grey);
    }

    // --- squad strip ---
    {
        const float y = 346, h = 24;
        if (!hud.squad.empty()) {
            int cnt[NUM_BUYABLE] = {0, 0, 0, 0};
            float hp = 0, mx = 0;
            int n = 0;
            for (int id : hud.squad)
                if (const Unit* u = g.getUnit(id)) {
                    if (int(u->type) < NUM_BUYABLE) cnt[int(u->type)]++;
                    hp += u->hp; mx += u->maxHp; ++n;
                }
            drawButtonBox(10, y, PANEL_W - 20, h, col(20, 44, 30), col(120, 255, 150));
            drawIcon(1, 22, y + 12, 12, col(130, 255, 160));
            text(34, y + 8, fmt("SQUAD %d", n), 1.5f, col(210, 255, 220));
            static const char* tl[4] = {"S", "A", "M", "T"};
            float tx = 126;
            for (int i = 0; i < NUM_BUYABLE; ++i)
                if (cnt[i] > 0) { text(tx, y + 8, fmt("%s%d", tl[i], cnt[i]), 1.5f, col(230, 240, 235)); tx += 34; }
            const float fr = mx > 0 ? hp / mx : 0.f;
            rect(PANEL_W - 78, y + 9, 56, 6, col(0, 0, 0));
            rect(PANEL_W - 77, y + 10, 54 * fr, 4, fr > 0.5f ? col(90, 220, 90) : fr > 0.25f ? col(240, 200, 60) : col(235, 70, 60));
            if (hud.activeGroup >= 0) text(PANEL_W - 82, y + 8, fmt("G%d", hud.activeGroup), 1.5f, gold, 2);
        } else {
            drawButtonBox(10, y, PANEL_W - 20, h, col(20, 22, 32), col(60, 64, 80));
            std::string gs;
            for (int k = 1; k <= 9; ++k)
                if (hud.groupCount[k] > 0) gs += fmt("%d:%d ", k, hud.groupCount[k]);
            text(16, y + 8, "DRAG TO SELECT UNITS", 1, col(130, 136, 156));
            if (!gs.empty()) text(PANEL_W - 16, y + 8, "GROUPS " + gs, 1, gold, 2);
        }
    }

    // --- recruit buttons ---
    for (int i = 0; i < NUM_BUYABLE; ++i) {
        const BtnRect& b = btnRects()[i];
        const UnitType ut = static_cast<UnitType>(i);
        const UnitStats& st = statsFor(me, ut);
        const bool allowed = trainableAt(ut, sel.capital);
        const bool afford = !hud.autoplay && sel.owner == me && g.canBuy(me, ut, sel.id);
        const bool hover = hud.hover == b.id;
        drawButtonBox(b.x, b.y, b.w, b.h, afford ? (hover ? col(52, 58, 82) : col(34, 38, 56)) : col(24, 26, 36),
                      afford ? withAlpha(th.glow, hover ? 255 : 150) : col(58, 60, 74));
        alphaMul_ = afford ? 1.f : 0.5f;
        drawMenuUnitIcon(me, ut, b.x + 22, b.y + 21, t);
        alphaMul_ = 1.f;
        SDL_Color tc = afford ? white : col(110, 112, 125);
        text(b.x + 46, b.y + 5, fmt("[%c] %s", "ZXCV"[i], st.name), 2, tc);
        if (!allowed) text(b.x + b.w - 8, b.y + 7, "CAPITAL ONLY", 1, col(200, 120, 100), 2);
        else text(b.x + b.w - 8, b.y + 5, fmt("%dG", st.cost), 2, afford ? gold : col(170, 80, 70), 2);
        text(b.x + 46, b.y + 25, fmt("HP %d  DMG %.0f  RNG %d  %.0fS", int(st.hp), st.heal > 0 ? st.heal : st.damage, int(st.range), trainTime(ut)), 1,
             afford ? col(170, 176, 196) : col(95, 97, 110));
        text(b.x + 46, b.y + 34, st.role, 1, afford ? col(135, 140, 160) : col(80, 82, 95));
    }

    // --- orders for the selected castle ---
    static const char* orderLabel[3] = {"[Q] CAPTURE", "[W] ASSAULT", "[E] DEFEND"};
    static const Order orderIds[3]   = {Order::Capture, Order::Assault, Order::Defend};
    static const int   orderIcon[3]  = {4, 5, 6};
    for (int i = 0; i < 3; ++i) {
        const BtnRect& b = btnRects()[4 + i];
        const bool active = hud.squad.empty() && sel.order == orderIds[i] && sel.owner == me;
        const bool hover = hud.hover == b.id;
        drawButtonBox(b.x, b.y, b.w, b.h, active ? withAlpha(th.body, 90) : (hover ? col(52, 58, 82) : col(34, 38, 56)),
                      active ? th.accent : withAlpha(th.glow, 110));
        drawIcon(orderIcon[i], b.x + 14, b.y + 12, 13, active ? th.accent : col(190, 196, 214));
        text(b.x + 28, b.y + 5, orderLabel[i], 2, active ? white : col(200, 204, 216));
        std::string d = i == 0 ? "RAID ENEMY TILES" : i == 2 ? "GUARD THIS CASTLE" : "ATTACK A CASTLE";
        if (i == 1 && sel.assaultTarget >= 0 && sel.order == Order::Assault) d = "-> " + g.regions[sel.assaultTarget].name;
        text(b.x + b.w - 8, b.y + 9, d, 1, active ? white : grey, 2);
    }
    if (!hud.squad.empty()) text(10, 641, "ORDERS APPLY TO THE SQUAD  (R = BACK TO CASTLE)", 1, col(130, 255, 160));
    else text(10, 641, sel.order == Order::Rally ? "RALLY POINT ACTIVE - RIGHT-CLICK TO MOVE IT"
                                                  : "RIGHT-CLICK: RALLY POINT / ENEMY CASTLE = ASSAULT", 1,
              sel.order == Order::Rally ? th.accent : col(120, 126, 145));

    // --- emperor ability ---
    {
        const BtnRect& b = btnRects()[7];
        const bool ready = ms.abilityCd <= 0 && g.emperor(me);
        const bool hover = hud.hover == Btn::Ability;
        drawButtonBox(b.x, b.y, b.w, b.h, ready ? (hover ? col(70, 66, 40) : col(52, 50, 34)) : col(26, 27, 36),
                      ready ? gold : col(70, 72, 86));
        drawIcon(7, b.x + 18, b.y + 14, 16, ready ? gold : col(110, 112, 125));
        text(b.x + 34, b.y + 5, fmt("[SPACE] %s", abilityName(me)), 2, ready ? white : col(120, 122, 135));
        text(b.x + b.w - 8, b.y + 5, ready ? "READY" : fmt("%.0fS", ms.abilityCd), 2, ready ? gold : col(170, 120, 90), 2);
        float fr = 1.f - ms.abilityCd / g.abilityCooldown(me);
        rect(b.x + 8, b.y + 26, b.w - 16, 9, col(0, 0, 0));
        rect(b.x + 9, b.y + 27, (b.w - 18) * fr, 7, ready ? gold : th.body);
        if (ready) {
            setAdditive(true);
            rect(b.x + 9, b.y + 27, (b.w - 18), 7, col(255, 220, 120, int(40 + 40 * std::sin(float(t) * 5))));
            setAdditive(false);
        }
    }

    // --- event log (click an entry to jump to where it happened) ---
    text(10, 698, "EVENTS  (CLICK TO JUMP)", 1, grey);
    const int rows = std::max(2, int((UIH - 38 - LOG_Y0) / LOG_DY));
    int row = 0;
    Vec2 hoverPos;
    const bool rowHover = hud.mouseX >= 0 && logAt(hud.mouseX, hud.mouseY, g, hoverPos);
    const int hoverRow = rowHover ? int(((hud.mouseY / ui_) - (LOG_Y0 - 2)) / LOG_DY) : -1;
    for (auto it = g.log.rbegin(); it != g.log.rend() && row < rows; ++it, ++row) {
        float a = 255.f - row * 30.f;
        if (row == hoverRow) rect(8, LOG_Y0 + row * LOG_DY - 2, PANEL_W - 16, LOG_DY, col(255, 255, 255, 28));
        text(10, LOG_Y0 + row * LOG_DY, fmt("%s %s", clockStr(it->time).c_str(), it->text.c_str()), 1, withAlpha(theme(it->team).glow, row == hoverRow ? 255.f : a));
    }
    text(10, UIH - 26, "A ATTACK-MOVE  S STOP  R RELEASE  CTRL+1-9 GROUP", 1, col(112, 118, 135));
    text(10, UIH - 13, "TAB CASTLE  P PAUSE  +/- SPEED  F FULL  M MUTE  ESC MENU", 1, col(112, 118, 135));
}

void Renderer::drawToasts(const Game&, const HudState& hud, double t) {
    xf_ = {ui_, 0, 0};
    for (size_t i = 0; i < toasts_.size();) {
        if (t - toasts_[i].born > 6.0) { toasts_.erase(toasts_.begin() + long(i)); continue; }
        ++i;
    }
    for (size_t i = 0; i < toasts_.size(); ++i) {
        const Toast& to = toasts_[i];
        float age = float(t - to.born);
        float a = std::min(age / 0.25f, 1.f) * std::min((6.f - age) / 0.8f, 1.f);
        ToastBox b = toastBox(ui_, mapRect_.w, int(i), measure(to.text, std::max(1.f, std::floor(2 * ui_ + 0.25f))));
        const bool captured = to.text.find("CAPTURED") != std::string::npos;
        const bool mine = !hud.autoplay && to.team == hud.player;
        SDL_Color edge = captured ? (mine ? col(120, 255, 150) : col(255, 120, 100)) : col(255, 150, 80);
        alphaMul_ = std::clamp(a, 0.f, 1.f);
        float x = b.x / ui_, y = b.y / ui_, w = b.w / ui_, h = b.h / ui_;
        rect(x, y, w, h, col(14, 10, 14, 225));
        rectOutline(x, y, w, h, edge, 1.5f);
        float pulse = 0.5f + 0.5f * std::sin(age * 8.f);
        drawIcon(captured ? 2 : 8, x + 18, y + h / 2, 15, withAlpha(edge, 180 + 75 * pulse));
        text(x + 38, y + h / 2 - 7, to.text, 2, col(255, 245, 235));
        alphaMul_ = 1.f;
    }
    setPanelXf();
}

void Renderer::drawTooltip(const Game& g, const HudState& hud) {
    if (hud.mouseX < 0 || !inMap(hud.mouseX, hud.mouseY) || hud.overlay != Overlay::None) return;
    Vec2 w = screenToWorld(hud.mouseX, hud.mouseY);
    int rid = g.castleAt(w, 6.f);
    if (rid < 0) {   // plain ground: only describe notable terrain
        if (w.x < 0 || w.y < 0 || w.x >= WORLD || w.y >= WORLD) return;
        Terrain tt = g.terrainAt(w);
        if (tt == Terrain::Plain) return;
        std::string a = terrainName(tt), b = terrainEffect(tt);
        xf_ = {ui_, 0, 0};
        float x = hud.mouseX / ui_ + 14, y = hud.mouseY / ui_ + 14;
        float w1 = std::max(textWidth(a, 2), textWidth(b, 1)) + 16;
        if (x + w1 > mapRect_.w / ui_) x = mapRect_.w / ui_ - w1 - 4;
        drawButtonBox(x, y, w1, 34, col(14, 16, 26, 235), col(190, 190, 200, 230));
        text(x + 8, y + 5, a, 2, col(235, 235, 240));
        text(x + 8, y + 23, b, 1, col(170, 176, 196));
        return;
    }
    const Region& r = g.regions[rid];
    const Unit* l = g.lord(rid);
    std::string l1 = fmt("%s%s", r.name.c_str(), r.capital ? " (CAPITAL)" : "");
    std::string l2 = fmt("%s  LORD %d/%d", r.owner == Empire::Fire ? "FIRE" : "WATER", l ? int(l->hp) : 0, l ? int(l->maxHp) : 0);
    std::string l3 = fmt("CONTROL %d%%  TILES %d", int(r.control() * 100 + 0.5f), r.tiles);
    xf_ = {ui_, 0, 0};
    const bool tr = r.trait != Trait::None;
    std::string l4 = tr ? std::string(traitName(r.trait)) + ": " + traitEffect(r.trait) : "";
    float x = hud.mouseX / ui_ + 14, y = hud.mouseY / ui_ + 14;
    float w1 = std::max({textWidth(l1, 2), textWidth(l2, 1), textWidth(l3, 1), textWidth(l4, 1)}) + 16;
    if (x + w1 > mapRect_.w / ui_) x = mapRect_.w / ui_ - w1 - 4;
    drawButtonBox(x, y, w1, tr ? 62 : 50, col(14, 16, 26, 235), withAlpha(theme(r.owner).glow, 230));
    text(x + 8, y + 5, l1, 2, theme(r.owner).accent);
    text(x + 8, y + 24, l2, 1, col(230, 230, 235));
    text(x + 8, y + 36, l3, 1, col(170, 176, 196));
    if (tr) text(x + 8, y + 48, l4, 1, traitColor(r.trait));
}

// ===================================================== pause / settings ====

void Renderer::drawPauseMenu(const HudState& hud) {
    xf_ = {1, 0, 0};
    rect(0, 0, float(winW_), float(winH_), col(0, 0, 0, 160));
    setCenteredXf();
    const Theme& th = theme(hud.player);
    drawButtonBox(PAUSE_BOX.x, PAUSE_BOX.y, PAUSE_BOX.w, PAUSE_BOX.h, col(16, 18, 28, 245), th.glow);
    rectOutline(PAUSE_BOX.x + 4, PAUSE_BOX.y + 4, PAUSE_BOX.w - 8, PAUSE_BOX.h - 8, withAlpha(th.glow, 90));
    text(PAUSE_BOX.x + PAUSE_BOX.w / 2, PAUSE_BOX.y + 36, "PAUSED", 5, col(255, 255, 255), 1);
    static const char* labels[3] = {"RESUME", "SETTINGS", "QUIT TO MENU"};
    for (int i = 0; i < 3; ++i) {
        MRect b = pauseButton(i);
        bool hv = hud.pauseHover == static_cast<PauseBtn>(i);
        drawButtonBox(b.x, b.y, b.w, b.h, hv ? withAlpha(th.body, 200) : col(34, 38, 56), hv ? th.accent : withAlpha(th.glow, 150));
        text(b.x + b.w / 2, b.y + 19, labels[i], 3, col(255, 255, 255), 1);
    }
    text(PAUSE_BOX.x + PAUSE_BOX.w / 2, PAUSE_BOX.y + PAUSE_BOX.h - 22, "ESC: RESUME", 1, col(140, 146, 165), 1);
}

void Renderer::drawSettingsPanel(int hoverRow) {
    xf_ = {1, 0, 0};
    rect(0, 0, float(winW_), float(winH_), col(0, 0, 0, 175));
    setCenteredXf();
    drawButtonBox(SET_BOX.x, SET_BOX.y, SET_BOX.w, SET_BOX.h, col(16, 18, 28, 248), col(255, 220, 150));
    rectOutline(SET_BOX.x + 4, SET_BOX.y + 4, SET_BOX.w - 8, SET_BOX.h - 8, col(255, 220, 150, 80));
    text(SET_BOX.x + SET_BOX.w / 2, SET_BOX.y + 24, "SETTINGS", 5, col(255, 235, 200), 1);

    for (int i = 0; i < int(SettingsRow::COUNT); ++i) {
        const SettingsRow row = static_cast<SettingsRow>(i);
        const float y = SET_ROW_Y + i * SET_ROW_DY;
        const bool hv = hoverRow == i;
        if (hv) rect(SET_BOX.x + 14, y - 8, SET_BOX.w - 28, SET_ROW_DY - 4, col(255, 255, 255, 22));
        if (row == SettingsRow::Back) {
            drawButtonBox(SET_BOX.x + 150, y - 4, SET_BOX.w - 300, 38, hv ? col(70, 76, 104) : col(34, 38, 56), col(255, 220, 150));
            text(SET_BOX.x + SET_BOX.w / 2, y + 6, "BACK", 3, col(255, 255, 255), 1);
            continue;
        }
        text(SET_BOX.x + 34, y + 6, SETTING_LABELS[i], 2, hv ? col(255, 255, 255) : col(210, 214, 226));
        float v = -1;
        std::string val;
        switch (row) {
        case SettingsRow::Master:   v = set_.master; break;
        case SettingsRow::Sfx:      v = set_.sfx; break;
        case SettingsRow::Music:    v = set_.music; break;
        case SettingsRow::Ambience: v = set_.ambience; break;
        case SettingsRow::Shake:    val = set_.shake ? "ON" : "OFF"; break;
        case SettingsRow::DamageNumbers: val = set_.damageNumbers ? "ON" : "OFF"; break;
        case SettingsRow::DayNight: val = set_.dayNight ? "CYCLE" : "ALWAYS DAY"; break;
        case SettingsRow::Quality:  val = set_.quality == 0 ? "LOW" : set_.quality == 1 ? "MEDIUM" : "HIGH"; break;
        case SettingsRow::Fullscreen: val = set_.fullscreen ? "ON" : "OFF"; break;
        default: break;
        }
        if (v >= 0) {
            rect(SLIDER_X, y + 8, SLIDER_W, 8, col(0, 0, 0));
            rectGradH(SLIDER_X + 1, y + 9, (SLIDER_W - 2) * v, 6, col(255, 190, 90), col(255, 235, 150));
            circle(SLIDER_X + SLIDER_W * v, y + 12, 8, col(255, 255, 255));
            circle(SLIDER_X + SLIDER_W * v, y + 12, 5, col(255, 200, 100));
            text(SET_BOX.x + SET_BOX.w - 30, y + 6, fmt("%d%%", int(v * 100 + 0.5f)), 2, col(255, 235, 200), 2);
        } else {
            text(SET_BOX.x + SET_BOX.w - 34, y + 6, val, 2, val == "OFF" ? col(190, 120, 110) : col(150, 240, 170), 2);
        }
    }
    text(SET_BOX.x + SET_BOX.w / 2, SET_BOX.y + SET_BOX.h - 22, "UP/DOWN: SELECT   LEFT/RIGHT: CHANGE   ESC: BACK", 1, col(140, 146, 165), 1);
}

// =============================================================== screens ===

void Renderer::drawEndScreen(const Game& g, const HudState& hud, double t) {
    layout();
    float a = std::clamp(hud.endTimer / 0.8f, 0.f, 1.f);
    xf_ = {1, 0, 0};
    rect(0, 0, float(winW_), float(winH_), col(0, 0, 0, int(170 * a)));
    if (a < 1.f) { flush(); return; }

    setCenteredXf();
    const bool won = g.winner == hud.player;
    const Theme& wt = theme(g.winner);
    const float bw = 640, bh = 380, bx = (1140 - bw) / 2, by = (800 - bh) / 2;
    drawButtonBox(bx, by, bw, bh, col(16, 18, 28, 245), wt.glow);
    rectOutline(bx + 4, by + 4, bw - 8, bh - 8, withAlpha(wt.glow, 90));

    std::string title = hud.autoplay ? std::string(g.winner == Empire::Fire ? "FIRE" : "WATER") + " WINS" : (won ? "VICTORY" : "DEFEAT");
    text(570, by + 28, title, 8, won || hud.autoplay ? wt.glow : col(200, 200, 205), 1);
    text(570, by + 100, g.reason == EndReason::EmperorSlain
             ? fmt("THE %s EMPEROR HAS FALLEN", g.winner == Empire::Fire ? "WATER" : "FIRE")
             : fmt("THE %s CONQUERED THE WORLD", g.winner == Empire::Fire ? "FIRE EMPIRE" : "WATER EMPIRE"),
         2, col(235, 235, 240), 1);
    text(570, by + 140, fmt("BATTLE LASTED %s", clockStr(g.time).c_str()), 2, col(190, 195, 210), 1);
    text(bx + 60, by + 180, "FIRE EMPIRE", 2, FIRE_THEME.glow);
    text(bx + bw - 60, by + 180, "WATER EMPIRE", 2, WATER_THEME.glow, 2);
    const char* labels[4] = {"TERRITORY", "REGIONS", "KILLS", "ARMY LEFT"};
    for (int i = 0; i < 4; ++i) {
        float y = by + 210 + i * 26;
        std::string l, r;
        if (i == 0) { l = fmt("%.1f%%", g.tilePercent(Empire::Fire)); r = fmt("%.1f%%", g.tilePercent(Empire::Water)); }
        if (i == 1) { l = fmt("%d", g.regionCount(Empire::Fire)); r = fmt("%d", g.regionCount(Empire::Water)); }
        if (i == 2) { l = fmt("%d", g.sides[0].kills); r = fmt("%d", g.sides[1].kills); }
        if (i == 3) { l = fmt("%d", g.sides[0].units); r = fmt("%d", g.sides[1].units); }
        text(bx + 60, y, l, 2, col(240, 240, 245));
        text(570, y, labels[i], 2, col(140, 145, 160), 1);
        text(bx + bw - 60, y, r, 2, col(240, 240, 245), 2);
    }
    float blink = 0.6f + 0.4f * std::sin(float(t) * 4);
    text(570, by + bh - 42, "ENTER: MENU     R: REMATCH     ESC: QUIT", 2, col(255, 255, 255, int(255 * blink)), 1);
    flush();
}

void Renderer::drawMenu(const Game& preview, const MenuState& m, double t) {
    layout();
    now_ = t;
    flush();
    blend_ = Blend::Normal;
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren_, 4, 6, 12, 255);
    SDL_RenderClear(ren_);
    updateTerrain(preview, t);

    // a live battle drifts by in the background
    {
        const Camera keep = cam;
        const SDL_Rect keepRect = mapRect_;
        mapRect_ = {0, 0, winW_, winH_};
        cam.zoom = std::max(float(winW_), float(winH_)) / 1050.f;
        cam.center = {WORLD / 2 + std::sin(float(t) * 0.035f) * 330.f, WORLD / 2 + std::cos(float(t) * 0.024f) * 280.f};
        clampCamera();
        HudState dummy;
        dummy.autoplay = true;
        updateShake(t);
        drawWorld(preview, dummy, t);
        cam = keep;
        mapRect_ = keepRect;
    }
    xf_ = {1, 0, 0};
    rect(0, 0, float(winW_), float(winH_), col(6, 8, 16, 150));
    setCenteredXf();

    text(1140 / 2 + 4, 24, "EMPIRE WARS", 9, col(0, 0, 0, 160), 1, false);
    text(1140 / 2, 20, "EMPIRE WARS", 9, col(255, 235, 200), 1);
    text(570, 104, "EACH EMPIRE HAS AN EMPEROR AND FIVE LORDS, EACH RULING A REGION FROM HIS CASTLE.", 1, col(200, 205, 220), 1);
    text(570, 118, "KILL A LORD TO TAKE HIS WHOLE REGION. KILL THE EMPEROR OR OWN EVERYTHING TO WIN.", 1, col(200, 205, 220), 1);
    text(570, 134, "BOTH EMPIRES START WITH 50% OF THE LAND, SCATTERED AT RANDOM.", 1, col(150, 155, 175), 1);

    for (int e = 0; e < 2; ++e) {
        const Empire emp = static_cast<Empire>(e);
        const Theme& th = theme(emp);
        const MRect& r = e == 0 ? FIRE_PANEL : WATER_PANEL;
        const bool sel = m.selected == emp;
        const bool hov = m.hover == (e == 0 ? MenuBtn::Fire : MenuBtn::Water);
        SDL_Color fill = e == 0 ? col(60, 16, 10, hov || sel ? 238 : 208) : col(10, 28, 64, hov || sel ? 238 : 208);
        drawButtonBox(r.x, r.y, r.w, r.h, fill, withAlpha(th.glow, sel ? 255 : 110));
        if (sel) {
            rectOutline(r.x - 3, r.y - 3, r.w + 6, r.h + 6, th.glow, 2.f);
            rectOutline(r.x - 6, r.y - 6, r.w + 12, r.h + 12, withAlpha(th.glow, 110), 1.f);
        }
        float x = r.x + 24, y = r.y + 16;
        text(x, y, e == 0 ? "FIRE EMPIRE" : "WATER EMPIRE", 4, th.glow);
        if (sel) text(r.x + r.w - 20, y + 4, "< SELECTED >", 2, th.accent, 2);
        text(x, y + 40, e == 0 ? "BURN EVERYTHING. HIT HARD, DIE FAST." : "OUTLAST THEM. TOUGH, SLOWING, HEALING.", 2, col(230, 230, 235));
        text(x, y + 64, e == 0 ? "Units ignite enemies for extra damage." : "Units chill foes and priests heal allies.", 1, col(185, 190, 205));
        for (int i = 0; i < NUM_TYPES; ++i) {
            const UnitType ut = static_cast<UnitType>(i);
            const UnitStats& st = statsFor(emp, ut);
            float yy = y + 92 + i * 52.f;
            drawMenuUnitIcon(emp, ut, x + 24, yy + 22, t);
            text(x + 60, yy + 4, st.name, 2, col(240, 240, 245));
            if (st.cost > 0) text(r.x + r.w - 24, yy + 4, fmt("%dG", st.cost), 2, col(255, 215, 80), 2);
            text(x + 60, yy + 24, st.role, 1, col(190, 195, 210));
            text(x + 60, yy + 36, fmt("HP %d  DMG %.0f  RNG %d", int(st.hp), st.heal > 0 ? st.heal : st.damage, int(st.range)), 1, col(140, 146, 165));
        }
        text(x, r.y + r.h - 34, fmt("EMPEROR POWER: %s", abilityName(emp)), 2, th.accent);
        text(x, r.y + r.h - 16, e == 0 ? "A fiery blast that burns every enemy nearby." : "A tidal wave that hurts foes and heals your army.", 1, col(185, 190, 205));
    }

    text(570, 650, "DIFFICULTY", 1, col(150, 155, 175), 1);
    {
        const bool hl = m.hover == MenuBtn::DiffLeft, hr = m.hover == MenuBtn::DiffRight;
        drawButtonBox(DIFF_LEFT.x, DIFF_LEFT.y, DIFF_LEFT.w, DIFF_LEFT.h, hl ? col(60, 66, 90) : col(30, 34, 52), col(150, 155, 180));
        drawButtonBox(DIFF_RIGHT.x, DIFF_RIGHT.y, DIFF_RIGHT.w, DIFF_RIGHT.h, hr ? col(60, 66, 90) : col(30, 34, 52), col(150, 155, 180));
        text(DIFF_LEFT.x + 20, DIFF_LEFT.y + 12, "<", 2, col(255, 255, 255), 1);
        text(DIFF_RIGHT.x + 20, DIFF_RIGHT.y + 12, ">", 2, col(255, 255, 255), 1);
        text(570, 672, difficultyName(m.difficulty), 3, col(255, 235, 200), 1);
    }
    {
        const bool h = m.hover == MenuBtn::Start;
        const Theme& th = theme(m.selected);
        drawButtonBox(START_BTN.x, START_BTN.y, START_BTN.w, START_BTN.h, h ? withAlpha(th.body, 230) : withAlpha(th.body, 170), th.accent);
        text(START_BTN.x + START_BTN.w / 2, START_BTN.y + 17, "START BATTLE", 3, col(255, 255, 255), 1);
        const bool hs = m.hover == MenuBtn::Settings;
        drawButtonBox(SETTINGS_BTN.x, SETTINGS_BTN.y, SETTINGS_BTN.w, SETTINGS_BTN.h, hs ? col(60, 66, 90) : col(30, 34, 52), col(255, 220, 150));
        text(SETTINGS_BTN.x + SETTINGS_BTN.w / 2, SETTINGS_BTN.y + 19, "SETTINGS", 2, col(255, 255, 255), 1);
    }
    text(570, 787, "ARROWS/1/2: CHOOSE   UP/DOWN: DIFFICULTY   ENTER: START   S: SETTINGS   F: FULLSCREEN   ESC: QUIT", 1, col(130, 135, 155), 1);

    if (m.settingsOpen) drawSettingsPanel(m.settingsHover);
    flush();
}

} // namespace ew
