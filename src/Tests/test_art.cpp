// Artwork and archives: tilesets, sprites, MPQ, embedded tables
//
// See harness.hpp for the assertions, fixtures and registration.

#include "harness.hpp"

#include "hd_art.hpp"
#include "png.hpp"

TEST_GROUP("art")

namespace pft {

std::vector<std::string> split_lines(const char* text) {
  std::vector<std::string> out;
  std::string current;
  for (const char* p = text; *p; p++) {
    if (*p == '\n') { out.push_back(current); current.clear(); }
    else current += *p;
  }
  if (!current.empty()) out.push_back(current);
  return out;
}

TEST(embedded_retail_tables_match_the_game_files) {
  // The game ships its own unit and upgrade tables as loose files, which is a
  // better provenance for what we embed than the copy taken out of a map.
  // They are the same payloads without the leading useDefaultData word, which
  // is why every one of them is exactly two bytes short of a section.
  // Two of them: `unitdato.dat` is the original game's table and
  // `unitdata.dat` the expansion's, which is the one the core embeds. They
  // differ in 225 fields across 10 units, so picking the wrong file would
  // quietly change what a unit costs.
  // Read them the way a user's machine would: out of the archive. They are
  // files inside `War2Dat.mpq`, not loose on disk — the unpacked tree beside
  // it is a convenience of this repository and nothing to test against.
  pf::DataSource source;
  if (source.add_directory(g_root + "/reference/app") == 0) { skip("no MPQ archives"); return; }

  std::vector<uint8_t> units, upgrades;
  if (!source.read("rez\\unitdata.dat", units) ||
      !source.read("rez\\upgrades.dat", upgrades)) {
    skip("no game data");
    return;
  }
  CHECK_EQ(int(units.size()), pf::kUdtaSizeWithSwamp - 2);
  CHECK_EQ(int(upgrades.size()), pf::kUgrdSize - 2);

  // Put the flag back and read it with our own field table: every field of
  // every unit has to come out as the retail value the core already embeds.
  std::vector<uint8_t> section(2, 0);
  section.insert(section.end(), units.begin(), units.end());
  CHECK_EQ(pf_component_kind(section.size()), PF_COMPONENT_UDTA);

  pf_status st = PF_OK;
  pf_map* map = pf_map_create(32, 32, 0, &st);
  CHECK(map != nullptr);
  if (!map) return;
  CHECK_EQ(pf_map_import_component(map, section.data(), section.size()), PF_OK);

  int differences = 0;
  for (int field = 0; field < pf_udta_field_count(); field++) {
    if (!pf_udta_field_units(field)) continue;
    for (int unit = 0; unit < pf::kUnitCount; unit++) {
      for (int c = 0; c < pf_udta_field_components(field); c++) {
        if (pf_map_unit_field(map, field, unit, c) !=
            pf_udta_default_field(field, unit, c)) differences++;
      }
    }
  }
  std::printf("     rez/unitdata.dat vs the embedded table: %d differences\n", differences);
  CHECK_EQ(differences, 0);

  // And the same for the upgrades. This half used to check only that the file
  // was the length a section is, which says the payload is the right shape and
  // nothing at all about whether it holds the right numbers — a table off by
  // one entry is exactly the right length.
  std::vector<uint8_t> ugrd(2, 0);
  ugrd.insert(ugrd.end(), upgrades.begin(), upgrades.end());
  CHECK_EQ(pf_component_kind(ugrd.size()), PF_COMPONENT_UGRD);
  CHECK_EQ(pf_map_import_component(map, ugrd.data(), ugrd.size()), PF_OK);

  int upgrade_differences = 0, upgrade_checked = 0;
  for (int field = 0; field < pf_ugrd_field_count(); field++) {
    for (int entry = 0; entry < pf_ugrd_field_entries(field); entry++) {
      upgrade_checked++;
      if (pf_map_upgrade_field(map, field, entry) !=
          pf_ugrd_default_field(field, entry)) {
        upgrade_differences++;
      }
    }
  }
  std::printf("     rez/upgrades.dat vs the embedded table: %d of %d differ\n",
              upgrade_differences, upgrade_checked);
  // 364 of them across the field table. The floor is here so that a loop which
  // silently ran zero times cannot pass as agreement.
  CHECK(upgrade_checked > 300);
  CHECK_EQ(upgrade_differences, 0);
  pf_map_free(map);
}
TEST(unit_names_come_from_the_games_own_string_table) {
  // The names were hand-written and several were guesses. The game ships the
  // real ones in rez/stat_txt.tbl, which is also where a localised install
  // keeps its translations — so reading them is both a correctness fix and the
  // only way a German copy of the game gets German unit names.
  pf_data_source* source = pf_data_source_create();
  if (!source) { CHECK(false); return; }
  if (pf_data_source_add_directory(source, (g_root + "/reference/app").c_str()) == 0) {
    pf_data_source_free(source);
    skip("no MPQ archives");
    return;
  }

  pf_status st = PF_OK;
  pf_strings* strings = pf_strings_open_source(source, &st);
  CHECK(strings != nullptr);
  if (!strings) { pf_data_source_free(source); return; }
  // 479 in the shipped table: units, upgrades, button captions, messages.
  CHECK_EQ(pf_strings_count(strings), 479);
  // Entry 0 is empty and the units start at 1, which is the offset everything
  // here depends on. If the table ever stops starting that way, every name
  // moves by one and this is the check that says so.
  CHECK(std::string(pf_strings_at(strings, 0)).empty());
  CHECK(std::string(pf_strings_at(strings, 1)) == "Footman");

  // Nothing changes until a host asks for it, so that a client with no game
  // folder is not a client with no names.
  CHECK(std::string(pf_unit_name(0x08)) == "Archer");
  pf_use_strings(strings);
  // The eight the built-in table had wrong, now the game's own words.
  CHECK(std::string(pf_unit_name(0x08)) == "Elven Archer");
  CHECK(std::string(pf_unit_name(0x09)) == "Troll Axethrower");
  CHECK(std::string(pf_unit_name(0x21)) == "Ogre Juggernaught");
  CHECK(std::string(pf_unit_name(0x40)) == "Scout Tower");
  CHECK(std::string(pf_unit_name(0x41)) == "Watch Tower");
  CHECK(std::string(pf_unit_name(0x56)) == "Human Oil Platform");
  CHECK(std::string(pf_unit_name(0x57)) == "Orc Oil Platform");
  CHECK(std::string(pf_unit_name(0x67)) == "Wall");

  // Where the game names nothing the built-in label stands, because "" in a
  // unit palette is worse than a label nobody translated. The five dead slots
  // and the orc wall are the whole of that set.
  CHECK(std::string(pf_unit_name(0x22)) == "Unused #34");
  CHECK(std::string(pf_unit_name(0x68)) == "Orc Wall");
  // And the five ids past the end of the block, which is the other way to have
  // no name: the unit block is 105 long where kUnitCount is 110, so an
  // unbounded read gives these the first five upgrade captions. Corpse came out
  // as the three lines of the first upgrade button, which is how it was found.
  CHECK(std::string(pf_unit_name(0x69)) == "Corpse");
  CHECK(std::string(pf_unit_name(0x6a)) == "1x1 Rubble");
  CHECK(std::string(pf_unit_name(0x6d)) == "4x4 Rubble");
  for (int unit = 0; unit < pf::kUnitCount; unit++) {
    // A name with a line break in it is a name read out of the button block.
    CHECK(std::string(pf_unit_name(unit)).find(0x0a) == std::string::npos);
  }
  // And every unit still has a name of some kind, which is the property the
  // palette and every list depend on.
  int named = 0;
  for (int unit = 0; unit < pf::kUnitCount; unit++) {
    const char* name = pf_unit_name(unit);
    CHECK(name != nullptr && *name != '\0');
    if (name && *name) named++;
  }
  CHECK_EQ(named, pf::kUnitCount);

  // Upgrades come from the table too, with the button's line breaks turned
  // into spaces — the raw entry keeps them, and the name must not.
  CHECK(std::string(pf_strings_at(strings, 106)).find('\n') != std::string::npos);
  CHECK(std::string(pf_upgrade_name(0)) == "Upgrade Sword Strength 1");
  CHECK(std::string(pf_upgrade_name(12)) == "Upgrade Human Ship Attack 1");
  CHECK(std::string(pf_upgrade_name(24)) == "Elven Ranger Training");
  CHECK(std::string(pf_upgrade_name(34)) == "Spell - Holy Vision");

  // Restriction bits are named by the unit or upgrade they stand for, so a page
  // that lists them reads in the game's words — and its language — rather than
  // in ours. Three of these four differ from the built-in label, which is the
  // point: bit 16 is "Farm" to us, and the pair to the game.
  CHECK(std::string(pf_alow_bit_name(0, 0)) == "Footman / Grunt");
  CHECK(std::string(pf_alow_bit_name(0, 16)) == "Farm / Pig Farm");
  CHECK(std::string(pf_alow_bit_name(1, 5)) == "Spell - Fireball");
  CHECK(std::string(pf_alow_bit_name(4, 2)) == "Upgrade Sword Strength 1");
  // A bit nothing names stays unnamed rather than borrowing a neighbour's.
  CHECK(pf_alow_bit_name(0, 13) == nullptr);
  CHECK(pf_alow_bit_name(1, 2) == nullptr);
  CHECK(std::string(pf_upgrade_name(51)) == "Spell - Death and Decay");
  // Every one of them named, on one line, for all 52. The block runs straight
  // through with no gaps, so a name that came back empty or wrapped would mean
  // the offset had drifted.
  for (int up = 0; up < pf::kUpgradeCount; up++) {
    const char* name = pf_upgrade_name(up);
    CHECK(name != nullptr && *name != '\0');
    CHECK(std::string(name).find('\n') == std::string::npos);
  }

  // The AI scripts, where the built-in list ran out of real names after 32 and
  // numbered the remaining 51. Every one of the 83 is named by the table.
  CHECK(std::string(pf_ai_name(0)) == "Land Attack");
  CHECK(std::string(pf_ai_name(25)) == "Sea Attack");
  // Without the leading underscore the table carries: that is Blizzard's mark
  // for the scripts their own editor hides, not part of the name, and this
  // client lists every script anyway.
  CHECK(std::string(pf_ai_name(32)) == "Orc Exp. 4");       // was "Expansion 1"
  CHECK(std::string(pf_ai_name(57)) == "Hum Exp. 6c (Orange)");
  CHECK(std::string(pf_ai_name(82)) == "Orc Exp.3");        // was "Expansion 51"
  for (int v = 0; v < pf_ai_name_count(); v++) {
    const char* one = pf_ai_name(v);
    CHECK(one && one[0] != '_');
  }
  int placeholders = 0;
  for (int v = 0; v < pf_ai_name_count(); v++) {
    const char* name = pf_ai_name(v);
    CHECK(name != nullptr && *name != '\0');
    if (name && std::string(name).rfind("Expansion ", 0) == 0) placeholders++;
  }
  CHECK_EQ(placeholders, 0);

  // The refusal messages, for the three codes the game words specifically
  // enough to be worth taking. They are whole sentences, so a caller uses them
  // as they are rather than joining them to a unit name.
  auto message = [](int code) {
    char buf[160] = {};
    pf_placement_message(code, buf, int(sizeof(buf)));
    return std::string(buf);
  };
  CHECK(message(PF_PLACE_OUT_OF_BOUNDS) == "You cannot build off the map.");
  CHECK(message(PF_PLACE_NEEDS_SHORE) ==
        "You must build this building on the coast.");
  CHECK(message(PF_PLACE_TOO_NEAR_MINE) ==
        "You cannot build a townhall too near a goldmine.");
  // And empty for the rest, deliberately: the game covers wrong ground, blocked
  // ground and the wrong element with one "You cannot build there.", where the
  // editor says which. An empty answer here is what keeps its own wording.
  CHECK(message(PF_PLACE_NEEDS_LAND).empty());
  CHECK(message(PF_PLACE_NEEDS_WATER).empty());
  CHECK(message(PF_PLACE_BLOCKED).empty());
  CHECK(message(PF_PLACE_OCCUPIED).empty());
  CHECK(message(PF_PLACE_OK).empty());

  // What the game calls a resource's remaining amount, which is per resource
  // where the built-in label was one "Amount" for either.
  auto label = [](int resource) {
    char buf[64] = {};
    pf_resource_label(resource, buf, int(sizeof(buf)));
    return std::string(buf);
  };
  CHECK(label(PF_RESOURCE_GOLD) == "Gold Left:");
  CHECK(label(PF_RESOURCE_OIL) == "Oil Left:");
  CHECK(label(PF_RESOURCE_NONE).empty());

  // Freeing uninstalls, so the built-ins come back rather than freed memory.
  pf_strings_free(strings);
  // And with no table there is no game wording to be had, which is the state a
  // client with no game folder runs in.
  CHECK(message(PF_PLACE_TOO_NEAR_MINE).empty());
  CHECK(label(PF_RESOURCE_GOLD).empty());
  CHECK(std::string(pf_unit_name(0x08)) == "Archer");
  CHECK(std::string(pf_ai_name(32)) == "Expansion 1");
  pf_data_source_free(source);
}

TEST(ai_scripts_decode_from_the_archive) {
  // The script table is read, not described: everything the editor says about a
  // script comes out of rez/ai.bin at runtime, so a modded archive is described
  // as it actually is. That is why the count is derived rather than assumed.
  if (!have_art()) { skip("no game artwork"); return; }
  pf_data_source* source = pf_data_source_create();
  pf_data_source_add_files(source, (g_corpus_dir + "/mpq/War2Dat").c_str());
  pf_ai_scripts* scripts = pf_ai_scripts_open_source(source, nullptr);
  if (!scripts) { pf_data_source_free(source); skip("no rez/ai.bin"); return; }

  // 83 is what the shipped file holds, and the parser has to find that without
  // being told: the offset table bounds itself, and every entry has to decode.
  CHECK_EQ(pf_ai_scripts_count(scripts), 83);

  // Every script produces a summary, and none of them fails to decode.
  int undecoded = 0;
  for (int i = 0; i < pf_ai_scripts_count(scripts); i++) {
    char text[2048];
    const int len = pf_ai_script_summary(scripts, i, text, sizeof(text));
    CHECK(len > 0);
    if (std::string(text).find("does not know") != std::string::npos) undecoded++;
  }
  CHECK_EQ(undecoded, 0);

  // The two scripts anyone recognises, as a check that the reading is right and
  // not merely self-consistent: Passive attacks with nothing, Sea attack goes by
  // sea and opens with a shipyard.
  char passive[4096], sea[4096];
  pf_ai_script_summary(scripts, 1, passive, sizeof(passive));
  pf_ai_script_summary(scripts, 25, sea, sizeof(sea));
  CHECK(std::string(passive).find("Attacks by: nothing") != std::string::npos);
  CHECK(std::string(sea).find("sea") != std::string::npos);
  CHECK(std::string(sea).find("battleships") != std::string::npos);

  // Lists, not prose: every line is a label and its values.
  for (const char* line : {passive, sea}) {
    CHECK(std::string(line).find(": ") != std::string::npos);
  }

  // Waves: a row per sleep, five tab-separated columns. A script that attacks
  // has some; Passive, which never does, has none worth showing.
  char waves[8192];
  CHECK(pf_ai_script_waves(scripts, 25, waves, sizeof(waves)) > 0);
  int rows = 0;
  for (const std::string& row : split_lines(waves)) {
    rows++;
    int tabs = 0;
    for (char c : row) tabs += c == '\t';
    CHECK_EQ(tabs, 4);
  }
  CHECK(rows > 1);
  CHECK(std::string(waves).find("sea") != std::string::npos);
  // The force grows across the waves rather than being stated once.
  CHECK(std::string(waves).find("destroyers") != std::string::npos);

  // The listing is a disassembly, so it holds instructions rather than prose.
  char listing[8192];
  CHECK(pf_ai_script_listing(scripts, 0, listing, sizeof(listing)) > 0);
  CHECK(std::string(listing).find("goto") != std::string::npos
        || std::string(listing).find("sleep") != std::string::npos);

  // Out of range says nothing rather than guessing.
  char none[64];
  CHECK_EQ(pf_ai_script_summary(scripts, 9999, none, sizeof(none)), 0);

  std::printf("     %d AI scripts decoded from rez/ai.bin\n",
              pf_ai_scripts_count(scripts));
  pf_ai_scripts_free(scripts);
  pf_data_source_free(source);
}
TEST(ai_scripts_are_named) {
  CHECK(std::string(pf_ai_name(0)) == "Land attack");
  CHECK(std::string(pf_ai_name(1)) == "Passive");
  CHECK(std::string(pf_ai_name(25)) == "Sea attack");
  CHECK(std::string(pf_ai_name(26)) == "Air attack");
  CHECK(pf_ai_name(-1) == nullptr);
  CHECK(pf_ai_name(pf_ai_name_count()) == nullptr);

  // Every value the shipped maps carry has to have a name, or a stock map
  // would show a bare number in its own player table.
  if (!have_corpus()) return;
  int checked = 0, unnamed = 0;
  for (const std::string& path : g_corpus) {
    pf_map* map = pf_map_open_file(path.c_str(), nullptr);
    if (!map) continue;
    for (int player = 0; player < 16; player++) {
      if (!pf_ai_name(pf_map_ai(map, player))) unnamed++;
      checked++;
    }
    pf_map_free(map);
  }
  std::printf("     %d player AI values, %d unnamed\n", checked, unnamed);
  CHECK_EQ(unnamed, 0);
}
TEST(tileset_art_decodes) {
  if (!have_art()) { skip("no game artwork"); return; }
  for (int era = 0; era < 4; era++) {
    pf::TilesetArt* art = pf::TilesetArt::open(g_bgs_dir, era);
    CHECK(art != nullptr);
    if (!art) continue;
    CHECK(art->megatile_count() > 300);

    // Solid terrain must have artwork, and look roughly the right colour.
    int water = art->megatile_for(0x0010);
    int grass = art->megatile_for(0x0050);
    CHECK(water >= 0);
    CHECK(grass >= 0);
    if (era == 0 && water >= 0 && grass >= 0) {
      uint32_t w = art->average(water), g = art->average(grass);
      CHECK(((w >> 16) & 0xff) > (w & 0xff));          // forest water is blue
      CHECK(((g >> 8) & 0xff) > (g & 0xff));           // forest grass is green
    }

    std::vector<uint32_t> block(32 * 32, 0);
    CHECK(art->draw_megatile(grass, block.data(), 32));
    bool any = false;
    for (uint32_t p : block) if (p) any = true;
    CHECK(any);
    delete art;
  }
}
TEST(changing_tileset_leaves_no_tile_without_artwork) {
  // The four tilesets are not one-to-one. Winter and wasteland populate water
  // variations 5 to 7 where forest and swamp leave them blank, and the swamp
  // coast stops at variation 9 where the others reach 11. So a map carried
  // from one tileset to another keeps a handful of tiles the new artwork
  // cannot draw, and they come out as flat colour - which is the "missing
  // tiles when switching tilesets" this fixes.
  if (!have_art()) { skip("no game artwork"); return; }

  pf_tileset_art* art[4] = {};
  for (int era = 0; era < 4; era++) art[era] = pf_tileset_art_open(g_bgs_dir.c_str(), era, nullptr);
  for (int era = 0; era < 4; era++) CHECK(art[era] != nullptr);

  // Every tile the shipped maps actually use, gathered per source tileset.
  std::vector<std::vector<uint16_t>> used(4);
  for (const std::string& path : g_shipped) {
    std::vector<uint8_t> bytes;
    if (!pf::read_file(path, bytes)) continue;
    pf::Status s;
    pf::Map* m = pf::Map::parse(bytes.data(), bytes.size(), s);
    if (!m) continue;
    for (uint16_t tile : m->tiles()) used[size_t(m->tileset())].push_back(tile);
    delete m;
  }

  int repaired = 0;
  for (int from = 0; from < 4; from++) {
    if (used[size_t(from)].empty()) continue;
    for (int to = 0; to < 4; to++) {
      if (from == to || !art[to]) continue;

      // A map holding one of each tile the source tileset uses.
      const int side = 64;
      pf_status st = PF_OK;
      pf_map* map = pf_map_create(side, side, to, &st);
      CHECK(map != nullptr);
      if (!map) continue;
      pf_map_set_tileset_art(map, art[to]);
      const auto& tiles = used[size_t(from)];
      for (int i = 0; i < side * side; i++) {
        pf_map_set_tile(map, i % side, i / side, tiles[size_t(i) % tiles.size()]);
      }

      repaired += pf_map_refit_tiles(map);

      int undrawable = 0;
      for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
          const uint16_t tile = uint16_t(pf_map_tile_at(map, x, y));
          const int m = pf_tileset_art_megatile_for(art[to], tile);
          if (m < 0 || pf_tileset_art_is_blank(art[to], m)) undrawable++;
        }
      }
      CHECK_EQ(undrawable, 0);

      // The terrain each tile stands for is untouched: only the variation may
      // move, so the group nibble has to be the one it started with.
      for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
          const uint16_t want = tiles[size_t(y * side + x) % tiles.size()];
          CHECK_EQ(pf_map_tile_at(map, x, y) >> 4, want >> 4);
        }
      }
      pf_map_free(map);
    }
  }
  std::printf("     tileset changes repaired %d tiles\n", repaired);
  CHECK(repaired > 0);
  for (int era = 0; era < 4; era++) pf_tileset_art_free(art[era]);
}

