// Installing mods into a game folder (docs/MOD_PROJECTS.md, phase 4): the reconcile, its rollback, the vault, the
// elevated helper's request file, the vault lock, hashing and the launch checks.
//
// Every test works on a fake game folder and a vault in a temporary folder of its own; nothing here touches an
// installed game or %ProgramData%. RuneFoundry's tests are ported by their number in its Program.cs ("RF 8").

#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#include "harness.hpp"

#include "mods/game_launch.h"
#include "mods/hashing.h"
#include "mods/install_apply.h"
#include "mods/install_plan.h"
#include "mods/mod_package.h"
#include "mods/mod_project.h"
#include "mods/path_safety.h"
#include "mods/vault_lock.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

TEST_GROUP("mod_install")

namespace fs = std::filesystem;
using namespace pfe::mods;

namespace {

std::string readText(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

void write(const fs::path& file, const std::string& bytes) {
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  std::ofstream out(file, std::ios::binary);
  out.write(bytes.data(), std::streamsize(bytes.size()));
}

// Every file under `root` and its bytes, by path from the root.
std::map<std::string, std::string> snapshot(const fs::path& root) {
  std::map<std::string, std::string> out;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file()) out[pathUtf8(fs::relative(it->path(), root))] = readText(it->path());
  return out;
}

// RuneFoundry's Sandbox: a temporary folder with a fake game (x86/Warcraft II.exe, x86/Data with two pictures and a
// string table) and a vault, removed afterwards.
struct Sandbox {
  fs::path root;
  GameFolder game;
  Vault vault;
  Sandbox() {
    std::random_device rd;
    std::error_code ec;
    root = fs::temp_directory_path(ec) / ("pf-install-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root, ec);
    const fs::path g = root / "game";
    write(g / "x86" / "Warcraft II.exe", "MZ");
    write(g / "x86" / "Data" / "Art" / "unit.png", "\xAB");
    write(g / "x86" / "Data" / "Art" / "other.png", "\xCD\xEF");
    write(g / "x86" / "Data" / "Rez" / "strings.tbl", std::string("\x01\x00\x04\x00Grunt\0", 10));
    std::string error;
    CHECK(GameFolder::open(g, game, error));
    vault.root = root / "vault";
  }
  ~Sandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  fs::path data(const std::string& rel) const { return game.dataRoot() / u8path(rel); }
  ModProject createProject(const std::string& id, const std::string& name) const {
    ModProject project;
    std::string error;
    CHECK(ModProject::create(root / "projects" / id / (id + ".w2proj"), name, project, error));
    project.id = id;
    CHECK(project.save(error));
    return project;
  }
  // A mod of one file, built against the game (RuneFoundry's BuildSimpleMod).
  fs::path simpleMod(const std::string& id, const std::string& rel, const std::string& bytes) const {
    ModProject project = createProject(id, id);
    std::string error;
    CHECK(project.writeOverride(rel, bytes, error));
    const fs::path out = root / (id + ".w2mod");
    ModManifest built;
    CHECK(buildModPackage(project, out, &game.root, nullptr, built, error));
    return out;
  }
  Installer installer() const {
    Installer i(game, vault);
    std::string error;
    CHECK(i.load(error));
    return i;
  }
};

bool add(Installer& i, const fs::path& package) {
  std::string id, error;
  return i.addPackage(package, id, error);
}

void enable(Installer& i, const char* id) {
  const std::string s = id;
  i.setOnlyEnabled(&s);
}

}  // namespace

// RF 8
TEST(package_build_install_restore_leaves_the_game_byte_identical) {
  Sandbox box;
  const auto before = snapshot(box.game.dataRoot());
  ModProject project = box.createProject("recolour", "Recolour");
  std::string error;
  CHECK(project.seedFromGame("Art/unit.png", box.game.root, nullptr, error));
  CHECK(project.writeOverride("Art/unit.png", std::string("\x09\x09\x09\x09"), error));
  CHECK(project.writeOverride("Art/brand-new.txt", "added by the mod", error));
  const fs::path package = box.root / "recolour.w2mod";
  ModManifest built;
  CHECK(buildModPackage(project, package, &box.game.root, nullptr, built, error));
  CHECK_EQ(built.files.size(), size_t(2));

  Installer i = box.installer();
  CHECK(add(i, package));
  enable(i, "recolour");  // (adding turns nothing on: RuneFoundry's added mod started on)
  const ApplyResult applied = i.apply();
  CHECK(applied.succeeded);
  CHECK_EQ(applied.filesWritten, 2);
  CHECK(i.verify().empty());
  CHECK(readText(box.data("Art/unit.png")) == std::string("\x09\x09\x09\x09"));
  CHECK(fs::exists(box.data("Art/brand-new.txt")));
  // Nothing moved aside is left behind once an apply is committed.
  for (const auto& [path, bytes] : snapshot(box.game.dataRoot())) CHECK(path.find("pudforge-undo") == std::string::npos);

  const ApplyResult restored = i.restoreVanilla();
  CHECK(restored.succeeded);
  CHECK_EQ(restored.filesRestored, 1);
  CHECK_EQ(restored.filesDeleted, 1);
  CHECK(!fs::exists(box.data("Art/brand-new.txt")));
  CHECK(snapshot(box.game.dataRoot()) == before);
  CHECK(!box.vault.hasOriginal("Art/unit.png"));  // the kept copy goes once nothing displaces the file
}

// RF 9
TEST(one_mod_is_on_at_a_time_and_switching_restores_the_others_files) {
  Sandbox box;
  const fs::path a = box.simpleMod("mod-a", "Art/unit.png", "\x01");
  const fs::path b = box.simpleMod("mod-b", "Art/unit.png", "\x02");
  Installer i = box.installer();
  CHECK(add(i, a) && add(i, b));
  enable(i, "mod-a");
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x01");
  enable(i, "mod-b");
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x02");
  CHECK(i.activeMod() && i.activeMod()->id == "mod-b");
  i.setOnlyEnabled(nullptr);
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\xAB");
  CHECK(i.activeMod() == nullptr);
}

// RF 10
TEST(a_tampered_package_is_refused) {
  Sandbox box;
  const fs::path package = box.simpleMod("tamper", "Art/unit.png", "\x07");
  // One payload byte rewritten without touching the manifest, as a damaged download would be.
  std::string bytes = readText(package);
  const std::string name = "files/Art/unit.png";
  const size_t at = bytes.find(name);
  CHECK(at != std::string::npos && at >= 30);
  const size_t extra = size_t(uint8_t(bytes[at - 30 + 28])) | size_t(uint8_t(bytes[at - 30 + 29])) << 8;
  bytes[at + name.size() + extra] ^= 0x0F;
  write(package, bytes);
  Installer i = box.installer();
  std::string id, error;
  CHECK(!i.addPackage(package, id, error));
  CHECK(!error.empty());
  CHECK(i.state().mods.empty());
  CHECK(readText(box.data("Art/unit.png")) == "\xAB");
}

// RF 11
TEST(state_survives_being_read_again_from_disk) {
  Sandbox box;
  const fs::path package = box.simpleMod("persist", "Art/unit.png", "\x05");
  {
    Installer first = box.installer();
    CHECK(add(first, package));
    enable(first, "persist");
    CHECK(first.apply().succeeded);
  }
  Installer second = box.installer();
  CHECK_EQ(second.state().mods.size(), size_t(1));
  CHECK_EQ(second.state().applied.size(), size_t(1));
  CHECK(second.verify().empty());
  const ApplyResult again = second.apply();
  CHECK(again.succeeded && again.didNothing());
}

// RF 12, 13
TEST(the_stock_file_is_the_vaults_copy_while_a_mod_is_applied) {
  Sandbox box;
  std::string error;
  CHECK(box.vault.storeOriginal("Art/unit.png", box.data("Art/unit.png"), error));
  write(box.data("Art/unit.png"), "\x07\x07\x07");  // as if a mod were applied
  CHECK(readText(box.vault.stockFile(box.game.dataRoot(), "Art/unit.png")) == "\xAB");
  CHECK(box.vault.stockFile(box.game.dataRoot(), "Art/other.png") == box.data("Art/other.png").lexically_normal());
  // A second store never replaces the kept stock copy with what a mod wrote.
  CHECK(box.vault.storeOriginal("Art/unit.png", box.data("Art/unit.png"), error));
  CHECK(readText(*box.vault.originalFile("Art/unit.png")) == "\xAB");
}

// RF 35
TEST(save_and_test_builds_installs_and_applies_twice_in_a_row) {
  Sandbox box;
  ModProject project = box.createProject("testrun", "Test Run");
  std::string error;
  CHECK(project.writeOverride("Art/unit.png", "\x07\x07\x07", error));
  const fs::path staging = box.root / "vault-staging" / "testrun.w2mod";
  fs::create_directories(staging.parent_path());
  Installer i = box.installer();
  ModManifest built;
  CHECK(buildModPackage(project, staging, &box.game.root, &box.vault, built, error));
  CHECK(add(i, staging));
  enable(i, "testrun");
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x07\x07\x07");
  CHECK(project.writeOverride("Art/unit.png", "\x08\x08\x08", error));
  CHECK(buildModPackage(project, staging, &box.game.root, &box.vault, built, error));
  CHECK(add(i, staging));
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x08\x08\x08");
  CHECK(i.restoreVanilla().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\xAB");
}

// RF 38
TEST(adding_a_mod_again_never_changes_whether_it_is_on) {
  Sandbox box;
  const fs::path package = box.simpleMod("recheck", "Art/unit.png", "\x06");
  Installer i = box.installer();
  CHECK(add(i, package));
  enable(i, "recheck");
  CHECK(i.apply().succeeded);
  CHECK(i.restoreVanilla().succeeded);
  CHECK(!i.state().mods[0].enabled);
  CHECK(add(i, package));
  CHECK(!i.state().mods[0].enabled);
  CHECK(i.apply().didNothing());
  CHECK(readText(box.data("Art/unit.png")) == "\xAB");
  enable(i, "recheck");
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x06");
}

// RF 39
TEST(switching_straight_from_one_mod_to_another) {
  Sandbox box;
  const fs::path alpha = box.simpleMod("alpha", "Art/unit.png", "\x01");
  const fs::path beta = box.simpleMod("beta", "Art/other.png", "\x02\x02");
  Installer i = box.installer();
  CHECK(add(i, alpha) && add(i, beta));
  enable(i, "alpha");
  CHECK(i.apply().succeeded);
  CHECK(readText(box.data("Art/unit.png")) == "\x01");
  CHECK(readText(box.data("Art/other.png")) == "\xCD\xEF");
  enable(i, "beta");
  const ApplyResult r = i.apply();
  CHECK(r.succeeded && r.filesRestored == 1 && r.filesWritten == 1);
  CHECK(readText(box.data("Art/unit.png")) == "\xAB");
  CHECK(readText(box.data("Art/other.png")) == "\x02\x02");
  i.setOnlyEnabled(nullptr);
  CHECK(i.apply().succeeded);
  CHECK(i.state().applied.empty());
  CHECK(readText(box.data("Art/other.png")) == "\xCD\xEF");
  CHECK_EQ(i.state().mods.size(), size_t(2));
}

// RF 40
TEST(playing_a_mod_twice_changes_nothing_the_second_time) {
  Sandbox box;
  const fs::path package = box.simpleMod("steady", "Art/unit.png", "\x03");
  Installer i = box.installer();
  CHECK(add(i, package));
  enable(i, "steady");
  CHECK(i.apply().succeeded);
  enable(i, "steady");
  const ApplyResult again = i.apply();
  CHECK(again.succeeded && again.didNothing());
}

// RF 41, 42
TEST(the_launch_knows_the_product_and_refuses_a_missing_game) {
  CHECK(std::string(kProductCode) == "w2r");
  CHECK(launchArguments("") == "-uid w2r");
  CHECK(launchArguments("human01") == "-uid w2r title tigerlily human01");
  const std::vector<LaunchTarget> targets = launchTargets();
  CHECK_EQ(targets.size(), size_t(57));
  CHECK(targets.front().scenario.empty() && targets.back().scenario == "xorc14");
  if (const auto client = findBattleNet()) CHECK(client->filename() == "Battle.net.exe");
  Sandbox box;
  std::string error;
  CHECK(checkLaunchable(box.game, error));
  fs::remove(box.game.executable());
  CHECK(!checkLaunchable(box.game, error));
  CHECK(error.find("does not exist") != std::string::npos);
}

TEST(a_folder_that_is_not_an_install_is_refused_and_x86_data_finds_the_root) {
  Sandbox box;
  GameFolder g;
  std::string error;
  CHECK(GameFolder::open(box.game.dataRoot(), g, error));
  CHECK(g.root == box.game.root);
  CHECK(!GameFolder::open(box.root / "vault", g, error));
  CHECK(!GameFolder::open({}, g, error));
  fs::path full;
  CHECK(!box.game.resolve("../x86/Warcraft II.exe", full, error));
}

// RF 68
TEST(a_state_file_that_cannot_be_written_says_so_and_leaves_nothing_behind) {
  Sandbox box;
  const fs::path file = box.root / "state" / "state.json";
  InstallState state;
  state.gameRoot = "C:\\Game";
  std::string error;
  CHECK(state.save(file, error));
  CHECK(!fs::exists(fs::path(file).concat(".tmp")));
#ifdef _WIN32
  // Saved again, it is the same file with new contents: a new file would take the rights of whoever wrote it.
  WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
  CHECK(GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a));
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
#endif
  state.gameRoot = "C:\\Elsewhere";
  CHECK(state.save(file, error));
#ifdef _WIN32
  CHECK(GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &b));
  CHECK(CompareFileTime(&a.ftCreationTime, &b.ftCreationTime) == 0);
#endif
  InstallState back;
  CHECK(InstallState::load(file, back, error) && back.gameRoot == "C:\\Elsewhere");
  const fs::path blocked = box.root / "state" / "blocked.json";
  fs::create_directories(blocked);
  error.clear();
  CHECK(!state.save(blocked, error));
  CHECK(!error.empty());
  CHECK(!fs::exists(fs::path(blocked).concat(".tmp")));
}

