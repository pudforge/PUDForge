// The units' small tools: the stack under a tile, the arrow keys' nudge, the Units list's search, Copy Position and
// the zone round a gold mine (PUDForgeEditor/unit_tools.*). The map view and the Units list panel only ask these.

#include "harness.hpp"

#include "../PUDForgeEditor/unit_tools.h"

#include <cstring>

TEST_GROUP("editor")

using pfwin::Editor;

namespace {

pf_map* blankMap(int w = 64, int h = 64) {
    pf_status status = PF_OK;
    pf_map* map = pf_map_create(w, h, PF_TILESET_FOREST, &status);
    CHECK(map != nullptr);
    return map;
}

int typeNamed(const char* name) {
    for (int t = 0; t < PF_UNIT_COUNT; ++t)
        if (const char* n = pf_unit_name(t); n && std::strcmp(n, name) == 0) return t;
    return -1;
}

int firstOfFlag(int bit) {
    for (int t = 0; t < PF_UNIT_COUNT; ++t)
        if ((pf_unit_flags(t) >> bit) & 1) return t;
    return -1;
}

}  // namespace

// A flier over a footman: the smaller box first, and of two the same size the one placed last; a second click goes
// round the stack and back to the first.
TEST(a_stack_is_picked_smallest_then_newest_and_a_click_goes_round_it) {
    pf_map* map = blankMap();
    const int footman = 0;
    const int flier = firstOfFlag(1);  // air
    const int farm = typeNamed("Town Hall");  // 4 x 4, over a flier's 2 x 2
    CHECK(flier >= 0 && farm >= 0);
    int fw = 1, fh = 1, aw = 1, ah = 1;
    pf_map_unit_footprint(map, farm, &fw, &fh);
    pf_map_unit_footprint(map, flier, &aw, &ah);
    CHECK(fw * fh > aw * ah);
    const int a = pf_map_add_unit(map, 10, 10, farm, 0, 1);
    const int b = pf_map_add_unit(map, 10, 10, flier, 0, 1);
    const int c = pf_map_add_unit(map, 11, 11, footman, 1, 1);
    CHECK(a >= 0 && b >= 0 && c >= 0);
    const std::vector<int> stack = pfe::unitsAt(map, 11, 11);
    CHECK_EQ(int(stack.size()), 3);
    // The footman and the flier before the farm; the farm is the biggest.
    CHECK_EQ(stack.back(), a);
    CHECK_EQ(pfe::nextInStack(map, 11, 11, stack[0]), stack[1]);
    CHECK_EQ(pfe::nextInStack(map, 11, 11, stack[2]), stack[0]);
    // One unit is no stack; a unit not in it has no next.
    CHECK_EQ(pfe::nextInStack(map, 40, 40, a), -1);
    CHECK_EQ(int(pfe::unitsAt(map, 40, 40).size()), 0);
    pf_map_free(map);
}

// A burst of arrow presses is one undo step; a pause, or another edit between, starts a new one. A move that does not
// fit is refused as a whole and changes nothing.
TEST(arrow_nudges_are_one_step_a_burst_and_refused_whole) {
    pf_map* map = blankMap();
    Editor ed(map);
    ed.SetMode(pfwin::Mode::kUnit);
    ed.placing_type = 0;
    const int u = ed.PlaceUnit(5, 5);
    CHECK(u >= 0);
    ed.SelectOnly(u);
    const int before = ed.HistoryCount();
    pfe::Nudger n;
    CHECK(n.nudge(ed, 1, 0, 1000));
    CHECK(n.nudge(ed, 1, 0, 1200));
    CHECK(n.nudge(ed, 0, 1, 1900));
    CHECK_EQ(ed.HistoryCount(), before + 1);
    pf_unit at{};
    CHECK(pf_map_unit(map, u, &at) == PF_OK);
    CHECK_EQ(int(at.x), 7);
    CHECK_EQ(int(at.y), 6);
    // After a pause: a step of its own.
    CHECK(n.nudge(ed, 1, 0, 1900 + pfe::kNudgeBurstMs + 1));
    CHECK_EQ(ed.HistoryCount(), before + 2);
    // An undo between presses: the next press is a new step, not a part of the undone one.
    CHECK(ed.Undo());
    ed.SelectOnly(u);  // (an undo drops the selection)
    CHECK(n.nudge(ed, 1, 0, 3000));
    CHECK_EQ(ed.HistoryPosition(), before + 2);
    // Off the map: refused, nothing moves, no step.
    CHECK(pf_map_unit(map, u, &at) == PF_OK);
    const int steps = ed.HistoryCount();
    CHECK(!n.nudge(ed, -100, 0, 9000));
    CHECK(!ed.last_refusal.empty());
    pf_unit still{};
    CHECK(pf_map_unit(map, u, &still) == PF_OK);
    CHECK_EQ(int(still.x), int(at.x));
    CHECK_EQ(ed.HistoryCount(), steps);
    pf_map_free(map);
}

