// Custom terrain: the files (names, text, folders) and the Editor's two map-sized tools that came with it, the stamp
// brush that places custom terrain and the on-map resize. All window-free.

#include "harness.hpp"

#include <chrono>
#include <filesystem>

#include "../PUDForgeEditor/Editor.hpp"
#include "../PUDForgeEditor/custom_terrain.h"

TEST_GROUP("custom_terrain")

using pfwin::Editor;
namespace fs = std::filesystem;

namespace {

pf_map* blank(int side = 64) {
  pf_status status = PF_OK;
  pf_map* map = pf_map_create(side, side, PF_TILESET_FOREST, &status);
  CHECK(map != nullptr);
  return map;
}

// A folder of its own under the system's temporary folder, removed when the test ends.
struct TempRoot {
  fs::path dir;
  TempRoot() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / ("pf_custom_terrain_" + std::to_string(static_cast<long long>(stamp)));
    fs::create_directories(dir);
  }
  ~TempRoot() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

pfe::CustomTerrain sample(const std::string& name) {
  pfe::CustomTerrain t;
  t.name = name;
  t.tileset = 0;
  t.width = 3, t.height = 2;
  t.tiles = {10, 11, 0, 12, 13, 14};
  t.mask = {1, 1, 0, 1, 1, 1};
  t.created = 1792310400;
  return t;
}

int water() { return pf_solid_tile(PF_TERRAIN_WATER_LIGHT, 0); }

}  // namespace

// ------------------------------------------------------------------ the files

TEST(names_follow_stardrafts_rules) {
  std::string why;
  CHECK(pfe::customTerrainNameOk("Coast_Bay-Left 2", why));
  CHECK(!pfe::customTerrainNameOk("", why));
  CHECK(!pfe::customTerrainNameOk(" Bay", why));
  CHECK(!pfe::customTerrainNameOk("Bay ", why));
  CHECK(!pfe::customTerrainNameOk("a/b", why));
  CHECK(!pfe::customTerrainNameOk("dot.dot", why));
  CHECK(pfe::customTerrainNameOk(std::string(64, 'a'), why));
  CHECK(!pfe::customTerrainNameOk(std::string(65, 'a'), why));
  CHECK(pfe::customTerrainNameOk("Br\xC3\xBC" "cke", why));  // a letter outside ASCII
}

TEST(file_names_escape_and_ignore_case) {
  CHECK(pfe::customTerrainFileName("Coast Bay") == "coast%20bay");
  // A device name would open the device, not a file.
  CHECK(pfe::customTerrainFileName("CON") == "%43on");
  CHECK(pfe::customTerrainFileName("com1") == "%43om1");
  CHECK(pfe::customTerrainFileName("Console") == "console");
  CHECK(pfe::customTerrainSameName("Bridge", "BRIDGE"));
  CHECK(!pfe::customTerrainSameName("Bridge", "Bridges"));
  CHECK(pfe::customTerrainNameFromFile("coast%20bay") == "coast bay");
}

TEST(the_text_reads_back_the_same) {
  const pfe::CustomTerrain t = sample("Coast_Bay");
  const std::string text = pfe::customTerrainText(t);
  CHECK(text.find("\"mask\": \"110111\"") != std::string::npos);
  CHECK(text.find("\"tileset\": \"Forest\"") != std::string::npos);
  CHECK(text.find("\"version\": 1") != std::string::npos);
  pfe::CustomTerrain back;
  std::string error;
  CHECK(pfe::parseCustomTerrain("pasted from chat:\n```\n" + text + "```\n", back, error));
  CHECK(back.name == t.name);
  CHECK(back.tiles == std::vector<uint16_t>({10, 11, 0, 12, 13, 14}));
  CHECK(back.mask == t.mask);
  CHECK_EQ(back.created, t.created);
  CHECK_EQ(back.count(), 5);
}

TEST(a_whole_rectangle_has_no_mask_field) {
  pfe::CustomTerrain t = sample("Full");
  t.mask.assign(6, 1);
  CHECK(pfe::customTerrainText(t).find("mask") == std::string::npos);
  pfe::CustomTerrain back;
  std::string error;
  CHECK(pfe::parseCustomTerrain(pfe::customTerrainText(t), back, error));
  CHECK_EQ(back.count(), 6);
}

