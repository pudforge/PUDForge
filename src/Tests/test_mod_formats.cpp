// RuneFoundry's own formats and the mod project model (docs/MOD_PROJECTS.md, phase 1).
//
// The RuneFoundry tests are ported by their number in its Program.cs ("RF 165"). The fixtures in
// test/fixtures/mods/ were written by RuneFoundry 0.6.5 itself: the text it writes for a project, a manifest, a
// state file, a settings file and a frames.json, and a .w2mod made by its packager (so by .NET's zip writer). Never
// delete one; add one when a format moves.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <set>
#include <sstream>

#include "harness.hpp"

#include "json.h"
#include "mods/format_release.h"
#include "mods/install_state.h"
#include "mods/mod_manifest.h"
#include "mods/mod_package.h"
#include "mods/mod_project.h"
#include "mods/net_json.h"
#include "mods/path_safety.h"
#include "mods/project_migrations.h"
#include "mods/rf_settings.h"
#include "mods/sprite_folder.h"
#include "mods/scenario_rules.h"
#include "mods/vault.h"
#include "png.hpp"
#include "w2r/deflate.hpp"

TEST_GROUP("mods")

namespace fs = std::filesystem;
using namespace pfe::mods;

namespace {

// A folder of its own under the temp folder, removed afterwards; a fake game in it the way RuneFoundry's tests made
// one (x86/Warcraft II.exe, x86/Data with two pictures and a string table).
struct Sandbox {
  fs::path root;
  Sandbox() {
    std::random_device rd;
    std::error_code ec;
    root = fs::temp_directory_path(ec) / ("pf-mods-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root, ec);
  }
  ~Sandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  fs::path createGame() const {
    const fs::path game = root / "game";
    write(game / "x86" / "Warcraft II.exe", std::string("MZ"));
    write(game / "x86" / "Data" / "Art" / "unit.png", std::string("\xAB"));
    write(game / "x86" / "Data" / "Art" / "other.png", std::string("\xCD\xEF"));
    write(game / "x86" / "Data" / "Rez" / "strings.tbl", std::string("\x01\x00\x04\x00Grunt\0", 10));
    return game;
  }
  ModProject createProject(const std::string& id, const std::string& name) const {
    ModProject project;
    std::string error;
    CHECK(ModProject::create(root / "projects" / id / (id + ".w2proj"), name, project, error));
    project.id = id;
    CHECK(project.save(error));
    return project;
  }
  static void write(const fs::path& file, const std::string& bytes) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary);
    out.write(bytes.data(), std::streamsize(bytes.size()));
  }
};

std::string readText(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string fixture(const char* name) { return readText(fs::path(pft::g_root) / "test" / "fixtures" / "mods" / name); }

void checkSameText(const std::string& got, const std::string& want, const char* what, int line) {
  ::pft::g_checks++;
  if (got == want) return;
  size_t at = 0;
  while (at < got.size() && at < want.size() && got[at] == want[at]) ++at;
  const size_t from = at > 40 ? at - 40 : 0;
  ::pft::fail(__FILE__, line,
              std::string(what) + " differs at byte " + std::to_string(at) + ":\n  got  ..." + got.substr(from, 100) + "\n  want ..." +
                  want.substr(from, 100));
}
#define CHECK_TEXT(got, want) checkSameText((got), (want), #got, __LINE__)

bool contains(const std::vector<std::string>& list, const char* needle) {
  for (const std::string& s : list)
    if (s.find(needle) != std::string::npos) return true;
  return false;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
  for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
  return s;
}

// Drops the one line holding `key`, so a file can be compared with one that has no such line.
std::string dropLine(std::string s, const std::string& key) {
  const size_t at = s.find("\r\n  \"" + key + "\": ");
  if (at == std::string::npos) return s;
  const size_t end = s.find("\r\n", at + 2);
  return s.erase(at, end - at);
}

// What PUDForge writes is RuneFoundry's text with a newer stamp and a "writtenBy" line: undo those two.
std::string asRuneFoundry065(std::string s) { return replaceAll(dropLine(std::move(s), "writtenBy"), std::string("\"") + kModFormatRelease + "\"", "\"0.6.5-alpha\""); }

ScenarioRules farmRules() {
  ScenarioRules rules;
  Condition farm;
  farm.kind = int(ConditionKind::OwnCount), farm.counter = "farm", farm.count = 4;
  Condition refinery;
  refinery.kind = int(ConditionKind::EnemyHasNone), refinery.counter = "refinery";
  rules.victory.conditions = {farm, refinery};
  return rules;
}

// The project files RuneFoundry's tests keep, exactly as each release wrote them (Program.cs).
const char kProject050[] = R"({
  "schema": 1, "id": "oldproj", "name": "Old Project", "version": "1.0.0", "author": "", "description": "",
  "website": "", "contentFolder": "content", "previewImage": "", "lastGameRoot": "C:\\Games",
  "objectives": { "31": 256 }, "thresholds": {}
})";

const char kProject060[] = R"({
  "schema": 1, "id": "oldproj", "name": "Old Project", "version": "1.0.0", "author": "", "description": "",
  "website": "", "contentFolder": "Old-content", "previewImage": "", "lastGameRoot": "",
  "objectives": {}, "thresholds": {},
  "scenarios": { "4": { "Victory": { "Match": 0, "Conditions": [ { "Kind": 1, "Player": null, "Counter": "buildings", "Op": 0, "Count": 1,
                         "Heroes": 0, "FinishedOnly": false, "Invert": false, "Latch": false } ],
                         "Groups": [ { "Match": 1, "Conditions": [ { "Kind": 8, "Counter": null, "Op": 0, "Count": 3 } ], "Groups": [] } ] },
                        "Defeat": { "Match": 0, "Conditions": [ { "Kind": 2, "Player": 0, "Op": 0, "Count": 1 } ], "Groups": [] } } }
})";

