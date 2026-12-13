// The pathing overlay and the rush distance: where a footman can walk, which ground is one island, and the shortest
// walk between two start locations. The map view only draws these answers.

#include "harness.hpp"

#include "../PUDForgeEditor/pathing.h"

#include <cstring>

TEST_GROUP("pathing")

namespace {

pf_map* blank(int w = 64, int h = 64) {
    pf_status status = PF_OK;
    pf_map* map = pf_map_create(w, h, PF_TILESET_FOREST, &status);
    CHECK(map != nullptr);
    return map;
}

// Forest and rock: what stops a walker (SQ_LAND | SQ_UNPASSABLE).
constexpr int kBlocked = 0x0081;

int typeNamed(const char* name) {
    for (int t = 0; t < PF_UNIT_COUNT; ++t)
        if (const char* n = pf_unit_name(t); n && std::strcmp(n, name) == 0) return t;
    return -1;
}

int startLocationType() {
    for (int t = 0; t < PF_UNIT_COUNT; ++t)
        if (pf_unit_in_group(t, PF_GROUP_START_LOCATIONS)) return t;
    return -1;
}

}  // namespace

// On open ground a diagonal step costs what a straight one does, so a walk is as long as its longer side.
TEST(open_ground_is_walked_straight_and_diagonally_alike) {
    pf_map* map = blank();
    const pfe::GroundMap g = pfe::groundMap(map);
    CHECK_EQ(g.islands, 1);
    const pfe::Route r = pfe::groundRoute(g, 2, 2, 10, 5);
    CHECK(r.reachable);
    CHECK_EQ(r.steps, 8);
    CHECK_EQ(int(r.path.size()), 9);
    CHECK(r.path.front() == std::make_pair(2, 2));
    CHECK(r.path.back() == std::make_pair(10, 5));
    pf_map_free(map);
}

// A wall across the map makes two islands and no route; a gap in it makes one island and a route through the gap.
TEST(a_wall_splits_the_ground_and_a_gap_joins_it) {
    pf_map* map = blank();
    for (int y = 0; y < 64; ++y) CHECK_EQ(int(pf_map_set_movement(map, 32, y, kBlocked)), int(PF_OK));
    pfe::GroundMap g = pfe::groundMap(map);
    CHECK_EQ(g.islands, 2);
    CHECK(g.islandAt(10, 10) != g.islandAt(50, 10));
    CHECK(!pfe::groundRoute(g, 10, 10, 50, 10).reachable);

    CHECK_EQ(int(pf_map_set_movement(map, 32, 60, 0x0001)), int(PF_OK));
    g = pfe::groundMap(map);
    CHECK_EQ(g.islands, 1);
    const pfe::Route r = pfe::groundRoute(g, 10, 10, 50, 10);
    CHECK(r.reachable);
    // Down to the gap and back up: much longer than the 40 tiles straight across.
    CHECK(r.steps >= 2 * (60 - 10));
    CHECK(std::find(r.path.begin(), r.path.end(), std::make_pair(32, 60)) != r.path.end());
    pf_map_free(map);
}

// Two corners touching on a diagonal are a wall: a unit does not squeeze between them.
TEST(a_diagonal_line_of_rock_is_a_wall) {
    pf_map* map = blank(16, 16);
    for (int i = 0; i < 16; ++i) CHECK_EQ(int(pf_map_set_movement(map, i, 15 - i, kBlocked)), int(PF_OK));
    const pfe::GroundMap g = pfe::groundMap(map);
    CHECK_EQ(g.islands, 2);
    CHECK(!pfe::groundRoute(g, 0, 0, 15, 15).reachable);
    pf_map_free(map);
}

// A gold mine stays where it is, so it is walked round; a unit that walks is not in the way.
TEST(buildings_and_mines_block_and_walkers_do_not) {
    pf_map* map = blank();
    const int mine = typeNamed("Gold Mine"), peasant = typeNamed("Peasant");
    CHECK(mine >= 0 && peasant >= 0);
    CHECK(pf_map_add_unit(map, 20, 20, mine, 15, 10) >= 0);
    CHECK(pf_map_add_unit(map, 40, 40, peasant, 0, 1) >= 0);
    const pfe::GroundMap g = pfe::groundMap(map);
    CHECK(!g.walkable(20, 20));
    CHECK(!g.walkable(22, 22));
    CHECK(g.walkable(23, 23));
    CHECK(g.walkable(40, 40));
    // Through the mine's middle is not a way: the walk goes round it, one step longer than straight.
    const pfe::Route r = pfe::groundRoute(g, 19, 21, 23, 21);
    CHECK(r.reachable);
    CHECK(r.steps > 4);
    // From inside the mine (a start location under a town hall), the walk starts from the ground round it.
    CHECK(pfe::groundRoute(g, 21, 21, 30, 21).reachable);
    pf_map_free(map);
}

// Each two start locations, once, by player; the time follows the length.
TEST(rush_routes_join_each_two_start_locations) {
    pf_map* map = blank();
    const int start = startLocationType();
    CHECK(start >= 0);
    CHECK(pf_map_add_unit(map, 50, 50, start, 2, 0) >= 0);
    CHECK(pf_map_add_unit(map, 5, 5, start, 0, 0) >= 0);
    CHECK(pf_map_add_unit(map, 50, 5, start, 1, 0) >= 0);
    const std::vector<pfe::StartPoint> s = pfe::startPoints(map);
    CHECK_EQ(int(s.size()), 3);
    CHECK_EQ(s[0].player, 0);
    CHECK_EQ(s[2].player, 2);
    const pfe::GroundMap g = pfe::groundMap(map);
    const std::vector<pfe::Route> routes = pfe::rushRoutes(g, s);
    CHECK_EQ(int(routes.size()), 3);
    CHECK_EQ(routes[0].from, 0);
    CHECK_EQ(routes[0].to, 1);
    CHECK_EQ(routes[0].steps, 45);
    CHECK_EQ(routes[1].steps, 45);  // (5,5) to (50,50): all diagonal
    CHECK(pfe::walkSeconds(45) > pfe::walkSeconds(10));
    CHECK(pfe::walkSeconds(0) == 0.0);
    pf_map_free(map);
}

// The fixtures: every start location stands on ground, so each pair has an answer, reachable or not, and a reachable
// one walks only on ground.
TEST(fixture_routes_walk_only_on_ground) {
    const std::string path = ::pft::g_root + "/test/fixtures/skirmish-a.pud";
    pf_status st = PF_OK;
    pf_map* map = pf_map_open_file(path.c_str(), &st);
    if (!map) return ::pft::skip("no fixture");
    const pfe::GroundMap g = pfe::groundMap(map);
    const std::vector<pfe::StartPoint> s = pfe::startPoints(map);
    const std::vector<pfe::Route> routes = pfe::rushRoutes(g, s);
    CHECK_EQ(int(routes.size()), int(s.size() * (s.size() - 1) / 2));
    for (const pfe::Route& r : routes) {
        if (!r.reachable) continue;
        for (auto [x, y] : r.path) CHECK(g.walkable(x, y));
    }
    pf_map_free(map);
}