// A green box for the file's 0 (active), a blue one for its 1 (passive). Drawn
// over flat colours, so it runs without the game's artwork.
TEST(the_activity_overlay_colours_a_unit_by_what_the_game_does_with_it) {
  pf_status st = PF_OK;
  pf_map* map = pf_map_create(32, 32, 0, &st);
  CHECK(map != nullptr);
  if (!map) return;
  pf_sprite_set* none = pf_sprite_set_create();
  pf_render_options o = {};
  o.cols = 8;
  o.rows = 8;
  o.sprites = none;
  o.mark_activity = 1;
  const int size = pf_map_compose_region(map, &o, nullptr, 0);
  CHECK(size > 0);
  std::vector<uint32_t> px(size_t(size > 0 ? size : 0));
  for (int value : {int(PF_UNIT_ACTIVE), int(PF_UNIT_PASSIVE)}) {
    const int unit = pf_map_add_unit(map, 2, 2, 0x00, 0, value);
    CHECK(unit >= 0);
    CHECK_EQ(pf_map_compose_region(map, &o, px.data(), px.size()), size);
    int green = 0, blue = 0;
    for (uint32_t p : px) {
      green += int((p & 0xffffffu) == 0x40e040u);
      blue += int((p & 0xffffffu) == 0xff8040u);   // the buffer is 0xAABBGGRR
    }
    CHECK_EQ(int(green > 0), int(value == PF_UNIT_ACTIVE));
    CHECK_EQ(int(blue > 0), int(value == PF_UNIT_PASSIVE));
    CHECK_EQ(pf_map_remove_unit(map, unit), PF_OK);
  }
  pf_sprite_set_free(none);
  pf_map_free(map);
}
TEST(compose_region_draws_the_map) {
  // The renderer moved out of the clients and into here. This is the cheap
  // check that it composes at all and respects its options; the pixel-for-pixel
  // agreement with the old JavaScript one was verified separately, across
  // terrain, artwork, grid, and the movement and region overlays.
  if (!have_art() || g_shipped.empty()) { skip("no game artwork"); return; }

  pf_tileset_art* art = pf_tileset_art_open(g_bgs_dir.c_str(), 0, nullptr);
  CHECK(art != nullptr);
  if (!art) return;

  pf_status st = PF_OK;
  pf_map* map = pf_map_create(32, 32, 0, &st);
  CHECK(map != nullptr);
  if (!map) { pf_tileset_art_free(art); return; }
  for (int y = 4; y < 28; y++) {
    for (int x = 4; x < 28; x++) pf_map_paint_terrain(map, x, y, PF_TERRAIN_WATER_LIGHT, 1);
  }

  pf_render_options o = {};
  o.cols = 8;
  o.rows = 8;
  o.art = art;
  const int want = o.cols * o.rows * 32 * 32;

  // Asking with no buffer reports the size needed.
  CHECK_EQ(pf_map_compose_region(map, &o, nullptr, 0), want);

  std::vector<uint32_t> px(static_cast<size_t>(want), 0u);
  CHECK_EQ(pf_map_compose_region(map, &o, px.data(), px.size()), want);
  // A short buffer is refused rather than overrun.
  CHECK_EQ(pf_map_compose_region(map, &o, px.data(), size_t(want) - 1), -1);

  // Every pixel is opaque, and the water region is not the same colour as the
  // ground around it - i.e. something was actually drawn.
  int opaque = 0;
  for (uint32_t p : px) opaque += int((p >> 24) == 0xff);
  CHECK_EQ(opaque, want);
  CHECK(px[0] != px[size_t(4 * 32) * size_t(o.cols * 32) + size_t(5 * 32)]);

  // The grid darkens the tile boundaries, so turning it on has to change
  // pixels and turning it off has to put them back.
  std::vector<uint32_t> plain = px;
  o.grid = 1;
  CHECK_EQ(pf_map_compose_region(map, &o, px.data(), px.size()), want);
  CHECK(px != plain);
  o.grid = 0;
  CHECK_EQ(pf_map_compose_region(map, &o, px.data(), px.size()), want);
  CHECK(px == plain);

  // The minimap is one pixel per tile.
  std::vector<uint32_t> mini(32 * 32);
  CHECK_EQ(pf_map_compose_minimap(map, art, mini.data(), mini.size()), 32 * 32);
  CHECK_EQ(pf_map_compose_minimap(map, art, nullptr, 0), 32 * 32);

  // A building never turns: its second frame is scaffolding, not a facing.
  CHECK_EQ(pf_unit_facing_count(0x3a), 1);      // Farm
  CHECK(pf_unit_facing_count(0) > 1);           // Footman

  pf_map_free(map);
  pf_tileset_art_free(art);
}
TEST(painted_tiles_all_have_artwork) {
  // A tile group defines up to 16 variations but a tileset populates only
  // some. An unfiltered TileIndex hands back the unpopulated ones, and the
  // editor then paints tiles the renderer can only draw as a flat colour —
  // which is what "the stitching looks wrong" turned out to be. Painting
  // against the artwork must never produce a tile without a megatile.
  if (!have_art()) { skip("no game artwork"); return; }

  for (int era = 0; era < 4; era++) {
    pf::TilesetArt* art = pf::TilesetArt::open(g_bgs_dir, era);
    CHECK(art != nullptr);
    if (!art) continue;

    pf::Status s;
    pf::Map* map = pf::Map::create(32, 32, era, s);
    CHECK(map != nullptr);
    if (!map) { delete art; continue; }

    pf::CornerGrid grid = pf::CornerGrid::from_map(*map);
    pf::TileIndex index(
        [](uint16_t tile, void* ctx) {
          // One slot each, which is what a plain "can the tileset draw it"
          // filter means now that the index takes a weight.
          return static_cast<const pf::TilesetArt*>(ctx)->megatile_for(tile) >= 0
                     ? 1
                     : 0;
        },
        art);

    // Every terrain a brush offers, painted into and across each other.
    const uint8_t brushes[] = {pf::kWaterDark, pf::kWaterLight, pf::kCoastLight,
                               pf::kGroundLight, pf::kGroundDark, pf::kForest,
                               pf::kMountain};
    int at = 3;
    for (uint8_t terrain : brushes) {
      pf::paint_auto(*map, grid, index, at, at, terrain, 5);
      pf::paint_auto(*map, grid, index, at + 4, at + 2, terrain, 3);
      at += 3;
    }

    long missing = 0;
    for (uint16_t tile : map->tiles()) {
      if (art->megatile_for(tile) < 0) missing++;
    }
    if (missing) std::printf("     tileset %d: %ld painted tiles without artwork\n", era, missing);
    CHECK_EQ(missing, 0L);

    delete map;
    delete art;
  }
}
TEST(mpq_extracts_every_file_byte_for_byte) {
  // The whole point of the reader is that somebody can point at the game they
  // already own. So the test is not "does it decompress something" but "does
  // it produce exactly what is in the archive" — and there is ground truth for
  // that, because both archives sit beside an unpacked copy of themselves.
  struct Pair { const char* archive; const char* tree; };
  const Pair pairs[] = {
      {"/reference/app/War2Dat.mpq", "/reference/war2_ref/mpq/War2Dat"},
      {"/reference/app/War2Patch.mpq", "/reference/war2_ref/mpq/War2Patch"},
  };

  int checked = 0, mismatched = 0, unreadable = 0, archives = 0;
  for (const Pair& pair : pairs) {
    const std::string archive_path = g_root + pair.archive;
    pf::Status status = pf::Status::Ok;
    pf::MpqArchive* archive = pf::MpqArchive::open(archive_path, status);
    if (!archive) continue;
    archives++;

    for (const std::string& name : archive->files()) {
      std::string relative = name;
      for (char& c : relative) {
        if (c == '\\') c = '/';
      }
      std::vector<uint8_t> truth;
      if (!pf::read_file(g_root + pair.tree + "/" + relative, truth)) continue;

      std::vector<uint8_t> got;
      checked++;
      if (!archive->read(name, got)) { unreadable++; continue; }
      if (got != truth) mismatched++;
    }
    delete archive;
  }

  if (!archives) { skip("no MPQ archives"); return; }
  std::printf("     %d files from %d archives, %d unreadable, %d mismatched\n",
              checked, archives, unreadable, mismatched);
  CHECK(checked > 1000);
  CHECK_EQ(unreadable, 0);
  CHECK_EQ(mismatched, 0);
}
TEST(data_source_serves_artwork_from_the_install) {
  // The point of the whole milestone: point at a Warcraft II folder and the
  // artwork comes out, with nothing unpacked and no paths known to the caller.
  pf_data_source* source = pf_data_source_create();
  CHECK(source != nullptr);
  if (!source) return;

  if (pf_data_source_add_directory(source, (g_root + "/reference/app").c_str()) == 0) {
    pf_data_source_free(source);
    skip("no MPQ archives");
    return;
  }

  for (int tileset = 0; tileset < 4; tileset++) {
    pf_status st = PF_OK;
    pf_tileset_art* art = pf_tileset_art_open_source(source, tileset, &st);
    CHECK(art != nullptr);
    if (!art) continue;
    CHECK(pf_tileset_art_megatile_count(art) > 100);
    // A tile that every tileset draws, so this is artwork and not an empty
    // object that happened to construct.
    CHECK(pf_tileset_art_megatile_for(art, 0x0050) >= 0);
    pf_tileset_art_free(art);
  }

  pf_status st = PF_OK;
  pf_sprite* footman = pf_sprite_open_source(source, 0, 0, &st);
  CHECK(footman != nullptr);
  if (footman) {
    CHECK(pf_sprite_width(footman) > 0);
    CHECK(pf_sprite_frame_count(footman) >= 5);
    pf_sprite_free(footman);
  }

  size_t len = 0;
  uint8_t* bytes = pf_data_source_read(source, "art/bgs/forest/forest.ppl", &len);
  CHECK(bytes != nullptr);
  CHECK_EQ(int(len), 768);
  if (bytes) pf_buffer_free(bytes);

  pf_data_source_free(source);
}
TEST(mpq_data_source_prefers_the_patch) {
  pf::DataSource source;
  if (source.add_directory(g_root + "/reference/app") == 0) { skip("no MPQ archives"); return; }
  CHECK(source.archive_count() >= 1);

  // Something only the base archive has.
  std::vector<uint8_t> bytes;
  CHECK(source.read("art\\bgs\\forest\\forest.ppl", bytes));
  CHECK_EQ(int(bytes.size()), 768);

  // Forward slashes work too: every caller in this codebase writes them.
  std::vector<uint8_t> again;
  CHECK(source.read("art/bgs/forest/forest.ppl", again));
  CHECK(again == bytes);

  CHECK(!source.read("no/such/file.dat", bytes));
}
TEST(water_animates_by_cycling_its_palette) {
  // Warcraft II animates water by rotating palette entries, not by holding
  // extra frames. Indices 38 to 47 are used by water and by nothing else in
  // all four tilesets, and in each they run one rise and fall of a wave.
  if (!have_art()) { skip("no game artwork"); return; }

  pf_tileset_art* art = pf_tileset_art_open(g_bgs_dir.c_str(), 0, nullptr);
  CHECK(art != nullptr);
  if (!art) return;

  const int water = pf_tileset_art_megatile_for(art, 0x0020);   // solid deep water
  const int grass = pf_tileset_art_megatile_for(art, 0x0050);   // solid ground
  CHECK(water >= 0);
  CHECK(grass >= 0);

  auto snapshot = [&](int megatile) {
    std::vector<uint32_t> px(32 * 32, 0);
    pf_tileset_art_draw(art, megatile, px.data(), 32);
    return px;
  };

  const std::vector<uint32_t> water0 = snapshot(water);
  const std::vector<uint32_t> grass0 = snapshot(grass);

  CHECK_EQ(pf_tileset_art_water_cycle(), 10);

  int water_moved = 0;
  for (int phase = 1; phase < pf_tileset_art_water_cycle(); phase++) {
    pf_tileset_art_set_water_phase(art, phase);
    if (snapshot(water) != water0) water_moved++;
    // Land must not so much as shimmer: the whole point of the band being
    // water-only is that everything else is untouched.
    CHECK(snapshot(grass) == grass0);
  }
  CHECK(water_moved >= 8);

  // A full turn of the cycle comes back to where it started, so counting up
  // forever is safe.
  pf_tileset_art_set_water_phase(art, pf_tileset_art_water_cycle());
  CHECK(snapshot(water) == water0);
  pf_tileset_art_set_water_phase(art, 0);
  CHECK(snapshot(water) == water0);

  pf_tileset_art_free(art);
}
TEST(mirrored_megatiles_are_exact_mirrors) {
  // The rock-to-coast edge exists in both handednesses, and the tileset does
  // not draw the second one: it lists the same minitiles in reversed column
  // order with a flip bit set on each. So the two must come out pixel-exact
  // mirrors of one another, and they do — all 1,024 of them.
  //
  // Reading that bit as a vertical flip instead turned every affected tile
  // into jumbled eight-pixel blocks. Only 62 of forest's 372 megatiles carry
  // a flipped minitile, which is why the rest of the artwork looked fine.
  if (!have_art()) { skip("no game artwork"); return; }

  pf_tileset_art* art = pf_tileset_art_open(g_bgs_dir.c_str(), 0, nullptr);
  CHECK(art != nullptr);
  if (!art) return;

  const int left = pf_tileset_art_megatile_for(art, 0x0490);
  const int right = pf_tileset_art_megatile_for(art, 0x0441);
  CHECK(left >= 0);
  CHECK(right >= 0);

  std::vector<uint32_t> a(32 * 32, 0), b(32 * 32, 0);
  CHECK(pf_tileset_art_draw(art, left, a.data(), 32) == PF_OK);
  CHECK(pf_tileset_art_draw(art, right, b.data(), 32) == PF_OK);

  int differ = 0;
  for (int y = 0; y < 32; y++) {
    for (int x = 0; x < 32; x++) {
      if (a[size_t(y) * 32 + size_t(x)] != b[size_t(y) * 32 + size_t(31 - x)]) differ++;
    }
  }
  CHECK_EQ(differ, 0);

  pf_tileset_art_free(art);
}
TEST(sprites_decode) {
  if (!have_art() || g_unit_dir.empty()) { skip("no unit artwork"); return; }
  pf::TilesetArt* art = pf::TilesetArt::open(g_bgs_dir, 0);
  CHECK(art != nullptr);
  if (!art) return;

  // A building's canvas is exactly its tile footprint, which cross-checks the
  // sprite mapping against the unit data.
  const struct { int id; int tiles; } kBuildings[] = {
      {0x3a, 2}, {0x3c, 3}, {0x4a, 4}, {0x5a, 4}, {0x5c, 3}, {0x65, 4},
  };
  for (const auto& b : kBuildings) {
    pf::Sprite* s = pf::Sprite::open(g_unit_dir, b.id, 0);
    CHECK(s != nullptr);
    if (!s) continue;
    CHECK_EQ(s->width(), b.tiles * 32);
    CHECK_EQ(s->height(), b.tiles * 32);

    std::vector<uint32_t> px(size_t(s->width()) * size_t(s->height()), 0);
    uint32_t palette[256];
    pf::apply_player_color(art->palette(), 0xc81414u, palette);
    CHECK(s->draw_frame(0, palette, px.data()));
    long drawn = 0;
    for (uint32_t p : px) if (p) drawn++;
    CHECK(drawn > 500);
    delete s;
  }

  // Every mapped sprite must exist and decode.
  int loaded = 0, failed = 0;
  for (int id = 0; id < pf::kUnitCount; id++) {
    if (pf::sprite_path_for(id, 0).empty()) continue;
    pf::Sprite* s = pf::Sprite::open(g_unit_dir, id, 0);
    if (!s) { failed++; std::printf("     missing sprite for %s\n", pf::kUnits[id].name); continue; }
    std::vector<uint32_t> px(size_t(s->width()) * size_t(s->height()), 0);
    s->draw_frame(0, art->palette(), px.data());
    loaded++;
    delete s;
  }
  std::printf("     %d sprites loaded, %d missing\n", loaded, failed);
  CHECK_EQ(failed, 0);
  delete art;
}
}  // namespace pft