// RF 69, and the helper's whole path on a request file in a temporary folder
TEST(the_elevated_helper_reports_back_as_an_ordinary_apply_result) {
  ApplyRequest request;
  request.gameRoot = "C:\\Program Files (x86)\\Warcraft II Remastered";
  request.vaultRoot = "C:\\ProgramData\\RuneFoundry";
  ApplyRequest round;
  std::string error;
  CHECK(ApplyRequest::fromJson(request.toJson(), round, error));
  CHECK(round.gameRoot == request.gameRoot && !round.modId && !round.callerSid);
  ApplyResponse response;
  response.succeeded = true, response.filesWritten = 2, response.filesRestored = 1;
  response.warnings.push_back("something to pass on");
  ApplyResponse back;
  CHECK(ApplyResponse::fromJson(response.toJson(), back, error));
  const ApplyResult result = back.toResult();
  CHECK(result.succeeded && result.filesWritten == 2 && result.filesRestored == 1 && result.warnings.size() == 1 && !result.didNothing());

  Sandbox box;
  const fs::path package = box.simpleMod("helped", "Art/unit.png", "\x04");
  {
    Installer i = box.installer();
    CHECK(add(i, package));
    CHECK(i.save(error));
  }
  ApplyRequest real;
  real.gameRoot = pathUtf8(box.game.root);
  real.vaultRoot = pathUtf8(box.vault.root);
  real.modId = "helped";
  real.callerSid = "S-1-5-21-1";
  const fs::path file = box.root / "request.json";
  write(file, real.toJson());
  std::string repairedFor;
  CHECK_EQ(executeApplyRequest(file, [&](const fs::path& root, const std::string& sid) {
             CHECK(root == box.vault.root);
             repairedFor = sid;
           }),
           0);
  CHECK(repairedFor == "S-1-5-21-1");
  const ApplyResponse got = readApplyResponse(file);
  CHECK(got.succeeded && got.filesWritten == 1);
  CHECK(!fs::exists(responsePathFor(file)));
  CHECK(readText(box.data("Art/unit.png")) == "\x04");
  // The program reads the state again and sees what the helper did.
  Installer after = box.installer();
  CHECK(after.activeMod() && after.activeMod()->id == "helped");

  // No answer at all is a failure that says so.
  CHECK(!readApplyResponse(box.root / "none.json").succeeded);
  write(file, "not json");
  CHECK_EQ(executeApplyRequest(file), 1);
  CHECK(!readApplyResponse(file).succeeded);
}

