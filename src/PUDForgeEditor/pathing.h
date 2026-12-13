#pragma once
// Where a ground unit can walk, and how far one base is from another on foot: the pathing overlay and the rush
// distance (StarDraft's path_overlay.inc and Rush Distance, for Warcraft II's square grid). Window-free, so the rules
// are tested (src/Tests/test_pathing.cpp); the map view draws the answer.
//
// The ground is what a footman may stand on (the core's placement rule for the terrain and the movement layer) less
// the tiles under buildings, gold mines and oil patches: those stay where they are, where a unit in the way moves.
// A unit steps to any of its eight neighbours, and a diagonal step takes as long as a straight one, as in the game;
// it does not cut a corner between two tiles it could not stand on.

#include <cstdint>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfe {

struct GroundMap {
    int width = 0, height = 0;
    std::vector<uint8_t> walk;  // 1: a footman can stand there
    // The walkable areas a unit cannot leave on foot, numbered from 1; 0 under what is not walkable.
    std::vector<int> island;
    int islands = 0;
    bool walkable(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height && walk[size_t(y) * size_t(width) + size_t(x)]; }
    int islandAt(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height ? island[size_t(y) * size_t(width) + size_t(x)] : 0; }
};
GroundMap groundMap(const pf_map* map);

struct StartPoint {
    int player = 0, x = 0, y = 0;
};
// The start locations, one a player (the first when a map holds two), by player.
std::vector<StartPoint> startPoints(const pf_map* map);

struct Route {
    int from = 0, to = 0;  // indices into the start points
    bool reachable = false;
    int steps = 0;  // tiles walked
    std::vector<std::pair<int, int>> path;  // the tiles, from the first start to the second
};
// The shortest walk between each two start locations (from < to), in the order of the start points.
std::vector<Route> rushRoutes(const GroundMap& ground, const std::vector<StartPoint>& starts);
// The shortest walk between two tiles; not reachable when either is not on the ground or they are on two islands.
// A start location under a building starts from the ground round it.
Route groundRoute(const GroundMap& ground, int x0, int y0, int x1, int y1);

// About how long a footman or a grunt takes to walk `steps` tiles at the game's Normal speed, in seconds.
double walkSeconds(int steps);

}  // namespace pfe
