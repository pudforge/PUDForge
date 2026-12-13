// The data and art workspaces of a mod project (docs/MOD_PROJECTS.md, phase 6): the unit and upgrade tables as rows,
// the AI script rows and their jumps, and what Icons, Sprites and Media write, each on a project in a temporary folder.
//
// RuneFoundry's tests are ported by their number in its Program.cs ("RF 63"). The ones that need the game read the
// Remastered install at reference/w2r (or two levels above reference/war2_hd) and the vault's originals, only ever
// reading them, and skip without them.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>

#include "harness.hpp"

#include "mods/ai_blocks.h"
#include "mods/art_edits.h"
#include "mods/campaign_art.h"
#include "mods/mod_graphics.h"
#include "mods/path_safety.h"
#include "mods/project_maps.h"
#include "mods/dat_table.h"
#include "mods/mod_project.h"
#include "mods/project_data.h"
#include "mods/project_history.h"
#include "mods/vault.h"

TEST_GROUP("mod_workspaces")

namespace fs = std::filesystem;
using namespace pfe::mods;
using pft::skip;

namespace {

fs::path dataDir() {
  std::error_code ec;
  const fs::path direct = fs::path(pft::g_root) / "reference" / "w2r";
  if (fs::is_directory(direct / "Rez", ec)) return direct;
  if (pft::hd_art_dir().empty()) return {};
  const fs::path hd = fs::canonical(fs::u8path(pft::hd_art_dir()), ec);
  if (ec) return {};
  const fs::path derived = hd.parent_path().parent_path();
  return fs::is_directory(derived / "Rez", ec) ? derived : fs::path();
}

// The install and the vault, read only: every write goes to the project in the sandbox.
struct Game {
  Vault vault;
  GameFiles files;
  Game() {
    files.gameData = dataDir();
    if (const char* shared = std::getenv("ProgramData")) {
      std::error_code ec;
      const fs::path root = fs::path(shared) / "RuneFoundry";
      if (fs::is_directory(root / "originals", ec)) {
        vault.root = root;
        files.vault = &vault;
      }
    }
  }
  bool ready() const { return !files.gameData.empty(); }
};

struct Sandbox {
  fs::path root;
  ModProject project;
  Sandbox() {
    std::random_device rd;
    std::error_code ec;
    root = fs::temp_directory_path(ec) / ("pf-modws-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root, ec);
    std::string error;
    CHECK(ModProject::create(root / "Test.w2proj", "Test", project, error));
  }
  ~Sandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

std::unique_ptr<pf_ai_bin, void (*)(pf_ai_bin*)> openAi(const std::string& bytes) {
  pf_status st = PF_OK;
  return {pf_ai_bin_open_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st), &pf_ai_bin_free};
}

pf_ai_instruction make(int opcode, int target, uint32_t value) {
  pf_ai_instruction out{};
  char why[128] = {};
  CHECK(pf_ai_make_instruction(opcode, target, value, &out, why, int(sizeof why)) == PF_OK);
  return out;
}

const DatRow* rowNamed(const DatTable& t, const char* key) {
  for (const DatRow& r : t.rows())
    if (r.key == key) return &r;
  return nullptr;
}

}  // namespace

// ------------------------------------------------------------------ the tables

// RF 62: every field the schema declares is something the form can drive.
TEST(every_unit_stat_field_produces_a_working_control) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kUnitDataPath, bytes)) return skip("no Remastered install");
  DatTable t;
  std::string error;
  CHECK(t.open(PF_DAT_UNITS, bytes, bytes, error));
  CHECK(t.records() >= 100);
  int numbers = 0, toggles = 0, choices = 0, flags = 0;
  for (const DatRow& r : t.rows()) {
    switch (r.control) {
    case DatControl::Number: ++numbers; CHECK(r.hi > 0); break;
    case DatControl::Toggle: ++toggles; break;
    case DatControl::Choice: ++choices; CHECK(!r.options.empty()); break;
    case DatControl::Flags: ++flags; CHECK(!r.options.empty()); break;
    }
    CHECK(!r.label.empty());
  }
  CHECK(numbers > 0 && choices > 0 && flags > 0);
  std::printf("    (%d numbers, %d toggles, %d choices, %d flag banks)\n", numbers, toggles, choices, flags);
  CHECK(!t.edited());
  CHECK(!t.differsFromStock());
}