const char kProject062[] = R"({
  "schema": 1, "id": "oldproj", "name": "Old Project", "version": "1.0.0", "author": "", "description": "",
  "website": "", "contentFolder": "Old-content", "previewImage": "", "lastGameRoot": "",
  "objectives": {}, "thresholds": { "33": 4097 },
  "scenarios": { "33": { "Victory": { "Match": 0, "Conditions": [ { "Kind": 9, "Player": null, "Counter": "25", "Op": 0, "Count": 1,
                          "Heroes": 1, "FinishedOnly": false, "Invert": false, "Latch": false } ], "Groups": [] },
                         "Defeat": { "Match": 1, "Conditions": [ { "Kind": 9, "Player": 6, "Counter": "units", "Op": 1, "Count": 0 } ], "Groups": [] } } }
})";

// A manifest as 0.6.2 wrote them: no builtWith, and a baseSha256 copied from a game folder that already held the mod.
const char kManifest062[] = R"({
  "schema": 1, "id": "oldmod", "name": "Old Mod", "version": "0.1.0", "author": "someone",
  "description": "", "website": "", "createdUtc": "2026-09-23T18:00:38Z", "builtAgainst": "C:\\Games",
  "files": [ { "path": "Rez/ai.bin", "sha256": "823b612d63994d3cacb37d0613ef6fcb5c175e169de0d058dcd8700fec122a29",
               "size": 4, "isNew": false, "baseSha256": "823b612d63994d3cacb37d0613ef6fcb5c175e169de0d058dcd8700fec122a29" } ],
  "objectives": {}, "thresholds": { "33": 4097 },
  "scenarios": { "31": { "Victory": { "Match": 0, "Conditions": [ { "Kind": 9, "Counter": "25", "Op": 0, "Count": 1 } ], "Groups": [] },
                         "Defeat":  { "Match": 1, "Conditions": [ { "Kind": 2, "Counter": "units", "Op": 1, "Count": 0 } ], "Groups": [] } } },
  "scenarioVersion": 2, "TotalSize": 4
})";

// The chunks RuneFoundry's fixture generator used for a map without ALOW: TYPE, UDTA, MTXM.
std::vector<uint8_t> sampleMap() {
  std::vector<uint8_t> pud;
  auto chunk = [&](const char* tag, std::vector<uint8_t> payload) {
    pud.insert(pud.end(), tag, tag + 4);
    const uint32_t n = uint32_t(payload.size());
    for (int i = 0; i < 4; i++) pud.push_back(uint8_t(n >> (8 * i)));
    pud.insert(pud.end(), payload.begin(), payload.end());
  };
  chunk("TYPE", {'W', 'A', 'R', '2', ' ', 'M', 'A', 'P', 0, 0});
  chunk("UDTA", {1, 2, 3, 4});
  chunk("MTXM", {5, 6, 7, 8});
  return pud;
}

// The content of the fixture project rf065-project.w2proj, as the generator wrote it.
void writeSampleContent(const ModProject& project) {
  auto put = [&](const char* path, const std::string& bytes) {
    fs::path full;
    std::string error;
    CHECK(project.resolveContentPath(path, full, error));
    Sandbox::write(full, bytes);
  };
  const std::vector<uint8_t> map = sampleMap();
  put("Rez/ai.bin", std::string("\x01\x02\x03\x04", 4));
  put("Campaign/Human/level01h.pud", std::string(map.begin(), map.end()));
  std::string big(100000, '\0');
  for (int i = 0; i < 100000; i++) big[size_t(i)] = char(i * 7 % 251 < 100 ? 65 : i % 13);
  put("Art/hd/unit/big.bin", big);
  put("Art/\xC3\xBCn\xC3\xAF.png", std::string("\x89\x50", 2));
  Sandbox::write(project.projectDirectory() / "cover.png", std::string("\x89PNG\x01\x02\x03", 7));
}

}  // namespace

// ------------------------------------------------------------------------ core: hash, deflate, zip

