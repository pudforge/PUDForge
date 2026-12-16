// The Mod Project document (docs/MOD_PROJECTS.md, phase 5): the rail of a mod project's tab, opening a project with
// the upgrade question, a new project, the import of a RuneFoundry project or a .w2mod, the Files workspace's rows, the
// JSON table, the project's undo history and what is taken from RuneFoundry's settings.
//
// The RuneFoundry tests are ported by their number in its Program.cs ("RF 28"). Everything runs on folders under the
// temp folder and the fixtures in test/fixtures/mods/; nothing touches a real game folder.

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

#include "harness.hpp"

#include "mods/json_tree.h"
#include "mods/mod_package.h"
#include "mods/mod_project.h"
#include "mods/path_safety.h"
#include "mods/project_doc.h"
#include "mods/project_history.h"
#include "mods/rf_settings.h"
#include "mods/rf_settings_import.h"
#include "mods/vault.h"
#include "workspaces.h"

#define CHECK_SAME(a, b) CHECK((a) == (b))
// Two texts, and where they part when they differ.
static void checkSameProjectText(const std::string& got, const std::string& want, const char* what, int line) {
  ::pft::g_checks++;
  if (got == want) return;
  size_t at = 0;
  while (at < got.size() && at < want.size() && got[at] == want[at]) ++at;
  const size_t from = at > 40 ? at - 40 : 0;
  ::pft::fail(__FILE__, line, std::string(what) + " differs at byte " + std::to_string(at) + ":\n  got  ..." + got.substr(from, 100) + "\n  want ..." +
                                  want.substr(from, 100));
}
#define CHECK_TEXT(got, want) checkSameProjectText(std::string(got), std::string(want), #got, __LINE__)

TEST_GROUP("mod_project")

namespace fs = std::filesystem;
using namespace pfe::mods;

namespace {

struct Sandbox {
  fs::path root;
  Sandbox() {
    std::random_device rd;
    std::error_code ec;
    root = fs::temp_directory_path(ec) / ("pf-modproj-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root, ec);
  }
  ~Sandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  fs::path createGame() const {
    const fs::path game = root / "game";
    write(game / "x86" / "Warcraft II.exe", "MZ");
    write(game / "x86" / "Data" / "Art" / "unit.png", "\xAB");
    write(game / "x86" / "Data" / "Art" / "other.png", "\xCD\xEF");
    write(game / "x86" / "Data" / "Rez" / "strings.tbl", std::string("\x01\x00\x04\x00Grunt\0", 10));
    return game;
  }
  static void write(const fs::path& file, const std::string& bytes) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary);
    out.write(bytes.data(), std::streamsize(bytes.size()));
  }
  static std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream b;
    b << in.rdbuf();
    return b.str();
  }
  // Every file under a folder with its bytes: what "nothing was written" is compared by.
  static std::map<std::string, std::string> snapshot(const fs::path& folder) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    if (fs::is_regular_file(folder, ec)) {
      out[folder.filename().string()] = read(folder);
      return out;
    }
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      if (it->is_regular_file()) out[it->path().lexically_relative(folder).generic_string()] = read(it->path());
    return out;
  }
};

fs::path fixturePath(const char* name) { return fs::path(pft::g_root) / "test" / "fixtures" / "mods" / name; }

// A copy of a fixture project with its content folder, so a test may write beside it.
fs::path copyFixtureProject(const Sandbox& s, const char* fixture, const char* as) {
  const fs::path dir = s.root / "source";
  std::error_code ec;
  fs::create_directories(dir, ec);
  const fs::path file = dir / as;
  fs::copy_file(fixturePath(fixture), file, fs::copy_options::overwrite_existing, ec);
  return file;
}

ModProject newProject(const Sandbox& s, const std::string& name) {
  NewProjectChoice c;
  c.name = name;
  c.location = s.root / "projects";
  ModProject p;
  std::string error;
  CHECK(createNewProject(c, p, error));
  return p;
}

}  // namespace

// ------------------------------------------------------------------ the rail