TEST(a_failed_apply_puts_the_game_folder_the_vault_and_the_state_back) {
  Sandbox box;
  // The mod writes three files; the last (by path) cannot be written, because a folder is in its place.
  ModProject project = box.createProject("broken", "Broken");
  std::string error;
  CHECK(project.writeOverride("Art/other.png", "\x11", error));
  CHECK(project.writeOverride("Art/unit.png", "\x22", error));
  CHECK(project.writeOverride("Rez/zz.bin", "\x33", error));
  const fs::path package = box.root / "broken.w2mod";
  ModManifest built;
  CHECK(buildModPackage(project, package, &box.game.root, nullptr, built, error));
  Installer i = box.installer();
  CHECK(add(i, package));
  CHECK(i.save(error));
  fs::create_directories(box.data("Rez/zz.bin"));
  const auto game = snapshot(box.game.dataRoot());
  const auto vault = snapshot(box.vault.root);
  enable(i, "broken");
  const ApplyResult r = i.apply();
  CHECK(!r.succeeded && !r.failureMessage.empty());
  CHECK(snapshot(box.game.dataRoot()) == game);
  CHECK(snapshot(box.vault.root) == vault);
  CHECK(fs::is_directory(box.data("Rez/zz.bin")));
  CHECK(i.state().applied.empty() && !i.activeMod());  // read again from disk: the switch never happened
}