// ----------------------------------------------------------------- PNG
//
// The encoder writes DEFLATE by hand, so the only test worth having is one
// that reads it back with something that is not the encoder. This is a
// fixed-Huffman inflate, which is all `pf::zlib_compress` emits, kept here in
// the tests rather than the core because nothing shipping needs to decompress.

namespace {

struct Inflater {
  const uint8_t* data;
  size_t length;
  size_t pos = 0;
  int bit = 0;
  bool bad = false;

  int next_bit() {
    if (pos >= length) { bad = true; return 0; }
    const int value = (data[pos] >> bit) & 1;
    if (++bit == 8) { bit = 0; pos++; }
    return value;
  }
  uint32_t bits(int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= uint32_t(next_bit()) << i;
    return v;
  }
  /// Huffman codes travel most-significant bit first, unlike everything else.
  uint32_t code(int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v = (v << 1) | uint32_t(next_bit());
    return v;
  }

  /// One literal/length symbol under the fixed table of RFC 1951 section 3.2.6.
  int symbol() {
    uint32_t v = code(7);
    if (v <= 0x17) return int(v) + 256;
    v = (v << 1) | uint32_t(next_bit());
    if (v >= 0x30 && v <= 0xbf) return int(v) - 0x30;
    if (v >= 0xc0 && v <= 0xc7) return int(v) - 0xc0 + 280;
    v = (v << 1) | uint32_t(next_bit());
    if (v >= 0x190 && v <= 0x1ff) return int(v) - 0x190 + 144;
    bad = true;
    return -1;
  }
};

/// Inflate a zlib stream produced by the core. Empty on malformed input.
std::vector<uint8_t> inflate_fixed(const std::vector<uint8_t>& zlib) {
  std::vector<uint8_t> out;
  if (zlib.size() < 6) return out;
  Inflater in{zlib.data() + 2, zlib.size() - 6};   // skip 2-byte header, 4-byte adler

  static const int kLenBase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19,
                                 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
                                 131, 163, 195, 227, 258};
  static const int kLenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                  3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const int kDistBase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65,
                                  97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                                  2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const int kDistExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                   7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