TEST(a_mod_project_rail_has_its_workspaces_in_order_and_help_last) {
  const auto items = pfe::railItems(pfe::DocKind::ModProject);
  const pfe::Workspace want[] = {pfe::Workspace::Map,      pfe::Workspace::Data,      pfe::Workspace::Properties, pfe::Workspace::Triggers, pfe::Workspace::Project,
                                 pfe::Workspace::Files,    pfe::Workspace::Campaign,  pfe::Workspace::Units,      pfe::Workspace::Upgrades,
                                 pfe::Workspace::Icons,    pfe::Workspace::Sprites,   pfe::Workspace::Media,      pfe::Workspace::AiScripts,
                                 pfe::Workspace::Help};
  CHECK_SAME(items.size(), sizeof want / sizeof want[0]);
  for (size_t i = 0; i < items.size() && i < sizeof want / sizeof want[0]; ++i) CHECK(items[i].ws == want[i]);
  for (const auto& it : items) CHECK(pfe::railItemOf(it.ws) != nullptr);
  // The first nine by Ctrl+1 to Ctrl+9; AI Scripts last. The project's map has the map's pages, at the places (and
  // keys) they have in a map's tab (SHL-11, SHL-14).
  const auto map = pfe::railItems(pfe::DocKind::Map);
  for (pfe::Workspace ws : {pfe::Workspace::Map, pfe::Workspace::Data, pfe::Workspace::Properties, pfe::Workspace::Triggers})
    CHECK_SAME(pfe::railPlaceOf(items, ws), pfe::railPlaceOf(map, ws));
  CHECK(pfe::railItemAt(items, 5)->ws == pfe::Workspace::Project);
  CHECK(pfe::railItemAt(items, 6)->ws == pfe::Workspace::Files);
  // A map's tab has none of the project's workspaces.
  for (const auto& it : map) CHECK(it.ws != pfe::Workspace::Project && it.ws != pfe::Workspace::Files);
  // Every command is its own.
  for (size_t i = 0; i < items.size(); ++i)
    for (size_t k = i + 1; k < items.size(); ++k) CHECK(std::strcmp(items[i].command, items[k].command) != 0);
}

TEST(the_maps_commands_are_for_the_workspaces_that_show_the_map) {
  // Map, Data, Properties and Triggers show the tab's map; every other workspace of a project gray the map's commands, as their
  // keys are by scope (MOD_PROJECTS.md 3.6).
  int map = 0;
  for (int i = 0; i < int(pfe::Workspace::Count); ++i)
    if (pfe::isMapWorkspace(pfe::Workspace(i))) ++map;
  CHECK_SAME(map, 4);
  CHECK(pfe::isMapWorkspace(pfe::Workspace::Triggers));
  CHECK(pfe::isMapWorkspace(pfe::Workspace::Map) && pfe::isMapWorkspace(pfe::Workspace::Data) && pfe::isMapWorkspace(pfe::Workspace::Properties));
  for (pfe::Workspace ws : {pfe::Workspace::Project, pfe::Workspace::Files, pfe::Workspace::Campaign, pfe::Workspace::Units, pfe::Workspace::AiScripts,
                            pfe::Workspace::Help})
    CHECK(!pfe::isMapWorkspace(ws));
  // Every map page is in one of them.
  for (int p = 0; p < pfe::kMapPageCount; ++p) CHECK(pfe::isMapWorkspace(pfe::placeOfMapPage(p).ws));
}

TEST(the_workspaces_of_later_phases_are_there_but_not_built) {
  for (pfe::Workspace ws : {pfe::Workspace::Project, pfe::Workspace::Files, pfe::Workspace::Map, pfe::Workspace::Campaign, pfe::Workspace::Units,
                            pfe::Workspace::Upgrades, pfe::Workspace::Icons, pfe::Workspace::Sprites, pfe::Workspace::Media, pfe::Workspace::AiScripts})
    CHECK(pfe::workspaceBuilt(pfe::DocKind::ModProject, ws));
  CHECK(pfe::workspaceBuilt(pfe::DocKind::Map, pfe::Workspace::AiScripts));
  // Each project workspace remembers that it is the one shown, as a map's do.
  pfe::Workspaces w;
  w.show(pfe::Workspace::Files);
  CHECK(w.shown() == pfe::Workspace::Files);
  CHECK(pfe::mapPagesOf(pfe::Workspace::Files).empty());
}

// ------------------------------------------------------------------ open

TEST(a_project_named_by_its_file_or_its_folder_is_one_project) {
  Sandbox s;
  ModProject p = newProject(s, "Twice");
  fs::path a, b;
  std::string error;
  CHECK(findProjectFile(p.projectPath, a, error));
  CHECK(findProjectFile(p.projectDirectory(), b, error));
  CHECK_SAME(a.lexically_normal().string(), b.lexically_normal().string());
  // The second open finds the first tab, whichever way it was named.
  const std::vector<std::string> open = {"", (s.root / "elsewhere.pud").string(), pathUtf8(a)};
  CHECK_SAME(openDocumentOf(open, b), 2);
  CHECK_SAME(openDocumentOf(open, s.root / "other.w2proj"), -1);
  // A folder with two projects is not a guess.
  ModProject second;
  CHECK(ModProject::create(p.projectDirectory() / "Second.w2proj", "Second", second, error));
  CHECK(!findProjectFile(p.projectDirectory(), b, error));
  CHECK(error.find("more than one") != std::string::npos);
  CHECK(isProjectFile("x/Y.W2PROJ") && isModPackageFile("a.w2mod") && !isProjectFile("a.pud"));
}