TEST(sha256_matches_the_standard_vectors) {
  char hex[65];
  pf_sha256_hex(nullptr, 0, hex);
  CHECK(std::string(hex) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  pf_sha256_hex(reinterpret_cast<const uint8_t*>("abc"), 3, hex);
  CHECK(std::string(hex) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  pf_sha256_hex(reinterpret_cast<const uint8_t*>(two), std::strlen(two), hex);
  CHECK(std::string(hex) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // A million 'a', in uneven pieces, which is how a file is hashed.
  pf_sha256_state* state = pf_sha256_begin();
  const std::string a(1000, 'a');
  for (int sent = 0; sent < 1000000;) {
    const int n = std::min(1000000 - sent, 1 + sent % 997);
    pf_sha256_update(state, reinterpret_cast<const uint8_t*>(a.data()), size_t(n));
    sent += n;
  }
  pf_sha256_end_hex(state, hex);
  CHECK(std::string(hex) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(deflate_and_inflate_round_trip) {
  std::vector<uint8_t> data;
  for (int i = 0; i < 70000; i++) data.push_back(uint8_t(i % 7 == 0 ? i : 'x'));
  const std::vector<uint8_t> packed = pf::deflate_raw(data.data(), data.size());
  CHECK(packed.size() < data.size() / 2);
  std::vector<uint8_t> back;
  size_t used = 0;
  CHECK(pf::inflate_raw(packed.data(), packed.size(), back, &used));
  CHECK(back == data);
  CHECK_EQ(used, packed.size());
  // The PNG side still goes through the same streams.
  CHECK(pf::zlib_decompress(pf::zlib_compress(data.data(), data.size()).data(), pf::zlib_compress(data.data(), data.size()).size()) == data);
}

TEST(a_zip_written_here_reads_back_and_damage_is_caught) {
  pf_zip_writer* w = pf_zip_writer_new();
  pf_zip_writer_set_time(w, 2026, 12, 13, 15, 35, 6);
  const std::string text(5000, 'q');
  const uint8_t noise[] = {0x13, 0x77, 0x01};
  CHECK(pf_zip_writer_add(w, "files/Art/\xC3\xBC.txt", reinterpret_cast<const uint8_t*>(text.data()), text.size(), PF_ZIP_SMALLEST) == PF_OK);
  CHECK(pf_zip_writer_add(w, "stored.bin", noise, sizeof noise, PF_ZIP_SMALLEST) == PF_OK);
  CHECK(pf_zip_writer_add(w, "empty", nullptr, 0, PF_ZIP_DEFLATED) == PF_OK);
  size_t length = 0;
  uint8_t* archive = pf_zip_writer_finish(w, &length);
  pf_zip_writer_free(w);
  std::vector<uint8_t> bytes(archive, archive + length);
  pf_buffer_free(archive);

  pf_status status = PF_OK;
  pf_zip* zip = pf_zip_open_memory(bytes.data(), bytes.size(), &status);
  CHECK(zip != nullptr);
  CHECK_EQ(pf_zip_entry_count(zip), 3);
  CHECK(std::string(pf_zip_entry_name(zip, 0)) == "files/Art/\xC3\xBC.txt");
  CHECK_EQ(pf_zip_find(zip, "stored.bin"), 1);
  CHECK_EQ(pf_zip_find(zip, "STORED.BIN"), -1);  // exact, as .NET's GetEntry
  size_t n = 0;
  uint8_t* read = pf_zip_read(zip, 0, &n, &status);
  CHECK(read && std::string(reinterpret_cast<char*>(read), n) == text);
  pf_buffer_free(read);
  read = pf_zip_read(zip, 2, &n, &status);
  CHECK(read != nullptr && n == 0);
  pf_buffer_free(read);
  pf_zip_free(zip);
  // Bit 11 marks the UTF-8 name, as .NET writes it; the deflated entry is version 2.0 and the stored one 1.0.
  CHECK_EQ(bytes[6] | (bytes[7] << 8), 0x0800);
  CHECK_EQ(bytes[4], 20);

  // The stored entry's last byte changed: the CRC says so.
  const std::string stored = "stored.bin";
  const size_t at = std::string(bytes.begin(), bytes.end()).find(stored) + stored.size() + 2;
  bytes[at] ^= 0xff;
  zip = pf_zip_open_memory(bytes.data(), bytes.size(), &status);
  CHECK(pf_zip_read(zip, 1, &n, &status) == nullptr && status == PF_ERR_MALFORMED);
  CHECK(std::string(pf_zip_last_error(zip)).find("CRC") != std::string::npos);
  pf_zip_free(zip);
  CHECK(pf_zip_open_memory(reinterpret_cast<const uint8_t*>("not a zip at all, not at all"), 28, &status) == nullptr);
}

// ------------------------------------------------------------------------ RF 1, 2: path safety

TEST(path_safety_rejects_traversal_and_device_names) {
  std::string why;
  for (const char* bad : {"../evil.dll", "..\\evil.dll", "Art/../../evil.dll", "/absolute/thing", "C:/Windows/system32/evil.dll", "Art/CON",
                          "Art/nul.txt", "Art/trailing ", "Art//empty"})
    CHECK(!isSafeRelativePath(bad, why));
  for (const char* good : {"Art/hd/unit/foot.png", "Rez/2xhum1.tbl", "Campaign/Human/HUMAN01.PUD"}) CHECK(isSafeRelativePath(good, why));
  CHECK(normalizePath(" .\\Art\\x.png/ ") == "Art/x.png");
  CHECK(isValidModId("sample-mod") && !isValidModId("Not A Valid Id") && !isValidModId("con") && !isValidModId("a"));
  CHECK(suggestModId("My Mod!") == "my-mod");
  CHECK(suggestModId("X") == "mod-x");
  CHECK(isValidModId(suggestModId("Caf\xC3\xA9 \xE6\xBC\xA2")));
}

TEST(resolving_a_path_never_escapes_the_root) {
  const fs::path root = fs::temp_directory_path() / "w2m-root";
  fs::path full;
  std::string why;
  CHECK(!resolveUnder(root, "../outside.txt", full, why));
  CHECK(resolveUnder(root, "Art/x.png", full, why));
  CHECK(pathUtf8(full).find(pathUtf8(fs::absolute(root))) == 0);
}

// ------------------------------------------------------------------------ RF 23 to 25, 36, 37: the project

TEST(two_projects_in_one_folder_keep_their_files_apart) {
  Sandbox box;
  const fs::path folder = box.root / "mods";
  ModProject first, second;
  std::string error;
  CHECK(ModProject::create(folder / "First.w2proj", "First", first, error));
  CHECK(ModProject::create(folder / "Second.w2proj", "Second", second, error));
  CHECK(first.contentRoot() != second.contentRoot());
  Sandbox::write(folder / "payload.bin", "\x01\x02\x03");
  CHECK(first.importOverride("Rez/ai.bin", folder / "payload.bin", error));
  CHECK(first.hasOverride("Rez/ai.bin"));
  CHECK(!second.hasOverride("Rez/ai.bin"));
  CHECK(second.enumerateOverrides().empty());
  ModProject reopened;
  CHECK(ModProject::load(first.projectPath, reopened, error));
  CHECK(reopened.contentRoot() == first.contentRoot());
}

TEST(a_project_validates_for_build_before_its_hashes_exist) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("prebuild", "Pre-build");
  std::string error;
  CHECK(project.seedFromGame("Art/unit.png", game, nullptr, error));
  CHECK(project.writeOverride("Art/unit.png", "\x03\x03", error));
  const ModManifest manifest = project.buildManifest(&game, nullptr);
  CHECK(contains(manifest.validate(), "SHA-256"));
  CHECK(manifest.validateMetadata().empty());
  ModManifest built;
  CHECK(buildModPackage(project, box.root / "prebuild.w2mod", &game, nullptr, built, error));
  CHECK(fs::exists(box.root / "prebuild.w2mod"));
}

TEST(metadata_validation_still_catches_a_bad_id_and_unsafe_paths) {
  ModManifest manifest;
  manifest.id = "Not A Valid Id";
  manifest.name = "";
  ModFileEntry escape;
  escape.path = "../escape.dll";
  manifest.files.push_back(escape);
  const std::vector<std::string> problems = manifest.validateMetadata();
  CHECK(contains(problems, "id"));
  CHECK(contains(problems, "name"));
  CHECK(contains(problems, "Unsafe path"));
}

TEST(building_an_empty_project_fails_with_a_message) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("empty", "Empty");
  CHECK(project.enumerateOverrides().empty());
  ModManifest built;
  std::string error;
  CHECK(!buildModPackage(project, box.root / "empty.w2mod", &game, nullptr, built, error));
  CHECK(error.find("nothing to package") != std::string::npos);
}

TEST(save_as_copies_the_whole_project_leaving_the_original_intact) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject source = box.createProject("original", "Original");
  std::string error;
  source.author = "pudforge";
  source.version = "2.1";
  CHECK(source.seedFromGame("Art/unit.png", game, nullptr, error));
  CHECK(source.writeOverride("Art/unit.png", "\x04\x04", error));
  CHECK(source.writeOverride("Rez/strings.tbl", "placeholder", error));
  CHECK(source.save(error));

  const fs::path copyPath = box.root / "projects" / "copy" / "copy.w2proj";
  ModProject copy;
  CHECK(ModProject::create(copyPath, source.name, copy, error));
  copy.id = source.id, copy.version = source.version, copy.author = source.author;
  CHECK(copy.save(error));
  for (const std::string& p : source.enumerateOverrides()) {
    fs::path full;
    CHECK(source.resolveContentPath(p, full, error));
    CHECK(copy.importOverride(p, full, error));
  }
  CHECK_EQ(copy.enumerateOverrides().size(), source.enumerateOverrides().size());
  ModProject reloaded;
  CHECK(ModProject::load(copyPath, reloaded, error) && reloaded.version == "2.1");
  fs::path mine, theirs;
  copy.resolveContentPath("Art/unit.png", mine, error);
  source.resolveContentPath("Art/unit.png", theirs, error);
  CHECK(readText(mine) == "\x04\x04");
  Sandbox::write(mine, "\x09\x09");
  CHECK(readText(theirs) == "\x04\x04");
}

// ------------------------------------------------------------------------ RF 120, 121, 138: rules

TEST(scenario_rules_survive_a_round_trip_through_the_project_file) {
  Sandbox box;
  ModProject project = box.createProject("rules", "Rules");
  const ScenarioRules rules = farmRules();
  std::string error;
  CHECK(project.setScenario(6, &rules));
  CHECK(!project.setScenario(6, &rules));
  const ScenarioRules copy = rules;
  CHECK(!project.setScenario(6, &copy));  // an equal copy is no change either
  CHECK(project.save(error));

  ModProject reopened;
  CHECK(ModProject::load(project.projectPath, reopened, error));
  const ScenarioRules* back = reopened.scenarioFor(6);
  CHECK(back != nullptr);
  CHECK_EQ(back->victory.conditions.size(), size_t(2));
  CHECK(back->victory.conditions[0].counter == std::optional<std::string>("farm"));
  CHECK_EQ(back->victory.conditions[0].count, 4);
  CHECK(back->defeat.isEmpty());
  CHECK(reopened.setScenario(6, nullptr));
  CHECK(reopened.save(error));
  ModProject cleared;
  CHECK(ModProject::load(project.projectPath, cleared, error) && cleared.scenarioFor(6) == nullptr);
}

TEST(scenario_rules_travel_in_the_built_mod) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("carry", "Carry");
  ScenarioRules rules;
  rules.victory.match = int(Match::Any);
  Condition out;
  out.kind = int(ConditionKind::PlayerEliminated), out.player = 1;
  rules.victory.conditions.push_back(out);
  CHECK(project.setScenario(3, &rules));
  const ModManifest manifest = project.buildManifest(&game, nullptr);
  CHECK_EQ(manifest.scenarios.size(), size_t(1));
  CHECK_EQ(manifest.scenarioVersion, ScenarioRules::kVersion);
  CHECK_EQ(findSlot(manifest.scenarios, 3)->victory.match, int(Match::Any));
  CHECK(findSlot(manifest.scenarios, 3)->victory.conditions[0].player == std::optional<int>(1));
}

TEST(a_mod_made_only_of_rules_still_builds) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("rulesonly", "Rules Only");
  ScenarioRules rules = farmRules();
  rules.victory.conditions.pop_back();
  CHECK(project.setScenario(0, &rules));
  CHECK(project.enumerateOverrides().empty());
  ModManifest built;
  std::string error;
  CHECK(buildModPackage(project, box.root / "rulesonly.w2mod", &game, nullptr, built, error));
  CHECK(built.files.empty() && built.scenarios.size() == 1);
  ModPackage package;
  CHECK(ModPackage::open(box.root / "rulesonly.w2mod", package, error));
  CHECK(findSlot(package.manifest.scenarios, 0)->victory.conditions[0].counter == std::optional<std::string>("farm"));
}

