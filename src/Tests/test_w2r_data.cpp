// The game's data formats (docs/MOD_PROJECTS.md, phase 2): ai.bin read, edited
// and relinked, the .dat tables, the text files and the executable's tables.
//
// RuneFoundry's tests ported by their number in its Program.cs ("RF 48"). Most
// need the Remastered install; they find its Data folder at reference/w2r, or
// two levels above reference/war2_hd, and skip without one. Like RuneFoundry
// they prefer the stock copy its vault keeps under %ProgramData%, since the
// game folder holds whatever mod is applied.

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>

#include "harness.hpp"

#include "tbl.hpp"
#include "w2r/ai_bin.hpp"
#include "w2r/dat.hpp"
#include "w2r/exe_tables.hpp"
#include "w2r/strings.hpp"
#include "mods/mod_package.h"

TEST_GROUP("mods")

namespace fs = std::filesystem;
using namespace pf::w2r;
using pft::skip;

namespace {

bool read_file(const fs::path& path, std::vector<uint8_t>& out) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) return false;
  std::ifstream in(path, std::ios::binary);
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return bool(in) || in.eof();
}

/// The install's x86/Data folder, or empty.
fs::path data_dir() {
  std::error_code ec;
  const fs::path direct = fs::path(pft::g_root) / "reference" / "w2r";
  if (fs::is_directory(direct / "Rez", ec)) return direct;
  if (pft::hd_art_dir().empty()) return {};
  // reference/war2_hd is normally a junction, so its parents are the repository's
  // until it is resolved.
  const fs::path hd = fs::canonical(fs::u8path(pft::hd_art_dir()), ec);
  if (ec) return {};
  const fs::path derived = hd.parent_path().parent_path();
  return fs::is_directory(derived / "Rez", ec) ? derived : fs::path();
}

fs::path exe_path() {
  const fs::path data = data_dir();
  return data.empty() ? fs::path() : data.parent_path() / "Warcraft II.exe";
}

/// RuneFoundry's StockFile: the vault's original when it holds one, else the game's.
bool stock_bytes(const std::string& relative, std::vector<uint8_t>& out) {
  if (const char* shared = std::getenv("ProgramData")) {
    if (read_file(fs::path(shared) / "RuneFoundry" / "originals" / fs::u8path(relative), out)) return true;
  }
  const fs::path data = data_dir();
  return !data.empty() && read_file(data / fs::u8path(relative), out);
}

bool game_bytes(const std::string& relative, std::vector<uint8_t>& out) {
  const fs::path data = data_dir();
  return !data.empty() && read_file(data / fs::u8path(relative), out);
}

std::unique_ptr<AiBin> stock_ai() {
  std::vector<uint8_t> bytes;
  if (!stock_bytes("Rez/ai.bin", bytes)) return nullptr;
  return AiBin::parse(bytes, nullptr);
}

AiInstruction one(const std::string& text) {
  std::vector<AiInstruction> out;
  std::string error;
  CHECK(ai_from_text(text, out, error));
  return out.empty() ? AiInstruction() : out[0];
}

bool contains(const std::string& haystack, const char* needle) {
  return haystack.find(needle) != std::string::npos;
}

std::vector<uint8_t> must_write(const AiBin& file) {
  std::vector<uint8_t> out;
  std::string error;
  CHECK(file.to_bytes(out, error));
  return out;
}

/// The retail unit table the core embeds, as a .dat: UDTA without its first word.
std::unique_ptr<DatTable> embedded_units() {
  return DatTable::parse(pf::kDefaultUdta + 2, size_t(pf::kDefaultUdtaSize - 2), DatKind::kUnits, nullptr);
}

std::unique_ptr<DatTable> stock_units(const char* name) {
  std::vector<uint8_t> bytes;
  if (!stock_bytes(name, bytes)) return nullptr;
  return DatTable::parse(bytes.data(), bytes.size(), DatKind::kUnits, nullptr);
}

int field(const char* name) { return pf::udta_field_index(name); }

}  // namespace

// ------------------------------------------------------------------ TBL

TEST(tbl_round_trips_through_parse_and_write) {   // RF 3
  const std::vector<std::string> strings = {"Grunt", "Peasant", "Lord Khadgar, Keeper of the Eternal Watch", ""};
  std::vector<uint8_t> bytes;
  std::string error;
  CHECK(pf::tbl_write(strings, bytes, error));
  pf::Tbl back;
  // The reader refuses an offset at the very end, which the empty last string
  // would have without its terminator; the writer always gives it one.
  CHECK(back.parse(bytes.data(), bytes.size()));
  CHECK_EQ(back.count(), int(strings.size()));
  for (int i = 0; i < back.count(); i++) CHECK(back.at(i) == strings[size_t(i)]);

  // cp1252 both ways, including the curly apostrophe a localised table uses.
  const std::string curly = "Kel\xe2\x80\x99Thuzad \xc3\xa9";
  CHECK(pf::utf8_to_cp1252(curly) == std::string("Kel\x92Thuzad \xe9"));
  CHECK(pf::cp1252_to_utf8("Kel\x92Thuzad \xe9", 12) == curly);
  CHECK(pf::utf8_to_cp1252("\xe4\xb8\xad") == "?");

  // Through the ABI, into the reader the client already uses.
  const char* list[] = {"One", "Two"};
  size_t len = 0;
  pf_status status = PF_ERR_IO;
  uint8_t* written = pf_tbl_write(list, 2, &len, &status, nullptr, 0);
  CHECK_EQ(int(status), int(PF_OK));
  pf_strings* table = pf_strings_open_memory(written, len, &status);
  CHECK(table != nullptr);
  if (table) {
    CHECK(std::string(pf_strings_at(table, 1)) == "Two");
    pf_strings_free(table);
  }
  pf_buffer_free(written);

  // Past what 16-bit offsets address is refused, not wrapped.
  std::vector<std::string> huge(70000, "x");
  CHECK(!pf::tbl_write(huge, bytes, error));
}

TEST(tbl_stat_txt_reads_back_through_the_writer) {
  std::vector<uint8_t> bytes;
  if (!game_bytes("Rez/stat_txt.tbl", bytes)) { skip("no Rez/stat_txt.tbl"); return; }
  pf::Tbl table;
  CHECK(table.parse(bytes.data(), bytes.size()));
  std::vector<std::string> strings;
  for (int i = 0; i < table.count(); i++) strings.push_back(table.at(i));
  std::vector<uint8_t> written;
  std::string error;
  CHECK(pf::tbl_write(strings, written, error));
  pf::Tbl back;
  CHECK(back.parse(written.data(), written.size()));
  CHECK_EQ(back.count(), table.count());
  int differ = 0;
  for (int i = 0; i < table.count(); i++) differ += back.at(i) != table.at(i);
  CHECK_EQ(differ, 0);
  std::printf("     %d strings, %s\n", table.count(),
              written == bytes ? "byte-identical" : "same strings, laid out afresh");
}

// ----------------------------------------------------------------- .dat

TEST(dat_tables_are_the_map_sections_without_their_first_word) {
  CHECK_EQ(kUnitDatSize, 5694);
  CHECK_EQ(kUnitDatSizeWithSwamp, 5948);
  CHECK_EQ(kUpgradeDatSize, 780);
  std::string error;
  std::vector<uint8_t> wrong(1000, 0);
  CHECK(!DatTable::parse(wrong.data(), wrong.size(), DatKind::kUnits, &error));
  CHECK(contains(error, "5694"));

  // The embedded retail table answers the anchors without an install: hit
  // points 60,60,30,30,110,110,90,90,40,40, found at byte 1676 of the file by
  // searching it for that run.
  auto units = embedded_units();
  CHECK(units != nullptr);
  if (!units) return;
  const int hp = field("hitPoints");
  const int expected[] = {60, 60, 30, 30, 110, 110, 90, 90, 40, 40};
  for (int i = 0; i < 10; i++) {
    int64_t v = 0;
    CHECK(units->get(hp, i, 0, v));
    CHECK_EQ(int(v), expected[i]);
  }
  CHECK_EQ(pf::segment_offset(pf::kUdtaSegments, pf::kUdtaSegmentCount, hp) - 2, 1676);

  // Costs are stored in tens, and a cost that is not one is refused, not rounded.
  const int gold = field("goldCost");
  CHECK_EQ(units->scale(gold), 10);
  int64_t footman_gold = 0;
  CHECK(units->get(gold, 0, 0, footman_gold));
  CHECK_EQ(int(footman_gold), 600);
  CHECK(!units->set(gold, 0, 0, 605, error));
  CHECK(contains(error, "steps of 10"));
  CHECK(!units->set(gold, 0, 0, 2560, error));
  CHECK(units->set(gold, 0, 0, 2550, error));
  CHECK(!units->set(hp, 0, 0, -1, error));
  CHECK(!units->set_raw(hp, 0, 0, 70000, error));
  CHECK(!units->has(0));   // useDefaultData is never in a .dat
}

