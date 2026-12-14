// What the Win32 client did that the new program keeps without a window: its settings brought over on the first run
// (PUDForgeEditor/win32_settings), the headless --render and --tilesheet (PUDForgeEditor/render_cli), and the
// translation lookup new text goes through (PUDForgeEditor/ui_text.h). The registry is never read here: the values
// are made up, as the app's reader would hand them over.

#include "harness.hpp"

#include <cstring>
#include <map>

#include "../PUDForgeEditor/render_cli.h"
#include "../PUDForgeEditor/ui_text.h"
#include "../PUDForgeEditor/win32_settings.h"

TEST_GROUP("cli")

#define CHECK_SAME(a, b) CHECK((a) == (b))

namespace {

using Kind = pfe::Win32Value::Kind;

pfe::Win32Value number(const char* key, const char* name, uint32_t v) {
  pfe::Win32Value x;
  x.key = key, x.name = name, x.kind = Kind::Number, x.number = v;
  return x;
}
pfe::Win32Value text(const char* key, const char* name, const char* v) {
  pfe::Win32Value x;
  x.key = key, x.name = name, x.kind = Kind::Text, x.text = v;
  return x;
}

std::map<std::string, pfe::Settings::Value> imported(const std::vector<pfe::Win32Value>& values) {
  std::map<std::string, pfe::Settings::Value> m;
  for (const auto& [name, value] : pfe::win32SettingsImport(values)) m[name] = value;
  return m;
}

int64_t num(const std::map<std::string, pfe::Settings::Value>& m, const std::string& name) {
  const auto it = m.find(name);
  return it != m.end() && std::holds_alternative<int64_t>(it->second) ? std::get<int64_t>(it->second) : -999;
}

// A WINDOWPLACEMENT as the Win32 client stored it.
pfe::Win32Value placement(int32_t l, int32_t t, int32_t r, int32_t b, uint32_t show) {
  pfe::Win32Value x;
  x.key = "Settings", x.name = "Placement", x.kind = Kind::Bytes;
  const int32_t words[11] = {44, 0, int32_t(show), -1, -1, -1, -1, l, t, r, b};
  x.bytes.resize(44);
  std::memcpy(x.bytes.data(), words, 44);
  return x;
}

std::vector<std::string> args(std::initializer_list<const char*> a) { return {a.begin(), a.end()}; }

}  // namespace

TEST(no_registry_values_import_nothing) { CHECK(pfe::win32SettingsImport({}).empty()); }

TEST(the_game_folder_and_the_recent_maps_come_over_in_order) {
  const auto m = imported({text("", "GamePath", "D:\\Games\\War2Combat\\Data"), text("Recent", "File1", "C:\\maps\\b.pud"),
                           text("Recent", "File0", "C:\\maps\\a.pud"), text("Recent", "File2", ""), text("Recent", "Other", "x"),
                           text("Recent", "File10", "C:\\maps\\eleventh.pud")});
  CHECK_SAME(std::get<std::string>(m.at("Game/Path")), std::string("D:\\Games\\War2Combat\\Data"));
  const auto& recent = std::get<std::vector<std::string>>(m.at("Recent"));
  CHECK_SAME(recent.size(), size_t(2));
  CHECK_SAME(recent[0], std::string("C:\\maps\\a.pud"));
  CHECK_SAME(recent[1], std::string("C:\\maps\\b.pud"));
}

TEST(editor_options_and_view_settings_get_their_new_names) {
  const auto m = imported({number("Settings", "BrushSize", 3), number("Settings", "AllowStacked", 1), number("Settings", "UnitArt", 1),
                           number("Settings", "VaryFacing", 0), number("Settings", "UnitSounds", 1), number("Settings", "Water", 0),
                           number("Settings", "HdArtTilePx", 96), number("Settings", "TerrainColumns", 7),
                           number("Settings", "LeftDock", 300), number("Settings", "SetupSeen", 1)});
  CHECK_EQ(num(m, "Editor/BrushSize"), 3);
  CHECK_EQ(num(m, "Editor/AllowStacked"), 1);
  CHECK_EQ(num(m, "View/UnitArt"), 1);
  CHECK_EQ(num(m, "View/VaryFacing"), 0);
  CHECK_EQ(num(m, "View/UnitSounds"), 1);
  CHECK_EQ(num(m, "View/AnimateWater"), 0);
  // The new program has one Remastered size.
  CHECK_EQ(num(m, "View/RemasteredArt"), 64);
  CHECK(!m.count("Editor/HdArtTilePx"));
  // The dock layout and the palettes' column counts have nothing to become.
  CHECK(!m.count("TerrainColumns") && !m.count("LeftDock") && !m.count("SetupSeen"));
  // Setup seen without a game folder: the new program must still ask for the game.
  CHECK(!m.count("Game/SetupSeen"));
  CHECK_SAME(m.size(), size_t(7));
}

