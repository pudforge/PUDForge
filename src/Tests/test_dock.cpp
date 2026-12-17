// Where the panels go when they are dragged. The model is all of it: the window only draws what it says, so a drop
// that loses a panel or duplicates one is caught here, without a window.

#include "harness.hpp"

#include <algorithm>

#include "../PUDForgeEditor/dock_layout.h"
#include "../PUDForgeEditor/palette_state.h"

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

// ------------------------------------------------------------------ copies of a panel

TEST(copies_get_the_lowest_free_number_beside_their_original) {
    DockLayout d = fresh();
    CHECK(d.duplicate("terrain") == "terrain#2");
    CHECK(d.duplicate("terrain") == "terrain#3");
    // A copy of a copy is a copy of the original.
    CHECK(d.duplicate("terrain#2") == "terrain#4");
    CHECK(eachOnce(d));
    // A tab after the one it copies, and in front.
    const auto& g = d.left.groups[0].panels;
    CHECK(g[0] == "terrain" && g[1] == "terrain#3" && g[2] == "terrain#2" && g[3] == "terrain#4");
    CHECK_EQ(d.left.groups[0].selected, 3);
    CHECK_EQ(DockLayout::copyNumber("terrain#4"), 4);
    CHECK_EQ(DockLayout::copyNumber("terrain"), 1);
    CHECK(DockLayout::baseOf("units#12") == "units");
    // A number that is free again is used again.
    d.close("terrain#3");
    CHECK(d.duplicate("terrain") == "terrain#3");
}

TEST(copies_survive_save_and_load) {
    DockLayout d = fresh();
    d.duplicate("units");
    const std::string units3 = d.duplicate("units");
    d.move(units3, target(DockTarget::Kind::Float, DockSide::Left), 40, 50);
    DockLayout back = DockLayout::fromText(d.toText());
    back.normalize(kPanels, DockSide::Right, {"terrain", "units", "movement"});
    CHECK(back.toText() == d.toText());
    CHECK(back.isDocked("units#2"));
    CHECK(back.isFloating("units#3"));
    CHECK(eachOnce(back));
    // A copy of a panel that cannot be copied (or no longer exists) is dropped, never added.
    DockLayout other = DockLayout::fromText(d.toText());
    other.normalize(kPanels, DockSide::Right, {"terrain"});
    CHECK(!other.holds("units#2") && !other.holds("units#3"));
    CHECK(other.copies().empty());
}

TEST(closing_a_copy_removes_it_and_closing_the_original_hides_it) {
    DockLayout d = fresh();
    const std::string c = d.duplicate("movement");
    d.close(c);
    CHECK(!d.holds(c));
    CHECK(d.hidden.empty());
    d.close("movement");
    CHECK(d.isHidden("movement"));
    CHECK(eachOnce(d));
    // A hidden copy (an older layout) is not kept: closing it was for good.
    DockLayout old = DockLayout::fromText("L 300\nG 0 0 terrain\nR 280\nG 0 0 minimap\nH terrain#2\n");
    old.normalize(kPanels, DockSide::Right, {"terrain"});
    CHECK(!old.holds("terrain#2"));
}

TEST(a_floating_panel_docks_back_where_it_is_dropped) {
    DockLayout d = fresh();
    d.move("units", target(DockTarget::Kind::Float, DockSide::Left), 100, 200);
    // Dropped on the tabs of the right column's second group, first.
    d.move("units", target(DockTarget::Kind::Tab, DockSide::Right, 1, 0));
    CHECK(eachOnce(d));
    CHECK(!d.isFloating("units"));
    CHECK(d.right.groups[1].panels[0] == "units");
    CHECK_EQ(d.right.groups[1].selected, 0);
    // Above a group: a group of its own there.
    d.move("units", target(DockTarget::Kind::Float, DockSide::Left), 100, 200);
    d.move("units", target(DockTarget::Kind::Above, DockSide::Right, 0));
    CHECK(eachOnce(d));
    CHECK(d.right.groups[0].panels.size() == 1 && d.right.groups[0].panels[0] == "units");
}