  for (;;) {
    const int final_block = int(in.bits(1));
    const int kind = int(in.bits(2));
    if (kind != 1 || in.bad) return {};   // this core only emits fixed Huffman
    for (;;) {
      const int sym = in.symbol();
      if (in.bad) return {};
      if (sym == 256) break;
      if (sym < 256) { out.push_back(uint8_t(sym)); continue; }
      const int li = sym - 257;
      if (li < 0 || li > 28) return {};
      const int len = kLenBase[li] + int(in.bits(kLenExtra[li]));
      const int di = int(in.code(5));
      if (di > 29) return {};
      const int dist = kDistBase[di] + int(in.bits(kDistExtra[di]));
      if (dist <= 0 || size_t(dist) > out.size()) return {};
      const size_t from = out.size() - size_t(dist);
      for (int i = 0; i < len; i++) out.push_back(out[from + size_t(i)]);
    }
    if (final_block) break;
  }
  return out;
}

uint32_t be32_at(const std::vector<uint8_t>& v, size_t at) {
  return (uint32_t(v[at]) << 24) | (uint32_t(v[at + 1]) << 16) |
         (uint32_t(v[at + 2]) << 8) | uint32_t(v[at + 3]);
}

}  // namespace

/**
 * A PNG the core writes decodes back to the pixels that went in.
 *
 * Read with a decoder that shares nothing with the encoder — an independent
 * fixed-Huffman inflate above, plus the container walked chunk by chunk with
 * every CRC recomputed. A hand-rolled DEFLATE that only its own author can
 * read is not an encoder, it is a private format.
 */