// ------------------------------------------------------------------------ RF 165 to 173: every version fixture

TEST(a_mod_from_062_still_loads_and_its_self_referencing_base_hash_is_dropped) {
  ModManifest manifest;
  std::string error;
  CHECK(ModManifest::fromJson(kManifest062, manifest, error));
  CHECK(manifest.validate().empty());
  CHECK(manifest.builtWith.empty());
  CHECK(manifest.isFromOlderRelease());
  CHECK_EQ(manifest.scenarios.size(), size_t(1));
  CHECK(!manifest.files[0].baseSha256.has_value());
  // And what 0.6.5 wrote for it after reading it, key for key.
  CHECK_TEXT(manifest.toJson(), fixture("rf065-manifest062-reserialized.json"));
}

TEST(a_mod_from_062_installs_without_a_warning_per_file) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("stamped", "Stamped");
  std::string error;
  CHECK(project.seedFromGame("Art/unit.png", game, nullptr, error));
  CHECK(project.writeOverride("Art/unit.png", "\x07\x07\x07", error));
  // What applying it did (phase 4 does it for real): the stock file into the vault, the mod's into the game.
  const Vault vault{box.root / "vault"};
  Sandbox::write(vault.originalsRoot() / "Art" / "unit.png", "\xAB");
  Sandbox::write(gameDataFolder(game) / "Art" / "unit.png", "\x07\x07\x07");

  const ModManifest stale = project.buildManifest(&game, nullptr);
  std::string gameHash;
  CHECK(sha256File(gameDataFolder(game) / "Art" / "unit.png", gameHash));
  CHECK(stale.files[0].baseSha256 == std::optional<std::string>(gameHash));
  const ModManifest withVault = project.buildManifest(&game, &vault);
  CHECK(withVault.files[0].baseSha256 != stale.files[0].baseSha256);
  ModManifest built;
  CHECK(buildModPackage(project, box.root / "second.w2mod", &game, nullptr, built, error));
  CHECK(!built.files[0].baseSha256.has_value());
}

