// File > Surprise map: whatever the number, the map can be played and is fair.

#include "harness.hpp"

#include "../PUDForgeEditor/map_overview.h"
#include "../PUDForgeEditor/pathing.h"
#include "../PUDForgeEditor/surprise_map.h"

#include <algorithm>
#include <set>
#include <string>

TEST_GROUP("surprise")

TEST(every_surprise_is_a_map_to_play) {
    std::set<int> sizes, tilesets, players;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const pfe::SurpriseMap s = pfe::surpriseMap(seed);
        CHECK(s.map != nullptr);
        if (!s.map) continue;
        const pfe::MapOverview o = pfe::mapOverview(s.map);
        CHECK(o.ready());
        CHECK_EQ(o.errors + o.warnings, 0);
        CHECK_EQ(o.startsPlaced, s.players);
        for (const pfe::Route& w : pfe::rushRoutes(pfe::groundMap(s.map), pfe::startPoints(s.map))) CHECK(w.reachable);
        CHECK(std::string(pf_map_description(s.map)) == s.name);
        sizes.insert(pf_map_width(s.map)), tilesets.insert(pf_map_tileset(s.map)), players.insert(s.players);
        pf_map_free(s.map);
    }
    CHECK_EQ(int(sizes.size()), 3);
    CHECK_EQ(int(tilesets.size()), 4);
    CHECK_EQ(int(players.size()), 2);
}

TEST(a_seed_is_one_map) {
    const pfe::SurpriseMap a = pfe::surpriseMap(7), b = pfe::surpriseMap(7);
    CHECK(a.map && b.map && a.name == b.name);
    size_t n = 0, m = 0;
    pf_status st = PF_OK;
    uint8_t* x = pf_map_save(a.map, &n, &st);
    uint8_t* y = pf_map_save(b.map, &m, &st);
    CHECK(x && y && n == m && std::equal(x, x + n, y));
    pf_buffer_free(x), pf_buffer_free(y);
    pf_map_free(a.map), pf_map_free(b.map);
}