TEST(a_current_project_opens_without_a_question) {
  Sandbox s;
  ModProject p = newProject(s, "Current");
  const auto before = Sandbox::snapshot(p.projectDirectory());
  bool asked = false, declined = false;
  ModProject opened;
  fs::path backup;
  std::string error;
  CHECK(openProject(p.projectPath, [&](const ProjectUpgradeCheck&) { return asked = true; }, opened, backup, declined, error));
  CHECK(!asked && !declined && backup.empty());
  CHECK_SAME(opened.name, std::string("Current"));
  CHECK(Sandbox::snapshot(p.projectDirectory()) == before);
}

TEST(an_older_project_asks_and_a_no_writes_nothing) {
  Sandbox s;
  const fs::path file = copyFixtureProject(s, "rf065-project.w2proj", "Sample.w2proj");
  const auto before = Sandbox::snapshot(file.parent_path());
  bool declined = false;
  ModProject opened;
  fs::path backup;
  std::string error, asked;
  CHECK(!openProject(file, [&](const ProjectUpgradeCheck& c) { asked = c.fileVersionText(); return false; }, opened, backup, declined, error));
  CHECK(declined);
  CHECK_SAME(asked, std::string("0.6.5-alpha"));
  CHECK(Sandbox::snapshot(file.parent_path()) == before);
}

TEST(an_older_project_upgraded_keeps_a_backup_the_old_release_can_open) {
  Sandbox s;
  const fs::path file = copyFixtureProject(s, "rf065-project.w2proj", "Sample.w2proj");
  const std::string original = Sandbox::read(file);
  bool declined = false;
  ModProject opened;
  fs::path backup;
  std::string error;
  CHECK(openProject(file, [](const ProjectUpgradeCheck&) { return true; }, opened, backup, declined, error));
  CHECK(!declined);
  CHECK_SAME(backup.filename().string(), std::string("Sample.w2proj.0.6.5-alpha.bak"));
  CHECK_TEXT(Sandbox::read(backup), original);
  CHECK(Sandbox::read(file).find("\"editorVersion\": \"0.7.0\"") != std::string::npos);
  CHECK_SAME(opened.name, std::string("Sample Mod"));
}

TEST(a_newer_project_is_refused_and_left_alone) {
  Sandbox s;
  const fs::path file = copyFixtureProject(s, "rf065-project.w2proj", "Future.w2proj");
  std::string text = Sandbox::read(file);
  const size_t at = text.find("0.6.5-alpha");
  CHECK(at != std::string::npos);
  text.replace(at, 11, "99.0.0");
  Sandbox::write(file, text);
  const auto before = Sandbox::snapshot(file.parent_path());
  bool asked = false, declined = false;
  ModProject opened;
  fs::path backup;
  std::string error;
  CHECK(!openProject(file, [&](const ProjectUpgradeCheck&) { return asked = true; }, opened, backup, declined, error));
  CHECK(!asked && !declined);
  CHECK(error.find("Update PUDForge") != std::string::npos);
  CHECK(Sandbox::snapshot(file.parent_path()) == before);
}

// ------------------------------------------------------------------ new

TEST(a_new_project_names_its_folder_and_files_before_it_makes_them) {
  Sandbox s;
  NewProjectChoice c;
  c.location = s.root;
  CHECK(!planNewProject(c).problem.empty());  // (no name)
  for (const char* bad : {"a/b", "x:y", "what?", "trailing.", "trailing ", "CON"}) {
    c.name = bad;
    CHECK(!projectNameProblem(bad).empty());
    CHECK(!planNewProject(c).problem.empty());
  }
  c.name = "My Mod";
  NewProjectPlan plan = planNewProject(c);
  CHECK_TEXT(plan.problem, std::string());
  CHECK_SAME(plan.files.size(), size_t(3));
  CHECK_TEXT(plan.files[1].path, std::string("My Mod/My Mod.w2proj"));
  CHECK_TEXT(plan.files[2].path, std::string("My Mod/My Mod-content/"));
  CHECK(!fs::exists(plan.folder));  // (planning makes nothing)
  c.id = "Bad Id";
  CHECK(!planNewProject(c).problem.empty());
  c.id.clear();
  c.author = "someone";
  ModProject p;
  std::string error;
  CHECK(createNewProject(c, p, error));
  CHECK(fs::is_regular_file(plan.projectFile));
  CHECK(fs::is_directory(plan.contentFolder));
  CHECK_SAME(p.id, std::string("my-mod"));
  CHECK_SAME(p.author, std::string("someone"));
  // The folder is not empty now: a second project of the name is refused.
  CHECK(!planNewProject(c).problem.empty());
  CHECK(!createNewProject(c, p, error));
}