TEST(a_package_is_stamped_with_the_format_release_that_built_it) {
  Sandbox box;
  const fs::path game = box.createGame();
  ModProject project = box.createProject("stamp", "Stamp");
  std::string error;
  CHECK(project.seedFromGame("Art/unit.png", game, nullptr, error));
  CHECK(project.writeOverride("Art/unit.png", "\x01", error));
  ModManifest built;
  CHECK(buildModPackage(project, box.root / "stamp.w2mod", &game, nullptr, built, error));
  ModPackage package;
  CHECK(ModPackage::open(box.root / "stamp.w2mod", package, error));
  CHECK(package.manifest.builtWith == kModFormatRelease);
  CHECK(package.manifest.writtenByField == writtenBy());
  CHECK(!package.manifest.isFromOlderRelease());
}

TEST(a_mod_from_a_newer_release_is_refused_with_a_reason) {
  ModManifest manifest;
  std::string error;
  CHECK(ModManifest::fromJson(replaceAll(kManifest062, "\"schema\": 1,", "\"schema\": 1, \"builtWith\": \"99.0.0\","), manifest, error));
  const std::vector<std::string> problems = manifest.validate();
  CHECK_EQ(problems.size(), size_t(1));
  CHECK(contains(problems, "Update PUDForge"));
}

TEST(a_project_saved_by_each_release_opens_asks_to_upgrade_and_keeps_its_work) {
  const std::pair<const char*, size_t> fixtures[] = {{kProject050, 0}, {kProject060, 1}, {kProject062, 1}};
  for (const auto& [json, scenarios] : fixtures) {
    Sandbox box;
    const fs::path path = box.root / "old.w2proj";
    Sandbox::write(path, json);
    ProjectUpgradeCheck check;
    std::string error;
    CHECK(ModProject::checkUpgrade(path, check, error));
    CHECK(!check.isNewerThanEditor);
    CHECK(check.needsUpgrade);
    CHECK(check.fileVersionText() == "0.6.2 or earlier");
    CHECK(readText(path) == json);

    ModProject project;
    CHECK(ModProject::load(path, project, error));
    CHECK(readText(path) == json);
    CHECK_EQ(project.scenarios.size(), scenarios);

    fs::path backup;
    CHECK(project.commitUpgrade(backup, error));
    CHECK(backup.filename() == "old.w2proj.0.6.2-or-earlier.bak");
    CHECK(readText(backup) == json);
    CHECK(ModProject::checkUpgrade(path, check, error) && !check.needsUpgrade);

    ModProject reopened;
    CHECK(ModProject::load(path, reopened, error));
    CHECK(reopened.editorVersion == kModFormatRelease);
    CHECK(reopened.contentFolder == project.contentFolder);
    CHECK_EQ(reopened.objectives.size(), project.objectives.size());
    for (const auto& [slot, rules] : project.scenarios) CHECK(reopened.scenarioFor(slot) && *reopened.scenarioFor(slot) == rules);
  }
}

TEST(upgraded_projects_are_written_as_runefoundry_065_writes_them) {
  const std::pair<const char*, const char*> cases[] = {{kProject050, "rf065-upgraded-050.w2proj"}, {kProject060, "rf065-upgraded-060.w2proj"}};
  for (const auto& [json, written] : cases) {
    Sandbox box;
    Sandbox::write(box.root / "old.w2proj", json);
    ModProject project;
    fs::path backup;
    std::string error;
    CHECK(ModProject::load(box.root / "old.w2proj", project, error));
    CHECK(project.commitUpgrade(backup, error));
    const std::string ours = readText(box.root / "old.w2proj");
    CHECK(ours.find("\"writtenBy\": \"" + writtenBy() + "\"") != std::string::npos);
    CHECK_TEXT(asRuneFoundry065(ours), fixture(written));
  }
}

TEST(a_project_from_runefoundry_065_opens_upgrades_and_is_written_back_unchanged) {
  Sandbox box;
  const std::string original = fixture("rf065-project.w2proj");
  CHECK(!original.empty());
  const fs::path path = box.root / "Sample" / "Sample.w2proj";
  Sandbox::write(path, original);
  ProjectUpgradeCheck check;
  std::string error;
  CHECK(ModProject::checkUpgrade(path, check, error));
  CHECK(check.needsUpgrade && check.fileVersionText() == "0.6.5-alpha" && check.steps.empty());
  ModProject project;
  CHECK(ModProject::load(path, project, error));
  CHECK(project.contentFolder == "Sample-content");
  CHECK(project.description.find("\xF0\x9F\x98\x80") != std::string::npos);  // the emoji, from its two escapes
  CHECK(project.scenarioFor(4) && project.scenarioFor(4)->victory.conditions[1].isAnyPlayer());
  CHECK(project.wantsDestroyAll(31));
  fs::path backup;
  CHECK(project.commitUpgrade(backup, error));
  CHECK(backup.filename() == "Sample.w2proj.0.6.5-alpha.bak");
  CHECK_TEXT(asRuneFoundry065(readText(path)), original);
}

TEST(a_project_from_a_newer_release_is_refused_and_left_alone) {
  Sandbox box;
  const fs::path path = box.root / "future.w2proj";
  const std::string json = replaceAll(kProject062, "\"schema\": 1,", "\"schema\": 1, \"editorVersion\": \"99.0.0\",");
  Sandbox::write(path, json);
  ProjectUpgradeCheck check;
  std::string error;
  CHECK(ModProject::checkUpgrade(path, check, error));
  CHECK(check.isNewerThanEditor && !check.needsUpgrade);
  ModProject project;
  CHECK(!ModProject::load(path, project, error));
  CHECK(error.find("Update PUDForge") != std::string::npos);
  CHECK(readText(path) == json);
}

TEST(a_new_project_is_stamped_and_not_asked_to_upgrade) {
  Sandbox box;
  const ModProject project = box.createProject("fresh", "Fresh");
  ProjectUpgradeCheck check;
  std::string error;
  CHECK(ModProject::checkUpgrade(project.projectPath, check, error) && !check.needsUpgrade);
  CHECK(readText(project.projectPath).find(std::string("\"editorVersion\": \"") + kModFormatRelease + "\"") != std::string::npos);
}

