// EmpireWars - computer opponent.
#pragma once
#include "Game.hpp"

namespace ew {

class AI {
public:
    AI(Empire team, Difficulty diff, uint32_t seed);
    void update(Game& g, float dt);

private:
    UnitType chooseUnit(const Game& g);
    int      chooseCastle(const Game& g, UnitType t);
    void     planOrders(Game& g);
    void     maybeUseAbility(Game& g);
    static float armyPower(const Game& g, Empire e);
    static float powerNear(const Game& g, Empire e, Vec2 p, float radius);

    Empire       team_;
    Difficulty   diff_;
    std::mt19937 rng_;
    float        buyTimer_ = 1.f, orderTimer_ = 3.f, abilityTimer_ = 1.f;
    UnitType     want_ = UnitType::Soldier;
    bool         haveWant_ = false;
    bool         attacking_ = false;
    int          target_ = -1;       // enemy region the AI is campaigning against
};

} // namespace ew