// ------------------------------------------------------------------ import

TEST(importing_a_runefoundry_project_never_writes_it) {
  Sandbox s;
  const fs::path file = copyFixtureProject(s, "rf065-project.w2proj", "Sample.w2proj");
  // Its content folder ("Sample-content", as the fixture says) with two overrides, and its cover.
  Sandbox::write(file.parent_path() / "Sample-content" / "Art" / "unit.png", "mine");
  Sandbox::write(file.parent_path() / "Sample-content" / "Rez" / "ai.bin", "ai");
  Sandbox::write(file.parent_path() / "cover.png", "png");
  const auto before = Sandbox::snapshot(file.parent_path());

  ImportScan scan;
  std::string error;
  CHECK(scanImport(file.parent_path(), scan, error));  // (the folder means its one project)
  CHECK(scan.kind == ImportKind::Project);
  CHECK_SAME(scan.name, std::string("Sample Mod"));
  CHECK_SAME(scan.release, std::string("0.6.5-alpha"));
  CHECK_SAME(scan.parts.size(), size_t(4));
  CHECK_TEXT(scan.parts[1].what, std::string("2 files"));
  CHECK(scan.parts[3].available);

  NewProjectChoice target;
  target.name = "Imported";
  target.location = s.root / "projects";
  ModProject out;
  std::vector<std::string> report;
  CHECK(importProject(scan, target, out, report, error));
  CHECK(Sandbox::snapshot(file.parent_path()) == before);
  CHECK(out.hasOverride("Art/unit.png") && out.hasOverride("Rez/ai.bin"));
  CHECK_SAME(out.id, std::string("sample-mod"));
  CHECK_SAME(out.version, std::string("1.2.3"));
  CHECK(out.objectiveFor(31) == 256);
  CHECK(out.scenarioFor(4) != nullptr);
  CHECK_SAME(out.previewImage, std::string("cover.png"));
  CHECK_TEXT(Sandbox::read(out.projectDirectory() / "cover.png"), std::string("png"));
  // The copy is at this release; the source still says its own.
  ProjectUpgradeCheck check;
  CHECK(ModProject::checkUpgrade(out.projectPath, check, error));
  CHECK(!check.needsUpgrade);
  CHECK_SAME(report.size(), size_t(4));
  CHECK_TEXT(report[1], std::string("Files: 2 files came over"));
}

TEST(importing_a_w2mod_unpacks_it_into_a_new_project_and_leaves_parts_out_when_asked) {
  Sandbox s;
  const fs::path pkg = s.root / "in" / "sample.w2mod";
  std::error_code ec;
  fs::create_directories(pkg.parent_path(), ec);
  fs::copy_file(fixturePath("rf065-sample.w2mod"), pkg, ec);
  const auto before = Sandbox::snapshot(pkg.parent_path());

  ImportScan scan;
  std::string error;
  CHECK(scanImport(pkg, scan, error));
  CHECK(scan.kind == ImportKind::Package);
  ModPackage opened;
  CHECK(ModPackage::open(pkg, opened, error));
  for (ImportPart& p : scan.parts)
    if (p.id == ImportPartId::Rules) p.selected = false;

  NewProjectChoice target;
  target.name = "From Package";
  target.location = s.root / "projects";
  ModProject out;
  std::vector<std::string> report;
  CHECK(importProject(scan, target, out, report, error));
  CHECK(Sandbox::snapshot(pkg.parent_path()) == before);
  CHECK_SAME(out.enumerateOverrides().size(), opened.manifest.files.size());
  for (const ModFileEntry& f : opened.manifest.files) {
    fs::path mine;
    CHECK(out.resolveContentPath(f.path, mine, error));
    std::string sha;
    CHECK(sha256File(mine, sha));
    CHECK_TEXT(sha, f.sha256);
  }
  CHECK(out.objectives.empty() && out.scenarios.empty());
  bool notSelected = false;
  for (const std::string& line : report) notSelected = notSelected || line == "Campaign rules: not selected";
  CHECK(notSelected);
  if (opened.hasPreview()) CHECK_SAME(out.previewImage, std::string("cover.png"));
}