TEST(migration_steps_run_in_order_and_only_on_projects_older_than_them) {
  const std::vector<ProjectMigration> steps = {
      {"0.0.1", "rename a",
       [](pfe::Json& j) {
         for (auto& f : j.fields)
           if (f.first == "a") f.first = "b";
       }},
      {"0.0.2", "double b",
       [](pfe::Json& j) {
         for (auto& f : j.fields)
           if (f.first == "b") f.second.n *= 2;
       }},
  };
  pfe::Json old;
  std::string error;
  CHECK(parseJson(R"({ "a": 5 })", old, error));
  const ProjectUpgradeCheck check = checkProjectUpgrade(old, &steps);
  CHECK_EQ(check.steps.size(), size_t(2));
  applyProjectMigrations(old, check);
  CHECK_EQ(old.integer("b", 0), 10);
  pfe::Json mid;
  CHECK(parseJson(R"({ "editorVersion": "0.0.1", "b": 5 })", mid, error));
  const ProjectUpgradeCheck midCheck = checkProjectUpgrade(mid, &steps);
  CHECK(midCheck.steps.size() == 1 && midCheck.steps[0].summary == "double b");
  CHECK(allProjectMigrations().empty());
}

TEST(mods_from_050_and_060_still_load) {
  ModManifest m050, m060;
  std::string error;
  CHECK(ModManifest::fromJson(replaceAll(replaceAll(kManifest062, "\"scenarios\": {", "\"unused\": {"), "\"scenarioVersion\": 2,", ""), m050, error));
  CHECK(m050.validate().empty());
  CHECK(m050.scenarios.empty());
  CHECK(ModManifest::fromJson(replaceAll(kManifest062, "\"scenarioVersion\": 2", "\"scenarioVersion\": 1"), m060, error));
  CHECK(m060.validate().empty());
  CHECK(m060.scenarioVersion <= ScenarioRules::kVersion);
}

// ------------------------------------------------------------------------ RF 178: releases

TEST(release_numbers_compare_on_the_release_not_the_tag) {
  CHECK_EQ(compareRelease("0.6.2-alpha", "0.6.2"), 0);
  CHECK(compareRelease("0.6.2", "0.6.10") < 0);
  CHECK(compareRelease("", "0.0.1") < 0);
  CHECK(compareRelease("garbage", "0.6.2") < 0);
  CHECK(compareRelease("1", "0.0.1") < 0);  // one number is not a version to .NET
  CHECK_EQ(compareRelease("0.6.5.9", "0.6.5"), 0);
  // Every RuneFoundry release is older than the formats PUDForge writes, so all of them open and none is refused.
  for (const char* rf : {"0.5.0-alpha", "0.6.0-alpha", "0.6.1-alpha", "0.6.2-alpha", "0.6.3-alpha", "0.6.4-alpha", "0.6.5-alpha"})
    CHECK(compareRelease(rf, kModFormatRelease) < 0);
  CHECK(writtenBy().rfind("PUDForge ", 0) == 0);
}

// ------------------------------------------------------------------------ RuneFoundry 0.6.5's own files

TEST(a_w2mod_made_by_runefoundry_065_opens_and_verifies) {
  const std::string bytes = fixture("rf065-sample.w2mod");
  CHECK(!bytes.empty());
  ModPackage package;
  std::string error;
  CHECK(ModPackage::openMemory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), package, error));
  CHECK(package.verifyPayload().empty());
  CHECK(package.manifest.builtWith == "0.6.5-alpha" && package.manifest.isFromOlderRelease());
  CHECK_EQ(package.manifest.files.size(), size_t(4));
  CHECK(package.manifest.files[1].path == "Art/\xC3\xBCn\xC3\xAF.png");
  std::vector<uint8_t> preview;
  CHECK(package.readPreview(preview) && preview.size() == 7);
  // Its manifest, read and written again, is the text it holds.
  CHECK_TEXT(package.manifest.toJson(), fixture("rf065-mod.json"));
  // RuneFoundry gave the map its open ALOW section where ensureAllow puts one, but with its blocks one off
  // (overrides/w2r_alow_fanout.cpp): the same file but for the section's 0x180 bytes, and a map carrying
  // RuneFoundry's section gets the right one in its place.
  Sandbox box;
  CHECK(package.extractFile(package.manifest.files[2], box.root / "map.pud", error));
  const std::string extracted = readText(box.root / "map.pud");
  const std::vector<uint8_t> ours = ensureAllow(sampleMap());
  CHECK_EQ(extracted.size(), ours.size());
  size_t first = 0, last = 0, differ = 0;
  for (size_t i = 0; i < ours.size() && i < extracted.size(); i++)
    if (uint8_t(extracted[i]) != ours[i]) last = i, first = differ++ ? first : i;
  CHECK(differ > 0 && last - first < 0x180);
  const size_t section = std::string(ours.begin(), ours.end()).find("ALOW") + 8;
  CHECK(first >= section && last < section + 0x180);
  CHECK(ensureAllow(std::vector<uint8_t>(extracted.begin(), extracted.end())) == ours);
  CHECK(ensureAllow(ours) == ours);  // a map with the section is shipped as it is
  uint32_t open[PF_W2R_ALOW_VALUES];
  pf_w2r_campaign_alow(0, 0, 0, 0xFFFF, open);
  CHECK(std::memcmp(ours.data() + section, open, sizeof open) == 0);
  CHECK_EQ(open[0], 0xFFFFFFFFu);        // units allowed, player 1
  CHECK_EQ(open[16], 0x4020u);           // spells known
  CHECK_EQ(open[3 * 16 + 5], 0u);        // nothing researching
  // A changed manifest hash is caught when extracting.
  ModFileEntry tampered = package.manifest.files[3];
  tampered.sha256[0] = tampered.sha256[0] == '0' ? '1' : '0';
  CHECK(!package.extractFile(tampered, box.root / "ai.bin", error));
  CHECK(error.find("integrity") != std::string::npos);
  CHECK(!fs::exists(box.root / "ai.bin"));
}