TEST(a_chosen_game_skips_the_first_run_question) {
  const auto m = imported({text("", "GamePath", "D:\\Games\\War2Combat"), number("Settings", "SetupSeen", 1)});
  CHECK_EQ(num(m, "Game/SetupSeen"), 1);
}

TEST(a_value_of_the_wrong_kind_or_key_is_left_out) {
  const auto m = imported({text("Settings", "BrushSize", "3"), number("", "GamePath", 1), number("Recent", "File0", 1),
                           number("Elsewhere", "Grid", 1)});
  CHECK(m.empty());
}

TEST(the_two_bars_are_one_switch_shown_if_either_was) {
  CHECK_EQ(num(imported({number("Settings", "ShowToolbar", 0), number("Settings", "ShowStatus", 1)}), "View/Bars"), 1);
  CHECK_EQ(num(imported({number("Settings", "ShowToolbar", 0), number("Settings", "ShowStatus", 0)}), "View/Bars"), 0);
  CHECK_EQ(num(imported({number("Settings", "ShowToolbar", 1)}), "View/Bars"), 1);
  CHECK_EQ(num(imported({number("Settings", "CheckUpdates", 0)}), "Update/Check"), 0);
  CHECK(!imported({number("Settings", "ShowDocks", 0)}).count("View/Bars"));
}

TEST(the_window_placement_becomes_the_normal_rectangle) {
  auto m = imported({placement(100, 50, 1300, 850, 3)});
  CHECK_EQ(num(m, "Window/X"), 100);
  CHECK_EQ(num(m, "Window/Y"), 50);
  CHECK_EQ(num(m, "Window/Width"), 1200);
  CHECK_EQ(num(m, "Window/Height"), 800);
  CHECK_EQ(num(m, "Window/Maximized"), 1);
  CHECK_EQ(num(imported({placement(-1800, 20, -200, 900, 1)}), "Window/X"), -1800);
  CHECK_EQ(num(imported({placement(-1800, 20, -200, 900, 1)}), "Window/Maximized"), 0);
  // An empty rectangle, or a blob of another size, is no placement.
  CHECK(imported({placement(10, 10, 10, 500, 1)}).empty());
  pfe::Win32Value shortBlob = placement(0, 0, 800, 600, 1);
  shortBlob.bytes.resize(40);
  CHECK(imported({shortBlob}).empty());
}

// ---------------------------------------------------------------- --render

TEST(only_the_headless_options_ask_for_a_headless_run) {
  CHECK(pfe::wantsRenderCli(args({"--render", "m.pud"})));
  CHECK(pfe::wantsRenderCli(args({"--out", "x.png", "--tilesheet", "2"})));
  CHECK(pfe::wantsRenderCli(args({"--help"})));
  CHECK(pfe::wantsRenderCli(args({"--version"})));
  CHECK(!pfe::wantsRenderCli(args({"m.pud", "--snapshot", "s.png", "--scale", "2"})));
  CHECK(!pfe::wantsRenderCli({}));
}