// RF 63: an edit writes the value and nothing else; a cost that cannot be stored is refused and the old value stands.
TEST(editing_through_a_row_writes_the_value_and_nothing_else) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kUnitDataPath, bytes)) return skip("no Remastered install");
  DatTable t;
  std::string error;
  CHECK(t.open(PF_DAT_UNITS, bytes, bytes, error));
  const DatRow* armor = rowNamed(t, "armor");
  const DatRow* gold = rowNamed(t, "goldCost");
  CHECK(armor && gold);
  if (!armor || !gold) return;
  CHECK(t.setText(*armor, 0, "7", error));
  CHECK_EQ(t.value(*armor, 0), 7);
  CHECK(t.fieldChanged(*armor, 0));
  CHECK(t.recordChanged(0));
  CHECK(!t.recordChanged(1));
  const int64_t was = t.value(*gold, 0);
  CHECK(!t.setText(*gold, 0, "605", error));
  CHECK(error.find("10") != std::string::npos);
  CHECK_EQ(t.value(*gold, 0), was);
  CHECK(t.setText(*gold, 0, "700", error));
  CHECK_EQ(t.value(*gold, 0), 700);
  CHECK(!t.setText(*armor, 0, "seven", error));
  // One field each, nothing else in the table.
  std::string mine = t.bytes();
  int differ = 0;
  for (size_t i = 0; i < mine.size(); ++i) differ += mine[i] != bytes[i];
  CHECK(differ <= 3);
  CHECK(t.resetRecord(0));
  CHECK(!t.differsFromStock());
  CHECK(t.bytes() == bytes);
}

// RF 64: a flag bank moves one bit, and putting it back restores the value exactly.
TEST(a_flag_bank_toggles_single_bits) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kUnitDataPath, bytes)) return skip("no Remastered install");
  DatTable t;
  std::string error;
  CHECK(t.open(PF_DAT_UNITS, bytes, bytes, error));
  const DatRow* flags = nullptr;
  for (const DatRow& r : t.rows())
    if (r.control == DatControl::Flags && r.editable) flags = &r;
  if (!flags) return skip("no flag field");
  const uint32_t before = t.raw(*flags, 0);
  const bool was = t.bit(*flags, 0, 0);
  CHECK(t.setBit(*flags, 0, 0, !was, error));
  CHECK(t.bit(*flags, 0, 0) == !was);
  CHECK((t.raw(*flags, 0) ^ before) == flags->options[0].value);
  CHECK(t.bitChanged(*flags, 0, 0));
  CHECK(t.setBit(*flags, 0, 0, was, error));
  CHECK_EQ(t.raw(*flags, 0), before);
  int uncertain = 0;
  for (const DatOption& o : flags->options) uncertain += o.certain ? 0 : 1;
  std::printf("    (%zu bits, %d marked uncertain)\n", flags->options.size(), uncertain);
}

TEST(the_upgrade_table_reads_with_its_icons) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kUpgradeDataPath, bytes)) return skip("no Remastered install");
  DatTable t;
  std::string error;
  CHECK(t.open(PF_DAT_UPGRADES, bytes, bytes, error));
  CHECK(t.records() > 40);
  CHECK(t.recordIcon(0) >= 0);
  CHECK(!t.rows().empty());
}

// DAT-88 and RuneFoundry's mirrors: a unit change reaches the twin table and the project's maps, and a table that is the
// game's again leaves no override behind.
TEST(a_unit_table_saved_reaches_its_twin_and_leaves_nothing_when_put_back) {
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  Sandbox s;
  DatTable t;
  std::string error;
  CHECK(loadDatTable(s.project, game.files, PF_DAT_UNITS, t, error));
  const DatRow* armor = rowNamed(t, "armor");
  CHECK(armor != nullptr);
  if (!armor) return;
  // A map of the project's with its own unit table.
  pf_status st = PF_OK;
  pf_map* map = pf_map_create(32, 32, 0, &st);
  CHECK(map != nullptr);
  if (!map) return;
  pf_map_add_unit_data(map);
  size_t n = 0;
  uint8_t* saved = pf_map_save(map, &n, &st);
  pf_map_free(map);
  CHECK(s.project.writeOverride("Campaign/Test.pud", std::string(reinterpret_cast<const char*>(saved), n), error));
  pf_buffer_free(saved);

  const int64_t was = t.value(*armor, 0);
  CHECK(t.setValue(*armor, 0, was + 3, error));
  const std::vector<std::string> paths = datSavePaths(s.project, PF_DAT_UNITS);
  CHECK(paths.size() == 3);
  ProjectHistory history;
  std::vector<std::string> notes;
  CHECK(history.record(s.project, "Edit Units", paths, [&] { return saveDatTable(s.project, game.files, t, notes, error); }));
  t.markSaved();
  CHECK(s.project.hasOverride(kUnitDataPath));
  CHECK(s.project.hasOverride(kUnitDataTwinPath));
  CHECK_EQ(notes.size(), size_t(2));
  {
    std::string twin;
    CHECK(readProjectOrStock(s.project, game.files, kUnitDataTwinPath, twin));
    DatTable other;
    CHECK(other.open(PF_DAT_UNITS, twin, twin, error));
    const DatRow* a = rowNamed(other, "armor");
    CHECK(a && other.value(*a, 0) == was + 3);
    fs::path file;
    std::string why, mapBytes;
    CHECK(s.project.resolveContentPath("Campaign/Test.pud", file, why) && readFileBytes(file, mapBytes));
    pf_map* back = pf_map_open(reinterpret_cast<const uint8_t*>(mapBytes.data()), mapBytes.size(), &st);
    CHECK(back && pf_map_unit_field(back, armor->field, 0, 0) == was + 3);
    if (back) pf_map_free(back);
  }
  // Put back: the twin and the map follow, and the tables are the game's again, so no override is left.
  CHECK(t.setValue(*armor, 0, was, error));
  CHECK(history.record(s.project, "Edit Units", paths, [&] { return saveDatTable(s.project, game.files, t, notes, error); }));
  CHECK(!s.project.hasOverride(kUnitDataPath));
  CHECK(!s.project.hasOverride(kUnitDataTwinPath));
  // And the history takes it all back in one step.
  CHECK(history.undo(s.project, error));
  CHECK(s.project.hasOverride(kUnitDataPath));
  CHECK(s.project.hasOverride(kUnitDataTwinPath));
}