TEST(dat_flag_hints_mark_the_doubtful_bits) {
  // RuneFoundry names bit 13 "Corpse"; it is set on exactly the five corpse
  // slots, which is all that is known, so PUDForge still leaves it unnamed.
  auto units = embedded_units();
  if (!units) return;
  const int flags = field("flags");
  std::vector<int> with;
  for (int u = 0; u < units->records(flags); u++) {
    uint32_t v = 0;
    units->get_raw(flags, u, 0, v);
    if (v & (1u << 13)) with.push_back(u);
  }
  CHECK((with == std::vector<int>{105, 106, 107, 108, 109}));
  int count = 0;
  pf::udta_field_options(flags, &count);
  int uncertain = 0;
  for (int i = 0; i < count; i++) uncertain += !pf_udta_field_option_certain(flags, i);
  CHECK_EQ(uncertain, 3);   // bits 2, 14 and 25
  CHECK(!pf_udta_field_editable(field("swampFrames")));
  CHECK(pf_udta_field_editable(field("hitPoints")));
  CHECK(pf_udta_field_help(field("goldCost")) != nullptr);
  CHECK(!pf_ugrd_field_editable(7));   // flags: one bit per research
}

TEST(dat_files_rebuild_byte_for_byte) {   // RF 59
  int seen = 0;
  for (const char* name : {"Rez/unitdata.dat", "Rez/unitdato.dat", "Rez/upgrades.dat"}) {
    std::vector<uint8_t> bytes;
    if (!game_bytes(name, bytes)) continue;
    seen++;
    pf_status status = PF_ERR_IO;
    pf_dat* dat = pf_dat_open_memory(bytes.data(), bytes.size(),
                                     contains(name, "upgrades") ? PF_DAT_UPGRADES : PF_DAT_UNITS, &status);
    CHECK(dat != nullptr);
    if (!dat) continue;
    size_t len = 0;
    uint8_t* out = pf_dat_bytes(dat, &len);
    CHECK(len == bytes.size() && std::memcmp(out, bytes.data(), len) == 0);
    pf_buffer_free(out);
    if (contains(name, "unitdata")) CHECK(pf_dat_has_swamp_frames(dat));
    if (contains(name, "unitdato")) CHECK(!pf_dat_has_swamp_frames(dat));
    pf_dat_free(dat);
  }
  if (!seen) skip("no Rez/*.dat");
}

TEST(dat_unit_stats_read_the_values_the_game_uses) {   // RF 60
  auto units = stock_units("Rez/unitdata.dat");
  if (!units) { skip("no Rez/unitdata.dat"); return; }
  const int expected[] = {60, 60, 30, 30, 110, 110, 90, 90, 40, 40};
  for (int i = 0; i < 10; i++) {
    int64_t v = 0;
    units->get(field("hitPoints"), i, 0, v);
    CHECK_EQ(int(v), expected[i]);
  }
}

TEST(dat_a_stat_edit_changes_only_that_field) {   // RF 61
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/unitdata.dat", original)) { skip("no Rez/unitdata.dat"); return; }
  auto units = DatTable::parse(original.data(), original.size(), DatKind::kUnits, nullptr);
  std::string error;
  CHECK(units->set(field("hitPoints"), 0, 0, 123, error));
  int64_t v = 0;
  units->get(field("hitPoints"), 0, 0, v);
  CHECK_EQ(int(v), 123);
  std::vector<size_t> changed;
  for (size_t i = 0; i < original.size(); i++) {
    if (units->bytes()[i] != original[i]) changed.push_back(i);
  }
  CHECK(!changed.empty() && changed.size() <= 2);
  for (size_t at : changed) CHECK(at >= 1676 && at < 1678);
}

TEST(dat_one_record_is_put_back_without_disturbing_the_rest) {   // RF 21
  auto mine = stock_units("Rez/unitdata.dat");
  auto stock = stock_units("Rez/unitdata.dat");
  // The embedded table is the same shape, so this runs without an install too.
  if (!mine) {
    mine = embedded_units();
    stock = embedded_units();
  }
  std::string error;
  CHECK(mine->set(field("hitPoints"), 2, 0, 300, error));
  CHECK(mine->set(field("goldCost"), 2, 0, 800, error));
  CHECK(mine->set(field("armor"), 6, 0, 9, error));
  CHECK_EQ(mine->reset_record(2, *stock), 2);
  const std::vector<DatChange> left = mine->diff(*stock);
  CHECK_EQ(int(left.size()), 1);
  if (!left.empty()) CHECK_EQ(left[0].record, 6);
  int64_t hp = 0;
  mine->get(field("hitPoints"), 2, 0, hp);
  CHECK_EQ(int(hp), 30);
}

TEST(dat_a_stat_change_maps_onto_the_other_unit_table) {   // RF 22
  std::vector<uint8_t> expansion, original;
  if (!stock_bytes("Rez/unitdata.dat", expansion) || !stock_bytes("Rez/unitdato.dat", original)) {
    // Without an install, cut the short table out of the long one: it is the
    // same layout stopping before the swamp frames.
    auto embedded = embedded_units();
    expansion = embedded->bytes();
    if (expansion.size() == size_t(kUnitDatSize)) expansion.resize(size_t(kUnitDatSizeWithSwamp), 0);
    original.assign(expansion.begin(), expansion.begin() + kUnitDatSize);
  }
  auto mine = DatTable::parse(expansion.data(), expansion.size(), DatKind::kUnits, nullptr);
  auto stock = DatTable::parse(expansion.data(), expansion.size(), DatKind::kUnits, nullptr);
  auto other = DatTable::parse(original.data(), original.size(), DatKind::kUnits, nullptr);
  CHECK(mine && stock && other);
  if (!mine || !stock || !other) return;
  std::string error;
  CHECK(mine->set(field("hitPoints"), 2, 0, 300, error));
  const std::vector<DatChange> changes = mine->diff(*stock);
  CHECK_EQ(int(changes.size()), 1);
  for (const DatChange& c : changes) {
    CHECK(other->has(c.field));
    CHECK(other->set_raw(c.field, c.record, c.component, c.mine, error));
  }
  int64_t hp = 0;
  other->get(field("hitPoints"), 2, 0, hp);
  CHECK_EQ(int(hp), 300);
  CHECK(!other->has(field("swampFrames")));
}

TEST(map_carries_its_own_unit_table_and_it_can_be_rewritten) {   // RF 20
  std::vector<uint8_t> bytes;
  if (!stock_bytes("Campaign/Human/HUMAN01.PUD", bytes)) { skip("no Campaign/Human/HUMAN01.PUD"); return; }
  pf_status status = PF_ERR_IO;
  pf_map* map = pf_map_open(bytes.data(), bytes.size(), &status);
  CHECK(map != nullptr);
  if (!map) return;
  const int hp = field("hitPoints");
  CHECK_EQ(int(pf_map_unit_field(map, hp, 2, 0)), 30);
  CHECK_EQ(int(pf_map_set_unit_field(map, hp, 2, 0, 300)), int(PF_OK));
  size_t len = 0;
  uint8_t* out = pf_map_save(map, &len, &status);
  CHECK_EQ(len, bytes.size());
  int changed = 0;
  for (size_t i = 0; i < len && i < bytes.size(); i++) changed += out[i] != bytes[i];
  CHECK_EQ(changed, 2);
  pf_buffer_free(out);
  pf_map_free(map);
}

// --------------------------------------------------------------- ai.bin