TEST(a_cancelled_apply_and_one_whose_state_cannot_be_saved_change_nothing) {
  Sandbox box;
  const fs::path a = box.simpleMod("first", "Art/unit.png", "\x01");
  ModProject project = box.createProject("second", "Second");
  std::string error;
  CHECK(project.writeOverride("Art/other.png", "\x02", error));
  CHECK(project.writeOverride("Art/added.png", "\x03", error));
  ModManifest built;
  CHECK(buildModPackage(project, box.root / "second.w2mod", &box.game.root, nullptr, built, error));
  Installer i = box.installer();
  CHECK(add(i, a) && add(i, box.root / "second.w2mod"));
  enable(i, "first");
  CHECK(i.apply().succeeded);
  const auto game = snapshot(box.game.dataRoot());
  const auto vault = snapshot(box.vault.root);

  // Cancelled after the first step: the first mod's file restored and the second's written are taken back.
  std::atomic<bool> stop{false};
  enable(i, "second");
  const ApplyResult cancelled = i.apply([&](const ApplyProgress& p) { stop = p.done >= 1; }, &stop);
  CHECK(!cancelled.succeeded && cancelled.cancelled);
  CHECK(snapshot(box.game.dataRoot()) == game);
  CHECK(snapshot(box.vault.root) == vault);
  CHECK(i.activeMod() && i.activeMod()->id == "first");

  // A state that cannot be saved is a failure too: the game would otherwise hold files nothing records.
  fs::remove(box.vault.statePath());
  fs::create_directories(box.vault.statePath());
  enable(i, "second");
  const ApplyResult unsaved = i.apply();
  CHECK(!unsaved.succeeded);
  const auto gameAfter = snapshot(box.game.dataRoot());
  CHECK(gameAfter == game);
}