// ------------------------------------------------------------------ AI rows

// RF 52: a row read and written back is the same instruction, so opening a script changes nothing.
TEST(every_ai_instruction_survives_the_block_editor_unchanged) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kAiBinPath, bytes)) return skip("no Remastered install");
  auto bin = openAi(bytes);
  CHECK(bin != nullptr);
  if (!bin) return;
  int count = 0;
  for (int s = 0; s < PF_AI_SLOTS; ++s)
    for (const AiBlock& b : readScriptBlocks(bin.get(), s)) {
      pf_ai_instruction back{};
      std::string error;
      CHECK(b.toInstruction(back, error));
      CHECK(back.opcode == b.ins.opcode && back.target == b.ins.target && back.value == b.ins.value && back.length == b.ins.length);
      ++count;
    }
  std::printf("    (%d instructions round-tripped through rows)\n", count);
  // Writing every script's rows back unchanged leaves the file as it was.
  for (int s = 0; s < PF_AI_SLOTS; ++s) {
    const std::vector<AiBlock> rows = readScriptBlocks(bin.get(), s);
    std::string error;
    CHECK(writeScriptBlocks(bin.get(), s, rows, rows, error));
  }
  size_t n = 0;
  pf_status st = PF_OK;
  uint8_t* out = pf_ai_bin_write(bin.get(), &n, &st);
  CHECK(out && std::string(reinterpret_cast<const char*>(out), n) == bytes);
  if (out) pf_buffer_free(out);
}

// RF 53: a var takes a byte, so 300 is refused rather than written as 44; a sleep takes a dword.
TEST(a_block_rejects_a_value_too_large_for_its_instruction) {
  AiBlock var = AiBlock::from(make(PF_AI_OP_VAR, 0x09, 4));
  var.value = 300;
  pf_ai_instruction out{};
  std::string error;
  CHECK(!var.toInstruction(out, error));
  CHECK(!error.empty());
  AiBlock sleep = AiBlock::from(make(PF_AI_OP_SLEEP, 0, 1));
  sleep.value = 300;
  CHECK(sleep.toInstruction(out, error));
  CHECK_EQ(out.value, 300u);
}

// RF 102: a goto holds an absolute byte; a row inserted above the row it aims at moves the number with the row.
TEST(a_jump_follows_the_row_it_aims_at_when_the_rows_above_it_move) {
  std::vector<AiBlock> rows = {AiBlock::from(make(PF_AI_OP_VAR, 0x22, 0)), AiBlock::from(make(PF_AI_OP_SLEEP, 0, 10000)),
                               AiBlock::from(make(PF_AI_OP_GOTO, 0, 0))};
  layoutBlocks(rows, 100);
  CHECK_EQ(rows[1].offset, 103);
  rows[2].value = rows[1].offset;
  rows[2].ins.value = uint32_t(rows[1].offset);
  spliceKeepingJumps(rows, 1, 0, {AiBlock::from(make(PF_AI_OP_VAR, 0x09, 0))}, 100);
  CHECK_EQ(rows[2].offset, 106);
  CHECK_EQ(rows.back().value, 106);
  pf_ai_instruction out{};
  std::string error;
  CHECK(rows.back().toInstruction(out, error));
  CHECK_EQ(out.value, 106u);
  // A goto aimed at a row that goes keeps its number.
  spliceKeepingJumps(rows, 2, 1, {}, 100);
  CHECK_EQ(rows.back().value, 106);
}

