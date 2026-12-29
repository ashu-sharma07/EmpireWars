// Headless AI-vs-AI simulation used for balance tests and regression fingerprints.
// usage: sim START COUNT      prints one line per game:
//   R seed winner(0 fire,1 water,-1 none) seconds reason fire% armyFire armyWater regionsFire regionsWater kills
#include "Game.hpp"
#include "AI.hpp"
#include <cstdio>
#include <cstdlib>
using namespace ew;
int main(int argc, char** argv) {
    int start = argc > 1 ? atoi(argv[1]) : 1, n = argc > 2 ? atoi(argv[2]) : 10;
    float dt = getenv("DT") ? atof(getenv("DT")) : 1.f / 60.f;
    float cap = getenv("CAP") ? atof(getenv("CAP")) : 2400.f;
    for (int s = start; s < start + n; ++s) {
        Game g(s, false);
        AI a(Empire::Fire, Difficulty::Normal, s * 3 + 1), b(Empire::Water, Difficulty::Normal, s * 5 + 2);
        while (!g.over && g.time < cap) { a.update(g, dt); b.update(g, dt); g.update(dt); }
        printf("R %d %d %.0f %d %.1f %d %d %d %d %d\n", s, g.over ? (int)g.winner : -1, g.time, (int)g.reason, g.tilePercent(Empire::Fire),
               g.sides[0].units, g.sides[1].units, g.regionCount(Empire::Fire), g.regionCount(Empire::Water), g.sides[0].kills + g.sides[1].kills);
    }
}