TEST(the_plan_keeps_a_modded_file_whose_stock_copy_is_gone) {
  InstallState state;
  AppliedFile a;
  a.path = "Art/unit.png", a.moddedSha256 = std::string(64, 'a'), a.hadOriginal = true;
  state.applied.emplace_back("Art/unit.png", a);
  AppliedFile n;
  n.path = "Art/new.png", n.moddedSha256 = std::string(64, 'b');
  state.applied.emplace_back("Art/new.png", n);
  PlanFacts facts;
  facts.gameHas = [](const std::string&) { return true; };
  facts.gameSha = [](const std::string&) { return std::optional<std::string>(); };
  facts.vaultHas = [](const std::string&) { return false; };
  const InstallPlan plan = planInstall(state, {}, facts);
  CHECK_EQ(plan.steps.size(), size_t(2));
  CHECK(plan.steps[0].action == PlanAction::KeepModded);
  CHECK(plan.steps[1].action == PlanAction::Delete);

  // A later mod in the list wins a path; the paths come sorted without case.
  InstallState two;
  InstalledMod m1, m2;
  m1.id = "one", m2.id = "two";
  two.mods = {m1, m2};
  ModManifest f1, f2;
  ModFileEntry e;
  e.path = "b.png", e.sha256 = "1";
  f1.files = {e};
  e.sha256 = "2";
  f2.files = {e};
  e.path = "A.png";
  f2.files.push_back(e);
  const DesiredFiles desired = desiredFiles(two, {{"one", &f1}, {"two", &f2}});
  CHECK_EQ(desired.size(), size_t(2));
  CHECK(desired[0].first == "A.png" && desired[1].second.modId == "two");
}