TEST(a_package_built_here_has_the_manifest_runefoundry_065_writes) {
  Sandbox box;
  const fs::path dir = box.root / "Sample";
  Sandbox::write(dir / "Sample.w2proj", fixture("rf065-project.w2proj"));
  ModProject project;
  std::string error;
  CHECK(ModProject::load(dir / "Sample.w2proj", project, error));
  writeSampleContent(project);
  // The generator's fake game: only Rez/ai.bin is stock.
  const fs::path game = box.root / "game";
  Sandbox::write(gameDataFolder(game) / "Rez" / "ai.bin", "\x09\x09");
  ModManifest manifest = project.buildManifest(&game, nullptr);
  manifest.builtAgainst = "C:\\Games\\Warcraft II Remastered";
  manifest.createdUtc = "2026-12-01T10:20:30.123Z";
  std::vector<std::pair<std::string, fs::path>> files;
  for (const std::string& p : project.enumerateOverrides()) {
    fs::path full;
    CHECK(project.resolveContentPath(p, full, error));
    files.emplace_back(p, full);
  }
  std::vector<uint8_t> cover;
  CHECK(readWholeFile(dir / "cover.png", cover));
  // Stamped as 0.6.5 so the whole manifest can be compared; .NET's reader opened such a package (by hand, with
  // RuneFoundry's own ModPackage.Open and VerifyPayload) and refused the kModFormatRelease one only for its stamp.
  const fs::path out = box.root / "sample.w2mod";
  CHECK(writeModPackage(out, manifest, files, &cover, error, nullptr, "0.6.5-alpha"));
  ModPackage package;
  CHECK(ModPackage::open(out, package, error));
  CHECK(package.verifyPayload().empty());
  // Byte for byte but the map's hash: RuneFoundry shipped it with its open ALOW section one block off, and this one
  // carries the section put right (overrides/w2r_alow_fanout.cpp).
  std::string want = fixture("rf065-mod.json");
  const std::string rfMap = "06f37acb7887cd7193febfef525a077b6438520ac5cb2719e17eeb508b393a90";
  const size_t at = want.find(rfMap);
  CHECK(at != std::string::npos);
  for (const ModFileEntry& f : package.manifest.files)
    if (at != std::string::npos && f.path.size() > 4 && f.path.compare(f.path.size() - 4, 4, ".pud") == 0) want.replace(at, rfMap.size(), f.sha256);
  CHECK_TEXT(dropLine(package.manifest.toJson(), "writtenBy"), want);
  if (const char* keep = std::getenv("PF_MODS_KEEP_PACKAGE")) {  // for checking with .NET's reader by hand
    std::error_code ec;
    fs::copy_file(out, keep, fs::copy_options::overwrite_existing, ec);
    ModManifest current;
    CHECK(buildModPackage(project, fs::path(keep).replace_extension(".current.w2mod"), &game, nullptr, current, error));
  }
}

TEST(state_json_from_runefoundry_065_reads_and_writes_back_unchanged) {
  const std::string text = fixture("rf065-state.json");
  InstallState state;
  std::string error;
  CHECK(InstallState::fromJson(text, state, error));
  CHECK_EQ(state.mods.size(), size_t(2));
  CHECK(state.find("SAMPLE-MOD") != nullptr && !state.find("old")->enabled);
  CHECK(state.appliedFile("rez/AI.BIN") && state.appliedFile("rez/AI.BIN")->hadOriginal);
  CHECK(!state.appliedFile("Campaign/Human/level01h.pud")->originalSha256.has_value());
  CHECK(state.owner("Rez/ai.bin") && *state.owner("Rez/ai.bin") == "sample-mod");
  CHECK_TEXT(state.toJson(), text);

  Sandbox box;
  const Vault vault{box.root / "vault"};
  InstallState missing;
  CHECK(InstallState::load(vault.statePath(), missing, error) && missing.mods.empty());
  CHECK(state.save(vault.statePath(), error));
  CHECK(readText(vault.statePath()) == text);
  Sandbox::write(vault.statePath(), "{ not json");
  CHECK(!InstallState::load(vault.statePath(), missing, error));
  CHECK(error.find("vault") != std::string::npos);
}

TEST(frames_json_is_written_as_runefoundry_065_writes_it) {
  // The sidecar is phase 3's (sprite_folder.*); this holds it to the files RuneFoundry's export wrote.
  CHECK_TEXT(pfe::spriteSidecarJson("Peon (forest)", "Art/hd/unit/units_forest.json", "peon_", 72, 72, 5, 5, 25, "peon.png",
                                    std::string("peon_team.png"), 25),
             fixture("rf065-frames.json"));
  CHECK_TEXT(pfe::spriteSidecarJson("Peon (forest)", "Art/hd/unit/units_forest.json", "peon_", 72, 72, 5, 5, 25, "peon.png",
                                    std::nullopt, 0),
             fixture("rf065-frames-nomask.json"));
}

TEST(runefoundry_settings_are_read_and_never_written) {
  RfSettings settings;
  CHECK(RfSettings::fromJson(fixture("rf065-settings.json"), settings));
  CHECK(settings.gameRoot == "C:\\Games\\Warcraft II Remastered");
  CHECK_EQ(settings.recentProjects.size(), size_t(2));
  CHECK(settings.launchMethod == 1 && settings.ticksPerSecond == 60 && settings.lastAiScript == -1);
  CHECK(settings.campaignLocale == "Strings/enUS.json" && settings.campaignRulesConsent == "allow");
  CHECK(!RfSettings::fromJson(R"({ "ticksPerSecond": "fast" })", settings) && settings.ticksPerSecond == 52);

  Sandbox box;
  CHECK(findRfSettings(box.root).empty());
  Sandbox::write(box.root / "RuneFoundryStudio" / "settings.json", R"({ "gameRoot": "D:\\Old" })");
  CHECK(loadRfSettings(box.root, settings) && settings.gameRoot == "D:\\Old");
  Sandbox::write(box.root / "RuneFoundry" / "settings.json", fixture("rf065-settings.json"));
  CHECK(loadRfSettings(box.root, settings) && settings.theme == "dark");
  CHECK(readText(box.root / "RuneFoundry" / "settings.json") == fixture("rf065-settings.json"));
}

// ------------------------------------------------------------------------ PUDForge's own rules