TEST(a_png_decodes_back_to_its_pixels) {
  // Flat runs, a gradient and a hard checker edge: the three things filtering
  // and matching each get wrong in different ways.
  const int w = 137, h = 91;
  std::vector<uint32_t> pixels(size_t(w) * size_t(h));
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const uint32_t r = uint32_t(x * 255 / w);
      const uint32_t g = uint32_t(y * 255 / h);
      const uint32_t b = ((x / 8) + (y / 8)) % 2 ? 240u : 16u;
      const uint32_t a = x < w / 2 ? 255u : 128u;
      pixels[size_t(y) * size_t(w) + size_t(x)] = r | (g << 8) | (b << 16) | (a << 24);
    }
  }

  size_t len = 0;
  uint8_t* encoded = pf_png_encode(pixels.data(), w, h, &len);
  CHECK(encoded != nullptr);
  if (!encoded) return;
  const std::vector<uint8_t> png(encoded, encoded + len);
  pf_buffer_free(encoded);

  const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  CHECK(std::memcmp(png.data(), signature, 8) == 0);

  std::vector<uint8_t> idat;
  std::string order;
  size_t p = 8;
  while (p + 12 <= png.size()) {
    const uint32_t n = be32_at(png, p);
    const std::string type(png.begin() + long(p) + 4, png.begin() + long(p) + 8);
    order += type + " ";
    // Every chunk carries a CRC over its type and payload; a wrong one is how
    // a decoder decides the file is corrupt.
    CHECK_EQ(be32_at(png, p + 8 + n), pf::crc32(png.data() + p + 4, n + 4));
    if (type == "IHDR") {
      CHECK_EQ(int(be32_at(png, p + 8)), w);
      CHECK_EQ(int(be32_at(png, p + 12)), h);
      CHECK_EQ(int(png[p + 16]), 8);   // bit depth
      CHECK_EQ(int(png[p + 17]), 6);   // truecolour with alpha
    } else if (type == "IDAT") {
      idat.insert(idat.end(), png.begin() + long(p) + 8,
                  png.begin() + long(p) + 8 + long(n));
    }
    p += 12 + n;
  }
  CHECK(order == "IHDR IDAT IEND ");
  CHECK_EQ(p, png.size());

  const std::vector<uint8_t> raw = inflate_fixed(idat);
  const size_t stride = size_t(w) * 4;
  CHECK_EQ(raw.size(), size_t(h) * (stride + 1));
  if (raw.size() != size_t(h) * (stride + 1)) return;

  // The declared Adler-32 has to match what actually came out.
  CHECK_EQ(be32_at(idat, idat.size() - 4), pf::adler32(raw.data(), raw.size()));

  int wrong = 0;
  for (int y = 0; y < h; y++) {
    const uint8_t* row = raw.data() + size_t(y) * (stride + 1);
    CHECK_EQ(int(row[0]), 1);   // Sub, on every row
    std::vector<uint8_t> line(row + 1, row + 1 + stride);
    for (size_t i = 4; i < stride; i++) line[i] = uint8_t(line[i] + line[i - 4]);
    for (int x = 0; x < w; x++) {
      const uint32_t want = pixels[size_t(y) * size_t(w) + size_t(x)];
      for (int c = 0; c < 4; c++) {
        if (line[size_t(x) * 4 + size_t(c)] != uint8_t((want >> (8 * c)) & 0xff)) {
          wrong++;
        }
      }
    }
  }
  CHECK_EQ(wrong, 0);
  std::printf("     %d x %d in %zu bytes, %.1fx smaller than raw\n", w, h, len,
              double(pixels.size() * 4) / double(len));
}

TEST(png_rejects_nothing_to_encode) {
  size_t len = 123;
  CHECK(pf_png_encode(nullptr, 4, 4, &len) == nullptr);
  CHECK_EQ(len, size_t(0));
  const uint32_t one = 0;
  CHECK(pf_png_encode(&one, 0, 4, &len) == nullptr);
  CHECK(pf_png_encode(&one, 4, -1, &len) == nullptr);
  // One pixel is a legal image and must survive the same path.
  uint8_t* tiny = pf_png_encode(&one, 1, 1, &len);
  CHECK(tiny != nullptr);
  CHECK(len > 8);
  pf_buffer_free(tiny);
}

/**
 * The core's own decoder reads the core's own writer.
 *
 * The test above walks the container by hand to prove the encoder; this one
 * is the round trip through decode_png, which is what a client importing
 * artwork actually calls. Same pixels in and out, or the pair is no use.
 */
TEST(the_decoder_reads_what_the_encoder_wrote) {
  const int w = 137, h = 91;
  std::vector<uint32_t> pixels(size_t(w) * size_t(h));
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      // Flat runs, a gradient and a hard edge, for the same reason as above.
      const uint32_t r = uint32_t(x * 255 / w);
      const uint32_t g = uint32_t(y * 255 / h);
      const uint32_t b = ((x / 8) + (y / 8)) % 2 ? 0xf0u : 0x10u;
      const uint32_t a = x < w / 2 ? 0xffu : 0x80u;
      pixels[size_t(y) * size_t(w) + size_t(x)] = r | (g << 8) | (b << 16) | (a << 24);
    }
  }
  const std::vector<uint8_t> png = pf::encode_png(pixels.data(), w, h);
  CHECK(!png.empty());

  int got_w = 0, got_h = 0;
  const std::vector<uint32_t> back = pf::decode_png(png.data(), png.size(), &got_w, &got_h);
  CHECK_EQ(got_w, w);
  CHECK_EQ(got_h, h);
  CHECK_EQ(back.size(), pixels.size());
  if (back.size() != pixels.size()) return;
  int wrong = 0;
  for (size_t i = 0; i < pixels.size(); i++) wrong += back[i] != pixels[i];
  CHECK_EQ(wrong, 0);

  // One pixel, which is where an off-by-one in the row filters shows up.
  const uint32_t single = 0x8040201fu;
  const std::vector<uint8_t> one_png = pf::encode_png(&single, 1, 1);
  const std::vector<uint32_t> one_back = pf::decode_png(one_png.data(), one_png.size());
  CHECK_EQ(one_back.size(), size_t(1));
  if (one_back.size() == 1) CHECK_EQ(one_back[0], single);
}

/**
 * And a PNG this project did not write.
 *
 * Our encoder only ever emits fixed Huffman codes, so a round trip through it
 * never exercises the dynamic codes that every other encoder produces — which
 * is most of what an inflate has to do. The icon atlases (made in a browser by
 * tools/icongen) and the app icon (tools/make_app_icon.py) are checked in, so
 * this runs on a bare clone with no game and no corpus.
 */
TEST(the_decoder_reads_pngs_from_other_tools) {
  struct Sheet { const char* path; int w; int h; };
  const Sheet kSheets[] = {
      {"/src/PUDForgeApp/res/atlas-16.png", 2752, 16},
      {"/packaging/linux/icons/hicolor/128x128/apps/io.github.pudforge.PUDForge.png", 128, 128},
  };
  for (const Sheet& sheet : kSheets) {
    std::vector<uint8_t> bytes;
    if (!pf::read_file(pft::g_root + sheet.path, bytes)) {
      pft::skip("no icon sheet");
      return;
    }
    int w = 0, h = 0;
    const std::vector<uint32_t> pixels = pf::decode_png(bytes.data(), bytes.size(), &w, &h);
    CHECK_EQ(w, sheet.w);
    CHECK_EQ(h, sheet.h);
    CHECK_EQ(pixels.size(), size_t(sheet.w) * size_t(sheet.h));
    if (pixels.size() != size_t(sheet.w) * size_t(sheet.h)) continue;

    // Artwork, so it has to have both drawn and transparent pixels in it: an
    // inflate that quietly produced zeros would pass a size check alone.
    int opaque = 0, clear = 0;
    for (uint32_t p : pixels) {
      if ((p >> 24) == 0) clear++;
      else if ((p >> 24) == 255) opaque++;
    }
    CHECK(opaque > 0);
    CHECK(clear > 0);
    std::printf("     %-28s %4d x %-4d %6d opaque, %6d clear\n", sheet.path, w, h,
                opaque, clear);
  }
}

/**
 * The Remastered sidecar, read for the six fields that matter.
 *
 * The trap this is really about: a frame's value object has fields named `x`,
 * `y`, `w` and `h`, and so do the two nested boxes inside it. A reader that
 * searches for a name without respecting nesting finds whichever comes first,
 * which is how a sprite ends up cut from the wrong rectangle.
 */
TEST(an_atlas_sidecar_gives_up_its_frames) {
  static const char kSidecar[] =
      "{\"frames\": {\n"
      "  \"grunt_0\": { \"frame\": {\"x\":1,\"y\":2,\"w\":10,\"h\":20},\n"
      "                 \"rotated\": false, \"trimmed\": true,\n"
      "                 \"spriteSourceSize\": {\"x\":3,\"y\":4,\"w\":10,\"h\":20},\n"
      "                 \"sourceSize\": {\"w\":72,\"h\":72} },\n"
      "  \"grunt_10\": { \"frame\": {\"x\":30,\"y\":40,\"w\":5,\"h\":6},\n"
      "                  \"rotated\": true, \"trimmed\": true,\n"
      "                  \"spriteSourceSize\": {\"x\":0,\"y\":0,\"w\":5,\"h\":6},\n"
      "                  \"sourceSize\": {\"w\":72,\"h\":72} },\n"
      "  \"grunt_2\": { \"frame\": {\"x\":7,\"y\":8,\"w\":9,\"h\":9},\n"
      "                 \"rotated\": false, \"trimmed\": false,\n"
      "                 \"spriteSourceSize\": {\"x\":0,\"y\":0,\"w\":9,\"h\":9},\n"
      "                 \"sourceSize\": {\"w\":72,\"h\":72} },\n"
      "  \"peon_0\": { \"frame\": {\"x\":50,\"y\":60,\"w\":4,\"h\":4},\n"
      "                \"rotated\": false, \"trimmed\": false,\n"
      "                \"spriteSourceSize\": {\"x\":0,\"y\":0,\"w\":4,\"h\":4},\n"
      "                \"sourceSize\": {\"w\":72,\"h\":72} }\n"
      "}, \"meta\": { \"app\": \"texturepacker\", \"format\": \"RGBA8888\",\n"
      "              \"size\": {\"w\":512,\"h\":256}, \"scale\": \"1\" }}";

  pf::HdAtlas atlas;
  CHECK(pf::parse_hd_atlas(kSidecar, sizeof(kSidecar) - 1, atlas));
  CHECK_EQ(atlas.width, 512);
  CHECK_EQ(atlas.height, 256);
  CHECK_EQ(int(atlas.frames.size()), 4);

  // The outer rectangle, not either of the nested ones that repeat its names.
  const pf::HdFrame* first = nullptr;
  for (const pf::HdFrame& f : atlas.frames) if (f.key == "grunt_0") first = &f;
  CHECK(first != nullptr);
  if (first) {
    CHECK_EQ(first->x, 1);
    CHECK_EQ(first->y, 2);
    CHECK_EQ(first->w, 10);
    CHECK_EQ(first->h, 20);
    CHECK_EQ(first->offset_x, 3);
    CHECK_EQ(first->offset_y, 4);
    CHECK_EQ(first->source_w, 72);
    CHECK(!first->rotated);
  }

  // A sprite is its frames in frame order, and 10 sorts after 2 rather than
  // between 0 and 2 the way a string compare would put it.
  const std::vector<const pf::HdFrame*> grunt = atlas.sprite("grunt");
  CHECK_EQ(int(grunt.size()), 3);
  if (grunt.size() == 3) {
    CHECK(grunt[0]->key == "grunt_0");
    CHECK(grunt[1]->key == "grunt_2");
    CHECK(grunt[2]->key == "grunt_10");
    CHECK(grunt[2]->rotated);
  }
  // And a stem is a whole name: "grunt" must not answer for "grunt_hero".
  CHECK_EQ(int(atlas.sprite("peon").size()), 1);
  CHECK_EQ(int(atlas.sprite("run").size()), 0);
  CHECK(!pf::parse_hd_atlas("{\"meta\":{}}", 11, atlas));
}