TEST(an_import_into_a_folder_that_is_not_empty_makes_nothing) {
  Sandbox s;
  const fs::path file = copyFixtureProject(s, "rf065-project.w2proj", "Sample.w2proj");
  ImportScan scan;
  std::string error;
  CHECK(scanImport(file, scan, error));
  NewProjectChoice target;
  target.name = "Taken";
  target.location = s.root / "projects";
  Sandbox::write(target.location / "Taken" / "keep.txt", "x");
  ModProject out;
  std::vector<std::string> report;
  CHECK(!importProject(scan, target, out, report, error));
  CHECK_SAME(Sandbox::snapshot(target.location / "Taken").size(), size_t(1));
}

// ------------------------------------------------------------------ files

TEST(rf12_a_new_project_shows_the_games_values_not_the_applied_mods) {
  Sandbox s;
  const fs::path game = s.createGame();
  Vault vault;
  vault.root = s.root / "vault";
  const fs::path live = gameDataFolder(game) / "Art" / "unit.png";
  const std::string stock = Sandbox::read(live);
  Sandbox::write(vault.originalsRoot() / "Art" / "unit.png", stock);
  Sandbox::write(live, "\x07\x07\x07");  // as if a mod were applied
  ModProject p = newProject(s, "Shows");
  const fs::path shown = previewSource(p, gameDataFolder(game), &vault, "Art/unit.png");
  CHECK_TEXT(Sandbox::read(shown), stock);
  // Copy and edit takes the same bytes.
  std::string error;
  CHECK(p.seedFromGame("Art/unit.png", game, &vault, error));
  fs::path mine;
  CHECK(p.resolveContentPath("Art/unit.png", mine, error));
  CHECK_TEXT(Sandbox::read(mine), stock);
  // Now the project's own copy is what shows.
  Sandbox::write(mine, "edited");
  CHECK_TEXT(Sandbox::read(previewSource(p, gameDataFolder(game), &vault, "Art/unit.png")), std::string("edited"));
}

TEST(the_files_list_is_every_game_file_and_every_override_once) {
  Sandbox s;
  const fs::path game = s.createGame();
  ModProject p = newProject(s, "Rows");
  std::string error;
  CHECK(p.writeOverride("art/UNIT.png", "x", error));  // (the game's file, in another case)
  CHECK(p.writeOverride("Art/new.png", "yy", error));
  const auto rows = listProjectFiles(p, gameDataFolder(game));
  CHECK_SAME(rows.size(), size_t(4));
  std::vector<std::string> paths;
  for (const auto& r : rows) paths.push_back(r.path);
  // (on a file system that ignores case the folder keeps the case it was made with: "art/new.png")
  std::string first = paths[0];
  for (char& c : first) c = char(std::tolower(static_cast<unsigned char>(c)));
  CHECK_TEXT(first, std::string("art/new.png"));
  CHECK(rows[0].inMod && !rows[0].inGame && rows[0].modSize == 2);
  CHECK(rows[2].inGame && rows[2].inMod);  // Art/unit.png
  CHECK(rows[3].inGame && !rows[3].inMod);
  CHECK_SAME(filterProjectFiles(rows, "", true).size(), size_t(2));
  CHECK_SAME(filterProjectFiles(rows, "ART png", false).size(), size_t(3));
  CHECK_SAME(filterProjectFiles(rows, "tbl", false).size(), size_t(1));
  CHECK_TEXT(fileKindOf("Rez/strings.tbl"), std::string("Text"));
  CHECK_TEXT(fileKindOf("a/b.JSON"), std::string("Table"));
  CHECK_TEXT(fileKindOf("Campaign/Human/human01.pud"), std::string("Map"));
  CHECK(fs::equivalent(findGameRoot(gameDataFolder(game) / "Art"), game));
  CHECK(findGameRoot(s.root / "projects").empty());
}

TEST(rf27_replacing_an_override_twice_leaves_the_newest_bytes) {
  Sandbox s;
  ModProject p = newProject(s, "Twice");
  const fs::path source = s.root / "incoming.bin";
  std::string error;
  Sandbox::write(source, "\x01\x01");
  CHECK(p.importOverride("Art/unit.png", source, error));
  Sandbox::write(source, "\x02\x02");
  CHECK(p.importOverride("Art/unit.png", source, error));
  fs::path mine;
  CHECK(p.resolveContentPath("Art/unit.png", mine, error));
  CHECK_SAME(int(Sandbox::read(mine)[0]), 2);
}