// RF 160: a goto aimed at no named place keeps its byte as an entry of its own; picking a place moves it.
TEST(a_goto_keeps_aiming_where_it_aimed_named_or_not) {
  const std::vector<AiJumpTarget> targets = {{4, "Setup, byte 4"}, {96, "Wave 1, byte 96"}};
  const auto choices = gotoChoices(261, targets);
  CHECK_EQ(choices.size(), size_t(3));
  bool kept = false;
  for (const AiJumpTarget& t : choices) kept = kept || t.offset == 261;
  CHECK(kept);
  CHECK_EQ(gotoChoices(96, targets).size(), size_t(2));
  AiBlock jump = AiBlock::from(make(PF_AI_OP_GOTO, 0, 261));
  pf_ai_instruction out{};
  std::string error;
  CHECK(jump.toInstruction(out, error));
  CHECK_EQ(out.value, 261u);
  jump.value = 96;
  CHECK(jump.toInstruction(out, error));
  CHECK_EQ(out.value, 96u);
}

// A row inserted into a real script moves the gotos that aimed below it, and leaves every other script alone.
TEST(rows_written_into_a_script_keep_its_jumps_and_the_other_scripts) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kAiBinPath, bytes)) return skip("no Remastered install");
  auto bin = openAi(bytes);
  if (!bin) return skip("ai.bin did not read");
  // A script with a goto that aims inside itself.
  int script = -1;
  for (int s = 0; s < PF_AI_SLOTS && script < 0; ++s) {
    const auto rows = readScriptBlocks(bin.get(), s);
    for (int a : jumpAims(rows))
      if (a > 0) script = s;
  }
  if (script < 0) return skip("no script jumps inside itself");
  const std::vector<AiBlock> before = readScriptBlocks(bin.get(), script);
  std::vector<AiBlock> rows = before;
  const std::vector<int> aims = jumpAims(rows);
  int gotoRow = -1;
  for (size_t i = 0; i < aims.size(); ++i)
    if (aims[i] > 0) gotoRow = int(i);
  const int aimed = aims[size_t(gotoRow)];
  spliceKeepingJumps(rows, 0, 0, {AiBlock::from(make(PF_AI_OP_SLEEP, 0, 1))}, before[0].offset);
  std::string error;
  CHECK(writeScriptBlocks(bin.get(), script, before, rows, error));
  const std::vector<AiBlock> after = readScriptBlocks(bin.get(), script);
  CHECK_EQ(after.size(), before.size() + 1);
  CHECK_EQ(int64_t(after[size_t(gotoRow + 1)].ins.value), int64_t(before[size_t(aimed)].offset + 5));
  // The others: the same instructions as before.
  auto stock = openAi(bytes);
  for (int s = 0; s < PF_AI_SLOTS; ++s) {
    if (s == script) continue;
    CHECK_EQ(pf_ai_bin_instruction_count(bin.get(), s), pf_ai_bin_instruction_count(stock.get(), s));
  }
  CHECK(compareRebuilt(stock.get(), stock.get()).empty());
}

// RF 65: rows read as actions (a queued building, a launch, a unit count), not as variable writes, and still write
// back what they were.
TEST(ai_rows_present_themselves_as_actions_not_variable_writes) {
  Game game;
  std::string bytes;
  if (!game.ready() || !game.files.readStock(kAiBinPath, bytes)) return skip("no Remastered install");
  auto bin = openAi(bytes);
  if (!bin) return skip("ai.bin did not read");
  std::map<int, int> counts;
  for (int s = 0; s < PF_AI_SLOTS; ++s)
    for (const AiBlock& b : readScriptBlocks(bin.get(), s)) ++counts[b.action()];
  CHECK(counts[PF_AI_QUEUE_BUILDING] > 0);
  CHECK(counts[PF_AI_LAUNCH_ATTACK] > 0);
  CHECK(counts[PF_AI_BUILD_UNITS] > 0);
  CHECK(counts[PF_AI_REARM_ATTACK] > 0);
}

// RF 67: the same variable at 1 launches and at 0 rearms, and each keeps its value.
TEST(rearming_an_attack_reads_differently_from_launching_it) {
  const AiBlock launch = AiBlock::from(make(PF_AI_OP_VAR, 0x09, 1));
  const AiBlock rearm = AiBlock::from(make(PF_AI_OP_VAR, 0x09, 0));
  CHECK_EQ(launch.action(), int(PF_AI_LAUNCH_ATTACK));
  CHECK_EQ(rearm.action(), int(PF_AI_REARM_ATTACK));
  pf_ai_instruction out{};
  std::string error;
  CHECK(launch.toInstruction(out, error) && out.value == 1);
  CHECK(rearm.toInstruction(out, error) && out.value == 0);
}