// RF 74, and a state RuneFoundry 0.6.5 wrote reads as the library
TEST(the_vault_runefoundry_made_is_the_library) {
  Sandbox box;
  write(box.vault.statePath(), readText(fs::path(pft::g_root) / "test" / "fixtures" / "mods" / "rf065-state.json"));
  Installer i = box.installer();
  CHECK_EQ(i.state().mods.size(), size_t(2));
  CHECK(i.activeMod() && i.activeMod()->id == "sample-mod");
  CHECK(i.state().gameRoot == "C:\\Program Files (x86)\\Warcraft II Remastered");  // (kept: not this sandbox's)
  // Its files are not in this fake game, and Verify says so rather than calling them fine.
  CHECK_EQ(i.verify().size(), size_t(2));
  // A package RuneFoundry built goes into the library.
  std::string id, error;
  CHECK(i.addPackage(fs::path(pft::g_root) / "test" / "fixtures" / "mods" / "rf065-sample.w2mod", id, error));
  CHECK(id == "sample-mod" && i.activeMod() && i.activeMod()->id == "sample-mod");
  CHECK(fs::exists(box.vault.packagePath("sample-mod")));
}

// RF 77, 79 (the project side is phase 1's; this is after a real apply)
TEST(an_applied_mods_own_files_are_not_mistaken_for_the_games) {
  Sandbox box;
  ModProject project = box.createProject("mine", "Mine");
  std::string error;
  CHECK(project.writeOverride("Art/unit.png", "\x09\x09", error));
  ModManifest built;
  CHECK(buildModPackage(project, box.root / "mine.w2mod", &box.game.root, nullptr, built, error));
  Installer i = box.installer();
  CHECK(add(i, box.root / "mine.w2mod"));
  enable(i, "mine");
  CHECK(i.apply().succeeded);
  std::set<std::string> applied;
  for (const auto& [path, a] : i.state().applied) applied.insert(path);
  CHECK(project.findUnchangedOverrides(box.game.root, &box.vault, &applied).empty());
  CHECK_EQ(project.findUnchangedOverrides(box.game.root, nullptr).size(), size_t(1));  // the mistake, shown
}