TEST(a_floating_copy_floats_beside_its_original_and_keeps_being_collapsed) {
    DockLayout d = fresh();
    d.move("terrain", target(DockTarget::Kind::Float, DockSide::Left), 100, 200);
    d.floating[0].collapsed = true;
    const std::string c = d.duplicate("terrain");
    CHECK(d.isFloating(c));
    CHECK_EQ(d.floating[1].x, 132);
    CHECK(!d.floating[1].collapsed);
    const DockLayout back = DockLayout::fromText(d.toText());
    CHECK(back.floating[0].collapsed);
    CHECK(!back.floating[1].collapsed);
}

// ------------------------------------------------------------------ each palette panel's own state

namespace {
struct MapFixture {
    pf_map* map = nullptr;
    MapFixture() {
        pf_status status = PF_OK;
        map = pf_map_create(64, 64, PF_TILESET_FOREST, &status);
    }
    ~MapFixture() { pf_map_free(map); }
};
}  // namespace

TEST(the_panel_touched_last_drives_the_editor_and_the_others_keep_theirs) {
    MapFixture f;
    CHECK(f.map != nullptr);
    pfwin::Editor e(f.map);
    pfe::PaletteStates s;
    const int doc = 0;
    s.activate("terrain", &doc, e);
    e.brush_index = 5, e.brush_size = 4;
    s.sync(&doc, e);
    s.copy("terrain", "terrain#2", &doc, e);
    CHECK(s.activate("terrain#2", &doc, e));
    CHECK_EQ(e.brush_index, 5);  // a copy starts as its original was
    e.brush_index = 7, e.brush_size = 2;
    s.sync(&doc, e);
    s.activate("terrain", &doc, e);
    CHECK_EQ(e.brush_index, 5);
    CHECK_EQ(e.brush_size, 4);
    {
        // The copy shows its own pick for a moment, and the editor has the active one's again after.
        pfe::PaletteStates::Scope show(s, "terrain#2", &doc, &e);
        CHECK_EQ(e.brush_index, 7);
    }
    CHECK_EQ(e.brush_index, 5);
    CHECK(s.active(&doc) == "terrain");
}

TEST(touching_a_units_panel_takes_its_mode_tool_and_player) {
    MapFixture f;
    pfwin::Editor e(f.map);
    pfe::PaletteStates s;
    const int doc = 0;
    s.activate("units", &doc, e);
    e.placing_owner = 3, e.placing_type = 2;
    e.SetTool(pfwin::Tool::kPlace);
    s.sync(&doc, e);
    s.activate("terrain", &doc, e);
    CHECK(e.mode() == pfwin::Mode::kTerrain);
    s.copy("units", "units#2", &doc, e);
    s.activate("units#2", &doc, e);
    CHECK(e.mode() == pfwin::Mode::kUnit);
    CHECK(e.tool() == pfwin::Tool::kPlace);
    CHECK_EQ(e.placing_owner, 3);
    e.placing_owner = 5;
    s.sync(&doc, e);
    s.activate("units", &doc, e);
    CHECK_EQ(e.placing_owner, 3);
    // A mode change from a key goes to the panel of that mode used last, with its pick but the key's tool.
    e.SetTool(pfwin::Tool::kPaint);
    CHECK(s.modeChanged(&doc, e));
    CHECK(s.active(&doc) == "terrain");
    e.SetTool(pfwin::Tool::kErase);
    CHECK(s.modeChanged(&doc, e));
    CHECK(s.active(&doc) == "units");
    CHECK(e.tool() == pfwin::Tool::kErase);
    s.forgetPanel("units");
    CHECK(s.active(&doc).empty());
}

TEST(a_layout_from_before_the_locations_palette_gets_it_beside_the_others) {
  DockLayout d;
  d.left.groups = {{{"terrain", "units", "movement", "customTerrain"}, 3, 0}};
  d.right.groups = {{{"minimap"}, 0, 0}};
  d.normalize({"terrain", "units", "movement", "customTerrain", "minimap", "locations"}, DockSide::Right, {});
  CHECK(d.left.groups[0].panels == (std::vector<std::string>{"terrain", "units", "movement", "locations", "customTerrain"}));
  CHECK_EQ(d.left.groups[0].selected, 4);  // (still Custom Terrain)
}