TEST(rf78_the_overrides_list_does_not_rehash_unchanged_files) {
  Sandbox s;
  const fs::path game = s.createGame();
  std::string big(4 * 1024 * 1024, '\0');
  std::mt19937 rng(1);
  for (char& c : big) c = char(rng());
  Sandbox::write(gameDataFolder(game) / "Rez" / "ai.bin", big);
  ModProject p = newProject(s, "Hash");
  std::string error;
  CHECK(p.writeOverride("Rez/ai.bin", big, error));
  const auto t0 = std::chrono::steady_clock::now();
  CHECK_SAME(p.findUnchangedOverrides(game, nullptr).size(), size_t(1));
  const auto first = std::chrono::steady_clock::now() - t0;
  const auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < 20; ++i) p.findUnchangedOverrides(game, nullptr);
  const auto again = std::chrono::steady_clock::now() - t1;
  CHECK(again < first * 2 + std::chrono::milliseconds(20));
  // A change to the file is seen: the cache is by size and time, not by path alone.
  big[0] = char(big[0] + 1);
  CHECK(p.writeOverride("Rez/ai.bin", big, error));
  CHECK(p.findUnchangedOverrides(game, nullptr).empty());
}

// ------------------------------------------------------------------ undo

TEST(rf84_undo_puts_a_change_back_and_redo_puts_it_forward) {
  Sandbox s;
  ModProject p = newProject(s, "Undo");
  ProjectHistory h;
  std::string error;
  CHECK(!h.canUndo() && !h.canRedo() && h.undoName().empty());
  CHECK(h.record(p, "Copy and edit Art/unit.png", {"Art/unit.png"}, [&] { return p.writeOverride("Art/unit.png", "one", error); }));
  CHECK(p.hasOverride("Art/unit.png"));
  CHECK_TEXT(h.undoName(), std::string("Copy and edit Art/unit.png"));
  CHECK(h.undo(p, error));
  CHECK(!p.hasOverride("Art/unit.png"));  // (the step made it: undo removes it)
  CHECK(h.canRedo());
  CHECK(h.redo(p, error));
  CHECK(p.hasOverride("Art/unit.png"));
  // A new change after an undo drops what was undone.
  CHECK(h.undo(p, error));
  CHECK(h.record(p, "Replace Art/other.png", {"Art/other.png"}, [&] { return p.writeOverride("Art/other.png", "x", error); }));
  CHECK(!h.canRedo());
  // A change that changed nothing is no step.
  const size_t n = h.size();
  CHECK(h.record(p, "Nothing", {"Art/other.png"}, [] { return true; }));
  CHECK_SAME(h.size(), n);
}

TEST(rf98_undo_steps_back_through_replacements_of_the_same_file) {
  Sandbox s;
  ModProject p = newProject(s, "Steps");
  ProjectHistory h(s.root / "spill");
  std::string error;
  const std::string path = "Backgrounds/loadscreen.png";
  // Big enough that its copies go to the spill folder, not into memory.
  const std::string first(ProjectHistory::kSpillBytes + 10, '\x01'), second(ProjectHistory::kSpillBytes + 10, '\x02');
  CHECK(h.record(p, "first", {path}, [&] { return p.writeOverride(path, first, error); }));
  CHECK(h.record(p, "second", {path}, [&] { return p.writeOverride(path, second, error); }));
  fs::path mine;
  CHECK(p.resolveContentPath(path, mine, error));
  CHECK_SAME(int(Sandbox::read(mine)[0]), 2);
  CHECK(h.undo(p, error));
  CHECK_SAME(int(Sandbox::read(mine)[0]), 1);  // the first replacement, not the game's copy
  CHECK(h.redo(p, error));
  CHECK_SAME(int(Sandbox::read(mine)[0]), 2);
  CHECK(h.undo(p, error) && h.undo(p, error));
  CHECK(!p.hasOverride(path));
  CHECK(!fs::is_empty(s.root / "spill"));
  h.clear();
  CHECK(fs::is_empty(s.root / "spill"));
}

// ------------------------------------------------------------------ the JSON table

