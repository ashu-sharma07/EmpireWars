#include "RenderInternal.hpp"
#include "Renderer.hpp"

namespace ew {

using namespace rd;

// Units are small upright figures seen from a slight angle: legs that step, a torso, a head and a
// weapon arm that swings. They mirror left/right with the direction they face.

void Renderer::drawUnit(const Unit& u, double t) {
    const UnitStats& st = u.stats();
    const bool bigStatic = isStatic(u.type);

    if (cam.zoom * st.radius < 3.4f && !bigStatic) {
        // far away: a simple coloured dot is all that can be seen anyway
        const Theme& th = theme(u.team);
        circle(u.pos.x, u.pos.y, st.radius + 1.2f, th.dark);
        circle(u.pos.x, u.pos.y, st.radius, u.flash > 0 ? col(255, 255, 255) : th.body);
        return;
    }
    drawUnitFull(u, t);

    const Theme& th = theme(u.team);
    const float r = st.radius;
    if (u.burn > 0) {
        setAdditive(true);
        glowDisc(u.pos.x, u.pos.y - r * 0.4f, r * 2.2f, col(255, 130, 30, 120));
        float fl = 0.7f + 0.3f * std::sin(float(t) * 20 + u.phase);
        circle(u.pos.x, u.pos.y - r * 0.9f, r * 0.5f * fl, col(255, 200, 90, 220));
        setAdditive(false);
    }
    if (u.slow > 0) {
        circleOutline(u.pos.x, u.pos.y + r * 0.6f, r * 1.3f, 1.4f, col(160, 225, 255, 200));
        for (int k = 0; k < 3; ++k) {
            float a = float(t) * 2.f + k * 2.1f + u.phase;
            circle(u.pos.x + std::cos(a) * r, u.pos.y + r * 0.6f + std::sin(a) * r * 0.4f, 1.1f, col(220, 245, 255, 220));
        }
    }

    if (u.id >= 0 && (u.hp < u.maxHp * 0.999f || bigStatic || isSelected(u.id))) {
        const bool emp = u.type == UnitType::Emperor;
        float w = emp ? 54.f : (bigStatic ? 40.f : 18.f), h = emp ? 6.f : (bigStatic ? 5.f : 3.f);
        float yoff = emp ? r + 27 : (bigStatic ? r + 21 : (u.type == UnitType::Mage ? r + 17 : r + 9));
        float x0 = u.pos.x - w / 2, y0 = u.pos.y - yoff;
        float fr = std::clamp(u.hp / u.maxHp, 0.f, 1.f);
        rect(x0 - 1, y0 - 1, w + 2, h + 2, col(0, 0, 0, 180));
        rect(x0, y0, w * fr, h, fr > 0.55f ? col(90, 220, 90) : fr > 0.25f ? col(240, 200, 60) : col(235, 70, 60));
    }
    (void)th;
}

void Renderer::drawUnitFull(const Unit& u, double t) {
    const Theme& th = theme(u.team);
    const UnitStats& st = u.stats();
    const bool fire = u.team == Empire::Fire;
    const float r = st.radius;
    const Vec2 f = u.face.normalized();
    const float sgn = f.x >= 0 ? 1.f : -1.f;
    const bool mv = u.moving;
    const float ph = u.phase * 10.f;
    const float stepA = mv ? std::sin(ph) : 0.f;
    const float bob = mv ? std::fabs(std::sin(ph)) * r * 0.14f : std::sin(u.phase * 2.2f) * r * 0.03f;
    const float swing = u.anim > 0 ? u.anim / 0.22f : 0.f;       // 1 -> 0 during an attack
    const float prog = swing > 0 ? 1.f - swing : -1.f;           // 0 -> 1 during an attack
    const float act = swing > 0 ? std::sin(prog * PI) : 0.f;
    const bool hit = u.flash > 0;
    const Vec2 feet{u.pos.x, u.pos.y + r * 0.72f};
    const Vec2 bc{u.pos.x, u.pos.y + r * 0.05f - bob};            // torso centre
    const Vec2 hand{bc.x + sgn * r * 0.9f, bc.y - r * 0.05f};
    const SDL_Color gold = col(255, 215, 60), silver = col(226, 228, 238);
    const SDL_Color skin = fire ? col(236, 180, 140) : col(206, 214, 230);
    const SDL_Color body = hit ? col(255, 255, 255) : th.body;
    const SDL_Color bodyLt = mix(body, col(255, 255, 255), 0.3f);
    const SDL_Color bodyDk = mix(body, th.dark, 0.5f);

    // ground shadow, inside a team-colour base ring (the one reliable team cue at any zoom)
    {
        const float rw = r * (u.type == UnitType::Titan ? 1.3f : 1.12f);
        ellipse(feet.x, feet.y + 0.4f, rw + 1.f, r * 0.46f + 0.8f, col(10, 12, 20, 150));
        ellipse(feet.x, feet.y + 0.4f, rw, r * 0.43f, withAlpha(th.glow, 200));
        ellipse(feet.x + 0.8f, feet.y + 0.8f, rw - 1.6f, r * 0.43f - 1.3f, col(14, 16, 26, 200));
    }

    // legs
    const bool legs = u.type != UnitType::Mage && u.type != UnitType::Emperor && u.type != UnitType::Lord;
    if (legs) {
        for (int s = -1; s <= 1; s += 2) {
            float lift = std::max(0.f, s * stepA) * r * 0.42f;
            float lw = u.type == UnitType::Titan ? 0.4f : 0.27f;
            ellipse(feet.x + s * r * 0.34f, feet.y - lift, r * lw, r * 0.2f, th.dark);
            ellipse(feet.x + s * r * 0.34f, feet.y - lift - r * 0.1f, r * lw * 0.9f, r * 0.2f, bodyDk);
        }
    }

    // ----------------------------------------------------- per type body ---
    switch (u.type) {
    // ------------------------------------------------------------ soldier
    case UnitType::Soldier: {
        // torso with a belt and shoulder pads
        ellipse(bc.x, bc.y, r * 0.84f, r * 0.9f, th.dark);
        ellipse(bc.x, bc.y, r * 0.76f, r * 0.82f, body);
        ellipse(bc.x - r * 0.18f, bc.y - r * 0.22f, r * 0.45f, r * 0.4f, withAlpha(bodyLt, 150));
        rect(bc.x - r * 0.72f, bc.y + r * 0.22f, r * 1.44f, r * 0.2f, fire ? col(120, 70, 30) : col(36, 70, 120));
        circle(bc.x, bc.y + r * 0.32f, r * 0.15f, gold);
        circle(bc.x - r * 0.75f, bc.y - r * 0.38f, r * 0.3f, bodyDk);
        circle(bc.x + r * 0.75f, bc.y - r * 0.38f, r * 0.3f, bodyDk);
        // head and helmet
        const Vec2 hd{bc.x + sgn * r * 0.04f, bc.y - r * 0.98f};
        circle(hd.x, hd.y, r * 0.5f + 0.8f, th.dark);
        circle(hd.x, hd.y, r * 0.5f, skin);
        if (fire) {
            tri({hd.x - r * 0.52f, hd.y + r * 0.1f}, {hd.x + r * 0.52f, hd.y + r * 0.1f}, {hd.x, hd.y - r * 0.75f}, col(160, 40, 24));
            rect(hd.x - r * 0.5f, hd.y - r * 0.12f, r, r * 0.18f, gold);
            float fl = 0.75f + 0.25f * std::sin(float(t) * 14 + u.phase);        // flame plume
            setAdditive(true);
            circle(hd.x - sgn * r * 0.1f, hd.y - r * 0.85f, r * 0.34f * fl, col(255, 150, 40, 210));
            circle(hd.x - sgn * r * 0.1f, hd.y - r * 0.85f, r * 0.17f * fl, col(255, 235, 150, 240));
            setAdditive(false);
        } else {
            circle(hd.x, hd.y - r * 0.12f, r * 0.55f, col(120, 160, 205));
            rect(hd.x - r * 0.5f, hd.y - r * 0.04f, r, r * 0.2f, col(210, 232, 250));
            tri({hd.x - r * 0.12f, hd.y - r * 0.55f}, {hd.x + r * 0.12f, hd.y - r * 0.55f}, {hd.x - sgn * r * 0.3f, hd.y - r * 1.2f}, th.accent);
        }
        circle(hd.x + sgn * r * 0.18f, hd.y + r * 0.05f, r * 0.07f, col(20, 20, 30));
        if (!fire) {   // round shield on the off hand
            const Vec2 sh{bc.x - sgn * r * 0.85f, bc.y + r * 0.1f};
            circle(sh.x, sh.y, r * 0.6f, col(36, 70, 120));
            circle(sh.x, sh.y, r * 0.5f, col(150, 190, 235));
            circle(sh.x, sh.y, r * 0.2f, silver);
        }
        // weapon arm
        float ang = -PI / 2 + sgn * (prog >= 0 ? -1.0f + 2.5f * prog : 0.45f);
        const float len = r * 1.95f;
        Vec2 tip = hand + polar(ang, len);
        circle(hand.x, hand.y, r * 0.24f, skin);
        if (fire) {
            line(hand - polar(ang, r * 0.2f), tip, r * 0.28f, col(236, 238, 246));
            line(hand + polar(ang, r * 0.3f) - perp(polar(ang, 1)) * r * 0.4f, hand + polar(ang, r * 0.3f) + perp(polar(ang, 1)) * r * 0.4f, r * 0.2f, gold);
            setAdditive(true);
            line(hand + polar(ang, r * 0.5f), tip, r * 0.14f, col(255, 150, 50, 230));
            glowDisc(tip.x, tip.y, r * 0.9f, col(255, 150, 50, 140));
            setAdditive(false);
        } else {
            line(hand - polar(ang, r * 0.2f), tip, r * 0.2f, col(200, 235, 255));
            Vec2 pd = perp(polar(ang, 1));
            line(tip - pd * r * 0.4f, tip + pd * r * 0.4f, r * 0.17f, col(220, 245, 255));
            for (int k = -1; k <= 1; ++k) line(tip + pd * (r * 0.4f * k), tip + pd * (r * 0.4f * k) + polar(ang, r * 0.6f), r * 0.15f, col(230, 248, 255));
        }
        if (prog >= 0) {   // slash trail
            float a0 = ang - sgn * 1.2f, a1 = ang;
            setAdditive(true);
            arc(hand.x, hand.y, len * 0.95f, r * 0.4f, std::min(a0, a1), std::max(a0, a1), col(fire ? 255 : 200, fire ? 210 : 235, fire ? 140 : 255, int(150 * swing)));
            setAdditive(false);
        }
        break;
    }
    // ------------------------------------------------------------- archer
    case UnitType::Archer: {
        // quiver behind, cloak, torso
        line({bc.x - sgn * r * 0.55f, bc.y - r * 0.7f}, {bc.x - sgn * r * 0.75f, bc.y + r * 0.2f}, r * 0.4f, col(96, 62, 34));
        for (int k = 0; k < 3; ++k) line({bc.x - sgn * (r * 0.5f + k * 1.0f), bc.y - r * 0.7f}, {bc.x - sgn * (r * 0.4f + k * 1.2f), bc.y - r * 1.05f}, 1.0f, th.accent);
        const SDL_Color cloak = fire ? col(120, 44, 26) : col(70, 110, 160);
        ellipse(bc.x, bc.y + r * 0.05f, r * 0.82f, r * 0.9f, th.dark);
        ellipse(bc.x, bc.y + r * 0.05f, r * 0.74f, r * 0.82f, hit ? col(255, 255, 255) : cloak);
        ellipse(bc.x + sgn * r * 0.08f, bc.y - r * 0.1f, r * 0.42f, r * 0.5f, body);
        ellipse(bc.x - r * 0.15f, bc.y - r * 0.28f, r * 0.34f, r * 0.3f, withAlpha(bodyLt, 130));
        rect(bc.x - r * 0.7f, bc.y + r * 0.3f, r * 1.4f, r * 0.14f, col(60, 40, 24));
        // hooded head
        const Vec2 hd{bc.x + sgn * r * 0.04f, bc.y - r * 0.96f};
        circle(hd.x, hd.y, r * 0.55f + 0.8f, th.dark);
        circle(hd.x, hd.y, r * 0.55f, hit ? col(255, 255, 255) : cloak);
        circle(hd.x + sgn * r * 0.12f, hd.y + r * 0.08f, r * 0.34f, skin);
        tri({hd.x - r * 0.5f, hd.y - r * 0.1f}, {hd.x + r * 0.5f, hd.y - r * 0.1f}, {hd.x - sgn * r * 0.15f, hd.y - r * 0.95f}, hit ? col(255, 255, 255) : cloak);
        circle(hd.x + sgn * r * 0.26f, hd.y + r * 0.06f, r * 0.06f, col(20, 20, 30));
        // bow held out in front, drawn when about to shoot
        const bool draw = u.cooldown < 0.35f;
        const float aim = std::atan2(f.y, f.x) * 0.35f + (sgn > 0 ? 0.f : PI * (1 - 0.35f));
        (void)aim;
        Vec2 bowC{bc.x + sgn * r * 1.15f, bc.y - r * 0.1f};
        const SDL_Color bowC1 = fire ? col(176, 112, 52) : col(190, 236, 255);
        Vec2 top{bowC.x, bowC.y - r * 1.1f}, bot{bowC.x, bowC.y + r * 1.1f}, mid{bowC.x + sgn * r * 0.55f, bowC.y};
        line(top, mid, r * 0.24f, bowC1);
        line(mid, bot, r * 0.24f, bowC1);
        Vec2 nock = draw ? Vec2{bowC.x - sgn * r * 0.5f, bowC.y} : Vec2{bowC.x, bowC.y};
        line(top, nock, r * 0.1f, col(240, 240, 240, 220));
        line(nock, bot, r * 0.1f, col(240, 240, 240, 220));
        circle(bc.x + sgn * r * 0.62f, bc.y - r * 0.05f, r * 0.2f, skin);
        if (draw || prog >= 0) {
            Vec2 a0 = nock, a1 = Vec2{bowC.x + sgn * r * 0.95f, bowC.y};
            line(a0, a1, r * 0.13f, fire ? col(255, 170, 70) : col(225, 245, 255));
            setAdditive(true);
            glowDisc(a1.x, a1.y, r * 0.9f, fire ? col(255, 130, 40, 150) : col(150, 215, 255, 150));
            setAdditive(false);
        }
        if (!fire) {   // frost crystals on the bow
            tri({top.x - 1, top.y}, {top.x + 1, top.y}, {top.x, top.y - r * 0.5f}, col(210, 240, 255));
            tri({bot.x - 1, bot.y}, {bot.x + 1, bot.y}, {bot.x, bot.y + r * 0.5f}, col(210, 240, 255));
        }
        break;
    }
    // --------------------------------------------------------------- mage
    case UnitType::Mage: {
        // flowing robe
        const SDL_Color robe = fire ? col(150, 36, 28) : col(230, 242, 252);
        const SDL_Color robeEdge = fire ? col(255, 190, 70) : col(80, 140, 210);
        float sway = mv ? std::sin(ph) * r * 0.1f : 0.f;
        quad({bc.x - r * 0.55f, bc.y - r * 0.7f}, {bc.x + r * 0.55f, bc.y - r * 0.7f}, {bc.x + r * 1.0f + sway, feet.y}, {bc.x - r * 1.0f + sway, feet.y}, th.dark);
        quad({bc.x - r * 0.46f, bc.y - r * 0.68f}, {bc.x + r * 0.46f, bc.y - r * 0.68f}, {bc.x + r * 0.9f + sway, feet.y - 0.6f}, {bc.x - r * 0.9f + sway, feet.y - 0.6f}, hit ? col(255, 255, 255) : (fire ? col(176, 44, 30) : robe));
        tri({bc.x - r * 0.2f, bc.y - r * 0.6f}, {bc.x + r * 0.2f, bc.y - r * 0.6f}, {bc.x + sway, feet.y - 0.6f}, withAlpha(robeEdge, 200));
        rect(bc.x - r * 0.52f, bc.y - r * 0.05f, r * 1.04f, r * 0.15f, robeEdge);
        if (!fire) {   // priest: white cross on the chest
            rect(bc.x - r * 0.07f, bc.y - r * 0.55f, r * 0.14f, r * 0.45f, col(80, 140, 210));
            rect(bc.x - r * 0.22f, bc.y - r * 0.42f, r * 0.44f, r * 0.14f, col(80, 140, 210));
        }
        // head
        const Vec2 hd{bc.x + sgn * r * 0.04f, bc.y - r * 0.98f};
        circle(hd.x, hd.y, r * 0.48f + 0.8f, th.dark);
        circle(hd.x, hd.y, r * 0.48f, skin);
        circle(hd.x + sgn * r * 0.18f, hd.y + r * 0.04f, r * 0.06f, col(20, 20, 30));
        if (fire) {   // pointed hat
            tri({hd.x - r * 0.85f, hd.y - r * 0.2f}, {hd.x + r * 0.85f, hd.y - r * 0.2f}, {hd.x + sgn * r * 0.2f, hd.y - r * 1.5f}, col(120, 24, 20));
            line({hd.x - r * 0.85f, hd.y - r * 0.2f}, {hd.x + r * 0.85f, hd.y - r * 0.2f}, r * 0.2f, gold);
        } else {      // hood and halo
            circle(hd.x, hd.y - r * 0.12f, r * 0.58f, robe);
            circle(hd.x + sgn * r * 0.1f, hd.y + r * 0.02f, r * 0.4f, skin);
            setAdditive(true);
            circleOutline(hd.x, hd.y - r * 1.0f, r * 0.5f, r * 0.14f, col(210, 245, 255, 220));
            glowDisc(hd.x, hd.y - r * 1.0f, r * 1.2f, col(150, 220, 255, 90));
            setAdditive(false);
        }
        // staff with a floating orb
        float lift = prog >= 0 ? act * r * 0.5f : 0.f;
        Vec2 sb{bc.x + sgn * r * 1.0f, feet.y}, st2{bc.x + sgn * r * 1.0f, bc.y - r * 1.5f - lift};
        line(sb, st2, r * 0.22f, col(120, 84, 50));
        circle(bc.x + sgn * r * 0.78f, bc.y + r * 0.0f, r * 0.2f, skin);
        float orb = r * (0.46f + 0.15f * act) + 0.5f * std::sin(float(t) * 6 + u.phase);
        Vec2 oc{st2.x, st2.y - r * 0.55f};
        setAdditive(true);
        glowDisc(oc.x, oc.y, orb * 3.f, fire ? col(255, 130, 30, 150) : col(110, 200, 255, 140));
        setAdditive(false);
        circle(oc.x, oc.y, orb, fire ? col(255, 190, 70) : col(190, 235, 255));
        circle(oc.x, oc.y, orb * 0.5f, fire ? col(255, 245, 190) : col(255, 255, 255));
        addLight(oc, r * 5.f, fire ? col(255, 150, 50, 150) : col(120, 200, 255, 130), 1.f);
        break;
    }
    // -------------------------------------------------------------- titan
    case UnitType::Titan: {
        // huge armoured body
        ellipse(bc.x, bc.y, r * 1.02f, r * 1.0f, th.dark);
        ellipse(bc.x, bc.y, r * 0.94f, r * 0.92f, body);
        for (int k = 0; k < 5; ++k) {   // plates
            float a = k * 1.256f + 0.4f;
            circle(bc.x + std::cos(a) * r * 0.5f, bc.y + std::sin(a) * r * 0.45f, r * 0.28f, bodyDk);
            circle(bc.x + std::cos(a) * r * 0.5f - 0.6f, bc.y + std::sin(a) * r * 0.45f - 0.6f, r * 0.16f, bodyLt);
        }
        // shoulders
        for (int s = -1; s <= 1; s += 2) {
            circle(bc.x + s * r * 0.98f, bc.y - r * 0.5f, r * 0.42f, th.dark);
            circle(bc.x + s * r * 0.98f, bc.y - r * 0.5f, r * 0.34f, bodyDk);
            for (int sp = -1; sp <= 1; ++sp) tri({bc.x + s * r * 0.98f + sp * r * 0.18f - 1.5f, bc.y - r * 0.74f}, {bc.x + s * r * 0.98f + sp * r * 0.18f + 1.5f, bc.y - r * 0.74f}, {bc.x + s * r * 0.98f + sp * r * 0.18f, bc.y - r * 1.05f}, th.dark);
        }
        const Vec2 hd{bc.x + sgn * r * 0.04f, bc.y - r * 0.9f};
        circle(hd.x, hd.y, r * 0.42f + 0.8f, th.dark);
        circle(hd.x, hd.y, r * 0.42f, fire ? col(86, 52, 46) : col(60, 110, 130));
        setAdditive(true);
        circle(hd.x - r * 0.15f, hd.y, r * 0.09f, fire ? col(255, 190, 60) : col(150, 240, 255));
        circle(hd.x + r * 0.15f, hd.y, r * 0.09f, fire ? col(255, 190, 60) : col(150, 240, 255));
        if (fire) {   // glowing lava cracks
            float pulse = 0.65f + 0.35f * std::sin(float(t) * 3 + u.phase);
            for (int k = 0; k < 4; ++k) {
                float a = k * 1.7f + 0.8f;
                line({bc.x + std::cos(a) * r * 0.1f, bc.y + std::sin(a) * r * 0.1f}, {bc.x + std::cos(a + 0.3f) * r * 0.8f, bc.y + std::sin(a + 0.3f) * r * 0.75f}, r * 0.1f, col(255, 120, 30, int(210 * pulse)));
            }
        }
        setAdditive(false);
        if (fire) {
            // great hammer: raised then slammed
            float ang = -PI / 2 + sgn * (prog >= 0 ? -0.9f + 2.2f * prog : 0.5f);
            Vec2 h0 = {bc.x + sgn * r * 1.0f, bc.y - r * 0.2f};
            Vec2 tip = h0 + polar(ang, r * 1.9f);
            line(h0, tip, r * 0.3f, col(124, 80, 44));
            Vec2 pd = perp(polar(ang, 1));
            quad(tip - pd * r * 0.75f - polar(ang, r * 0.45f), tip + pd * r * 0.75f - polar(ang, r * 0.45f), tip + pd * r * 0.75f + polar(ang, r * 0.45f), tip - pd * r * 0.75f + polar(ang, r * 0.45f), col(92, 92, 104));
            setAdditive(true);
            line(tip - pd * r * 0.55f, tip + pd * r * 0.55f, r * 0.14f, col(255, 150, 50, 200));
            setAdditive(false);
            circle(h0.x, h0.y, r * 0.26f, skin);
        } else {
            // tentacles with suckers
            float base = std::atan2(f.y, f.x);
            for (int k = -1; k <= 1; ++k) {
                float a = base + k * 0.8f;
                float w = std::sin(float(t) * 4 + k + u.phase) * 0.6f;
                Vec2 s0 = bc + polar(a, r * 0.8f);
                Vec2 m = s0 + polar(a + w, r * 0.9f);
                Vec2 e2 = m + polar(a - w, r * 0.9f + act * r * 0.6f);
                line(s0, m, r * 0.42f, th.accent);
                line(m, e2, r * 0.32f, mix(th.accent, th.glow, 0.5f));
                circle(e2.x, e2.y, r * 0.2f, col(255, 255, 255));
                circle(m.x, m.y, r * 0.1f, withAlpha(th.dark, 160));
            }
            setAdditive(true);
            glowDisc(bc.x, bc.y, r * 1.8f, col(90, 200, 255, 60));
            setAdditive(false);
        }
        break;
    }
    // ----------------------------------------------------- emperor / lord
    case UnitType::Emperor:
    case UnitType::Lord: {
        const bool emp = u.type == UnitType::Emperor;
        const float pulse = 0.5f + 0.5f * std::sin(float(t) * 3.f);
        if (emp) {
            setAdditive(true);
            glowDisc(u.pos.x, u.pos.y, r * 3.4f + 4 * pulse, withAlpha(th.glow, 90));
            setAdditive(false);
            circleOutline(u.pos.x, u.pos.y + r * 0.3f, r + 8, 2, withAlpha(th.glow, 160));
        } else {
            circleOutline(u.pos.x, u.pos.y + r * 0.3f, r + 5, 1.8f, withAlpha(th.accent, 190));
        }
        // flowing cape
        for (int i = 0; i < 4; ++i) {
            float k0 = i / 4.f, k1 = (i + 1) / 4.f;
            float w0 = std::sin(float(t) * 3.f + k0 * 3.f) * r * 0.2f * k0, w1 = std::sin(float(t) * 3.f + k1 * 3.f) * r * 0.2f * k1;
            float y0 = bc.y - r * 0.6f + k0 * (feet.y - bc.y + r * 0.6f), y1 = bc.y - r * 0.6f + k1 * (feet.y - bc.y + r * 0.6f);
            float hw0 = r * (0.7f + 0.5f * k0), hw1 = r * (0.7f + 0.5f * k1);
            quad({bc.x - hw0 + w0, y0}, {bc.x + hw0 + w0, y0}, {bc.x + hw1 + w1, y1}, {bc.x - hw1 + w1, y1}, i % 2 ? mix(th.dark, col(120, 0, 30), 0.4f) : mix(th.dark, col(150, 10, 40), 0.5f));
        }
        // armour torso
        ellipse(bc.x, bc.y, r * 0.82f, r * 0.88f, th.dark);
        ellipse(bc.x, bc.y, r * 0.74f, r * 0.8f, body);
        ellipse(bc.x - r * 0.2f, bc.y - r * 0.25f, r * 0.42f, r * 0.38f, withAlpha(bodyLt, 160));
        circle(bc.x, bc.y + r * 0.05f, r * 0.26f, emp ? gold : silver);
        circle(bc.x, bc.y + r * 0.05f, r * 0.13f, th.dark);
        rect(bc.x - r * 0.7f, bc.y + r * 0.32f, r * 1.4f, r * 0.16f, emp ? gold : silver);
        for (int s = -1; s <= 1; s += 2) {
            circle(bc.x + s * r * 0.82f, bc.y - r * 0.42f, r * 0.32f, th.dark);
            circle(bc.x + s * r * 0.82f, bc.y - r * 0.42f, r * 0.25f, emp ? gold : silver);
        }
        // head with crown
        const Vec2 hd{bc.x + sgn * r * 0.03f, bc.y - r * 1.0f};
        circle(hd.x, hd.y, r * 0.5f + 0.8f, th.dark);
        circle(hd.x, hd.y, r * 0.5f, skin);
        circle(hd.x + sgn * r * 0.18f, hd.y + r * 0.04f, r * 0.06f, col(20, 20, 30));
        const SDL_Color cr = emp ? gold : silver;
        int spikes = emp ? 5 : 3;
        for (int k = 0; k < spikes; ++k) {
            float bx = hd.x + (k - (spikes - 1) / 2.f) * r * (emp ? 0.22f : 0.3f);
            float h = (k == spikes / 2) ? 0.8f : 0.55f;
            tri({bx - r * 0.12f, hd.y - r * 0.38f}, {bx + r * 0.12f, hd.y - r * 0.38f}, {bx, hd.y - r * (0.38f + h)}, cr);
            if (emp) circle(bx, hd.y - r * (0.38f + h), r * 0.07f, col(255, 80, 80));
        }
        rect(hd.x - r * 0.5f, hd.y - r * 0.45f, r, r * 0.16f, cr);
        // sceptre / staff
        float ang = -PI / 2 + sgn * (prog >= 0 ? -0.6f + 1.4f * prog : 0.2f);
        Vec2 h0 = {bc.x + sgn * r * 1.0f, bc.y - r * 0.0f};
        Vec2 tip = h0 + polar(ang, r * (emp ? 1.9f : 1.6f));
        line(h0, tip, r * 0.2f, fire ? col(140, 70, 30) : col(170, 220, 250));
        circle(h0.x, h0.y, r * 0.22f, skin);
        float orb = r * (0.34f + 0.12f * act) + 0.4f * std::sin(float(t) * 6.f + u.phase);
        setAdditive(true);
        glowDisc(tip.x, tip.y, orb * 3.4f, withAlpha(th.glow, 160));
        setAdditive(false);
        circle(tip.x, tip.y, orb, fire ? col(255, 214, 100) : col(215, 245, 255));
        circle(tip.x, tip.y, orb * 0.5f, col(255, 255, 255));
        addLight(tip, r * (emp ? 6.f : 4.5f), withAlpha(th.glow, 170), 1.f);
        break;
    }
    }
}

// ============================================================ projectiles ==

void Renderer::drawProjectile(const Projectile& p) {
    const Vec2 dir = (p.aim - p.pos).normalized();
    const float s = (p.type == UnitType::Emperor) ? 1.7f : (p.type == UnitType::Lord ? 1.3f : 1.f);
    const Vec2 q = p.pos;
    const bool big = p.type != UnitType::Archer;
    if (p.team == Empire::Fire) {
        if (!big) {
            line(q - dir * 16, q, 2.2f, col(255, 120, 30, 160));
            line(q - dir * 7, q, 1.8f, col(255, 235, 130));
            tri(q + dir * 4, q + perp(dir) * 1.8f, q - perp(dir) * 1.8f, col(255, 250, 220));
            setAdditive(true);
            glowDisc(q.x, q.y, 11.f, col(255, 140, 40, 170));
            setAdditive(false);
        } else {
            setAdditive(true);
            glowDisc(q.x, q.y, 18 * s, col(255, 110, 20, 160));
            setAdditive(false);
            circle(q.x, q.y, 5.5f * s, col(255, 150, 30));
            circle(q.x, q.y, 3.2f * s, col(255, 240, 150));
            for (int k = 0; k < 3; ++k) {     // flame tail
                float o = (k + 1) * 4.5f * s;
                setAdditive(true);
                circle(q.x - dir.x * o, q.y - dir.y * o, (4.2f - k) * s, col(255, 130, 30, 140 - k * 35));
                setAdditive(false);
            }
        }
    } else {
        if (!big) {
            line(q - dir * 14, q, 2.4f, col(190, 235, 255, 200));
            line(q - dir * 6, q, 1.6f, col(255, 255, 255));
            tri(q + dir * 4.5f, q + perp(dir) * 2.f, q - perp(dir) * 2.f, col(225, 247, 255));
            setAdditive(true);
            glowDisc(q.x, q.y, 10.f, col(130, 210, 255, 170));
            setAdditive(false);
        } else {
            setAdditive(true);
            glowDisc(q.x, q.y, 15 * s, col(70, 160, 255, 170));
            setAdditive(false);
            circle(q.x, q.y, 4.4f * s, col(90, 190, 255));
            circle(q.x, q.y, 2.2f * s, col(255, 255, 255));
            for (int k = 0; k < 3; ++k) {
                float o = (k + 1) * 4.f * s;
                circleOutline(q.x - dir.x * o, q.y - dir.y * o, (3.4f - k * 0.7f) * s, 0.9f, col(190, 235, 255, 150 - k * 40));
            }
        }
    }
}

} // namespace ew