TEST(unknown_keys_are_kept_in_a_current_project_and_dropped_from_an_old_one) {
  Sandbox box;
  ModProject project = box.createProject("keep", "Keep");
  std::string error;
  const std::string current = replaceAll(readText(project.projectPath), "\"id\": \"keep\"", "\"futureThing\": [1, 2],\r\n  \"id\": \"keep\"");
  Sandbox::write(project.projectPath, current);
  ModProject reopened;
  CHECK(ModProject::load(project.projectPath, reopened, error));
  CHECK(reopened.save(error));
  CHECK(readText(project.projectPath).find("\"futureThing\"") != std::string::npos);

  Sandbox::write(box.root / "old.w2proj", replaceAll(kProject050, "\"schema\": 1,", "\"schema\": 1, \"futureThing\": 1,"));
  ModProject old;
  fs::path backup;
  CHECK(ModProject::load(box.root / "old.w2proj", old, error) && old.commitUpgrade(backup, error));
  CHECK(readText(box.root / "old.w2proj").find("futureThing") == std::string::npos);
}

TEST(the_vault_keeps_runefoundrys_place_and_layout) {
  const fs::path shared = "C:\\ProgramData";
  std::set<std::string> present;
  auto exists = [&](const fs::path& p) { return present.count(pathUtf8(p.filename())) > 0; };
  CHECK(chooseVaultRoot(shared, exists).filename() == "RuneFoundry");
  present.insert("War2ModLoader");
  CHECK(chooseVaultRoot(shared, exists).filename() == "War2ModLoader");
  present.insert("RuneFoundry");
  CHECK(chooseVaultRoot(shared, exists).filename() == "RuneFoundry");

  const Vault vault{fs::path("vault")};
  std::string error;
  CHECK(vault.originalPath("../x", error).empty());
  CHECK(vault.packagePath("sample-mod").filename() == "sample-mod.w2mod");
  CHECK(vault.packagePath("Bad Id").empty());
  CHECK(std::string(Vault::kMutexName) == "Global\\RuneFoundry.Vault");
}

TEST(seeding_takes_the_vaults_original_and_unchanged_overrides_are_found) {
  Sandbox box;
  const fs::path game = box.createGame();
  const Vault vault{box.root / "vault"};
  // A mod is applied: the game folder holds its unit.png, the vault the stock one.
  Sandbox::write(gameDataFolder(game) / "Art" / "unit.png", "MODDED");
  Sandbox::write(vault.originalsRoot() / "Art" / "unit.png", "\xAB");
  ModProject project = box.createProject("seed", "Seed");
  std::string error;
  CHECK(project.seedFromGame("Art/unit.png", game, &vault, error));
  fs::path seeded;
  project.resolveContentPath("Art/unit.png", seeded, error);
  CHECK(readText(seeded) == "\xAB");
  CHECK(project.seedFromGame("Art/other.png", game, &vault, error));
  CHECK(!project.seedFromGame("Art/none.png", game, &vault, error));

  const std::vector<std::string> same = project.findUnchangedOverrides(game, &vault);
  CHECK(same.size() == 2);
  Sandbox::write(seeded, "\xAB\xAB");
  CHECK(project.findUnchangedOverrides(game, &vault) == std::vector<std::string>{"Art/other.png"});
  // Applied with nothing displaced is a file a mod added, so never "identical to stock".
  const std::set<std::string> applied = {"Art/other.png"};
  CHECK(project.writeOverride("Art/new.png", "N", error));
  CHECK(project.findUnchangedOverrides(game, nullptr, &applied).empty());
  CHECK(project.removeOverride("Art/new.png", error) && !project.hasOverride("Art/new.png"));
  CHECK(project.removeOverride("Art/unit.png", error) && project.removeOverride("Art/other.png", error));
  CHECK(!fs::exists(project.contentRoot() / "Art"));  // the emptied folder goes too
}

TEST(json_reads_characters_past_the_basic_plane_from_dotnet_escapes) {
  pfe::Json j;
  std::string error;
  CHECK(parseJson("\xEF\xBB\xBF{ \"s\": \"\\uD83D\\uDE00 \\u00E9\\b\" }", j, error));
  CHECK(j.str("s") == "\xF0\x9F\x98\x80 \xC3\xA9\b");
  CHECK(netJsonString(j.str("s")) == "\"\\uD83D\\uDE00 \\u00E9\\b\"");
  CHECK(!parseJson("{ \"a\": 1 } trailing", j, error));
}

// A real author's mod from RuneFoundry's own test files (war2modloader test-files/slayermod.w2mod, 62 MB, so only
// its manifest is here): twelve missions with their own rules, a threshold and its TotalSize, as RuneFoundry wrote
// them before the format stamps.
TEST(slayermod_manifest_from_runefoundry_reads_and_round_trips) {
  const std::string text = fixture("slayermod-mod.json");
  CHECK(!text.empty());
  ModManifest m;
  std::string error;
  CHECK(ModManifest::fromJson(text, m, error));
  CHECK(error.empty());
  CHECK(m.id == "slayermod" && m.name == "Slayer to the Shadowmoon");
  CHECK(m.builtWith.empty() && m.isFromOlderRelease());
  CHECK_EQ(m.files.size(), size_t(52));
  CHECK_EQ(m.totalSize(), 92205880LL);
  CHECK_EQ(m.scenarios.size(), size_t(12));
  CHECK_EQ(m.thresholds.size(), size_t(1));
  CHECK_EQ(m.scenarioVersion, 2);
  CHECK(m.validate().empty());
  CHECK(m.files[0].path == "Backgrounds/2xoact1.png" && m.files[0].size == 8948506 && !m.files[0].isNew);
  CHECK(m.files[0].sha256 == "823b612d63994d3cacb37d0613ef6fcb5c175e169de0d058dcd8700fec122a29");
  // Unstamped, so its baseSha256 values are 0.6.2's untrustworthy ones and are dropped (ModManifest::upgrade).
  bool anyBase = false;
  for (const ModFileEntry& f : m.files) anyBase = anyBase || f.baseSha256.has_value();
  CHECK(!anyBase);
  // What it writes reads back to the same text: nothing else is lost or changed on the way.
  const std::string out = m.toJson();
  ModManifest again;
  CHECK(ModManifest::fromJson(out, again, error));
  CHECK_TEXT(again.toJson(), out);
  CHECK_EQ(again.scenarios.size(), size_t(12));
}