TEST(rf28_the_json_table_keeps_each_values_type_when_writing_back) {
  const std::string json = R"({"frames":{"grunt_0":{"frame":{"x":0,"y":0,"w":46,"h":38},"rotated":false,"name":"grunt"}}})";
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(json, t, error));
  const int frame = t.child(t.child(t.root(), "frames"), "grunt_0");
  CHECK(t.setValue(t.child(t.child(frame, "frame"), "w"), "64"));
  CHECK(t.setValue(t.child(frame, "rotated"), "true"));
  CHECK(t.setValue(t.child(frame, "name"), "grunt \"renamed\""));
  const std::string written = t.text();
  CHECK(written.find("\"w\":64") != std::string::npos);
  CHECK(written.find("\"rotated\":true") != std::string::npos);
  CHECK(written.find("\"name\":\"grunt \\\"renamed\\\"\"") != std::string::npos);
  JsonTree again;
  CHECK(JsonTree::parse(written, again, error));
  CHECK_TEXT(again.node(again.child(again.child(again.child(again.child(again.root(), "frames"), "grunt_0"), "frame"), "w")).value, std::string("64"));
}

TEST(rf29_the_json_table_refuses_an_edit_that_would_change_a_values_type) {
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(R"({"x":10,"flag":false,"none":null})", t, error));
  const int x = t.child(t.root(), "x");
  CHECK(!t.setValue(x, "not a number"));
  CHECK(!t.node(x).error.empty());
  CHECK_TEXT(t.node(x).value, std::string("10"));
  CHECK(!t.setValue(x, "01"));
  CHECK(!t.setValue(t.child(t.root(), "flag"), "yes"));
  CHECK(!t.setValue(t.child(t.root(), "none"), "1"));
  CHECK(!t.edited());
  CHECK_TEXT(t.text(), std::string(R"({"x":10,"flag":false,"none":null})"));
  CHECK(t.setValue(x, "-1.5e3"));
  CHECK(t.node(x).error.empty());
}

TEST(rf30_the_json_table_handles_nested_arrays) {
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(R"({"points":[1,2,[3,4]]})", t, error));
  const int points = t.child(t.root(), "points");
  CHECK_SAME(t.node(points).children.size(), size_t(3));
  CHECK(t.setValue(t.child(points, "[1]"), "20"));
  CHECK(t.setValue(t.child(t.child(points, "[2]"), "[0]"), "30"));
  CHECK_TEXT(t.text(), std::string(R"({"points":[1,20,[30,4]]})"));
}

TEST(rf32_a_read_only_json_tree_refuses_every_edit_and_rf33_an_editable_one_accepts) {
  JsonTree ro;
  std::string error;
  CHECK(JsonTree::parse(R"({"x":10,"name":"grunt"})", ro, error, true));
  for (int c : ro.node(ro.root()).children) {
    CHECK(ro.node(c).readOnly);
    CHECK(!ro.setValue(c, "999"));
  }
  CHECK_TEXT(ro.text(), std::string(R"({"x":10,"name":"grunt"})"));
  JsonTree rw;
  CHECK(JsonTree::parse(R"({"x":10})", rw, error));
  CHECK(rw.setValue(rw.child(rw.root(), "x"), "42"));
  CHECK_TEXT(rw.text(), std::string(R"({"x":42})"));
}

TEST(rf43_the_json_table_starts_collapsed_and_lists_only_visible_rows) {
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(R"({"frames":{"a":{"x":1,"y":2},"b":{"x":3,"y":4}},"meta":{"app":"packer"}})", t, error));
  CHECK_SAME(t.rows().size(), size_t(2));
  CHECK_TEXT(t.node(t.rows()[0]).name, std::string("frames"));
  t.toggle(t.rows()[0]);
  CHECK_SAME(t.rows().size(), size_t(4));
  const int a = t.rows()[1];
  t.toggle(a);
  CHECK_SAME(t.rows().size(), size_t(6));
  CHECK_SAME(t.node(t.node(a).children[0]).depth, 3);
  CHECK_SAME(t.node(t.rows()[0]).depth, 1);
  t.collapseAll();
  CHECK_SAME(t.rows().size(), size_t(2));
}

TEST(rf44_the_json_filter_shows_matches_without_disturbing_what_is_open) {
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(R"({"frames":{"grunt":{"w":10},"peon":{"w":20}}})", t, error));
  const int frames = t.child(t.root(), "frames");
  t.setFilter("PEON");
  std::vector<std::string> names;
  for (int r : t.rows()) names.push_back(t.node(r).name);
  CHECK(std::find(names.begin(), names.end(), "peon") != names.end());
  CHECK(std::find(names.begin(), names.end(), "grunt") == names.end());
  CHECK(!t.node(frames).expanded);
  // A value matches too.
  t.setFilter("20");
  CHECK_SAME(t.rows().size(), size_t(3));  // frames, peon, w: the way to the match
  t.setFilter("");
  CHECK_SAME(t.rows().size(), size_t(1));
  CHECK(!t.node(frames).expanded);
}

