// Immersive mode's ear: what an edit changed, found by comparing the map with the copy of the frame before. The sounds
// and particles are the program's; which edit happened, and that a map read anew is not one, is decided here.

#include "harness.hpp"

#include "../PUDForgeEditor/Editor.hpp"
#include "../PUDForgeEditor/edit_watch.h"

TEST_GROUP("immersive")

using pfe::EditChanges;
using pfe::EditWatch;
using pfe::Ground;
using pfe::MapCopy;

namespace {

pf_map* blank() {
    pf_status status = PF_OK;
    pf_map* map = pf_map_create(64, 64, PF_TILESET_FOREST, &status);
    CHECK(map != nullptr);
    return map;
}

MapCopy copyOf(const pf_map* map) {
    MapCopy c;
    c.take(map);
    return c;
}

EditChanges after(pf_map* map, void (*edit)(pf_map*)) {
    const MapCopy before = copyOf(map);
    edit(map);
    return pfe::compareMaps(before, copyOf(map));
}

}  // namespace

TEST(nothing_changed_is_no_edit) {
    pf_map* map = blank();
    const EditChanges c = pfe::compareMaps(copyOf(map), copyOf(map));
    CHECK(c.empty());
    CHECK(c.ground == Ground::None);
    pf_map_free(map);
}

TEST(painted_water_is_heard_as_water_not_the_shore_round_it) {
    pf_map* map = blank();
    const EditChanges c = after(map, [](pf_map* m) { pf_map_paint_terrain(m, 32, 32, PF_TERRAIN_WATER_LIGHT, 4); });
    CHECK(!c.tiles.empty());
    CHECK(c.ground == Ground::Water);
    // The middle is water; the edge it made is shore.
    bool middle = false, shore = false;
    for (const EditChanges::Tile& t : c.tiles) {
        if (t.x == 32 && t.y == 32) middle = t.ground == Ground::Water;
        if (t.ground == Ground::Coast) shore = true;
        CHECK_EQ(int(t.tile), pf_map_tile_at(map, t.x, t.y));
    }
    CHECK(middle);
    CHECK(shore);
    CHECK(c.placed.empty() && c.removed.empty());
    pf_map_free(map);
}

TEST(each_terrain_is_heard_as_its_own_kind) {
    struct Case {
        int terrain;
        Ground ground;
    };
    for (const Case k : {Case{PF_TERRAIN_FOREST, Ground::Forest}, Case{PF_TERRAIN_MOUNTAIN, Ground::Rock},
                         Case{PF_TERRAIN_GROUND_DARK, Ground::Land}}) {
        pf_map* map = blank();
        const MapCopy before = copyOf(map);
        pf_map_paint_terrain(map, 20, 20, k.terrain, 3);
        const EditChanges c = pfe::compareMaps(before, copyOf(map));
        CHECK(!c.tiles.empty());
        CHECK_EQ(int(c.ground), int(k.ground));
        pf_map_free(map);
    }
    CHECK(pfe::groundOfTerrain(PF_TERRAIN_WALL_ORC) == Ground::Wall);
    CHECK(pfe::groundOfTerrain(PF_TERRAIN_COAST_DARK) == Ground::Coast);
    CHECK(pfe::groundOfTerrain(PF_TERRAIN_UNKNOWN) == Ground::None);
}

TEST(a_placed_unit_and_a_removed_one_are_told_apart) {
    pf_map* map = blank();
    EditChanges c = after(map, [](pf_map* m) { pf_map_add_unit(m, 10, 12, 0, 1, 1); });
    CHECK_EQ(c.placed.size(), size_t(1));
    CHECK(c.removed.empty() && c.tiles.empty());
    CHECK_EQ(int(c.placed[0].x), 10);
    CHECK_EQ(int(c.placed[0].y), 12);
    c = after(map, [](pf_map* m) { pf_map_remove_unit(m, 0); });
    CHECK(c.placed.empty());
    CHECK_EQ(c.removed.size(), size_t(1));
    CHECK_EQ(int(c.removed[0].type), 0);
    pf_map_free(map);
}

TEST(a_moved_or_given_away_unit_is_no_placement) {
    pf_map* map = blank();
    pf_map_add_unit(map, 10, 12, 0, 1, 1);
    pf_map_add_unit(map, 30, 30, 0x3a, 2, 1);  // a farm
    // Moved: gone from one place, the same type and owner at another.
    EditChanges c = after(map, [](pf_map* m) {
        pf_map_remove_unit(m, 0);
        pf_map_add_unit(m, 14, 12, 0, 1, 1);
    });
    CHECK(c.empty());
    // Given to another player, where it stands.
    c = after(map, [](pf_map* m) { pf_map_set_unit_owner(m, 0, 3); });
    CHECK(c.empty());
    // A second footman beside the first is a placement, though one of its kind was there.
    c = after(map, [](pf_map* m) { pf_map_add_unit(m, 20, 20, 0, 1, 1); });
    CHECK_EQ(c.placed.size(), size_t(1));
    pf_map_free(map);
}

TEST(maps_of_two_sizes_are_no_edit) {
    pf_map* map = blank();
    pf_status status = PF_OK;
    pf_map* big = pf_map_create(96, 96, PF_TILESET_FOREST, &status);
    CHECK(pfe::compareMaps(copyOf(map), copyOf(big)).empty());
    pf_map_free(big);
    pf_map_free(map);
}

TEST(the_watch_hears_edits_and_not_a_map_read_anew) {
    pf_map* map = blank();
    pfwin::Editor ed(map);
    EditWatch w;
    // The first look only takes the copy.
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    ed.Checkpoint("Paint");
    pf_map_paint_terrain(map, 20, 20, PF_TERRAIN_FOREST, 3);
    // Not looked at until the revision says the map changed.
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    ed.MarkMapChanged();
    const EditChanges painted = w.look(&ed, map, ed.revision(), ed.load_mark());
    CHECK(!painted.tiles.empty());
    CHECK(painted.ground == Ground::Forest);
    // Once: the next frame has nothing new.
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    // An undo puts the trees back to grass: no feedback, and a new copy.
    CHECK(ed.Undo());
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    CHECK(ed.Redo());
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    // Another tab's map is only copied.
    pf_map* other = blank();
    pfwin::Editor second(other);
    pf_map_add_unit(other, 5, 5, 0, 1, 1);
    second.MarkMapChanged();
    CHECK(w.look(&second, other, second.revision(), second.load_mark()).empty());
    // And back: the first map's copy is taken again, so what changed while it was not shown is not heard.
    pf_map_add_unit(map, 5, 5, 0, 1, 1);
    ed.MarkMapChanged();
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    // A unit placed now is.
    pf_map_add_unit(map, 9, 9, 0, 1, 1);
    ed.MarkMapChanged();
    CHECK_EQ(w.look(&ed, map, ed.revision(), ed.load_mark()).placed.size(), size_t(1));
    // Forgotten: the next look is a copy again.
    w.forget();
    pf_map_add_unit(map, 12, 9, 0, 1, 1);
    ed.MarkMapChanged();
    CHECK(w.look(&ed, map, ed.revision(), ed.load_mark()).empty());
    CHECK(w.look(&ed, nullptr, 0, 0).empty());
    pf_map_free(other);
    pf_map_free(map);
}