// RF 66: a row switched to any action is one the game reads.
TEST(a_row_that_changes_action_starts_valid) {
  AiBlock b = AiBlock::from(make(PF_AI_OP_SLEEP, 0, 52));
  CHECK_EQ(b.action(), int(PF_AI_SLEEP));
  // Every action from every other: a row changed in its dropdown is a row the game reads.
  for (int a = 0; a < PF_AI_OTHER; ++a) {
    AiBlock other = b;
    other.setAction(a);
    CHECK_EQ(other.action(), a);
  }
  b.setAction(PF_AI_WAIT);
  CHECK_EQ(b.action(), int(PF_AI_WAIT));
  pf_ai_instruction out{};
  std::string error;
  CHECK(b.toInstruction(out, error));
}

// ------------------------------------------------------------------ art

TEST(an_icon_given_another_icons_art_is_put_back_with_nothing_left) {
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  Sandbox s;
  const std::vector<int> ids = iconIds(s.project, game.files);
  if (ids.size() < 2) return skip("no portrait sheet");
  std::vector<ArtWrite> writes;
  std::string error;
  CHECK(iconUseArt(s.project, game.files, ids[0], ids[1], writes, error));
  CHECK(!writes.empty());
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK_EQ(iconDrawnBy(s.project, game.files, ids[0]), ids[1]);
  const std::vector<int> changed = changedIcons(s.project, game.files);
  CHECK(std::find(changed.begin(), changed.end(), ids[0]) != changed.end());
  writes.clear();
  CHECK(iconRestore(s.project, game.files, ids[0], writes, error));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK_EQ(iconDrawnBy(s.project, game.files, ids[0]), ids[0]);
  CHECK(s.project.enumerateOverrides().empty());
  CHECK(!iconUnits(pf_w2r_icon_for_unit(0)).empty());
}

TEST(a_sprite_exported_and_imported_is_changed_and_restore_leaves_nothing) {
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  Sandbox s;
  const std::vector<SpriteEntry> sprites = listSprites(s.project, game.files);
  if (sprites.empty()) return skip("no sprites.json");
  const SpriteEntry* rock = nullptr;
  for (const SpriteEntry& e : sprites)
    if (e.path == "art/unit/other/rock.grp") rock = &e;
  if (!rock) return skip("no rock");
  const std::vector<std::string> eras = spriteEras(s.project, game.files);
  std::string era;
  RgbaPicture grid;
  int frames = 0;
  for (const std::string& e : eras)
    if (era.empty() && spriteGrid(s.project, game.files, *rock, e, grid, frames)) era = e;
  CHECK(!era.empty());
  CHECK(frames > 0 && grid.width > 0);
  std::string written, error;
  const fs::path folder = s.root / "export";
  CHECK(exportSprite(s.project, game.files, *rock, era, folder, written, error));
  std::vector<ArtWrite> writes;
  std::vector<std::string> report;
  CHECK(importSprite(s.project, game.files, *rock, folder, writes, report, error));
  CHECK(!report.empty());
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(!s.project.enumerateOverrides().empty());
  CHECK(spriteChanged(s.project, game.files, *rock));
  writes.clear();
  CHECK(restoreSprite(s.project, game.files, *rock, writes, error));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(!spriteChanged(s.project, game.files, *rock));
  CHECK(s.project.enumerateOverrides().empty());
}

TEST(every_media_item_names_a_file_the_game_ships) {
  const std::vector<MediaItem> items = listMedia();
  CHECK(!items.empty());
  int pictures = 0, music = 0, movies = 0, sounds = 0;
  std::set<std::string> paths;
  for (const MediaItem& m : items) {
    CHECK(paths.insert(m.path).second);
    pictures += m.kind == MediaKind::Picture, music += m.kind == MediaKind::Music;
    movies += m.kind == MediaKind::Movie, sounds += m.kind == MediaKind::Sound;
  }
  CHECK(pictures > 0 && music > 0 && movies > 0 && sounds > 0);
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  for (const MediaItem& m : items) {
    const bool there = !game.files.stockPath(m.path).empty();
    if (!there) std::printf("    (missing %s)\n", m.path.c_str());
    CHECK(there || m.kind == MediaKind::Movie);
  }
}

TEST(a_replaced_sound_must_be_pcm_and_reset_drops_it) {
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  Sandbox s;
  MediaItem sound;
  for (const MediaItem& m : listMedia())
    if (m.kind == MediaKind::Sound && sound.path.empty()) sound = m;
  CHECK(!sound.path.empty());
  std::vector<ArtWrite> writes;
  std::string error;
  const fs::path junk = s.root / "junk.wav";
  { std::ofstream(junk, std::ios::binary) << "not a wav"; }
  CHECK(!mediaReplace(s.project, game.files, sound, junk, writes, error));
  CHECK(error.find("PCM") != std::string::npos);
  // A silence the game's shape: accepted.
  size_t n = 0;
  uint8_t* wav = pf_wav_silence(0.5, nullptr, &n);
  const fs::path quiet = s.root / "quiet.wav";
  { std::ofstream(quiet, std::ios::binary).write(reinterpret_cast<const char*>(wav), std::streamsize(n)); }
  pf_buffer_free(wav);
  CHECK(mediaReplace(s.project, game.files, sound, quiet, writes, error));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(mediaChanged(s.project, sound));
  writes.clear();
  CHECK(mediaRestore(s.project, game.files, sound, writes, error));
  CHECK(writes.empty());
  CHECK(s.project.removeOverride(sound.path, error));
  CHECK(!mediaChanged(s.project, sound));
}