// Every word must be in the unit's type or owner, whatever the case; no words: every unit, in the map's order.
TEST(units_list_search_takes_every_word_of_type_and_owner) {
    pf_map* map = blankMap();
    const int farm = typeNamed("Farm");
    const int a = pf_map_add_unit(map, 2, 2, 0, 0, 1);       // a footman, player 1
    const int b = pf_map_add_unit(map, 8, 8, farm, 1, 1);    // a farm, player 2
    const int c = pf_map_add_unit(map, 12, 12, 0, 1, 1);     // a footman, player 2
    CHECK(a >= 0 && b >= 0 && c >= 0);
    CHECK_EQ(int(pfe::unitsListRows(map, "").size()), 3);
    const std::string p2 = pfe::unitsListOwner(1);
    const std::vector<int> foot = pfe::unitsListRows(map, "  FOOT ");
    CHECK_EQ(int(foot.size()), 2);
    CHECK_EQ(foot[0], a);
    // A word of the owner's name with a word of the type's: only the unit with both.
    const std::string number = "2";
    CHECK(p2.find(number) != std::string::npos);
    const std::vector<int> both = pfe::unitsListRows(map, "footman " + number);
    CHECK_EQ(int(both.size()), 1);
    CHECK_EQ(both[0], c);
    CHECK_EQ(int(pfe::unitsListRows(map, "dragon").size()), 0);
    pf_map_free(map);
}

// One line a selected unit; with none, the tile asked about, or the unit standing there.
TEST(copy_position_is_a_line_a_unit_or_the_tile) {
    pf_map* map = blankMap();
    Editor ed(map);
    const int farm = typeNamed("Farm");
    const int a = pf_map_add_unit(map, 3, 4, 0, 0, 1);
    const int b = pf_map_add_unit(map, 20, 21, farm, 0, 1);
    CHECK(a >= 0 && b >= 0);
    CHECK(pfe::copyPositionText(ed, 30, 31) == "30, 31");
    CHECK(pfe::copyPositionText(ed, 21, 22) == "20, 21");  // on the farm: its place
    CHECK(pfe::copyPositionText(ed, -1, 5).empty());
    ed.SelectAll();
    CHECK(pfe::copyPositionText(ed, 30, 31) == "3, 4\n20, 21");
    pf_map_free(map);
}

// The zone is the mine grown by the clearance; a hall touching it is refused, one just outside is not.
TEST(mine_zone_matches_the_hall_refusal) {
    pf_map* map = blankMap();
    Editor ed(map);
    const int mine = firstOfFlag(22);
    const int hall = typeNamed("Town Hall");
    CHECK(mine >= 0 && hall >= 0);
    CHECK(pf_map_add_unit(map, 30, 30, mine, 15, 10) >= 0);
    const std::vector<pfwin::TileRect> z = pfe::mineZones(map);
    CHECK_EQ(int(z.size()), 1);
    const int clear = pf_mine_clearance_tiles();
    CHECK(clear > 0);
    CHECK_EQ(z[0].x, 30 - clear);
    int hw = 1, hh = 1;
    pf_map_unit_footprint(map, hall, &hw, &hh);
    // Its right edge on the zone's first column: refused. One tile further left: allowed.
    CHECK(!ed.PlacementRefusal(z[0].x - hw + 1, 30, hall).empty());
    CHECK(ed.PlacementRefusal(z[0].x - hw, 30, hall).empty());
    pf_map_free(map);
}