TEST(text_that_is_not_custom_terrain_is_refused) {
  pfe::CustomTerrain out;
  std::string error;
  CHECK(!pfe::parseCustomTerrain("hello", out, error));
  CHECK(!pfe::parseCustomTerrain("{\"version\": 1, \"name\": \"A\", \"tileset\": \"Jungle\", \"width\": 1, \"height\": 1, \"tiles\": [1]}", out, error));
  CHECK(!pfe::parseCustomTerrain("{\"version\": 1, \"name\": \"A\", \"tileset\": \"Winter\", \"width\": 2, \"height\": 1, \"tiles\": [1]}", out, error));
  CHECK(pfe::parseCustomTerrain("{\"version\": 2, \"name\": \"A\", \"tileset\": \"winter\", \"width\": 1, \"height\": 1, \"tiles\": [1]}", out, error));
  CHECK_EQ(out.tileset, 1);
}

TEST(files_are_listed_found_renamed_and_deleted) {
  TempRoot root;
  std::string error;
  pfe::CustomTerrain a = sample("Coast_Bay_Left"), b = sample("Ford");
  b.folder = "Rivers";
  b.created = a.created + 10;
  CHECK(pfe::writeCustomTerrain(root.dir, a, error));
  CHECK(pfe::writeCustomTerrain(root.dir, b, error));
  CHECK(a.file.extension() == ".pfterrain");
  CHECK(a.file.parent_path().filename() == "Forest");
  CHECK(b.file.parent_path().filename() == "Rivers");

  std::vector<pfe::CustomTerrain> all = pfe::listCustomTerrain(root.dir, 0);
  CHECK_EQ(int(all.size()), 2);
  CHECK(all[0].name == "Coast_Bay_Left");
  CHECK(all[1].folder == "Rivers");
  CHECK(pfe::listCustomTerrain(root.dir, 1).empty());  // another tileset's folder

  pfe::sortCustomTerrain(all, true);
  CHECK(all[0].name == "Ford");

  // A name is there once per tileset, in any folder and in any case.
  pfe::CustomTerrain found;
  CHECK(pfe::findCustomTerrain(root.dir, 0, "FORD", found));
  CHECK(found.folder == "Rivers");

  CHECK(!pfe::renameCustomTerrain(root.dir, a, "ford", error));
  CHECK(pfe::renameCustomTerrain(root.dir, a, "Coast_Cove", error));
  CHECK(!pfe::findCustomTerrain(root.dir, 0, "Coast_Bay_Left", found));
  CHECK(pfe::findCustomTerrain(root.dir, 0, "Coast_Cove", found));

  // A folder with something in it stays.
  CHECK(!pfe::removeCustomTerrainFolder(root.dir, 0, "Rivers", error));
  CHECK(pfe::deleteCustomTerrain(b, error));
  CHECK(pfe::removeCustomTerrainFolder(root.dir, 0, "Rivers", error));
  CHECK(pfe::makeCustomTerrainFolder(root.dir, 0, "Bridges", error));
  CHECK(pfe::customTerrainFolders(root.dir, 0) == std::vector<std::string>({"Bridges"}));
  CHECK(!pfe::makeCustomTerrainFolder(root.dir, 0, "a.b", error));
}

TEST(groups_come_from_the_folder_and_the_name) {
  pfe::CustomTerrain t = sample("Coast_Bay_Left");
  CHECK(pfe::customTerrainGroup(t) == "Coast/Bay");
  t.folder = "Sea";
  CHECK(pfe::customTerrainGroup(t) == "Sea/Coast/Bay");
  t.name = "Ford";
  CHECK(pfe::customTerrainGroup(t) == "Sea");
}

// ------------------------------------------------------------------ the stamp brush