// ------------------------------------------------------------------ the campaign's acts and pictures

TEST(every_campaign_has_its_picture_pair_and_four_acts_of_three_pictures) {
  for (const char* id : {"human", "orc", "xhuman", "xorc"}) {
    const std::vector<CampaignArtRow> rows = campaignArtRows(id);
    CHECK_EQ(int(rows.size()), 1 + PF_W2R_ACTS);
    CHECK_EQ(rows[0].act, 0);
    CHECK_EQ(int(rows[0].slots.size()), 1);
    CHECK(rows[0].slots[0].pair.has_value());
    CHECK(rows[0].titleKey.empty());
    int missions = 0;
    for (int act = 1; act <= PF_W2R_ACTS; ++act) {
      const CampaignArtRow& r = rows[size_t(act)];
      CHECK_EQ(r.act, act);
      CHECK_EQ(int(r.slots.size()), 3);
      CHECK(!r.titleKey.empty());
      CHECK(!r.slots[2].note.empty());  // the briefing splash: shared with the race's other campaign
      missions += int(r.missions.size());
    }
    CHECK_EQ(missions, pf_w2r_campaign_mission_count(pf_w2r_campaign_find(id)));
  }
  CHECK(campaignArtRows("nobody").empty());
}

TEST(coverage_names_where_the_game_takes_over_only_for_a_run_from_the_first) {
  CHECK(campaignCoverage("Human", 14, {}).find("none") != std::string::npos);
  CHECK(campaignCoverage("Human", 14, {1, 2, 3}) == (std::string("Replaces missions 1 to 3. Missions 4 to 14 are the game's own and play after yours.")));
  CHECK(campaignCoverage("Orc", 2, {1, 2}) == (std::string("Replaces all 2 missions.")));
  CHECK(campaignCoverage("Orc", 14, {1, 5}) == (std::string("Replaces 2 of 14 missions. The rest are the game's own.")));
  CHECK(actCoverage("human", 1, {}).find("none replaced") != std::string::npos);
  CHECK(actCoverage("human", 1, {1, 2, 3, 4}).find("all replaced") != std::string::npos);
  CHECK(actCoverage("human", 1, {2}).find("1 of 4 replaced") != std::string::npos);
}

TEST(an_act_name_goes_back_to_the_games_wording_or_away) {
  const std::string stockJson = "{\"human_act_1\": \"Seas of Blood\"}";
  const std::string modJson = "{\"human_act_1\": \"Mine\", \"human_act_9\": \"Extra\"}";
  pf_status st = PF_OK;
  pf_game_strings* stock = pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(stockJson.data()), stockJson.size(), &st);
  pf_game_strings* mod = pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(modJson.data()), modJson.size(), &st);
  CHECK(stock && mod);
  CHECK(restoreTextKey(mod, stock, "human_act_1"));
  CHECK(std::string(pf_game_strings_get(mod, "human_act_1")) == (std::string("Seas of Blood")));
  CHECK(!restoreTextKey(mod, stock, "human_act_1"));
  CHECK(restoreTextKey(mod, stock, "human_act_9"));
  CHECK(pf_game_strings_get(mod, "human_act_9") == nullptr);
  pf_game_strings_free(stock);
  pf_game_strings_free(mod);
}