TEST(render_options_read_as_the_win32_client_read_them) {
  const auto c = pfe::parseRenderCli(args({"--render", "m.pud", "--out", "o.png", "--tiles", "4,5,10,12", "--scale", "3", "--grid",
                                           "--no-units", "--overlay", "2", "--data", "D:/w2"}),
                                     "1.2.3");
  CHECK(c.kind == pfe::RenderCommand::Kind::Run);
  CHECK_SAME(c.args.map, std::string("m.pud"));
  CHECK_SAME(c.args.out, std::string("o.png"));
  CHECK_SAME(c.args.data, std::string("D:/w2"));
  CHECK(c.args.haveRect);
  CHECK_EQ(c.args.x, 4);
  CHECK_EQ(c.args.y, 5);
  CHECK_EQ(c.args.w, 10);
  CHECK_EQ(c.args.h, 12);
  CHECK_EQ(c.args.scale, 3);
  CHECK_EQ(c.args.overlay, 2);
  CHECK(c.args.grid && !c.args.units);
  const auto d = pfe::parseRenderCli(args({"--render", "m.pud"}), "1.2.3");
  CHECK_SAME(d.args.out, std::string("render.png"));
  CHECK(!d.args.haveRect && d.args.scale == 1 && d.args.units && !d.args.grid && d.args.tilesheet == -1);
}

TEST(bad_render_options_exit_with_two_and_say_why) {
  auto bad = [](std::initializer_list<const char*> a, const char* says) {
    const auto c = pfe::parseRenderCli(args(a), "1.2.3");
    return c.kind == pfe::RenderCommand::Kind::Print && c.code == 2 && c.text.find(says) != std::string::npos;
  };
  CHECK(bad({"--render", "m.pud", "--scale", "9"}, "--scale wants 1 to 8"));
  CHECK(bad({"--render", "m.pud", "--scale", "0"}, "--scale wants 1 to 8"));
  CHECK(bad({"--render", "m.pud", "--tiles", "1,2,0,4"}, "--tiles wants"));
  CHECK(bad({"--render", "m.pud", "--tiles", "1,2,x,4"}, "--tiles wants"));
  CHECK(bad({"--render", "m.pud", "--tiles", "1,2,3"}, "--tiles wants"));
  CHECK(bad({"--render"}, "--render needs a value"));
  CHECK(bad({"--render", "m.pud", "--frobnicate"}, "unknown option --frobnicate"));
  // A map named without --render is not one: the Win32 client said so too.
  CHECK(bad({"m.pud", "--render", "n.pud"}, "unknown option m.pud"));
}

TEST(help_and_version_answer_at_once) {
  const auto h = pfe::parseRenderCli(args({"--render", "m.pud", "--help"}), "1.2.3");
  CHECK(h.kind == pfe::RenderCommand::Kind::Print && h.code == 0);
  CHECK_SAME(h.text, std::string(pfe::renderUsage()));
  const auto v = pfe::parseRenderCli(args({"--version"}), "1.2.3");
  CHECK(v.code == 0 && v.text.rfind("PUDForge 1.2.3 (core ", 0) == 0);
}

TEST(a_render_is_32_pixels_a_tile_times_the_scale) {
  pf_status st = PF_OK;
  pf_map* map = pf_map_create(32, 32, 0, &st);
  CHECK(map != nullptr);
  if (!map) return;
  pfe::MapImage what;
  what.x0 = 2, what.y0 = 3, what.cols = 5, what.rows = 4, what.scale = 3;
  std::vector<uint32_t> px;
  int w = 0, h = 0;
  CHECK(pfe::composeMapImage(map, what, px, w, h));
  CHECK_EQ(w, 5 * 32 * 3);
  CHECK_EQ(h, 4 * 32 * 3);
  CHECK_SAME(px.size(), size_t(w) * size_t(h));
  // Whole pixels: each source pixel is a 3x3 block.
  CHECK_SAME(px[0], px[1]);
  CHECK_SAME(px[0], px[size_t(w) * 2 + 2]);
  what.cols = 31;  // past the right edge
  CHECK(!pfe::composeMapImage(map, what, px, w, h));
  pf_map_free(map);
}

TEST(magnify_repeats_each_pixel) {
  const std::vector<uint32_t> px = {1, 2, 3, 4};
  const auto big = pfe::magnifyPixels(px, 2, 2, 2);
  const std::vector<uint32_t> want = {1, 1, 2, 2, 1, 1, 2, 2, 3, 3, 4, 4, 3, 3, 4, 4};
  CHECK(big == want);
  CHECK(pfe::magnifyPixels(px, 2, 2, 1) == px);
}