/**
 * Cutting a frame out: put back where it was trimmed from, then shrunk.
 *
 * The alpha half of this is the one that bites. Averaging colour across
 * transparent pixels without premultiplying pulls every soft edge towards
 * black, which shows up as a dark fringe round each sprite — the same trap
 * the retired Win32 icon sheets hit from the encoding side.
 */
TEST(a_cut_frame_keeps_its_place_and_its_edges) {
  const int aw = 16, ah = 16;
  std::vector<uint32_t> atlas(size_t(aw) * size_t(ah), 0);
  // Four opaque red pixels at (2,2), on an otherwise empty sheet.
  for (int y = 2; y < 4; y++) {
    for (int x = 2; x < 4; x++) atlas[size_t(y) * aw + size_t(x)] = 0xff0000ffu;
  }
  pf::HdFrame frame;
  frame.key = "test_0";
  frame.x = 2; frame.y = 2; frame.w = 2; frame.h = 2;
  frame.offset_x = 4; frame.offset_y = 6;
  frame.source_w = 8; frame.source_h = 8;

  // At the artwork's own scale it comes back un-trimmed and unscaled.
  int w = 0, h = 0;
  std::vector<uint32_t> cut =
      pf::cut_hd_frame(atlas.data(), aw, ah, frame, pf::kHdPixelsPerTile, &w, &h);
  CHECK_EQ(w, 8);
  CHECK_EQ(h, 8);
  if (w == 8 && h == 8) {
    CHECK_EQ(cut[size_t(6) * 8 + 4], 0xff0000ffu);   // where the offset puts it
    CHECK_EQ(cut[0], 0u);                            // and nothing anywhere else
  }

  // At half the tile size the whole source box halves with it, padding and
  // all, so frames still line up with each other.
  cut = pf::cut_hd_frame(atlas.data(), aw, ah, frame, pf::kHdPixelsPerTile / 2, &w, &h);
  CHECK_EQ(w, 4);
  CHECK_EQ(h, 4);

  // The fringe test: one opaque white pixel among three transparent ones,
  // averaged down to a single pixel. Premultiplied that is white at a quarter
  // alpha; averaged straight it is a quarter-grey, which is the bug.
  std::vector<uint32_t> corner(4, 0x00000000u);
  corner[0] = 0xffffffffu;
  pf::HdFrame quad;
  quad.key = "q_0";
  quad.x = 0; quad.y = 0; quad.w = 2; quad.h = 2;
  quad.source_w = 2; quad.source_h = 2;
  const std::vector<uint32_t> one =
      pf::cut_hd_frame(corner.data(), 2, 2, quad, pf::kHdPixelsPerTile / 2, &w, &h);
  CHECK_EQ(w, 1);
  CHECK_EQ(h, 1);
  if (one.size() == 1) {
    CHECK_EQ(one[0] & 0xffu, 0xffu);            // red channel still full
    CHECK_EQ((one[0] >> 8) & 0xffu, 0xffu);     // green
    CHECK_EQ((one[0] >> 16) & 0xffu, 0xffu);    // blue
    CHECK_EQ((one[0] >> 24) & 0xffu, 63u);      // and a quarter of the alpha
  }
}

/**
 * Every sidecar the installed game ships, read end to end.
 *
 * The hand-written one above pins the shape; this pins that the shape is
 * actually what TexturePacker wrote, across all of them, with every rectangle
 * inside the sheet it claims to be cut from.
 */
TEST(the_installed_atlases_all_parse) {
  const std::string hd = pft::hd_art_dir();
  if (hd.empty()) { pft::skip("no Remastered artwork"); return; }

  int sidecars = 0;
  long frames = 0, outside = 0;
  for (const std::string& path : pft::files_under(hd, ".json")) {
    std::vector<uint8_t> bytes;
    if (!pf::read_file(path, bytes) || bytes.empty()) continue;
    pf::HdAtlas atlas;
    if (!pf::parse_hd_atlas(reinterpret_cast<const char*>(bytes.data()), bytes.size(),
                            atlas)) {
      continue;   // waterMasks and the like carry no frames
    }
    sidecars++;
    frames += long(atlas.frames.size());
    for (const pf::HdFrame& f : atlas.frames) {
      const bool fits = f.x >= 0 && f.y >= 0 && f.w > 0 && f.h > 0 &&
                        f.x + (f.rotated ? f.h : f.w) <= atlas.width &&
                        f.y + (f.rotated ? f.w : f.h) <= atlas.height;
      if (!fits) outside++;
    }
  }
  std::printf("     %d sidecars, %ld frames, %ld outside their sheet\n", sidecars,
              frames, outside);
  CHECK(sidecars > 0);
  CHECK(frames > 0);
  CHECK_EQ(outside, 0);
}

/**
 * A sprite made of pixels draws like any other.
 *
 * This is the seam the whole module rests on: the Remastered artwork becomes
 * an ordinary `pf_sprite`, so the sprite set, the renderer and every caller of
 * pf_sprite_draw carry on unchanged rather than growing a second path.
 */
TEST(a_sprite_can_be_pixels_instead_of_a_grp) {
  const int w = 4, h = 3, frames = 2;
  std::vector<uint32_t> pixels(size_t(w) * size_t(h) * size_t(frames), 0);
  for (int f = 0; f < frames; f++) {
    for (int i = 0; i < w * h; i++) {
      // Frame 0 solid red, frame 1 solid blue, both fully opaque except one
      // transparent pixel that must be left alone when drawn.
      const uint32_t colour = f == 0 ? 0xff0000ffu : 0xffff0000u;
      pixels[size_t(f) * size_t(w * h) + size_t(i)] = i == 5 ? 0u : colour;
    }
  }

  pf_status st = PF_OK;
  pf_sprite* sprite =
      pf_sprite_open_rgba(pixels.data(), w, h, frames, PF_TILE_PX, &st);
  CHECK(sprite != nullptr);
  CHECK_EQ(st, PF_OK);
  if (!sprite) return;
  CHECK_EQ(pf_sprite_width(sprite), w);
  CHECK_EQ(pf_sprite_height(sprite), h);
  CHECK_EQ(pf_sprite_frame_count(sprite), frames);

  // Drawn with no tileset art at all: a sprite that is already pixels needs no
  // palette, which is the point.
  std::vector<uint32_t> out(size_t(w) * size_t(h), 0xdeadbeefu);
  CHECK_EQ(pf_sprite_draw(sprite, 1, 0, nullptr, out.data()), PF_OK);
  CHECK_EQ(out[0], 0xffff0000u);
  CHECK_EQ(out[5], 0xdeadbeefu);        // the transparent pixel, untouched
  CHECK_EQ(pf_sprite_draw(sprite, 0, 0, nullptr, out.data()), PF_OK);
  CHECK_EQ(out[0], 0xff0000ffu);
  CHECK(pf_sprite_draw(sprite, frames, 0, nullptr, out.data()) != PF_OK);

  // And it goes into a sprite set like any other, which is what the renderer
  // is handed.
  pf_sprite_set* set = pf_sprite_set_create();
  CHECK(set != nullptr);
  if (set) {
    CHECK_EQ(pf_sprite_set_add(set, 0x00, 0, sprite), PF_OK);   // takes ownership
    CHECK(pf_sprite_set_has(set, 0x00, 0));
    CHECK(!pf_sprite_set_has(set, 0x01, 0));
    pf_sprite_set_free(set);
  }

  // The sizes that are not a sprite.
  CHECK(pf_sprite_open_rgba(nullptr, w, h, frames, PF_TILE_PX, &st) == nullptr);
  CHECK(pf_sprite_open_rgba(pixels.data(), 0, h, frames, PF_TILE_PX, &st) == nullptr);
  CHECK(pf_sprite_open_rgba(pixels.data(), w, h, 0, PF_TILE_PX, &st) == nullptr);
}

/**
 * The HD terrain atlas skips the blanks, and by exactly as many as it should.
 *
 * A tileset opens with 16 blank megatiles and the atlas holds 16 fewer frames
 * than the tileset has megatiles, in all four. So a megatile's frame is its
 * index less 16, and the blanks have none — which is the whole mapping, but
 * only while that 16 keeps holding, so it is asserted against the artwork
 * rather than trusted.
 */