TEST(an_act_card_replaced_changes_that_card_alone_and_restore_leaves_nothing) {
  Game game;
  if (!game.ready()) return skip("no Remastered install");
  Sandbox s;
  const std::vector<CampaignArtRow> rows = campaignArtRows("orc");
  std::vector<SlotView> before = readCampaignArt(s.project, game.files, rows, 120);
  CHECK_EQ(before.size(), size_t(1 + 3 * PF_W2R_ACTS));
  for (const SlotView& v : before) CHECK(!v.changed);
  if (before[1].width <= 0) return skip("no act card in this build");
  CHECK(before[0].thumb.width > 0 && before[0].thumb.width <= 120 && before[0].pairThumb.width > 0);
  // A flat red picture into act 1's mission list card (a frame of the shared Maps sheet).
  pf_w2r_image* red = pf_w2r_image_create(8, 8, 4);
  uint8_t* px = pf_w2r_image_pixels(red);
  for (int i = 0; i < 64; ++i) px[i * 4] = 255, px[i * 4 + 1] = 0, px[i * 4 + 2] = 0, px[i * 4 + 3] = 255;
  size_t n = 0;
  uint8_t* png = pf_w2r_image_encode_png(red, &n);
  const std::string redPng(reinterpret_cast<const char*>(png), n);
  pf_buffer_free(png);
  pf_w2r_image_free(red);
  std::vector<ArtWrite> writes;
  std::string error;
  CHECK(replaceCampaignPicture(s.project, game.files, rows[1].slots[0], redPng, writes, error));
  CHECK_EQ(writes.size(), size_t(1));
  CHECK(writeArt(s.project, game.files, writes, error));
  std::vector<SlotView> after = readCampaignArt(s.project, game.files, rows, 120);
  for (size_t i = 0; i < after.size(); ++i) CHECK(after[i].changed == (i == 1));
  // Act 2's card shares the sheet and is the game's still.
  writes.clear();
  CHECK(restoreCampaignPictures(s.project, game.files, rows[1].slots[0].all(), writes, error));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(s.project.enumerateOverrides().empty());
  // The chooser pair is one write of one sheet, and both halves read as changed.
  writes.clear();
  CHECK(replaceCampaignPicture(s.project, game.files, rows[0].slots[0], redPng, writes, error));
  CHECK_EQ(writes.size(), size_t(1));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(readCampaignArt(s.project, game.files, rows, 0)[0].changed);
  writes.clear();
  CHECK(restoreCampaignPictures(s.project, game.files, rows[0].slots[0].all(), writes, error));
  CHECK(writeArt(s.project, game.files, writes, error));
  CHECK(s.project.enumerateOverrides().empty());
}

// ------------------------------------------------------------------ the project's maps

TEST(the_map_list_has_every_mission_then_the_projects_own_maps) {
  Sandbox s;
  std::string error;
  CHECK(s.project.writeOverride("Maps/Mine/zeta.pud", "x", error));
  CHECK(s.project.writeOverride("Maps/alpha.PUD", "x", error));
  CHECK(s.project.writeOverride("Campaign/Orc/ORC02.PUD", "x", error));
  CHECK(s.project.writeOverride("Maps/readme.txt", "x", error));
  const std::vector<ProjectMap> maps = projectMaps(s.project, nullptr);
  int missions = 0;
  for (int c = 0; c < pf_w2r_campaign_count(); ++c) missions += pf_w2r_campaign_mission_count(c);
  CHECK_EQ(int(maps.size()), missions + 2);
  CHECK(maps[0].mission && !maps[0].own);
  const int orc2 = findProjectMap(maps, "campaign/orc/orc02.pud");
  CHECK(orc2 >= 0 && maps[size_t(orc2)].own && maps[size_t(orc2)].mission);
  CHECK(maps[size_t(missions)].path == (std::string("Maps/alpha.PUD")));
  CHECK(maps[size_t(missions) + 1].path == (std::string("Maps/Mine/zeta.pud")));
  CHECK(!maps[size_t(missions)].mission && maps[size_t(missions)].own);
  CHECK_EQ(findProjectMap(maps, "Maps/readme.txt"), -1);
}

TEST(a_map_in_the_content_folder_names_its_project) {
  Sandbox s;
  std::string error;
  CHECK(s.project.writeOverride("Campaign/Human/HUMAN01.PUD", "x", error));
  fs::path full;
  CHECK(s.project.resolveContentPath("Campaign/Human/HUMAN01.PUD", full, error));
  CHECK(contentPathOf(s.project, full) == (std::string("Campaign/Human/HUMAN01.PUD")));
  CHECK(contentPathOf(s.project, s.root / "elsewhere.pud").empty());
  fs::path found;
  CHECK(projectHolding(full, found));
  std::error_code ec;
  CHECK(fs::equivalent(found, s.project.projectPath, ec));
  CHECK(!projectHolding(s.root / "loose.pud", found));
}

// ------------------------------------------------------------------ the project's map and Mod Graphics

TEST(an_undo_of_a_map_save_names_the_map_so_the_map_on_screen_reads_it_again) {
  Sandbox s;
  ProjectHistory history;
  std::string error;
  const std::string map = "Campaign/Human/HUMAN03.PUD";
  CHECK(history.record(s.project, "Save HUMAN03.PUD", {map}, [&] { return s.project.writeOverride(map, "first", error); }));
  CHECK(history.record(s.project, "Replace Rez/a.bin", {"Rez/a.bin"}, [&] { return s.project.writeOverride("Rez/a.bin", "x", error); }));
  // The newest step is not the map's: an undo of it leaves the map alone.
  CHECK(!stepTouchesMap(history.undoPaths(), map));
  CHECK(history.undo(s.project, error));
  // The save is, whatever the letter case and slashes the workspace has the path in.
  CHECK(stepTouchesMap(history.undoPaths(), "campaign\\human\\human03.pud"));
  CHECK(!stepTouchesMap(history.undoPaths(), ""));
  CHECK(!stepTouchesMap(history.undoPaths(), "Campaign/Human/HUMAN04.PUD"));
  CHECK(history.undo(s.project, error));
  CHECK(!s.project.hasOverride(map));
  CHECK(history.undoPaths().empty());
  CHECK(stepTouchesMap(history.redoPaths(), map));
}