TEST(ai_bin_rebuilds_byte_for_byte_when_nothing_is_edited) {   // RF 48
  std::vector<uint8_t> original;
  if (!game_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(original, nullptr);
  CHECK(ai != nullptr);
  if (!ai) return;
  CHECK_EQ(int(ai->scripts.size()), 84);
  CHECK(must_write(*ai) == original);
  int decoded = 0, unknown = 0, sharing = 0;
  for (const AiScript& s : ai->scripts) {
    decoded += int(s.instructions.size());
    for (const AiInstruction& i : s.instructions) unknown += i.unknown;
    sharing += !s.shared_with.empty();
  }
  std::printf("     %d instructions, %d undecoded, %d slots sharing bytes\n", decoded, unknown, sharing);
}

TEST(ai_every_script_re_encodes_to_the_bytes_it_came_from) {   // RF 49
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  for (AiScript& s : ai->scripts) s.modified = true;
  auto back = AiBin::parse(must_write(*ai), nullptr);
  for (int i = 0; i < 84; i++) CHECK(ai->scripts[size_t(i)].original == back->scripts[size_t(i)].original);
}

TEST(ai_script_text_round_trips_through_the_assembler) {   // RF 50
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  int scripts = 0;
  for (const AiScript& s : ai->scripts) {
    std::vector<AiInstruction> parsed;
    std::string error;
    CHECK(ai_from_text(ai_to_text(s), parsed, error));
    CHECK_EQ(parsed.size(), s.instructions.size());
    for (size_t k = 0; k < parsed.size() && k < s.instructions.size(); k++) {
      CHECK(parsed[k].opcode == s.instructions[k].opcode);
      CHECK(parsed[k].operands == s.instructions[k].operands);
    }
    scripts++;
  }
  CHECK_EQ(scripts, 84);
}

TEST(ai_editing_a_script_changes_only_that_script) {   // RF 51
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  AiScript* target = nullptr;
  for (AiScript& s : ai->scripts) {
    if (!s.empty && s.shared_with.empty()) {
      for (const AiInstruction& i : s.instructions) {
        if (i.opcode == kAiSleep && !i.unknown) target = &s;
      }
    }
    if (target) break;
  }
  CHECK(target != nullptr);
  if (!target) return;
  for (AiInstruction& i : target->instructions) {
    if (i.opcode == kAiSleep && !i.unknown) {
      CHECK(i.dword() != 1234u);
      i = one("sleep 1234");
      break;
    }
  }
  target->modified = true;
  auto back = AiBin::parse(must_write(*ai), nullptr);
  for (const AiInstruction& i : back->scripts[size_t(target->index)].instructions) {
    if (i.opcode == kAiSleep) {
      CHECK_EQ(i.dword(), 1234u);
      break;
    }
  }
  for (const AiScript& other : ai->scripts) {
    if (other.index == target->index || !other.shared_with.empty()) continue;
    CHECK(other.original == back->scripts[size_t(other.index)].original);
  }
}

TEST(ai_an_empty_slot_survives_a_rebuild_as_empty) {   // RF 55
  std::vector<uint8_t> data;
  if (!stock_bytes("Rez/ai.bin", data)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(data, nullptr);
  int victim = -1;
  for (const AiScript& s : ai->scripts) {
    if (!s.empty && s.shared_with.empty()) { victim = s.index; break; }
  }
  data[size_t(victim) * 2] = 0;
  data[size_t(victim) * 2 + 1] = 0;
  auto back = AiBin::parse(data, nullptr);
  CHECK(back->scripts[size_t(victim)].empty);
  CHECK(must_write(*back) == data);
  CHECK(contains(back->describe(), "1 empty"));
}

TEST(ai_build_lists_resolve_to_real_buildings) {   // RF 56
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  const AiScript& land = ai->scripts[0];
  CHECK(!land.build_list.empty());
  const std::string first = ai_item_name(uint8_t(land.build_item_at(0)));
  CHECK(contains(first, "Town Hall") || contains(first, "Great Hall"));
  int named = 0, total = 0;
  for (const AiScript& s : ai->scripts) {
    if (s.empty) continue;
    if (!s.has_build_list) {
      CHECK_EQ(s.build_item_at(1), -1);   // never names what it cannot read
      continue;
    }
    for (size_t k = 0; k < s.build_list.size() && k < 40; k++) {
      total++;
      named += ai_is_plausible_item(s.build_list[k]);
    }
  }
  CHECK(total > 0 && named * 100 > total * 80);
}

TEST(ai_editing_a_script_never_moves_another_or_its_pointers) {   // RF 57
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(original, nullptr);
  AiScript* target = nullptr;
  for (AiScript& s : ai->scripts) {
    if (!s.empty && s.shared_with.empty() && s.instructions.size() > 30) { target = &s; break; }
  }
  target->instructions.erase(target->instructions.begin() + 10);
  target->modified = true;
  const std::vector<uint8_t> rebuilt = must_write(*ai);
  CHECK_EQ(rebuilt.size(), original.size());
  auto back = AiBin::parse(rebuilt, nullptr);
  for (const AiScript& before : ai->scripts) {
    if (before.empty) continue;
    const AiScript& after = back->scripts[size_t(before.index)];
    CHECK_EQ(before.offset, after.offset);
    CHECK_EQ(before.header0, after.header0);
    CHECK_EQ(before.header1, after.header1);
    if (before.index != target->index) CHECK(before.original == after.original);
  }
  CHECK_EQ(back->scripts[size_t(target->index)].instructions.size(), target->instructions.size());
}

TEST(ai_a_script_that_outgrows_its_space_is_refused) {   // RF 58
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  AiScript* target = nullptr;
  for (AiScript& s : ai->scripts) {
    if (!s.empty) { target = &s; break; }
  }
  for (int i = 0; i < 400; i++) target->instructions.insert(target->instructions.begin(), one("sleep 100"));
  target->modified = true;
  std::vector<uint8_t> out;
  std::string error;
  CHECK(!ai->to_bytes(out, error));
  CHECK(contains(error, "fit") || contains(error, "available"));
}

TEST(ai_rebuilding_an_untouched_file_gives_the_same_bytes) {   // RF 70
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(original, nullptr);
  std::vector<uint8_t> rebuilt;
  AiRebuildReport report;
  std::string error;
  CHECK(ai_rebuild(*ai, false, rebuilt, report, error));
  CHECK(rebuilt == original);
  CHECK_EQ(report.scripts_moved, 0);
}

TEST(ai_a_script_can_grow_and_everything_else_survives) {   // RF 71
  auto original = stock_ai();
  if (!original) { skip("no Rez/ai.bin"); return; }
  AiScript* target = nullptr;
  for (AiScript& s : original->scripts) {
    if (!s.empty && s.is_stub()) { target = &s; break; }
  }
  CHECK(target != nullptr);
  if (!target) return;
  int grew = 0;
  for (int i = 0; i < 20; i++) {
    const AiInstruction added = one("var peasants = 4");
    target->instructions.insert(target->instructions.begin(), added);
    grew += added.length();
  }
  target->modified = true;
  std::vector<uint8_t> rebuilt;
  AiRebuildReport report;
  std::string error;
  CHECK(ai_rebuild(*original, false, rebuilt, report, error));
  CHECK_EQ(int(rebuilt.size()), original->length() + grew);
  CHECK(report.scripts_moved > 0);
  auto after = AiBin::parse(rebuilt, nullptr);
  for (int i = 0; i < AiBin::kScriptCount; i++) {
    const AiScript& before = original->scripts[size_t(i)];
    const AiScript& now = after->scripts[size_t(i)];
    CHECK_EQ(before.empty, now.empty);
    if (before.empty) continue;
    CHECK_EQ(before.instructions.size(), now.instructions.size());
    for (size_t k = 0; k < before.instructions.size() && k < now.instructions.size(); k++) {
      CHECK(before.instructions[k].opcode == now.instructions[k].opcode);
      if (before.instructions[k].opcode == kAiGoto) continue;
      CHECK(before.instructions[k].operands == now.instructions[k].operands);
    }
    if (before.has_build_list) {
      CHECK(now.has_build_list);
      CHECK(before.build_list == now.build_list);
    }
  }
  for (const AiScript& s : after->scripts) {
    if (!s.empty && s.is_stub()) {
      CHECK(after->shared_routine != nullptr);
      if (after->shared_routine) CHECK_EQ(s.jumps_away_to, after->shared_routine->offset);
      break;
    }
  }
  std::printf("     %s\n", report.summary().c_str());
}

TEST(ai_separating_aliased_slots_makes_them_editable_apart) {   // RF 72
  auto original = stock_ai();
  if (!original) { skip("no Rez/ai.bin"); return; }
  std::vector<uint8_t> rebuilt;
  AiRebuildReport report;
  std::string error;
  CHECK(ai_rebuild(*original, true, rebuilt, report, error));
  CHECK(report.slots_separated > 0);
  auto after = AiBin::parse(rebuilt, nullptr);
  for (int i = 0; i < AiBin::kScriptCount; i++) {
    CHECK(after->scripts[size_t(i)].shared_with.empty());
    if (!original->scripts[size_t(i)].empty) {
      CHECK_EQ(original->scripts[size_t(i)].instructions.size(), after->scripts[size_t(i)].instructions.size());
    }
  }
}

TEST(ai_an_edit_to_a_shared_slot_is_not_overwritten_by_its_twin) {   // RF 73
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  AiScript* twin = nullptr;
  for (AiScript& s : file->scripts) {
    if (!s.empty && !s.shared_with.empty() &&
        s.index > *std::min_element(s.shared_with.begin(), s.shared_with.end())) {
      twin = &s;
      break;
    }
  }
  CHECK(twin != nullptr);
  if (!twin) return;
  const size_t before = twin->instructions.size();
  twin->instructions.insert(twin->instructions.begin(), one("var peasants = 9"));
  twin->modified = true;

  // Without separating, two edited halves of one script cannot both be kept.
  file->scripts[size_t(twin->shared_with[0])].modified = true;
  std::vector<uint8_t> rebuilt;
  AiRebuildReport report;
  std::string error;
  CHECK(!ai_rebuild(*file, false, rebuilt, report, error));
  CHECK(contains(error, "same script"));
  file->scripts[size_t(twin->shared_with[0])].modified = false;

  CHECK(ai_rebuild(*file, true, rebuilt, report, error));
  auto after = AiBin::parse(rebuilt, nullptr);
  CHECK_EQ(after->scripts[size_t(twin->index)].instructions.size(), before + 1);
  CHECK_EQ(after->scripts[size_t(twin->shared_with[0])].instructions.size(), before);
}

TEST(ai_a_rebuild_is_checked_by_what_its_scripts_say) {   // RF 100
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  std::vector<uint8_t> bytes;
  AiRebuildReport report;
  std::string error;
  CHECK(ai_rebuild(*file, false, bytes, report, error));
  auto back = AiBin::parse(bytes, nullptr);
  int compared = 0, jumps = 0;
  for (int i = 0; i < AiBin::kScriptCount; i++) {
    const AiScript& was = file->scripts[size_t(i)];
    const AiScript& now = back->scripts[size_t(i)];
    CHECK_EQ(was.instructions.size(), now.instructions.size());
    for (size_t k = 0; k < was.instructions.size() && k < now.instructions.size(); k++) {
      CHECK(was.instructions[k].opcode == now.instructions[k].opcode);
      if (was.instructions[k].opcode != kAiGoto) CHECK(was.instructions[k].operands == now.instructions[k].operands);
      compared++;
    }
  }
  for (const AiScript& s : back->scripts) {
    for (const AiInstruction& i : s.instructions) {
      if (i.opcode != kAiGoto || i.unknown) continue;
      CHECK(i.word() >= AiBin::kHeaderSize && i.word() < bytes.size());
      jumps++;
    }
  }
  std::printf("     %d instructions compared, %d jumps checked\n", compared, jumps);
  CHECK(compared > 5000);
}

TEST(ai_a_scripts_byte_budget_is_its_own) {   // RF 101, the measure without the row
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  int roomiest = 0;
  for (const AiScript& s : file->scripts) {
    if (s.empty) continue;
    const int room = s.code_capacity() - AiScript::kHeaderLength;
    CHECK(s.code_length() - AiScript::kHeaderLength <= room);
    roomiest = std::max(roomiest, room);
  }
  CHECK(roomiest >= 512);
}

TEST(ai_an_attack_wave_builds_the_units_it_then_gathers) {   // RF 103
  for (AiDomain domain : {AiDomain::kLand, AiDomain::kNaval, AiDomain::kAir}) {
    const std::vector<uint8_t> units = ai_units_for(domain);
    CHECK(!units.empty());
    AiAttackPart part;
    part.domain = domain;
    part.party_size = 3;
    for (size_t k = 0; k < 2 && k < units.size(); k++) part.builds.emplace_back(units[k], uint8_t(4));
    const std::vector<AiInstruction> wave = ai_attack_wave({part}, 120);
    CHECK(wave.front().opcode == kAiSleep);
    int built = 0, last_build = -1, wait_at = -1;
    for (size_t k = 0; k < wave.size(); k++) {
      const AiInstruction& i = wave[k];
      if (i.opcode == kAiWait && wait_at < 0) wait_at = int(k);
      if (i.opcode != kAiVar) continue;
      for (const auto& b : part.builds) {
        if (i.operands[0] == b.first) {
          built++;
          last_build = int(k);
          CHECK_EQ(int(i.operands[1]), 4);
        }
      }
    }
    CHECK_EQ(built, int(part.builds.size()));
    CHECK(wave[wave.size() - 2].opcode == kAiWait);
    CHECK(wave.back().opcode == kAiVar && wave.back().operands[1] == 1);
    CHECK(last_build < wait_at);
  }
  AiAttackPart quiet;
  quiet.builds = {{uint8_t(0x14), uint8_t(0)}, {uint8_t(0x15), uint8_t(2)}};
  for (const AiInstruction& i : ai_attack_wave({quiet}, 0)) CHECK(!(i.opcode == kAiVar && i.operands[0] == 0x14));
  CHECK_EQ(ai_attack_wave({AiAttackPart()}, 120).front().dword(), uint32_t(120 * ai_ticks_per_second()));
  CHECK_EQ(ai_attack_wave({AiAttackPart()}, 0).front().dword(), 22000u);
}

TEST(ai_the_opening_block_ends_at_the_first_repeated_setting) {   // RF 104
  CHECK_EQ(ai_setup_variable_count(), 26);
  CHECK_EQ(int(ai_standard_setup().size()), 26);
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  int biggest = 0;
  for (const AiScript& s : file->scripts) {
    if (s.empty || s.is_stub()) continue;
    std::set<uint8_t> seen;
    int block = 0;
    for (const AiInstruction& i : s.instructions) {
      if (i.unknown || i.opcode != kAiVar || !ai_is_setup_variable(i.operands[0]) ||
          !seen.insert(i.operands[0]).second) {
        break;
      }
      block++;
    }
    biggest = std::max(biggest, block);
  }
  CHECK(biggest <= 26);
}

TEST(ai_a_script_with_no_build_list_says_so) {   // RF 106
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  const AiScript& orc4 = file->scripts[0x04];
  CHECK(orc4.build_list.empty());
  CHECK(orc4.describe_build_limit(1) == "This script has no build list, so this does nothing");
  CHECK(orc4.describe_build_limit(50) == "This script has no build list, so this does nothing");
}

TEST(ai_a_variable_that_would_reach_another_player_is_refused) {   // RF 107
  std::vector<AiInstruction> out;
  std::string error;
  CHECK(!ai_from_text("var $40 = 1", out, error));
  CHECK(contains(error, "2F"));
  CHECK(contains(error, "Line 1: "));
  CHECK(ai_from_text("var $14 = 4", out, error));
  CHECK_EQ(int(out[0].operands[0]), 0x14);
  CHECK(ai_from_text("VAR Footmen = 0x10 ; a comment", out, error));
  CHECK_EQ(int(out[0].operands[1]), 16);
  CHECK(!ai_from_text("sleep 1\nfly 2", out, error));
  CHECK(error == "Line 2: 'fly' is not an AI instruction.");
}

TEST(ai_every_wait_condition_the_file_uses_has_a_name) {   // RF 108
  CHECK(contains(ai_wait_name(7), "workers"));
  CHECK(ai_wait_short(7) == "condition 7");
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  for (const AiScript& s : file->scripts) {
    for (const AiInstruction& i : s.instructions) {
      if (i.unknown || i.opcode != kAiWait) continue;
      CHECK(ai_wait_name(i.operands[0]).compare(0, 10, "condition ") != 0);
    }
  }
}

TEST(ai_room_is_measured_to_the_trailer) {   // RF 114
  std::vector<uint8_t> bytes;
  if (!game_bytes("Rez/ai.bin", bytes)) { skip("no Rez/ai.bin"); return; }
  auto file = AiBin::parse(bytes, nullptr);
  int with_trailer = 0;
  for (const AiScript& s : file->scripts) {
    if (s.empty) continue;
    CHECK(s.code_length() <= s.code_capacity());
    if (s.trailer.empty()) continue;
    with_trailer++;
    CHECK(s.code_capacity() < int(s.original.size()));
  }
  CHECK(with_trailer > 0);
}

TEST(ai_a_pasted_script_is_checked_before_it_can_be_used) {   // RF 115
  std::vector<uint8_t> bytes;
  if (!game_bytes("Rez/ai.bin", bytes)) { skip("no Rez/ai.bin"); return; }
  auto file = AiBin::parse(bytes, nullptr);
  const AiScript* script = nullptr;
  for (const AiScript& s : file->scripts) {
    if (!s.empty && s.instructions.size() > 4) { script = &s; break; }
  }
  const int room = script->code_capacity() - AiScript::kHeaderLength;
  const std::string text = ai_to_text(*script);
  const AiTextCheck read = ai_check_text(text, room);
  CHECK(read.usable());
  CHECK_EQ(read.instructions.size(), script->instructions.size());
  CHECK_EQ(read.bytes, script->code_length() - AiScript::kHeaderLength);
  const AiTextCheck twice = ai_check_text(text + "\n" + text, room);
  CHECK(!twice.usable() && contains(twice.problem, "holds"));
  CHECK(!ai_check_text("this is not an AI script", room).usable());
  CHECK(ai_check_text("   ", room).problem == "Paste a script to replace this one.");
  CHECK(ai_check_text("; only a comment", room).problem == "That has no instructions in it.");
  std::string stripped;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    line = line.substr(0, line.find(';'));
    stripped += line + "\n";
    start = end + 1;
  }
  const AiTextCheck bare = ai_check_text(stripped, room);
  CHECK(bare.usable());
  CHECK_EQ(bare.bytes, read.bytes);

  // And through the ABI.
  int weight = 0;
  char problem[256];
  CHECK_EQ(pf_ai_text_check(text.c_str(), room, &weight, problem, sizeof(problem)), 1);
  CHECK_EQ(weight, read.bytes);
}

TEST(ai_a_wave_can_attack_by_land_and_air_at_once) {   // RF 143
  AiAttackPart land, air;
  land.party_size = 3;
  land.builds = {{uint8_t(0x14), uint8_t(4)}};
  air.domain = AiDomain::kAir;
  air.party_size = 2;
  air.builds = {{uint8_t(0x20), uint8_t(2)}};
  const std::vector<AiInstruction> wave = ai_attack_wave({land, air}, 60);
  int sleeps = 0;
  std::set<int> waits, launches;
  std::map<int, int> sets;
  for (const AiInstruction& i : wave) {
    sleeps += i.opcode == kAiSleep;
    if (i.opcode == kAiWait) waits.insert(i.operands[0]);
    if (i.opcode == kAiVar) {
      sets[i.operands[0]] = i.operands[1];
      if (i.operands[1] == 1) launches.insert(i.operands[0]);
    }
  }
  CHECK_EQ(sleeps, 1);
  CHECK(waits.count(0x04) && waits.count(0x06));
  CHECK(launches.count(0x09) && launches.count(0x0B));
  CHECK_EQ(sets[0x0D], 3);
  CHECK_EQ(sets[0x0E], 1);
  CHECK_EQ(sets[0x11], 2);
  CHECK_EQ(sets[0x12], 1);

  // The same through the ABI.
  pf_ai_wave_part parts[2] = {};
  parts[0].domain = PF_AI_LAND;
  parts[0].party_size = 3;
  parts[0].build_count = 1;
  parts[0].build_unit[0] = 0x14;
  parts[0].build_amount[0] = 4;
  parts[1].domain = PF_AI_AIR;
  parts[1].party_size = 2;
  parts[1].build_count = 1;
  parts[1].build_unit[0] = 0x20;
  parts[1].build_amount[0] = 2;
  pf_ai_instruction out[32];
  CHECK_EQ(pf_ai_attack_wave(parts, 2, 60, out, 32), int(wave.size()));
}

TEST(ai_the_advice_is_quiet_on_the_games_own_scripts) {   // RF 144
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  int complaints = 0;
  for (const AiScript& s : file->scripts) {
    for (const AiInstruction& i : s.instructions) complaints += !ai_advice(s, i).empty();
  }
  CHECK_EQ(complaints, 0);
}

TEST(ai_the_advice_catches_what_it_is_for) {   // RF 145
  AiScript stub;
  CHECK(contains(ai_advice(stub, AiInstruction::var(0x40, 1)), "another player"));
  CHECK(ai_advice(stub, AiInstruction::var(0x14, 4)).empty());
  AiScript land_only;
  land_only.index = 1;
  land_only.instructions = {AiInstruction::var(0x14, 4), AiInstruction::var(0x0F, 3), AiInstruction::wait(0x05)};
  CHECK(contains(ai_caution(land_only, land_only.instructions[2]), "never asks"));
  AiScript no_keep;
  no_keep.has_build_list = true;
  no_keep.build_list = {0x4A, 0x3A};
  CHECK(contains(ai_caution(no_keep, AiInstruction::wait(0x01)), "never upgrades"));
  no_keep.build_list.push_back(0x98);
  CHECK(ai_caution(no_keep, AiInstruction::wait(0x01)).empty());
}

TEST(ai_a_build_limit_says_where_the_building_stops) {   // RF 146
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  const AiScript& green = file->scripts[0x1A];
  CHECK(green.has_build_list);
  CHECK_EQ(green.build_list.size(), size_t(27));
  CHECK(std::find(green.build_list.begin(), green.build_list.end(), 0xFF) == green.build_list.end());
  CHECK(green.describe_build_limit(0) == "Build nothing from the build list");
  CHECK(green.describe_build_limit(1) == "Build the list down to Town Hall / Great Hall");
  CHECK(green.describe_build_limit(27) == "Build everything in the build list");
  CHECK(green.describe_build_limit(28) == "Build everything in the build list");
  for (const AiInstruction& i : green.instructions) {
    if (!i.unknown && i.opcode == kAiVar && i.operands[0] == 0x22) {
      CHECK(!contains(ai_describe(i, &green), "build list entry"));
    }
  }
}

TEST(ai_no_instruction_describes_itself_as_a_number_when_it_has_a_name) {   // RF 147
  CHECK(ai_variable_name(0x3A) == "Farm");
  CHECK(ai_variable_name(0x3C) == "Barracks");
  CHECK(ai_is_build_item(0x3A));
  CHECK(!ai_is_build_item(0x14));
  CHECK(ai_describe_var(0x14, 4, nullptr) == "Build and ensure there's always 4 Footmen / Grunts in the army");
  CHECK(ai_describe_var(0x14, 0, nullptr) == "Stop building Footmen / Grunts");
  CHECK(ai_describe(AiInstruction::sleep(27000), nullptr) == "Pause for ~8 min 39 s (27,000 ticks)");
  CHECK(ai_describe_ticks(26) == "0.5 s");
  CHECK(ai_describe_ticks(3120) == "1 min");
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  int vague = 0;
  for (const AiScript& s : file->scripts) {
    for (const AiInstruction& i : s.instructions) {
      if (i.unknown) continue;
      const std::string text = ai_describe(i, &s);
      vague += contains(text, "Variable ") || contains(text, "item $");
    }
  }
  std::printf("     %d instructions still described by number\n", vague);
}

TEST(ai_rows_only_carry_a_description_where_it_adds_something) {   // RF 161
  auto file = stock_ai();
  if (!file) { skip("no Rez/ai.bin"); return; }
  int with_text = 0, total = 0;
  for (const AiScript& s : file->scripts) {
    if (s.empty) continue;
    for (const AiInstruction& i : s.instructions) {
      const std::string summary = ai_row_summary(i, &s, false);
      total++;
      with_text += !summary.empty();
      const AiAction action = ai_action_of(i);
      if (action == AiAction::kBuildUnits || action == AiAction::kAttackParty ||
          action == AiAction::kLaunchAttack || action == AiAction::kRearmAttack || action == AiAction::kWait) {
        CHECK(summary.empty());
      }
    }
  }
  std::printf("     %d of %d rows carry text\n", with_text, total);
  // The row model's own rules, which need no file.
  CHECK(ai_action_of(AiInstruction::var(0x09, 0)) == AiAction::kRearmAttack);
  CHECK(ai_action_of(AiInstruction::var(0x09, 1)) == AiAction::kLaunchAttack);
  CHECK(ai_with_action(AiInstruction::sleep(5), AiAction::kSleep) == AiInstruction::sleep(5));
  CHECK(ai_with_action(AiInstruction::var(0x14, 2), AiAction::kSleep).dword() == 500u);
  AiInstruction made;
  std::string error;
  CHECK(!ai_make_instruction(kAiVar, 0x30, 1, made, error));
  CHECK(contains(error, "another player's"));
  CHECK(!ai_make_instruction(kAiVar, 0x14, 256, made, error));
}

TEST(ai_stub_scripts_jump_to_shared_code) {   // RF 162
  auto ai = stock_ai();
  if (!ai) { skip("no Rez/ai.bin"); return; }
  int stubs = 0, first = 1 << 30;
  for (const AiScript& s : ai->scripts) {
    stubs += s.is_stub();
    if (!s.empty) first = std::min(first, s.offset);
  }
  CHECK(stubs > 0);
  CHECK(ai->scripts[1].is_stub());
  CHECK(ai->scripts[1].jumps_away_to < first);
  CHECK(ai->shared_code_length() > 0);
}

TEST(ai_the_shared_routine_decodes_and_rebuilds_in_place) {   // RF 163
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(original, nullptr);
  AiScript* routine = ai->shared_routine.get();
  CHECK(routine != nullptr);
  if (!routine) return;
  CHECK(routine->instructions.size() > 20);
  CHECK(routine->instructions.back().opcode == kAiGoto);
  CHECK(must_write(*ai) == original);
  routine->instructions[0] = one("var peasants = 3");
  routine->modified = true;
  const std::vector<uint8_t> rebuilt = must_write(*ai);
  CHECK_EQ(rebuilt.size(), original.size());
  for (size_t i = 0; i < original.size(); i++) {
    if (original[i] != rebuilt[i]) {
      CHECK(int(i) >= routine->offset && int(i) < routine->offset + int(routine->original.size()));
    }
  }
}

TEST(ai_shortening_a_script_does_not_drag_other_data_backwards) {   // RF 164
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  auto ai = AiBin::parse(original, nullptr);
  AiScript* victim = nullptr;
  for (AiScript& s : ai->scripts) {
    if (!s.empty && (!victim || s.trailer.size() > victim->trailer.size())) victim = &s;
  }
  CHECK(victim->trailer.size() > 200);
  std::set<int> pointers;
  for (const AiScript& s : ai->scripts) {
    if (s.empty) continue;
    for (int p : {int(s.header0), int(s.header1)}) {
      if (p + 16 <= int(original.size())) pointers.insert(p);
    }
  }
  victim->instructions.erase(victim->instructions.end() - 2);
  victim->modified = true;
  const std::vector<uint8_t> rebuilt = must_write(*ai);
  CHECK_EQ(rebuilt.size(), original.size());
  for (int p : pointers) CHECK(std::equal(original.begin() + p, original.begin() + p + 16, rebuilt.begin() + p));
}

TEST(ai_the_viewer_reads_opcode_3_as_a_wait) {
  std::vector<uint8_t> bytes;
  if (!game_bytes("Rez/ai.bin", bytes)) { skip("no Rez/ai.bin"); return; }
  pf_status status = PF_ERR_IO;
  pf_ai_scripts* scripts = pf_ai_scripts_open_memory(bytes.data(), bytes.size(), &status);
  CHECK(scripts != nullptr);
  if (!scripts) return;
  // The viewer's own table length, which stops before slot $53's junk header.
  CHECK_EQ(pf_ai_scripts_count(scripts), 83);
  int waits = 0;
  for (int i = 0; i < pf_ai_scripts_count(scripts); i++) {
    std::vector<char> text(size_t(pf_ai_script_listing(scripts, i, nullptr, 0)) + 1);
    pf_ai_script_listing(scripts, i, text.data(), int(text.size()));
    const std::string listing = text.data();
    CHECK(!contains(listing, "make "));
    waits += contains(listing, "wait until");
  }
  CHECK(waits > 0);
  pf_ai_scripts_free(scripts);
}

TEST(ai_the_abi_edits_and_relinks) {
  std::vector<uint8_t> original;
  if (!stock_bytes("Rez/ai.bin", original)) { skip("no Rez/ai.bin"); return; }
  pf_status status = PF_ERR_IO;
  pf_ai_bin* bin = pf_ai_bin_open_memory(original.data(), original.size(), &status);
  CHECK(bin != nullptr);
  if (!bin) return;
  CHECK(pf_ai_bin_has_script(bin, PF_AI_SHARED_ROUTINE));
  CHECK(pf_ai_bin_script_is_stub(bin, 1));
  size_t len = 0;
  uint8_t* same = pf_ai_bin_write(bin, &len, &status);
  CHECK(len == original.size() && std::memcmp(same, original.data(), len) == 0);
  pf_buffer_free(same);

  // Grow Passive past its room: the fixed layout refuses, Make room succeeds.
  pf_ai_instruction add[3];
  for (pf_ai_instruction& i : add) {
    char why[128];
    CHECK_EQ(int(pf_ai_make_instruction(PF_AI_OP_VAR, 0x13, 4, &i, why, sizeof(why))), int(PF_OK));
  }
  CHECK_EQ(int(pf_ai_bin_splice(bin, 1, 0, 0, add, 3)), int(PF_OK));
  CHECK(pf_ai_bin_write(bin, &len, &status) == nullptr);
  CHECK_EQ(int(status), int(PF_ERR_OUT_OF_RANGE));
  CHECK(contains(pf_ai_bin_last_error(bin), "available"));
  pf_ai_rebuild_report report = {};
  uint8_t* grown = pf_ai_bin_rebuild(bin, 0, &report, &len, &status);
  CHECK(grown != nullptr);
  CHECK_EQ(report.new_size, int(original.size()) + 9);
  CHECK_EQ(int(len), report.new_size);
  pf_ai_bin* back = pf_ai_bin_open_memory(grown, len, &status);
  CHECK_EQ(pf_ai_bin_instruction_count(back, 1), 4);
  pf_ai_instruction first = {};
  CHECK_EQ(int(pf_ai_bin_instruction(back, 1, 0, &first)), int(PF_OK));
  CHECK(first.opcode == PF_AI_OP_VAR && first.target == 0x13 && first.value == 4);
  CHECK_EQ(pf_ai_action_of(&first), int(PF_AI_BUILD_UNITS));
  pf_ai_bin_free(back);
  pf_buffer_free(grown);

  CHECK_EQ(int(pf_ai_bin_set_text(bin, 0, "var $50 = 1")), int(PF_ERR_MALFORMED));
  CHECK(contains(pf_ai_bin_last_error(bin), "Line 1"));
  pf_ai_bin_free(bin);
}

// ----------------------------------------------------------------- text

TEST(game_strings_write_back_in_the_shape_they_were_read) {
  // What System.Text.Json writes, measured with .NET 8: strict escapes the
  // HTML-sensitive characters and everything past ASCII, relaxed only what
  // JSON must. Keys are escaped the same way.
  const std::string strict =
      "{\r\n  \"k\\u0027\\u00E9\": \"q\\u0022b\\\\s/a\\u0027\\u0026\\u003C\\u003E\\u002B\\u0060~\\u007F"
      "\\u0001\\t\\n\\r\\b\\f \\u00E9\\u00A0\\u20AC\\u2028\\uD83D\\uDE00\",\r\n  \"e\": \"\"\r\n}";
  auto parsed = GameStrings::parse(reinterpret_cast<const uint8_t*>(strict.data()), strict.size(), nullptr);
  CHECK(parsed != nullptr);
  if (!parsed) return;
  const std::string value = *parsed->get("k'\xc3\xa9");
  CHECK(value == "q\"b\\s/a'&<>+`~\x7f\x01\t\n\n\b\f \xc3\xa9\xc2\xa0\xe2\x82\xac\xe2\x80\xa8\xf0\x9f\x98\x80");
  // The CR became a newline on the way in, as RuneFoundry's Set does, so the
  // way out differs from the input in that one escape only.
  std::string expected = strict;
  expected.replace(expected.find("\\r\\b"), 4, "\\n\\b");
  CHECK(parsed->to_json() == expected);

  // Relaxed: no \u anywhere in the input, and none written back.
  const std::string relaxed = "{\n  \"a\": \"\xc3\xa9t\xc3\xa9 \\\"x\\\" & y'z\\n\xc2\xa0\"\n}";
  auto loose = GameStrings::parse(reinterpret_cast<const uint8_t*>(relaxed.data()), relaxed.size(), nullptr);
  CHECK(loose->to_json() == relaxed);
  loose->set("b", "line\r\nnext");
  CHECK(*loose->get("b") == "line\nnext");
  CHECK(contains(loose->to_json(), "\n  \"b\": \"line\\nnext\"\n}"));
  CHECK(loose->remove("a"));
  CHECK(!loose->remove("a"));
  CHECK_EQ(loose->count(), 1);

  for (const char* bad : {"[]", "{\"a\": 1}", "{\"a\": \"b\"", "{\"a\": \"b\"} x"}) {
    CHECK(!GameStrings::parse(reinterpret_cast<const uint8_t*>(bad), std::strlen(bad), nullptr));
  }
}

TEST(game_strings_a_language_file_rewrites_byte_for_byte) {   // RF 75
  int canonical = 0, reformatted = 0;
  for (int i = 0; i < GameStrings::kKnownLocaleCount; i++) {
    const std::string relative = std::string("Strings/") + GameStrings::kKnownLocales[i] + ".json";
    std::vector<uint8_t> bytes;
    if (!stock_bytes(relative, bytes)) continue;
    pf_status status = PF_ERR_IO;
    pf_game_strings* strings = pf_game_strings_open_memory(bytes.data(), bytes.size(), &status);
    CHECK(strings != nullptr);
    if (!strings) continue;
    size_t len = 0;
    uint8_t* written = pf_game_strings_bytes(strings, &len);
    if (len == bytes.size() && std::memcmp(written, bytes.data(), len) == 0) {
      canonical++;
    } else {
      // Rewritten by hand somewhere along the way: held to stability instead.
      reformatted++;
      pf_game_strings* again = pf_game_strings_open_memory(written, len, &status);
      size_t len2 = 0;
      uint8_t* twice = pf_game_strings_bytes(again, &len2);
      CHECK(len2 == len && std::memcmp(twice, written, len) == 0);
      pf_buffer_free(twice);
      pf_game_strings_free(again);
    }
    pf_buffer_free(written);
    pf_game_strings_free(strings);
  }
  if (canonical + reformatted == 0) { skip("no Strings/*.json"); return; }
  CHECK(canonical > 0);
  std::printf("     %d byte-identical, %d already reformatted\n", canonical, reformatted);

  std::vector<uint8_t> en;
  if (!game_bytes("Strings/enUS.json", en)) return;
  auto strings = GameStrings::parse(en.data(), en.size(), nullptr);
  CHECK(strings->get("human_1_name") != nullptr);
  strings->set("human_1_name", "Hillsbrad Revisited");
  const std::string json = strings->to_json();
  auto back = GameStrings::parse(reinterpret_cast<const uint8_t*>(json.data()), json.size(), nullptr);
  CHECK(*back->get("human_1_name") == "Hillsbrad Revisited");
}

// ------------------------------------------------------------------ exe

TEST(exe_a_file_that_is_not_the_game_is_refused) {   // RF 157
  const uint8_t tiny[] = {1, 2, 3};
  std::vector<uint16_t> ids;
  std::string error;
  CHECK(!exe_objectives(tiny, sizeof(tiny), ids, error));
  CHECK(error == "Not an executable.");
  std::string mz = "MZ" + std::string(200, 'x');
  CHECK(!exe_objectives(reinterpret_cast<const uint8_t*>(mz.data()), mz.size(), ids, error));
  char why[128] = {};
  uint16_t out[PF_W2R_EXE_SLOTS];
  CHECK_EQ(int(pf_w2r_exe_objectives(tiny, sizeof(tiny), out, why, sizeof(why))), int(PF_ERR_MALFORMED));
  CHECK(std::string(why) == "Not an executable.");
}

TEST(exe_the_delivery_threshold_packs_a_count_and_a_hero_requirement) {   // RF 159
  CHECK_EQ(int(objective_threshold(1, 0)), 0x0001);
  CHECK_EQ(int(objective_threshold(1, 1)), 0x1001);
  CHECK_EQ(int(objective_threshold(4, 0)), 0x0004);
  CHECK_EQ(int(objective_threshold(4, 1)), 0x1004);
  CHECK_EQ(threshold_count(0x1001), 1);
  CHECK_EQ(threshold_heroes(0x1001), 1);
  CHECK_EQ(threshold_heroes(0x0004), 0);
  CHECK(hero_count_works(1) && hero_count_works(3) && !hero_count_works(2));
  std::vector<uint8_t> exe;
  if (!read_file(exe_path(), exe)) { skip("no Warcraft II.exe"); return; }
  std::vector<uint16_t> thresholds;
  std::string error;
  CHECK(exe_thresholds(exe.data(), exe.size(), thresholds, error));
  if (thresholds.size() != 52) return;
  CHECK_EQ(int(thresholds[2]), 0x0001);
  CHECK_EQ(int(thresholds[3]), 0x1001);
  CHECK_EQ(int(thresholds[18]), 0x0004);
  CHECK_EQ(int(thresholds[28]), 0x0003);
}

TEST(exe_the_campaign_objective_table_is_where_the_notes_say) {   // RF 80, the table half
  CHECK(objective_describe(8) == "Destroy the Dark Portal");
  CHECK(objective_describe(4) == objective_describe(0x200));
  CHECK(objective_describe(63) == "Objective 63, not yet decoded");
  std::vector<uint8_t> exe;
  if (!read_file(exe_path(), exe)) { skip("no Warcraft II.exe"); return; }
  std::vector<uint16_t> ids;
  std::string error;
  CHECK(exe_objectives(exe.data(), exe.size(), ids, error));
  if (ids.size() != 52) return;
  CHECK_EQ(int(ids[0]), 0);
  CHECK_EQ(int(ids[1]), 0);
  CHECK_EQ(int(ids[4]), 1);
  CHECK_EQ(int(ids[26]), 8);
  CHECK_EQ(int(ids[2]), 512);
  // Every id the game ships is one the rule list can name.
  for (uint16_t id : ids) CHECK(objective_rule_for(id) != nullptr);
}

TEST(exe_switching_a_mission_to_destroy_all_is_reversible) {   // RF 156
  std::vector<uint8_t> original;
  if (!read_file(exe_path(), original)) { skip("no Warcraft II.exe"); return; }
  std::vector<uint8_t> patched = original;
  std::string error;
  CHECK(exe_set_objective(patched, 0, kDestroyAllEnemies, error));
  int differing = 0;
  for (size_t i = 0; i < original.size(); i++) differing += original[i] != patched[i];
  CHECK_EQ(differing, 1);
  std::vector<uint16_t> before, after;
  exe_objectives(original.data(), original.size(), before, error);
  exe_objectives(patched.data(), patched.size(), after, error);
  CHECK(objective_is_destroy_all(after[0]));
  for (size_t i = 1; i < before.size(); i++) CHECK_EQ(before[i], after[i]);
  CHECK(exe_set_objective(patched, 0, before[0], error));
  CHECK(patched == original);
}

TEST(exe_the_campaign_tech_tables_hold_the_mission_restrictions) {   // RF 153
  CHECK_EQ(kObjectiveTable - kTechUnitsTable, 0x008C1BB8u - 0x008C1AE8u);
  std::vector<uint8_t> exe;
  if (!read_file(exe_path(), exe)) { skip("no Warcraft II.exe"); return; }
  std::vector<uint32_t> units, upgrades, spells;
  std::string error;
  CHECK(exe_tech(exe.data(), exe.size(), TechTable::kUnits, units, error));
  CHECK(exe_tech(exe.data(), exe.size(), TechTable::kUpgrades, upgrades, error));
  CHECK(exe_tech(exe.data(), exe.size(), TechTable::kSpells, spells, error));
  if (units.size() != 52 || upgrades.size() != 52 || spells.size() != 52) return;
  CHECK_EQ(units[0], 0x04030003u);
  CHECK_EQ(upgrades[0], 0u);
  CHECK_EQ(spells[0], 0u);
  CHECK(units[50] > units[0]);
  // The mask's bits are the map's ALOW unit bits: Human 1 allows footmen,
  // peasants, farms, barracks and a town hall, and nothing else.
  std::set<std::string> allowed;
  for (int bit = 0; bit < 32; bit++) {
    if (units[0] & (1u << bit)) allowed.insert(pf_alow_bit_name(0, bit));
  }
  CHECK((allowed == std::set<std::string>{"Footman / Grunt", "Peasant / Peon", "Farm", "Barracks",
                                          "Town Hall / Great Hall"}));
  // Upgrades and spells are the tables RuneFoundry had the other way round (overrides/w2r_alow_fanout.cpp):
  // Human 4, the first naval mission, researches arrows and its ships; Human 8 is the first with spells.
  std::set<std::string> researched, cast;
  for (int bit = 0; bit < 32; bit++) {
    if (upgrades[6] & (1u << bit)) researched.insert(pf_alow_bit_name(4, bit));
    if ((spells[14] & (1u << bit)) && pf_alow_bit_name(2, bit)) cast.insert(pf_alow_bit_name(2, bit));
  }
  CHECK((researched == std::set<std::string>{"Arrow 1 / Throwing Axe 1", "Arrow 2 / Throwing Axe 2", "Ship Cannon 1", "Ship Armor 1"}));
  CHECK((cast == std::set<std::string>{"Holy Vision", "Healing"}));
  for (int slot = 0; slot < 14; slot++) CHECK_EQ(spells[size_t(slot)], 0u);
  // Over the Tides of Darkness slots no unnamed upgrade bit is set; the expansion's open 0x3FFF whole.
  uint32_t everyUpgrade = 0;
  for (size_t slot = 0; slot < 28; slot++) everyUpgrade |= upgrades[slot];
  CHECK_EQ(everyUpgrade & 0x0000CC00u, 0u);  // bits 10, 11, 14 and 15 name no upgrade
}

TEST(alow_the_fanout_fills_the_blocks_in_the_format_s_order) {
  CHECK_EQ(pf_w2r_tech_alow_block(PF_W2R_TECH_UNITS), 0);
  CHECK_EQ(pf_w2r_tech_alow_block(PF_W2R_TECH_SPELLS), 2);
  CHECK_EQ(pf_w2r_tech_alow_block(PF_W2R_TECH_UPGRADES), 4);
  CHECK_EQ(pf_w2r_tech_alow_block(7), -1);
  for (int t = 0; t < 3; t++) CHECK(std::string(pf_alow_block_name(pf_w2r_tech_alow_block(t))).find("Allowed") != std::string::npos);
  uint32_t a[PF_W2R_ALOW_VALUES];
  pf_w2r_campaign_alow(0x04030003, 0, 0, 1u << 1, a);
  for (int p = 0; p < 16; p++) {
    const bool open = p == 1;
    CHECK_EQ(a[0 * 16 + p], open ? 0xFFFFFFFFu : 0x04030003u);
    CHECK_EQ(a[1 * 16 + p], 0x4020u);
    CHECK_EQ(a[2 * 16 + p], open ? 0xFFFFFFFFu : 0u);
    CHECK_EQ(a[3 * 16 + p], 0u);
    CHECK_EQ(a[4 * 16 + p], open ? 0xFFFFFFFFu : 0u);
    CHECK_EQ(a[5 * 16 + p], 0u);
  }
  CHECK(pf_w2r_alow_opens_everything(a, 1u << 1));
  CHECK(!pf_w2r_alow_opens_everything(a, 1u << 0));
  CHECK(!pf_w2r_alow_opens_everything(a, 0));
  // Every player open is the open section a mod ships: what a game that is no campaign gets.
  pf_w2r_campaign_alow(1, 2, 3, 0xFFFF, a);
  for (int b = 0; b < 6; b++) CHECK_EQ(int64_t(a[b * 16 + 9]), pf_alow_default(b) == 0x4421 ? int64_t(0x4020) : pf_alow_default(b));
}

TEST(alow_a_shipped_map_always_carries_its_own_build_restrictions) {   // RF 154
  std::vector<uint8_t> bare;
  if (!stock_bytes("Campaign/Human/HUMAN01.PUD", bare)) { skip("no HUMAN01.PUD"); return; }
  uint32_t arrays[PF_W2R_ALOW_VALUES];
  CHECK(!pfe::mods::readAllow(bare, arrays));  // a campaign map ships without one
  const std::vector<uint8_t> given = pfe::mods::ensureAllow(bare);
  CHECK(pfe::mods::readAllow(given, arrays));
  pf_status status = PF_OK;
  pf_map* map = pf_map_open(given.data(), given.size(), &status);
  CHECK(map != nullptr);
  for (int p = 0; map && p < 16; p++) {
    CHECK_EQ(pf_map_allow(map, 0, p), int64_t(0xFFFFFFFFu));  // every player may build
    CHECK_EQ(pf_map_allow(map, 2, p), int64_t(0xFFFFFFFFu));  // cast
    CHECK_EQ(pf_map_allow(map, 4, p), int64_t(0xFFFFFFFFu));  // and research
    CHECK_EQ(pf_map_allow(map, 1, p), int64_t(0x4020));       // the seeds are the game's own
    CHECK_EQ(pf_map_allow(map, 3, p), int64_t(0));
    CHECK_EQ(pf_map_allow(map, 5, p), int64_t(0));
  }
  pf_map_free(map);
  // An author's own restrictions are shipped untouched.
  uint32_t authored[PF_W2R_ALOW_VALUES];
  pf_w2r_campaign_alow(0x00000003, 0, 0, 1u << 1, authored);
  const std::vector<uint8_t> byAuthor = pfe::mods::writeAllow(bare, authored);
  CHECK(pfe::mods::ensureAllow(byAuthor) == byAuthor);
  CHECK(pfe::mods::readAllow(byAuthor, arrays));
  CHECK_EQ(arrays[0], 0x00000003u);
  CHECK_EQ(arrays[1], 0xFFFFFFFFu);
  CHECK(pfe::mods::ensureAllow(given) == given);  // writing one twice changes nothing
}

TEST(alow_a_section_lifts_a_missions_build_restrictions_in_the_map_itself) {   // RF 155
  std::vector<uint8_t> stock;
  if (!stock_bytes("Campaign/Human/HUMAN01.PUD", stock)) { skip("no HUMAN01.PUD"); return; }
  uint32_t arrays[PF_W2R_ALOW_VALUES];
  CHECK(!pfe::mods::readAllow(stock, arrays));
  // Human 1 is played by player 2: read from OWNR, not assumed.
  const std::vector<int> humans = pfe::mods::humanPlayers(stock);
  CHECK_EQ(humans.size(), size_t(1));
  if (humans.size() != 1) return;
  CHECK_EQ(humans[0], 1);
  uint32_t wanted[PF_W2R_ALOW_VALUES];
  pf_w2r_campaign_alow(0x04030003, 0, 0, 1u << humans[0], wanted);
  const std::vector<uint8_t> with = pfe::mods::writeAllow(stock, wanted);
  CHECK_EQ(with.size(), stock.size() + 8 + 0x180);
  CHECK(pfe::mods::readAllow(with, arrays));
  CHECK(std::equal(arrays, arrays + PF_W2R_ALOW_VALUES, wanted));
  // Straight after UDTA, and the map still reads as the game will read it.
  pf_status status = PF_OK;
  pf_map* map = pf_map_open(with.data(), with.size(), &status);
  CHECK(map != nullptr);
  if (map) {
    CHECK_EQ(pf_map_allow(map, 0, 1), int64_t(0xFFFFFFFFu));  // the human may build anything
    CHECK_EQ(pf_map_allow(map, 4, 1), int64_t(0xFFFFFFFFu));  // research anything
    CHECK_EQ(pf_map_allow(map, 2, 1), int64_t(0xFFFFFFFFu));  // and cast anything
    CHECK_EQ(pf_map_allow(map, 0, 0), int64_t(0x04030003u));  // the computer keeps the campaign's masks
    CHECK_EQ(pf_map_allow(map, 4, 0), int64_t(0));
    pf_map_free(map);
  }
  const std::string text(with.begin(), with.end());
  const size_t udta = text.find("UDTA"), alow = text.find("ALOW");
  CHECK(udta != std::string::npos && alow != std::string::npos);
  if (udta != std::string::npos) {
    const uint32_t len = uint32_t(with[udta + 4]) | uint32_t(with[udta + 5]) << 8 | uint32_t(with[udta + 6]) << 16;
    CHECK_EQ(alow, udta + 8 + len);
  }
  CHECK(pf_w2r_alow_opens_everything(arrays, 1u << 1));
  CHECK(!pf_w2r_alow_opens_everything(arrays, 1u << 0));
  CHECK(pfe::mods::removeAllow(with) == stock);  // taking it out gives the map back exactly
  CHECK_EQ(pfe::mods::writeAllow(with, wanted).size(), with.size());  // writing twice replaces
}

TEST(exe_only_the_build_the_notes_describe_is_recognised) {   // RF 81
  CHECK(!pf_w2r_build_known("0000000000000000000000000000000000000000000000000000000000000000"));
  CHECK(pf_w2r_build_known("1A396A77B123BBAE46C6A2D92ADC2EC6714134C24023ED8218F7A160A80EC162"));
  CHECK(!pf_w2r_build_known(nullptr));
  CHECK_EQ(pf_w2r_address("ObjectiveState"), int64_t(0x009191C4));
  CHECK_EQ(pf_w2r_address("nothing"), int64_t(-1));
  CHECK(pf_w2r_address_count() > 40);
  std::vector<uint8_t> exe;
  if (!read_file(exe_path(), exe)) { skip("no Warcraft II.exe"); return; }
  char hex[65];
  pf_sha256_hex(exe.data(), exe.size(), hex);
  std::printf("     the installed build is %s\n", pf_w2r_build_known(hex) ? "known" : "not one the notes describe");
}