// RF 82
TEST(only_one_program_at_a_time_may_apply_a_mod) {
  std::random_device rd;
  const std::string name = "Local\\PUDForge.Test.Vault." + std::to_string(rd());
  {
    VaultLock first(1000, name.c_str());
    CHECK(first.acquired());
    bool second = true;
    std::thread other([&] {
      VaultLock lock(200, name.c_str());
      second = lock.acquired();
    });
    other.join();
    CHECK(!second);
  }
  VaultLock after(1000, name.c_str());
  CHECK(after.acquired());
  CHECK(std::string(VaultLock::kBusyMessage).size() > 0);
}

// RF 83
TEST(hashing_many_files_at_once_gives_what_hashing_them_one_at_a_time_gives) {
  Sandbox box;
  std::vector<fs::path> files;
  for (int k = 0; k < 40; ++k) {
    const fs::path f = box.root / "h" / (std::to_string(k) + ".bin");
    write(f, std::string(size_t(k) * 997 + 1, char('a' + k % 26)));
    files.push_back(f);
  }
  const auto all = sha256Files(files);
  CHECK_EQ(all.size(), files.size());
  for (const fs::path& f : files) {
    std::string one;
    CHECK(sha256File(f, one));
    CHECK(all.at(f) == one);
  }
  CHECK(sha256Files({}).empty());
  CHECK_EQ(sha256Files({files[0], files[0]}).size(), size_t(1));
  const auto mixed = sha256Files({files[0], box.root / "not-here"});
  CHECK_EQ(mixed.size(), size_t(1));
}

// RF 179
TEST(run_as_administrator_is_read_from_the_compatibility_flags) {
  CHECK(requestsElevation("~ RUNASADMIN"));
  CHECK(requestsElevation("$ HIGHDPIAWARE runasadmin"));
  CHECK(!requestsElevation("~ HIGHDPIAWARE"));
  CHECK(!requestsElevation("~ RUNASADMINX"));
  CHECK(!requestsElevation(""));
#ifdef _WIN32
  // A real value under HKCU, for a path that cannot exist, removed again afterwards.
  std::random_device rd;
  const fs::path fake = fs::temp_directory_path() / ("pf-" + std::to_string(rd())) / "Warcraft II.exe";
  const wchar_t* layers = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
  HKEY key = nullptr;
  CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, layers, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &key, nullptr) == ERROR_SUCCESS);
  if (!key) return;
  const fs::path full = fs::absolute(fake).lexically_normal();
  auto set = [&](const wchar_t* v) {
    RegSetValueExW(key, full.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(v), DWORD((wcslen(v) + 1) * sizeof(wchar_t)));
  };
  set(L"~ RUNASADMIN");
  fs::path other = fake;
  other += ".other";
  const auto flagged = flaggedRunAsAdmin(std::vector<fs::path>{fake, other});
  CHECK_EQ(flagged.size(), size_t(1));
  CHECK(!flagged.empty() && flagged[0] == full);
  set(L"~ HIGHDPIAWARE");
  CHECK(flaggedRunAsAdmin(std::vector<fs::path>{fake}).empty());
  RegDeleteValueW(key, full.c_str());
  RegCloseKey(key);
#endif
}