TEST(a_stamp_lays_its_tiles_and_leaves_its_holes) {
  pf_map* map = blank();
  Editor ed(map);
  const int w = water();
  // An L: three tiles, a hole at the top right.
  for (int y = 10; y < 12; y++)
    for (int x = 10; x < 12; x++) pf_map_set_tile(map, x, y, w);
  ed.SelectTerrain(10, 10, 1, 2);
  ed.SelectTerrain(11, 11, 1, 1, Editor::Pick::kAdd);
  Editor::StampBrush s;
  CHECK(ed.CaptureTerrainSelection(s));
  CHECK_EQ(s.w, 2);
  CHECK_EQ(s.h, 2);
  CHECK(!s.has(1, 0));

  const int before = pf_map_tile_at(map, 41, 40);
  ed.fit_pasted_edges = false;
  ed.ArmStamp(s);
  CHECK(ed.stamping());
  const int steps = ed.HistoryCount();
  CHECK(ed.PlaceStampAt(40, 40));
  CHECK_EQ(pf_map_tile_at(map, 40, 40), w);
  CHECK_EQ(pf_map_tile_at(map, 41, 41), w);
  CHECK_EQ(pf_map_tile_at(map, 41, 40), before);  // the hole keeps the map's
  CHECK_EQ(ed.HistoryCount(), steps + 1);
  CHECK(ed.HistoryName(ed.HistoryCount() - 1) == "Place Custom Terrain");
  CHECK(ed.Undo());
  CHECK(pf_map_tile_at(map, 40, 40) != w);

  // Any tool put in hand puts the stamp down.
  ed.SetTool(pfwin::Tool::kRect);
  CHECK(!ed.stamping());
  pf_map_free(map);
}

TEST(blending_keeps_the_stamps_own_tiles) {
  pf_map* map = blank();
  Editor ed(map);
  Editor::StampBrush s;
  s.w = s.h = 3;
  s.tiles.assign(9, uint16_t(water()));
  s.mask.assign(9, 1);
  ed.fit_pasted_edges = true;
  ed.ArmStamp(s);
  CHECK(ed.PlaceStampAt(20, 20));
  for (int y = 20; y < 23; y++)
    for (int x = 20; x < 23; x++) CHECK_EQ(pf_map_tile_at(map, x, y), water());
  pf_map_free(map);
}

TEST(a_drag_lays_a_row_as_one_step) {
  pf_map* map = blank();
  Editor ed(map);
  Editor::StampBrush s;
  s.w = s.h = 2;
  s.tiles.assign(4, uint16_t(water()));
  s.mask.assign(4, 1);
  ed.fit_pasted_edges = false;
  ed.ArmStamp(s);
  const int steps = ed.HistoryCount();
  ed.BeginStampRun();
  CHECK(ed.PlaceStampAt(10, 10));
  CHECK(!ed.PlaceStampAt(11, 10));  // overlaps the last: skipped
  CHECK(ed.PlaceStampAt(12, 10));
  CHECK(ed.PlaceStampAt(14, 11));
  ed.EndStampRun();
  CHECK_EQ(ed.stamp_run_placed(), 3);
  CHECK_EQ(ed.HistoryCount(), steps + 1);
  CHECK_EQ(pf_map_tile_at(map, 15, 12), water());
  pf_map_free(map);
}

TEST(a_stamp_off_the_map_is_cut_or_refused) {
  pf_map* map = blank(32);
  Editor ed(map);
  Editor::StampBrush s;
  s.w = s.h = 4;
  s.tiles.assign(16, uint16_t(water()));
  s.mask.assign(16, 1);
  ed.fit_pasted_edges = false;
  ed.ArmStamp(s);
  CHECK(ed.PlaceStampAt(30, -2));
  CHECK_EQ(pf_map_tile_at(map, 31, 1), water());
  const int steps = ed.HistoryCount();
  CHECK(!ed.PlaceStampAt(40, 40));
  CHECK_EQ(ed.HistoryCount(), steps);  // nothing landed, no step
  pf_map_free(map);
}