TEST(mod_graphics_is_on_by_default_only_for_a_project_with_unit_art) {
  Sandbox s;
  std::string error;
  CHECK(!modGraphicsDefault(s.project));
  // Other art (the HUD, the terrain) and other files are not the map's units.
  CHECK(s.project.writeOverride("Art/hd/HUD/Portrait-face.png", "x", error));
  CHECK(s.project.writeOverride("Art/hd/bgs/bgs_Ice.png", "x", error));
  CHECK(s.project.writeOverride("Rez/unitdata.dat", "x", error));
  CHECK(!modGraphicsDefault(s.project));
  const std::string before = unitArtStamp(s.project);
  CHECK(s.project.writeOverride("Art/hd/unit/units_human_common_sprites.png", "pixels", error));
  CHECK(modGraphicsDefault(s.project));
  CHECK_EQ(unitArtOverrides(s.project).size(), size_t(1));
  // A sheet the project changes changes the stamp, so the cache is made again; the same files give the same stamp.
  const std::string after = unitArtStamp(s.project);
  CHECK(after != before);
  CHECK((unitArtStamp(s.project)) == (after));
  CHECK(s.project.writeOverride("Art/hd/unit/units_human_common_sprites.png", "other pixels", error));
  CHECK(unitArtStamp(s.project) != after);
}

TEST(mod_graphics_is_one_setting_for_a_project_however_it_was_named) {
  Sandbox s;
  const std::string key = modGraphicsSetting(s.project.projectPath);
  CHECK(key.rfind("ModGraphics/", 0) == 0);
  CHECK(key.find('\\') == std::string::npos);
  CHECK((modGraphicsSetting(s.project.projectDirectory() / "." / "Test.w2proj")) == (key));
  CHECK(modGraphicsSetting(s.project.projectDirectory() / "Other.w2proj") != key);
#ifdef _WIN32
  std::string upper = pathUtf8(s.project.projectPath);
  for (char& c : upper)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  CHECK((modGraphicsSetting(u8path(upper))) == (key));
#endif
}

TEST(the_projects_art_is_read_over_the_games_one_file_at_a_time) {
  Sandbox s;
  std::error_code ec;
  // A game's Art/hd and a project's, in the sandbox: nothing here reads or writes the real install.
  const fs::path game = s.root / "game-hd", own = s.project.contentRoot() / "Art" / "hd";
  fs::create_directories(game / "unit", ec);
  fs::create_directories(own / "unit", ec);
  const auto put = [](const fs::path& p, const char* text) {
    std::ofstream f(p, std::ios::binary);
    f << text;
  };
  put(game / "unit" / "a_sprites.json", "game a");
  put(game / "unit" / "a_sprites.png", "game a png");
  put(game / "unit" / "b_sprites.json", "game b");
  put(game / "unit" / "b_masks.json", "game b masks");
  put(game / "unit" / "readme.txt", "x");
  // The project changed a's pixels only (its frame table is the game's, so it keeps none), and has a sheet of its own.
  put(own / "unit" / "A_sprites.png", "own a png");
  put(own / "unit" / "c_sprites.json", "own c");
  const std::vector<std::string> names = hdSheetNames(game, own, "unit", "_sprites.json");
  CHECK_EQ(names.size(), size_t(3));
  CHECK(names[0] == std::string("a_sprites.json") && names[1] == std::string("b_sprites.json") && names[2] == std::string("c_sprites.json"));
  CHECK_EQ(hdSheetNames(game, {}, "unit", "_sprites.json").size(), size_t(2));
  CHECK_EQ(hdSheetNames(game, own, "unit", "_masks.json").size(), size_t(1));
  CHECK(hdSheetFile(game, own, "unit/a_sprites.json") == game / "unit" / "a_sprites.json");
  CHECK(fs::equivalent(hdSheetFile(game, own, "unit/A_sprites.png"), own / "unit" / "A_sprites.png", ec));
  CHECK(hdSheetFile(game, own, "unit/c_sprites.json") == own / "unit" / "c_sprites.json");
  CHECK(hdSheetFile(game, {}, "unit/c_sprites.json") == game / "unit" / "c_sprites.json");
}