TEST(hd_terrain_frames_line_up_with_the_megatiles) {
  // The arithmetic first, which needs no game.
  CHECK_EQ(pf::hd_terrain_frame(0, 356), -1);      // a blank at the front
  CHECK_EQ(pf::hd_terrain_frame(15, 356), -1);
  CHECK_EQ(pf::hd_terrain_frame(16, 356), 0);      // the first drawn one
  CHECK_EQ(pf::hd_terrain_frame(371, 356), 355);   // and the last
  CHECK_EQ(pf::hd_terrain_frame(372, 356), -1);    // past the end
  CHECK_EQ(pf::hd_terrain_frame(-1, 356), -1);

  const std::string hd = pft::hd_art_dir();
  if (hd.empty() || !pft::have_art()) {
    pft::skip("no HD artwork or no tilesets");
    return;
  }

  struct Set { const char* name; int id; const char* atlas; };
  const Set kSets[] = {{"forest", PF_TILESET_FOREST, "bgs_Forest"},
                       {"winter", PF_TILESET_WINTER, "bgs_Ice"},
                       {"wasteland", PF_TILESET_WASTELAND, "bgs_Swamp"},
                       {"swamp", PF_TILESET_SWAMP, "bgs_XSwamp"}};
  int checked = 0;
  for (const Set& set : kSets) {
    std::vector<uint8_t> bytes;
    if (!pf::read_file(hd + "/bgs/" + set.atlas + ".json", bytes)) continue;
    pf::HdAtlas atlas;
    if (!pf::parse_hd_atlas(reinterpret_cast<const char*>(bytes.data()), bytes.size(),
                            atlas)) continue;
    pf_status st = PF_OK;
    pf_tileset_art* art = pf_tileset_art_open(pft::g_bgs_dir.c_str(), set.id, &st);
    if (!art) continue;
    const int megatiles = pf_tileset_art_megatile_count(art);

    int leading_blank = 0;
    while (leading_blank < megatiles && pf_tileset_art_is_blank(art, leading_blank)) {
      leading_blank++;
    }
    std::printf("     %-10s %3d megatiles, %3d frames, %d blank at the front\n",
                set.name, megatiles, int(atlas.frames.size()), leading_blank);
    CHECK_EQ(leading_blank, pf::kHdTerrainSkipped);
    CHECK_EQ(megatiles - int(atlas.frames.size()), pf::kHdTerrainSkipped);
    // And every drawn megatile has a frame, the last one included.
    CHECK_EQ(pf::hd_terrain_frame(pf::kHdTerrainSkipped, int(atlas.frames.size())), 0);
    CHECK(pf::hd_terrain_frame(megatiles - 1, int(atlas.frames.size())) >= 0);
    // The tiles are square and the size the scale rule is built on.
    if (!atlas.frames.empty()) {
      CHECK_EQ(atlas.frames[0].source_w, pf::kHdPixelsPerTile);
      CHECK_EQ(atlas.frames[0].source_h, pf::kHdPixelsPerTile);
    }
    pf_tileset_art_free(art);
    checked++;
  }
  if (!checked) pft::skip("no tileset pairs to compare");
}

/**
 * Turning the Remastered artwork off is a null cache, not a reopened tileset:
 * the SDL editor's maps hold the tileset's pointer, and reopening it would
 * leave every one of them drawing through a freed one.
 */
TEST(a_null_cache_takes_the_remastered_tiles_off_again) {
  const std::string hd = pft::hd_art_dir();
  if (hd.empty() || !pft::have_art()) {
    pft::skip("no HD artwork or no tilesets");
    return;
  }
  std::vector<uint8_t> json, png;
  if (!pf::read_file(hd + "/bgs/bgs_Forest.json", json) ||
      !pf::read_file(hd + "/bgs/bgs_Forest.png", png)) {
    pft::skip("no forest terrain atlas");
    return;
  }
  pf_hd_cache* cache = pf_hd_cache_create(64, "test");
  CHECK(pf_hd_cache_add_terrain(cache, PF_TILESET_FOREST,
                                reinterpret_cast<const char*>(json.data()), json.size(),
                                png.data(), png.size()) > 0);
  pf_status st = PF_OK;
  pf_tileset_art* art = pf_tileset_art_open(pft::g_bgs_dir.c_str(), PF_TILESET_FOREST, &st);
  CHECK(art != nullptr);
  if (art) {
    CHECK(pf_tileset_art_use_hd(art, cache, PF_TILESET_FOREST) > 0);
    CHECK_EQ(pf_tileset_art_hd_size(art), 64);
    CHECK_EQ(pf_tileset_art_use_hd(art, nullptr, PF_TILESET_FOREST), 0);
    CHECK_EQ(pf_tileset_art_hd_size(art), 0);
    pf_tileset_art_free(art);
  }
  pf_hd_cache_free(cache);
}

/**
 * What an import would actually fetch.
 *
 * The whole case for the module is that this list is small: the atlases hold
 * about thirty thousand frames and an editor draws idle poses, so if this ever
 * starts returning thousands the memory budget in docs/hd_art.md is wrong.
 */
TEST(the_import_list_is_the_small_one) {
  const std::vector<pf::HdWanted> wanted = pf::hd_wanted_sprites();
  CHECK(!wanted.empty());

  long frames = 0;
  int most = 0;
  for (const pf::HdWanted& w : wanted) {
    CHECK(!w.stem.empty());
    CHECK(!w.race.empty());
    CHECK(w.frames >= 1);
    // Five facings is what the artwork holds; a sprite wanting more than that
    // is this list having grown a second meaning.
    CHECK(w.frames <= 5);
    frames += w.frames;
    most = std::max(most, w.frames);
    // The stem is a file name, not a path: the race was split off it.
    CHECK(w.stem.find('/') == std::string::npos);
  }
  std::printf("     %zu sprites, %ld frames, at most %d facings\n", wanted.size(),
              frames, most);
  CHECK(frames < 1000);

  // One entry per sprite. A Footman and an Attack Peasant share human/peon,
  // so the forest's list is shorter than the unit table it came from; the
  // tilesets' own buildings, mines, walls and critters are one frame each.
  int forest = 0;
  for (const pf::HdWanted& w : wanted) {
    forest += w.stem.size() < 2 || w.stem[1] != '_' ? 1 : 0;
  }
  CHECK(forest < pf::kUnitCount);
  for (size_t i = 0; i < wanted.size(); i++) {
    for (size_t j = i + 1; j < wanted.size(); j++) {
      CHECK(!(wanted[i].race == wanted[j].race && wanted[i].stem == wanted[j].stem));
    }
  }
}

/**
 * The cache survives a trip through bytes, and refuses one it should not use.
 */
TEST(the_cache_round_trips_and_knows_when_it_is_stale) {
  pf::HdCache cache;
  cache.tile_px = 64;
  cache.stamp = "build-1.2.3";
  for (int unit = 0; unit < 3; unit++) {
    pf::HdCachedSprite sprite;
    // The two the Footman and the Peasant actually draw, plus one that is
    // nobody's, so find() has something to miss on.
    sprite.race = unit == 1 ? "orc" : "human";
    sprite.stem = unit == 0 ? "grunt" : unit == 1 ? "grunt" : "nosuchsprite";
    sprite.width = 3 + unit;
    sprite.height = 2 + unit;
    sprite.frames = 1 + unit;
    sprite.pixels.assign(size_t(sprite.width) * size_t(sprite.height) * size_t(sprite.frames),
                         0u);
    for (size_t i = 0; i < sprite.pixels.size(); i++) {
      sprite.pixels[i] = uint32_t(i * 2654435761u) | 0xff000000u;
    }
    cache.sprites.push_back(std::move(sprite));
  }

  const std::vector<uint8_t> bytes = pf::write_hd_cache(cache);
  CHECK(bytes.size() > 20);

  pf::HdCache back;
  CHECK(pf::read_hd_cache(bytes.data(), bytes.size(), 64, "build-1.2.3", back));
  CHECK_EQ(back.tile_px, 64);
  CHECK(back.stamp == "build-1.2.3");
  CHECK_EQ(int(back.sprites.size()), 3);
  for (size_t i = 0; i < cache.sprites.size() && i < back.sprites.size(); i++) {
    CHECK(back.sprites[i].race == cache.sprites[i].race);
    CHECK(back.sprites[i].stem == cache.sprites[i].stem);
    CHECK_EQ(back.sprites[i].width, cache.sprites[i].width);
    CHECK_EQ(back.sprites[i].frames, cache.sprites[i].frames);
    CHECK(back.sprites[i].pixels == cache.sprites[i].pixels);
  }
  // Looked up by unit, through the same table the classic path uses: unit 0
  // is the Footman, which draws human/grunt, and unit 1 the Grunt.
  CHECK(back.find(0x00) != nullptr);
  CHECK(back.find(0x01) != nullptr);
  if (back.find(0x00) && back.find(0x01)) {
    CHECK(back.find(0x00)->race == "human");
    CHECK(back.find(0x01)->race == "orc");
  }
  CHECK(back.find(999) == nullptr);
  CHECK(back.find(-1) == nullptr);

  // Another tile size, or another game build, is a rebuild rather than art.
  pf::HdCache rejected;
  CHECK(!pf::read_hd_cache(bytes.data(), bytes.size(), 96, "build-1.2.3", rejected));
  CHECK(!pf::read_hd_cache(bytes.data(), bytes.size(), 64, "build-9.9.9", rejected));

  // And a file cut short is refused rather than read as an enormous one.
  CHECK(!pf::read_hd_cache(bytes.data(), bytes.size() / 2, 64, "build-1.2.3", rejected));
  CHECK(!pf::read_hd_cache(bytes.data(), 4, 64, "build-1.2.3", rejected));
}

/**
 * Which sprite a unit draws on each tileset, by name alone.
 */
TEST(a_tileset_asks_for_its_own_sprite_before_the_forests) {
  using Stems = std::vector<std::pair<std::string, std::string>>;
  // The Town Hall: the forest's everywhere, a tileset's own first.
  CHECK((pf::hd_sprite_stems(0x4a, PF_TILESET_FOREST) == Stems{{"human", "thall"}}));
  CHECK(pf::hd_sprite_stems(0x4a, PF_TILESET_WINTER) ==
        (Stems{{"human", "s_thall"}, {"human", "thall"}}));
  CHECK(pf::hd_sprite_stems(0x4a, PF_TILESET_WASTELAND) ==
        (Stems{{"human", "l_thall"}, {"human", "thall"}}));
  CHECK(pf::hd_sprite_stems(0x4a, PF_TILESET_SWAMP) ==
        (Stems{{"human", "x_thall"}, {"human", "thall"}}));
  // The names the sheets shortened.
  const Stems inventor = pf::hd_sprite_stems(0x44, PF_TILESET_WINTER);
  CHECK(std::find(inventor.begin(), inventor.end(),
                  std::make_pair(std::string("human"), std::string("s_inv"))) != inventor.end());
  CHECK(pf::hd_sprite_stems(0x5b, PF_TILESET_SWAMP)[1].second == "x_blakrk");
  // The critter is another animal, the walls another name.
  CHECK(pf::hd_sprite_stems(0x39, PF_TILESET_SWAMP)[0].second == "hellhog");
  CHECK(pf::hd_sprite_stems(0x39, PF_TILESET_WINTER)[0].second == "seal");
  CHECK(pf::hd_sprite_stems(0x67, PF_TILESET_WINTER)[0].second == "iwalunit");
  CHECK(pf::hd_sprite_stems(0x68, PF_TILESET_WASTELAND)[0].second == "swalunit");
  // A slot with no artwork asks for nothing, on any tileset.
  CHECK(pf::hd_sprite_stems(0x22, PF_TILESET_WINTER).empty());
  CHECK(pf::hd_sprite_stems(-1, PF_TILESET_FOREST).empty());
}

