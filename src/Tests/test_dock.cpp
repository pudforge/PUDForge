// Where the panels go when they are dragged. The model is all of it: the window only draws what it says, so a drop
// that loses a panel or duplicates one is caught here, without a window.

#include "harness.hpp"

#include <algorithm>

#include "../PUDForgeEditor/dock_layout.h"

TEST_GROUP("dock")

using pfe::DockLayout;
using pfe::DockSide;
using pfe::DockTarget;

namespace {

const std::vector<std::string> kPanels = {"terrain", "units", "movement", "minimap", "inspector", "log"};

// Every known panel exactly once, docked, floating or hidden.
bool eachOnce(const DockLayout& d) {
    for (const std::string& p : kPanels) {
        int n = 0;
        for (const auto* c : {&d.left, &d.right})
            for (const auto& g : c->groups) n += int(std::count(g.panels.begin(), g.panels.end(), p));
        for (const auto& f : d.floating) n += f.panel == p;
        n += int(std::count(d.hidden.begin(), d.hidden.end(), p));
        if (n != 1) return false;
    }
    return true;
}

DockTarget target(DockTarget::Kind k, DockSide s, int group = 0, int index = -1) {
    DockTarget t;
    t.kind = k, t.side = s, t.group = group, t.index = index;
    return t;
}

DockLayout fresh() {
    DockLayout d = DockLayout::defaults();
    d.normalize(kPanels);
    return d;
}

}  // namespace

TEST(the_defaults_hold_every_panel_once) { CHECK(eachOnce(fresh())); }

TEST(a_tab_dropped_on_another_group_joins_it_and_is_shown) {
    DockLayout d = fresh();
    d.move("minimap", target(DockTarget::Kind::Tab, DockSide::Left, 0, 1));
    CHECK(eachOnce(d));
    CHECK(d.left.groups[0].panels[1] == "minimap");
    CHECK_EQ(d.left.groups[0].selected, 1);
    // Its old group held only it, so the group went.
    CHECK_EQ(int(d.right.groups.size()), 1);
}

TEST(a_drop_on_its_own_lone_group_changes_nothing) {
    DockLayout d = fresh();
    const std::string before = d.toText();
    d.move("minimap", target(DockTarget::Kind::Above, DockSide::Right, 0));
    CHECK(d.toText() == before);
}

TEST(reordering_within_a_group_lands_where_it_was_dropped) {
    DockLayout d = fresh();
    // terrain, units, movement: terrain dropped after movement (index 3 before it leaves).
    d.move("terrain", target(DockTarget::Kind::Tab, DockSide::Left, 0, 3));
    CHECK(eachOnce(d));
    CHECK(d.left.groups[0].panels.back() == "terrain");
}

TEST(below_a_later_group_counts_the_groups_before_the_panel_left) {
    DockLayout d = fresh();
    // The right column is minimap, then inspector/log. Minimap below inspector: the minimap's group goes, so the
    // target index moves up with it.
    d.move("minimap", target(DockTarget::Kind::Below, DockSide::Right, 1));
    CHECK(eachOnce(d));
    CHECK_EQ(int(d.right.groups.size()), 2);
    CHECK(d.right.groups[1].panels[0] == "minimap");
}

TEST(floating_and_docking_again_keeps_it_once) {
    DockLayout d = fresh();
    d.move("units", target(DockTarget::Kind::Float, DockSide::Left), 100, 200);
    CHECK(eachOnce(d));
    CHECK(d.isFloating("units"));
    CHECK(d.floating[0].home == DockSide::Left);
    d.move("units", target(DockTarget::Kind::Column, DockSide::Right));
    CHECK(eachOnce(d));
    CHECK(!d.isFloating("units"));
    CHECK(d.right.groups.back().panels[0] == "units");
}

TEST(hidden_panels_come_back) {
    DockLayout d = fresh();
    d.hide("log");
    CHECK(eachOnce(d));
    CHECK(d.isHidden("log"));
    d.show("log");
    CHECK(eachOnce(d));
    CHECK(d.isDocked("log"));
}

TEST(the_text_reads_back_the_same) {
    DockLayout d = fresh();
    d.move("units", target(DockTarget::Kind::Float, DockSide::Left), 10, 20);
    d.hide("log");
    d.left.width = 333;
    const DockLayout back = DockLayout::fromText(d.toText());
    CHECK(back.toText() == d.toText());
}

TEST(a_layout_from_another_version_is_made_whole) {
    // A panel this version does not know goes; one the text does not name is added.
    DockLayout d = DockLayout::fromText("L 250\nG 0 0 terrain,gone\nR 250\nG 0 0 minimap,minimap\n");
    d.normalize(kPanels);
    CHECK(eachOnce(d));
    CHECK(!d.isDocked("gone"));
}

TEST(text_that_is_not_a_layout_gives_the_defaults) {
    CHECK(DockLayout::fromText("{not a layout}").toText() == DockLayout::defaults().toText());
}