TEST(a_stamp_removes_the_units_it_strands) {
  pf_map* map = blank();
  Editor ed(map);
  ed.placing_type = 0;  // footman
  CHECK(ed.PlaceUnit(30, 30) >= 0);
  Editor::StampBrush s;
  s.w = s.h = 3;
  s.tiles.assign(9, uint16_t(water()));
  s.mask.assign(9, 1);
  ed.fit_pasted_edges = false;
  ed.ArmStamp(s);
  ed.BeginStampRun();
  CHECK(ed.PlaceStampAt(29, 29));
  CHECK_EQ(ed.EndStampRun(), 1);
  CHECK_EQ(pf_map_unit_count(map), 0);
  pf_map_free(map);
}

// ------------------------------------------------------------------ the resize tool

TEST(resize_frames_snap_to_the_games_sizes) {
  using H = Editor::ResizeHandle;
  const Editor::ResizeFrame start{0, 0, 64};
  CHECK_EQ(Editor::SnapMapSize(70), 64);
  CHECK_EQ(Editor::SnapMapSize(90), 96);
  CHECK_EQ(Editor::SnapMapSize(500), 128);
  CHECK_EQ(Editor::SnapMapSize(1), 32);

  Editor::ResizeFrame f = Editor::DragResizeFrame(start, H::kRight, 40, 0, 64, 64);
  CHECK(f == (Editor::ResizeFrame{0, 0, 96}));
  // The left side moves, the right stays.
  f = Editor::DragResizeFrame(start, H::kLeft, -30, 0, 64, 64);
  CHECK(f == (Editor::ResizeFrame{-32, 0, 96}));
  f = Editor::DragResizeFrame(start, H::kTopLeft, 20, 25, 64, 64);
  CHECK(f == (Editor::ResizeFrame{32, 32, 32}));
  f = Editor::DragResizeFrame(start, H::kTopRight, 64, -10, 64, 64);
  CHECK(f == (Editor::ResizeFrame{0, -64, 128}));
  // A move keeps one tile of the map inside.
  f = Editor::DragResizeFrame(start, H::kMove, 100, -100, 64, 64);
  CHECK(f == (Editor::ResizeFrame{63, -63, 64}));
}

TEST(the_readout_names_each_side) {
  CHECK(Editor::ResizeReadout({-16, 0, 96}, 64, 64) == "96 x 96, +16 left, +16 right, +32 bottom");
  CHECK(Editor::ResizeReadout({8, 8, 32}, 64, 64) == "32 x 32, -8 left, -8 top, -24 right, -24 bottom");
  CHECK(Editor::ResizeReadout({0, 0, 64}, 64, 64) == "64 x 64");
}

TEST(resizing_moves_the_content_and_is_one_step) {
  pf_map* map = blank();
  Editor ed(map);
  ed.placing_type = 0;
  CHECK(ed.PlaceUnit(2, 2) >= 0);
  CHECK(ed.PlaceUnit(40, 40) >= 0);
  pf_map_set_tile(map, 40, 41, water());
  ed.SelectTerrain(0, 0, 4, 4);

  // Crop to the bottom right 32: the first footman is outside.
  const Editor::ResizeFrame crop{32, 32, 32};
  CHECK_EQ(ed.UnitsLostByResize(crop), 1);
  const int steps = ed.HistoryCount();
  CHECK_EQ(ed.ResizeMap(crop), 1);
  CHECK_EQ(pf_map_width(map), 32);
  CHECK_EQ(pf_map_tile_at(map, 8, 9), water());
  pf_unit u{};
  CHECK(pf_map_unit(map, 0, &u) == PF_OK);
  CHECK_EQ(int(u.x), 8);
  CHECK(ed.terrain_selection().empty());
  CHECK_EQ(ed.HistoryCount(), steps + 1);
  CHECK(ed.HistoryName(ed.HistoryCount() - 1) == "Resize Map");

  // The same size again changes nothing and takes no step.
  CHECK_EQ(ed.ResizeMap({0, 0, 32}), -1);
  CHECK_EQ(ed.HistoryCount(), steps + 1);

  CHECK(ed.Undo());
  CHECK_EQ(pf_map_width(map), 64);
  CHECK_EQ(pf_map_unit_count(map), 2);

  // Growing on the left puts the content further right.
  CHECK_EQ(ed.ResizeMap({-32, 0, 96}), 0);
  CHECK_EQ(pf_map_tile_at(map, 72, 41), water());
  pf_map_free(map);
}