/**
 * Every building a tileset's sheet draws for itself is one the editor asks
 * for: a sprite named there and reached by no unit would be a winter keep
 * drawn in forest colours.
 */
TEST(every_tileset_building_in_the_sheets_is_asked_for) {
  const std::string hd = pft::hd_art_dir();
  if (hd.empty()) { pft::skip("no Remastered artwork"); return; }
  struct Sheet { const char* race; const char* name; int tileset; const char* prefix; };
  static const Sheet kSheets[] = {
      {"human", "winter", PF_TILESET_WINTER, "s_"}, {"orc", "winter", PF_TILESET_WINTER, "s_"},
      {"human", "swamp", PF_TILESET_WASTELAND, "l_"}, {"orc", "swamp", PF_TILESET_WASTELAND, "l_"},
      {"human", "xswamp", PF_TILESET_SWAMP, "x_"}, {"orc", "xswamp", PF_TILESET_SWAMP, "x_"}};
  int reached = 0;
  for (const Sheet& sheet : kSheets) {
    std::vector<uint8_t> json;
    const std::string path =
        hd + "/unit/units_" + sheet.race + "_" + sheet.name + "_sprites.json";
    if (!pf::read_file(path, json)) { pft::skip("a unit sheet is missing"); return; }
    pf::HdAtlas atlas;
    CHECK(pf::parse_hd_atlas(reinterpret_cast<const char*>(json.data()), json.size(), atlas));
    std::vector<std::string> stems;
    for (const pf::HdFrame& f : atlas.frames) {
      // An animated frame is "<stem>_<n>_f0" and on (hd_art.cpp, frame_key).
      std::string key = f.key;
      if (const size_t at = key.rfind("_f"); at != std::string::npos && at + 2 < key.size() &&
          std::isdigit(static_cast<unsigned char>(key[at + 2]))) {
        key.resize(at);
      }
      const std::string stem = key.substr(0, key.rfind('_'));
      if (stem.rfind(sheet.prefix, 0) != 0) continue;
      // The first construction stages (ship1, ref1, oplat1): the editor draws
      // the finished building, which is the second.
      if (stem.back() == '1') continue;
      if (std::find(stems.begin(), stems.end(), stem) == stems.end()) stems.push_back(stem);
    }
    for (const std::string& stem : stems) {
      bool asked = false;
      for (int unit = 0; unit < pf::kUnitCount && !asked; unit++) {
        for (const auto& [race, want] : pf::hd_sprite_stems(unit, sheet.tileset)) {
          asked = asked || (race == sheet.race && want == stem);
        }
      }
      if (!asked) std::printf("     nobody asks for %s/%s\n", sheet.race, stem.c_str());
      CHECK(asked);
      reached++;
    }
  }
  std::printf("     %d tileset buildings\n", reached);
  CHECK(reached > 40);
}

/**
 * The import end to end, for the tileset variants and the command icons:
 * a winter Town Hall is not the forest's, and an icon comes out coloured for
 * its owner.
 */
TEST(the_import_gives_each_tileset_its_own_buildings_and_icons) {
  const std::string hd = pft::hd_art_dir();
  if (hd.empty()) { pft::skip("no Remastered artwork"); return; }
  pf_hd_cache* cache = pf_hd_cache_create(64, "test");
  auto add = [&](const std::string& name, bool masks) {
    std::vector<uint8_t> json, png;
    const std::string base = hd + "/unit/" + name;
    if (!pf::read_file(base + ".json", json) || !pf::read_file(base + ".png", png)) return -1;
    const char* text = reinterpret_cast<const char*>(json.data());
    return masks ? pf_hd_cache_add_masks(cache, (base + ".json").c_str(), text, json.size(),
                                         png.data(), png.size())
                 : pf_hd_cache_add_atlas(cache, (base + ".json").c_str(), text, json.size(),
                                         png.data(), png.size());
  };
  CHECK(add("units_human_forest_sprites", false) > 0);
  CHECK(add("units_human_winter_sprites", false) > 0);
  CHECK(add("units_human_winter_masks", true) > 0);

  pf_sprite* forest = pf_hd_cache_tileset_sprite(cache, 0x4a, PF_TILESET_FOREST, 0, nullptr);
  pf_sprite* winter = pf_hd_cache_tileset_sprite(cache, 0x4a, PF_TILESET_WINTER, 0, nullptr);
  // The swamp sheet was not imported: the forest's, rather than nothing.
  pf_sprite* swamp = pf_hd_cache_tileset_sprite(cache, 0x4a, PF_TILESET_SWAMP, 0, nullptr);
  // The inventor through the shortened name.
  pf_sprite* inventor = pf_hd_cache_tileset_sprite(cache, 0x44, PF_TILESET_WINTER, 0, nullptr);
  CHECK(forest && winter && swamp && inventor);
  if (forest && winter && swamp) {
    const int w = pf_sprite_width(forest), h = pf_sprite_height(forest);
    std::vector<uint32_t> a(size_t(w) * size_t(h)), b(a.size()), c(a.size());
    CHECK(pf_sprite_draw(forest, 0, 0, nullptr, a.data()) == PF_OK);
    CHECK(pf_sprite_draw(swamp, 0, 0, nullptr, c.data()) == PF_OK);
    CHECK(a == c);
    if (pf_sprite_width(winter) == w && pf_sprite_height(winter) == h) {
      CHECK(pf_sprite_draw(winter, 0, 0, nullptr, b.data()) == PF_OK);
      CHECK(a != b);
    }
  }
  // A winter Town Hall for two players: the mask, a byte a pixel, still tints.
  pf_sprite* blue = pf_hd_cache_tileset_sprite(cache, 0x4a, PF_TILESET_WINTER, 1, nullptr);
  CHECK(blue != nullptr);
  if (winter && blue) {
    const int w = pf_sprite_width(winter), h = pf_sprite_height(winter);
    std::vector<uint32_t> a(size_t(w) * size_t(h)), b(a.size());
    pf_sprite_draw(winter, 0, 0, nullptr, a.data());
    pf_sprite_draw(blue, 0, 1, nullptr, b.data());
    CHECK(a != b);
  }
  for (pf_sprite* s : {forest, winter, swamp, inventor, blue}) {
    if (s) pf_sprite_free(s);
  }

  // The icons, all four tilesets out of one decode, at twice the classic box.
  std::vector<uint8_t> json, png, mjson, mpng;
  if (pf::read_file(hd + "/HUD/Portrait-face.json", json) &&
      pf::read_file(hd + "/HUD/Portrait-face.png", png) &&
      pf::read_file(hd + "/HUD/Portrait-mask.json", mjson) &&
      pf::read_file(hd + "/HUD/Portrait-mask.png", mpng)) {
    const int taken = pf_hd_cache_add_portraits(
        cache, -1, reinterpret_cast<const char*>(json.data()), json.size(), png.data(),
        png.size(), 92, 76);
    CHECK(taken > 4 * 150);
    CHECK(pf_hd_cache_add_portrait_masks(cache, -1, reinterpret_cast<const char*>(mjson.data()),
                                         mjson.size(), mpng.data(), mpng.size(), 92, 76) > 0);
    // Again is nothing: every tileset is held.
    CHECK_EQ(pf_hd_cache_add_portraits(cache, -1, reinterpret_cast<const char*>(json.data()),
                                       json.size(), nullptr, 0, 92, 76),
             0);
    const int frame = pf_unit_icon(0x00);   // the Footman
    pf_sprite* red = pf_hd_cache_portrait(cache, PF_TILESET_WINTER, frame, 0, nullptr);
    pf_sprite* green = pf_hd_cache_portrait(cache, PF_TILESET_WINTER, frame, 2, nullptr);
    CHECK(red && green);
    if (red && green) {
      CHECK_EQ(pf_sprite_width(red), 92);
      CHECK_EQ(pf_sprite_height(red), 76);
      CHECK_EQ(pf_sprite_frame_count(red), 1);
      std::vector<uint32_t> a(92 * 76), b(a.size());
      pf_sprite_draw(red, 0, 0, nullptr, a.data());
      pf_sprite_draw(green, 0, 2, nullptr, b.data());
      CHECK(a != b);
    }
    if (red) pf_sprite_free(red);
    if (green) pf_sprite_free(green);
    CHECK(pf_hd_cache_portrait(cache, PF_TILESET_WINTER, 9999, 0, nullptr) == nullptr);
  }

  // And all of it through bytes and back.
  size_t length = 0;
  uint8_t* bytes = pf_hd_cache_save(cache, &length);
  CHECK(bytes != nullptr);
  std::printf("     %zu KB in memory, %zu KB on disk\n", pf_hd_cache_bytes(cache) / 1024,
              length / 1024);
  if (bytes) {
    pf_hd_cache* back = pf_hd_cache_load(bytes, length, 64, "test", nullptr);
    CHECK(back != nullptr);
    if (back) {
      CHECK_EQ(pf_hd_cache_bytes(back), pf_hd_cache_bytes(cache));
      CHECK_EQ(pf_hd_cache_tile_px(back), 64);
      pf_sprite* again = pf_hd_cache_tileset_sprite(back, 0x4a, PF_TILESET_WINTER, 1, nullptr);
      CHECK(again != nullptr);
      if (again) pf_sprite_free(again);
      pf_hd_cache_free(back);
    }
    pf_buffer_free(bytes);
  }
  pf_hd_cache_free(cache);
}

TEST(the_decoder_refuses_what_it_cannot_read) {
  CHECK(pf::decode_png(nullptr, 0).empty());
  const std::vector<uint8_t> rubbish(64, 0x5a);
  CHECK(pf::decode_png(rubbish.data(), rubbish.size()).empty());

  // A real PNG cut short: the signature and header survive, the pixels do not.
  const uint32_t one = 0x11223344u;
  std::vector<uint8_t> png = pf::encode_png(&one, 1, 1);
  CHECK(!png.empty());
  png.resize(png.size() / 2);
  CHECK(pf::decode_png(png.data(), png.size()).empty());

  // And a zlib stream that is not one.
  CHECK(pf::zlib_decompress(rubbish.data(), rubbish.size()).empty());
}