TEST(art_and_size_options_parse_and_bad_ones_are_refused) {
  auto run = [](std::vector<std::string> v) { return pfe::parseRenderCli(v, "0"); };
  auto c = run({"--render", "m.pud", "--art", "remastered", "--tile-px", "96", "--width", "800"});
  CHECK(c.kind == pfe::RenderCommand::Kind::Run);
  CHECK(c.args.remastered);
  CHECK_EQ(c.args.tilePx, 96);
  CHECK_EQ(c.args.outW, 800);
  c = run({"--render", "m.pud", "--size", "640x480"});
  CHECK_EQ(c.args.outW, 640);
  CHECK_EQ(c.args.outH, 480);
  CHECK(!c.args.remastered);
  CHECK_EQ(run({"--render", "m.pud", "--art", "pastel"}).code, 2);
  CHECK_EQ(run({"--render", "m.pud", "--size", "640"}).code, 2);
  CHECK_EQ(run({"--render", "m.pud", "--tile-px", "4"}).code, 2);
  CHECK_EQ(run({"--render", "m.pud", "--art"}).code, 2);
}

TEST(the_tile_size_follows_the_artwork_and_the_size_asked_for) {
  pfe::RenderArgs a;
  CHECK_EQ(pfe::renderTilePx(a, 64, 64), 32);
  a.remastered = true;
  CHECK_EQ(pfe::renderTilePx(a, 64, 64), 64);
  a.outW = 64 * 64;  // exactly 64 px a tile
  CHECK_EQ(pfe::renderTilePx(a, 64, 64), 64);
  a.outW = 64 * 80;  // more than 64 would stretch: the 96 cut
  CHECK_EQ(pfe::renderTilePx(a, 64, 64), 96);
  a.tilePx = 48;  // asked for: taken as it is
  CHECK_EQ(pfe::renderTilePx(a, 64, 64), 48);
}

TEST(a_size_keeps_the_maps_shape) {
  int w = 0, h = 0;
  pfe::fitSize(2048, 1024, 512, 0, w, h);
  CHECK_EQ(w, 512);
  CHECK_EQ(h, 256);
  pfe::fitSize(2048, 1024, 0, 512, w, h);
  CHECK_EQ(w, 1024);
  CHECK_EQ(h, 512);
  pfe::fitSize(2048, 1024, 512, 512, w, h);  // inside the box, not stretched to it
  CHECK_EQ(w, 512);
  CHECK_EQ(h, 256);
  pfe::fitSize(100, 100, 0, 0, w, h);
  CHECK_EQ(w, 100);
}

TEST(shrinking_averages_and_growing_takes_the_nearest) {
  // 2x2 of grey levels to 1x1: their mean, alpha too.
  const std::vector<uint32_t> px = {0xff000000u, 0xff646464u, 0xffc8c8c8u, 0xff646464u};
  const auto one = pfe::resizePixels(px, 2, 2, 1, 1);
  CHECK_SAME(one.size(), size_t(1));
  CHECK_SAME(one[0], 0xff646464u);  // (0 + 100 + 200 + 100) / 4 a channel
  const auto big = pfe::resizePixels({1, 2}, 2, 1, 4, 1);
  CHECK(big == std::vector<uint32_t>({1, 1, 2, 2}));
  CHECK(pfe::resizePixels(px, 2, 2, 2, 2) == px);
}

// ---------------------------------------------------------------- translation

TEST(tr_is_the_text_itself_until_a_language_is_chosen) {
  const wchar_t* en = L"Copy All";
  CHECK(pfe::tr(en) == en);
  static const pfe::UiText de[] = {{L"Copy All", L"Alles kopieren"}};
  pfe::setUiLanguage(de, 1);
  CHECK(std::wstring(pfe::tr(L"Copy All")) == L"Alles kopieren");
  CHECK(std::wstring(pfe::tr(L"Clear")) == L"Clear");
  CHECK(pfe::tr(std::wstring(L"Copy All")) == L"Alles kopieren");
  pfe::setUiLanguage(nullptr, 0);
  CHECK(std::wstring(pfe::tr(L"Copy All")) == L"Copy All");
}