TEST(rf45_filtering_a_large_json_stays_responsive) {
  std::string json = "{\"frames\":{";
  for (int i = 0; i < 20000; ++i) json += (i ? "," : "") + std::string("\"unit_") + std::to_string(i) + "\":{\"x\":" + std::to_string(i) + ",\"w\":32}";
  json += "}}";
  JsonTree t;
  std::string error;
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(JsonTree::parse(json, t, error));
  for (const char* prefix : {"f", "fo", "for", "fore", "fores", "forest", "unit_1999"}) t.setFilter(prefix);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK(ms < 3000);
  CHECK(t.nodeCount() > 60000);
  CHECK(t.rows().size() < 30);
}

TEST(rf46_string_values_carry_no_type_label_and_others_do) {
  CHECK_TEXT(std::string(JsonTree::typeLabel(JsonTree::Kind::String)), std::string());
  CHECK_TEXT(std::string(JsonTree::typeLabel(JsonTree::Kind::Number)), std::string("number"));
  CHECK_TEXT(std::string(JsonTree::typeLabel(JsonTree::Kind::Bool)), std::string("boolean"));
}

TEST(an_edit_changes_only_its_value_and_every_other_byte_stays) {
  const std::string json = "\xEF\xBB\xBF{\r\n  \"a\" : 1.50,\r\n  \"s\": \"caf\\u00e9 \\ud83d\\ude00\",\r\n  \"b\": [ 1e3 ]\r\n}\r\n";
  JsonTree t;
  std::string error;
  CHECK(JsonTree::parse(json, t, error));
  CHECK_TEXT(t.text(), json);
  CHECK_TEXT(t.node(t.child(t.root(), "s")).value, std::string("caf\xC3\xA9 \xF0\x9F\x98\x80"));
  CHECK(t.setValue(t.child(t.root(), "a"), "2"));
  std::string want = json;
  want.replace(want.find("1.50"), 4, "2");
  CHECK_TEXT(t.text(), want);
  CHECK(!JsonTree::parse("{\"a\":}", t, error));
  CHECK(!JsonTree::parse("{} x", t, error));
}

// ------------------------------------------------------------------ RuneFoundry's settings

TEST(runefoundrys_settings_bring_over_what_35_says_and_not_the_consent) {
  RfSettings rf;
  CHECK(RfSettings::fromJson(Sandbox::read(fixturePath("rf065-settings.json")), rf));
  const std::vector<std::string> recent = {"C:\\Maps\\one.pud", "D:\\Mods\\Other\\Other.w2proj"};
  auto values = rfSettingsImport(rf, recent, false, [](const std::string&) { return true; });
  std::map<std::string, pfe::Settings::Value> got(values.begin(), values.end());
  CHECK(std::get<std::string>(got["Game/Path"]) == "C:\\Games\\Warcraft II Remastered");
  const auto merged = std::get<std::vector<std::string>>(got["Recent"]);
  CHECK_SAME(merged.size(), size_t(3));  // (Other.w2proj was there already)
  CHECK_TEXT(merged[0], recent[0]);
  CHECK_TEXT(merged[2], std::string("D:\\Mods\\Sample\\Sample.w2proj"));
  CHECK_SAME(std::get<int64_t>(got["Mods/LaunchMethod"]), int64_t(1));
  CHECK_SAME(std::get<int64_t>(got["Mods/TicksPerSecond"]), int64_t(60));
  CHECK_SAME(std::get<int64_t>(got["Mods/LastAiScript"]), int64_t(-1));
  CHECK(std::get<std::string>(got["Mods/CampaignLocale"]) == "Strings/enUS.json");
  for (const auto& [name, v] : values) CHECK(name.find("onsent") == std::string::npos && name.find("heme") == std::string::npos);
  // A game folder already set, or one that is not Remastered, is kept.
  values = rfSettingsImport(rf, recent, true, [](const std::string&) { return true; });
  for (const auto& [name, v] : values) CHECK(name != "Game/Path");
  values = rfSettingsImport(rf, recent, false, [](const std::string&) { return false; });
  for (const auto& [name, v] : values) CHECK(name != "Game/Path");
}
