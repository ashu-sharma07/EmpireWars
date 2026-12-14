#include "AI.hpp"

#include <algorithm>

namespace ew {

AI::AI(Empire team, Difficulty diff, uint32_t seed) : team_(team), diff_(diff), rng_(seed) {}

float AI::armyPower(const Game& g, Empire e) {
    float p = 0;
    for (const auto& u : g.units)
        if (u.alive && u.team == e && !isStatic(u.type))
            p += u.stats().cost * (u.hp / u.maxHp);
    return p;
}

float AI::powerNear(const Game& g, Empire e, Vec2 pos, float radius) {
    float p = 0;
    for (const auto& u : g.units)
        if (u.alive && u.team == e && !isStatic(u.type) && distSq(u.pos, pos) < radius * radius)
            p += u.stats().cost * (u.hp / u.maxHp);
    return p;
}

void AI::update(Game& g, float dt) {
    if (g.over) return;
    const float buyEvery   = diff_ == Difficulty::Easy ? 2.0f : diff_ == Difficulty::Normal ? 1.0f : 0.6f;
    const float orderEvery = diff_ == Difficulty::Easy ? 4.0f : diff_ == Difficulty::Normal ? 2.0f : 1.0f;

    buyTimer_ -= dt;
    if (buyTimer_ <= 0) {
        buyTimer_ = buyEvery;
        if (!haveWant_) { want_ = chooseUnit(g); haveWant_ = true; }
        int castle = chooseCastle(g, want_);
        if (castle >= 0 && g.buy(team_, want_, castle)) haveWant_ = false;
    }

    orderTimer_ -= dt;
    if (orderTimer_ <= 0) {
        orderTimer_ = orderEvery;
        planOrders(g);
    }

    abilityTimer_ -= dt;
    if (abilityTimer_ <= 0) {
        abilityTimer_ = 0.5f;
        maybeUseAbility(g);
    }
}

// Picks a unit mix that counters what the opponent is fielding.
UnitType AI::chooseUnit(const Game& g) {
    float w[NUM_BUYABLE] = {3.f, 3.f, 1.5f, 1.5f};
    int mine[NUM_BUYABLE] = {0, 0, 0, 0};
    int melee = 0, ranged = 0, army = 0;
    for (const auto& u : g.units) {
        if (!u.alive || isStatic(u.type)) continue;
        if (u.team == team_) {
            mine[static_cast<int>(u.type)]++;
            army++;
        } else if (u.stats().melee()) {
            melee++;
        } else {
            ranged++;
        }
    }
    if (melee > ranged * 1.5f + 2) { w[1] += 2.f; w[2] += 1.f; }       // answer melee rushes with range
    if (ranged > melee * 1.5f + 2) { w[0] += 2.f; w[3] += 1.f; }       // close in on archers and mages
    if (team_ == Empire::Water && mine[2] * 7 < army) w[2] += 3.f;     // keep a few healers around     // keep a few healers around
    if (g.sides[idx(team_)].gold > 500) w[3] += 2.f;                   // rich: buy heavy units

    float total = 0;
    for (float x : w) total += x;
    float r = std::uniform_real_distribution<float>(0.f, total)(rng_);
    for (int i = 0; i < NUM_BUYABLE; ++i) {
        if (r < w[i]) return static_cast<UnitType>(i);
        r -= w[i];
    }
    return UnitType::Soldier;
}

// Chooses which castle trains the next unit: threatened castles and the front line first.
int AI::chooseCastle(const Game& g, UnitType t) {
    int best = -1;
    float bestScore = -1e9f;
    for (const Region& r : g.regions) {
        if (!g.canBuy(team_, t, r.id)) continue;
        float score = std::uniform_real_distribution<float>(0.f, 0.8f)(rng_);
        int threat = 0;
        for (const auto& u : g.units)
            if (u.alive && u.team != team_ && !isStatic(u.type) && distSq(u.pos, r.pos) < 260.f * 260.f) ++threat;
        score += threat * 1.5f;
        if (r.capital) score += 0.8f;
        if (r.trait == Trait::Barracks) score += 0.9f;     // two lanes and a discount
        if (target_ >= 0) score -= dist(r.pos, g.regions[target_].pos) / 700.f;
        score -= float(r.queue.size());
        if (const Unit* l = g.lord(r.id); l && l->hp < l->maxHp * 0.6f) score += 1.f;
        if (score > bestScore) { bestScore = score; best = r.id; }
    }
    return best;
}

void AI::planOrders(Game& g) {
    const Side& me = g.sides[idx(team_)];
    const float mine = armyPower(g, team_);
    const float theirs = armyPower(g, opposite(team_));
    const float ratio = mine / (theirs + 60.f);
    const float rushRatio = diff_ == Difficulty::Easy ? 1.8f : diff_ == Difficulty::Normal ? 1.35f : 1.2f;

    // An empire at its unit cap gains nothing by waiting, so it attacks whatever the ratio is.
    const bool crowded = me.units + g.queued(team_) >= int(g.popCap(team_) * 0.85f);
    if (attacking_) {
        if ((ratio < 0.8f && !crowded) || me.units < 6) attacking_ = false;
    } else if ((me.units >= 14 && ratio > rushRatio) || crowded) {
        attacking_ = true;
    }

    // choose the enemy castle to campaign against: close, lightly defended, preferably not the capital yet
    Vec2 centre = g.regions[me.capital].pos;
    {
        Vec2 sum;
        int n = 0;
        for (const auto& u : g.units)
            if (u.alive && u.team == team_ && !isStatic(u.type)) { sum += u.pos; ++n; }
        if (n > 0) centre = sum / float(n);
    }
    float bestScore = 1e9f;
    target_ = -1;
    for (const Region& r : g.regions) {
        if (r.owner == team_) continue;
        float score = dist(centre, r.pos) / 250.f + powerNear(g, opposite(team_), r.pos, 250.f) / 150.f;
        if (const Unit* l = g.lord(r.id)) score += l->hp / l->maxHp;
        if (r.capital) score += ratio > 1.6f ? -1.5f : 3.f;
        switch (r.trait) {
        case Trait::GoldMine: score -= 1.0f; break;
        case Trait::Barracks: score -= 0.6f; break;
        case Trait::Shrine:   score -= 0.6f; break;
        case Trait::Forge:    score -= 0.7f; break;
        case Trait::Harbor:   score -= 0.3f; break;
        case Trait::Fortress: score += 0.5f; break;      // hard to take
        default: break;
        }
        if (score < bestScore) { bestScore = score; target_ = r.id; }
    }

    for (const Region& r : g.regions) {
        if (r.owner != team_) continue;
        int threat = 0;
        for (const auto& u : g.units)
            if (u.alive && u.team != team_ && !isStatic(u.type) && distSq(u.pos, r.pos) < 230.f * 230.f) ++threat;
        const Unit* l = g.lord(r.id);
        const bool lordHurt = l && l->hp < l->maxHp * 0.6f;

        if (threat >= 3 || (threat >= 1 && lordHurt)) {
            g.setOrder(team_, r.id, Order::Defend);
        } else if (attacking_ && target_ >= 0) {
            g.setAssault(team_, r.id, target_);
        } else {
            g.setOrder(team_, r.id, r.capital ? Order::Capture : Order::Defend);
        }
    }
}

void AI::maybeUseAbility(Game& g) {
    const Side& me = g.sides[idx(team_)];
    const Unit* home = g.emperor(team_);
    if (!home || me.abilityCd > 0) return;

    const float R = abilityRadius(team_);
    int enemies = 0, hurtAllies = 0;
    for (const auto& u : g.units) {
        if (!u.alive || u.id == home->id || dist(u.pos, home->pos) > R) continue;
        if (u.team != team_) ++enemies;
        else if (u.hp < u.maxHp * 0.6f) ++hurtAllies;
    }
    const int need = diff_ == Difficulty::Easy ? 6 : diff_ == Difficulty::Normal ? 4 : 3;
    bool use = enemies >= need;
    if (home->hp < home->maxHp * 0.4f && enemies >= 1) use = true;
    if (team_ == Empire::Water && hurtAllies >= 5 && enemies >= 2) use = true;
    if (use) g.useAbility(team_);
}

} // namespace ew
