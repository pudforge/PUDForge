// A map at a glance (the Inspector while nothing is selected): the players, the gold and what the map still needs.

#include "harness.hpp"

#include "../PUDForgeEditor/map_overview.h"

#include <cstring>

TEST_GROUP("overview")

namespace {

int typeNamed(const char* name) {
    for (int t = 0; t < PF_UNIT_COUNT; ++t)
        if (const char* n = pf_unit_name(t); n && std::strcmp(n, name) == 0) return t;
    return -1;
}

int startFor(const pf_map* map, int player) {
    return typeNamed(pf_map_race(map, player) == PF_RACE_ORC ? "Orc Start Location" : "Human Start Location");
}

pf_map* twoPlayers() {
    pf_status st = PF_OK;
    pf_map* map = pf_map_create(64, 64, PF_TILESET_FOREST, &st);
    CHECK(map != nullptr);
    for (int p = 0; p < 8; ++p) pf_map_set_owner(map, p, p < 2 ? PF_OWNER_HUMAN : PF_OWNER_NOBODY);
    return map;
}

const pfe::OverviewPlayer* slot(const pfe::MapOverview& o, int p) {
    for (const pfe::OverviewPlayer& s : o.players)
        if (s.slot == p) return &s;
    return nullptr;
}

}  // namespace

TEST(each_step_to_a_playable_map_is_done_by_what_it_asks_for) {
    pf_map* map = twoPlayers();
    pfe::MapOverview o = pfe::mapOverview(map);
    CHECK_EQ(int(o.players.size()), 2);
    CHECK(o.step(pfe::ReadyStep::Players));
    CHECK(!o.step(pfe::ReadyStep::Starts));
    CHECK(!o.step(pfe::ReadyStep::Gold));
    CHECK(!o.ready());
    CHECK(o.errors > 0);  // two players with nowhere to start: a step to do, not a fault
    CHECK_EQ(o.faults, 0);
    CHECK(o.step(pfe::ReadyStep::NoErrors));
    CHECK_EQ(o.stepsDone(), 2);

    CHECK(pf_map_add_unit(map, 10, 10, startFor(map, 0), 0, 0) >= 0);
    o = pfe::mapOverview(map);
    CHECK_EQ(o.startsPlaced, 1);
    CHECK_EQ(o.startsWanted, 2);
    CHECK(!o.step(pfe::ReadyStep::Starts));

    CHECK(pf_map_add_unit(map, 50, 50, startFor(map, 1), 1, 0) >= 0);
    const int mine = typeNamed("Gold Mine");
    CHECK(pf_map_add_unit(map, 16, 10, mine, 15, pf_unit_default_value(mine)) >= 0);
    o = pfe::mapOverview(map);
    CHECK(o.step(pfe::ReadyStep::Starts));
    CHECK_EQ(o.mines, 1);
    CHECK(o.gold > 0);
    CHECK(!o.step(pfe::ReadyStep::Gold));  // the second player has none in reach
    CHECK(slot(o, 0) && slot(o, 0)->goldInReach > 0);
    CHECK(slot(o, 1) && slot(o, 1)->goldInReach == 0);

    CHECK(pf_map_add_unit(map, 44, 50, mine, 15, pf_unit_default_value(mine)) >= 0);
    o = pfe::mapOverview(map);
    CHECK(o.ready());
    CHECK_EQ(o.errors, 0);
    pf_map_free(map);
}

// A unit where it cannot stand is a fault, and holds the map back by itself.
TEST(a_unit_on_the_wrong_ground_is_a_fault) {
    pf_map* map = twoPlayers();
    CHECK(pf_map_add_unit(map, 20, 20, typeNamed("Footman"), 0, 1) >= 0);
    for (int y = 12; y < 28; ++y)
        for (int x = 12; x < 28; ++x) pf_map_paint_terrain(map, x, y, PF_TERRAIN_WATER_DARK, 1);
    const pfe::MapOverview o = pfe::mapOverview(map);
    CHECK_EQ(o.faults, 1);
    CHECK(!o.step(pfe::ReadyStep::NoErrors));
    CHECK(slot(o, 0) && slot(o, 0)->errors == 2);  // that, and no start location
    pf_map_free(map);
}

// A rescue or passive slot is in play and may have no start location: the list does not ask for one.
TEST(a_passive_slot_is_listed_and_needs_no_start_location) {
    pf_map* map = twoPlayers();
    pf_map_set_owner(map, 4, PF_OWNER_RESCUE_PASSIVE);
    const pfe::MapOverview o = pfe::mapOverview(map);
    CHECK(slot(o, 4) != nullptr);
    CHECK(slot(o, 4) && !slot(o, 4)->needsStart);
    CHECK_EQ(o.startsWanted, 2);
    pf_map_free(map);
}

// Units of a slot that is not in play still show, so a stray unit is found.
TEST(a_slot_not_in_play_is_listed_while_it_owns_a_unit) {
    pf_map* map = twoPlayers();
    CHECK(slot(pfe::mapOverview(map), 6) == nullptr);
    CHECK(pf_map_add_unit(map, 20, 20, typeNamed("Footman"), 6, 1) >= 0);
    const pfe::MapOverview o = pfe::mapOverview(map);
    CHECK(slot(o, 6) && slot(o, 6)->units == 1);
    pf_map_free(map);
}

// The step's own command must finish it, and give Neutral, which is in play on most maps, no start location.
TEST(placing_start_locations_does_the_step_and_no_more) {
    pf_map* map = twoPlayers();
    pf_map_set_owner(map, 15, PF_OWNER_PASSIVE_COMPUTER);
    CHECK_EQ(pf_map_place_start_locations(map, PF_MIRROR_NONE), 2);
    CHECK(pfe::mapOverview(map).step(pfe::ReadyStep::Starts));
    CHECK_EQ(pf_map_place_start_locations(map, PF_MIRROR_NONE), 0);
    pf_map_free(map);
}

TEST(no_map_has_an_empty_overview) {
    const pfe::MapOverview o = pfe::mapOverview(nullptr);
    CHECK(o.players.empty());
    CHECK(!o.ready());
}
