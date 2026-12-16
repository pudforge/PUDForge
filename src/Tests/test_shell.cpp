// The shell's window-free rules: the recent list (StarDraft's SHL-28, SHL-37, SHL-67), what a second program sends to
// the open one (SHL-126), and the crash report's text and folders (SVC-29 to SVC-37, SVC-100).

#include "harness.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

#include "../PUDForgeEditor/crash_report.h"
#include "../PUDForgeEditor/instance_text.h"
#include "../PUDForgeEditor/recent_files.h"
#include "../PUDForgeEditor/workspaces.h"

TEST_GROUP("shell")

// (CHECK_EQ prints with std::to_string, which has no string overload)
#define CHECK_SAME(a, b) CHECK((a) == (b))

namespace fs = std::filesystem;

TEST(a_recent_map_goes_first_once_and_the_list_is_cut) {
  std::vector<std::string> l;
  for (int i = 0; i < 12; ++i) l = pfe::recentAdded(l, "C:/maps/m" + std::to_string(i) + ".pud");
  CHECK_SAME(l.size(), pfe::kRecentMax);
  CHECK_SAME(l.front(), std::string("C:/maps/m11.pud"));
  l = pfe::recentAdded(l, "C:/maps/m5.pud");
  CHECK_SAME(l.front(), std::string("C:/maps/m5.pud"));
  CHECK_SAME(l.size(), pfe::kRecentMax);
  CHECK_SAME(std::count(l.begin(), l.end(), std::string("C:/maps/m5.pud")), 1);
}

TEST(a_palette_keeps_its_last_eight_picks_newest_first_once) {
  std::vector<int> l;
  for (int i = 0; i < 10; ++i) l = pfe::recentPicked(l, i);
  CHECK_SAME(l.size(), pfe::kRecentPicksMax);
  CHECK_SAME(l.front(), 9);
  CHECK_SAME(l.back(), 2);
  l = pfe::recentPicked(l, 5);
  CHECK_SAME(l.front(), 5);
  CHECK_SAME(l.size(), pfe::kRecentPicksMax);
  CHECK_SAME(std::count(l.begin(), l.end(), 5), 1);
}

TEST(the_same_file_with_the_other_separator_is_one_entry) {
  std::vector<std::string> l = pfe::recentAdded({}, "C:/maps/a.pud");
  l = pfe::recentAdded(l, "C:\\maps\\a.pud");
  CHECK_SAME(l.size(), size_t(1));
  CHECK_SAME(l.front(), std::string("C:\\maps\\a.pud"));
  l = pfe::recentRemoved(l, "C:/maps/a.pud");
  CHECK(l.empty());
}

TEST(the_recent_menu_numbers_its_entries) {
  CHECK_SAME(pfe::recentMenuLabel(0, "C:/maps/Garden.pud"), std::string("1  Garden.pud"));
  CHECK_SAME(pfe::recentMenuLabel(9, "/home/x/maps/Isle.pud"), std::string("10  Isle.pud"));
  CHECK_SAME(pfe::recentGoneMessage("C:/maps/a.pud"), std::string("C:/maps/a.pud is gone; removed from the list"));
}

TEST(the_start_page_sorts_by_date_and_puts_missing_files_last) {
  const std::map<std::string, std::time_t> disk = {{"/m/old.pud", 100}, {"/m/new.pud", 300}, {"/m/mid.pud", 200}};
  const auto stat = [&](const std::string& p, std::time_t& t) {
    const auto it = disk.find(p);
    if (it == disk.end()) return false;
    t = it->second;
    return true;
  };
  const auto rows = pfe::recentRows({"/m/gone1.pud", "/m/old.pud", "/m/new.pud", "/m/gone2.pud", "/m/mid.pud"}, stat);
  CHECK_SAME(rows.size(), size_t(5));
  CHECK_SAME(rows[0].name, std::string("new.pud"));
  CHECK_SAME(rows[1].name, std::string("mid.pud"));
  CHECK_SAME(rows[2].name, std::string("old.pud"));
  CHECK_SAME(rows[3].name, std::string("gone1.pud"));
  CHECK(!rows[3].found);
  CHECK_SAME(rows[4].name, std::string("gone2.pud"));
  CHECK_SAME(rows[0].folder, std::string("/m"));
  CHECK_SAME(pfe::recentDate(0), std::string());
  CHECK_SAME(pfe::recentDate(1000000000).size(), size_t(16));  // "YYYY-MM-DD HH:MM"
}

TEST(a_second_program_sends_its_files_and_only_that_text_opens_them) {
  std::vector<std::string> files;
  CHECK(pfe::readInstanceText(pfe::instanceText({"C:\\maps\\a b.pud", "/home/x/c.pud"}), files));
  CHECK_SAME(files.size(), size_t(2));
  CHECK_SAME(files[0], std::string("C:\\maps\\a b.pud"));
  CHECK_SAME(files[1], std::string("/home/x/c.pud"));
  // No files: the open window only comes to the front.
  CHECK(pfe::readInstanceText(pfe::instanceText({}), files));
  CHECK(files.empty());
  // Text from something else that found the pipe opens nothing.
  CHECK(!pfe::readInstanceText("C:\\Windows\\evil.pud\n", files));
  CHECK(files.empty());
  // A Windows line end is not part of a path.
  CHECK(pfe::readInstanceText("PUDForge open 1\r\nC:\\a.pud\r\n", files));
  CHECK_SAME(files.size(), size_t(1));
  CHECK_SAME(files[0], std::string("C:\\a.pud"));
}

TEST(a_crash_report_names_no_one) {
  CHECK_SAME(pfe::withoutUserFolder("open C:\\Users\\Ann\\maps\\a.pud", "C:\\Users\\Ann"), std::string("open ~\\maps\\a.pud"));
  CHECK_SAME(pfe::withoutUserFolder("c:/users/ann/x and D:\\Ann\\y and Annabel", "C:\\Users\\Ann"),
           std::string("~/x and D:\\<user>\\y and Annabel"));
  pfe::CrashFacts f;
  f.version = "1.2.3";
  f.system = "Windows 10.0.26200";
  f.exception = "Exception 0xC0000005 (access violation) at PUDForge.exe+0x1A2B, writing 0x0";
  f.map = "Garden.pud";
  f.stack = {"PUDForge.exe+0x1A2B  pfapp::crashTest"};
  f.log = {"  Opened /home/ann/maps/Garden.pud"};
  const std::string r = pfe::crashReportText(f, "/home/ann");
  CHECK(r.find("PUDForge 1.2.3\n") == 0);
  CHECK(r.find("Map: Garden.pud\n") != std::string::npos);
  CHECK(r.find("~/maps/Garden.pud") != std::string::npos);
  CHECK(r.find("/home/ann") == std::string::npos);
  CHECK(r.find("pfapp::crashTest") != std::string::npos);
  // The same crash has the same title (the address it wrote differs each time).
  CHECK_SAME(pfe::crashTitle(r), std::string("Crash: Exception 0xC0000005 (access violation) at PUDForge.exe+0x1A2B"));
  // The note is the user's text as typed, quoted before the report.
  const pfe::CrashIssue issue = pfe::crashIssue(r, "I pressed Save\nwith C:\\Users\\Ann open");
  CHECK_SAME(issue.summary, pfe::crashTitle(r));
  CHECK(issue.log.find("> I pressed Save\n> with C:\\Users\\Ann open\n") != std::string::npos);
  CHECK(issue.log.find(r) != std::string::npos);
  CHECK_SAME(pfe::crashIssue(r, "").log, r);
}

TEST(crash_reports_are_asked_about_until_they_are_done) {
  std::error_code ec;
  const fs::path root = fs::temp_directory_path(ec) / ("pf-crash-test-" + std::to_string(std::rand()));
  fs::remove_all(root, ec);
  for (const char* name : {"20261201-100000", "20261205-100000", "20261203-100000"}) {
    fs::create_directories(root / name, ec);
    std::ofstream(root / name / "report.txt") << "Exception x";
  }
  fs::create_directories(root / "not-a-report", ec);
  auto unsent = pfe::unsentCrashReports(root);
  CHECK_SAME(unsent.size(), size_t(3));
  CHECK_SAME(unsent.front().filename().string(), std::string("20261205-100000"));  // the newest first
  pfe::markCrashReport(root / "20261205-100000", "sent");
  unsent = pfe::unsentCrashReports(root);
  CHECK_SAME(unsent.size(), size_t(2));
  CHECK_SAME(pfe::unsentCrashReports(root / "none").size(), size_t(0));
  CHECK_SAME(pfe::crashFolderName(2026, 12, 3, 9, 5, 7), std::string("20261203-090507"));
  pfe::deleteOldCrashReports(root, 30);  // (all were just written: none goes)
  CHECK_SAME(pfe::unsentCrashReports(root).size(), size_t(2));
  fs::remove_all(root, ec);
}

// The rail (StarDraft's SHL-11 to SHL-15) and the map pages' working copies (VIEW-67).

TEST(a_map_rail_has_its_workspaces_in_order_and_help_last) {
  const auto items = pfe::railItems(pfe::DocKind::Map);
  CHECK_SAME(items.size(), size_t(6));
  CHECK(items[0].ws == pfe::Workspace::Map);
  CHECK(items[1].ws == pfe::Workspace::Data);
  CHECK(items[2].ws == pfe::Workspace::Properties);
  CHECK(items[3].ws == pfe::Workspace::Triggers);
  CHECK(items[4].ws == pfe::Workspace::AiScripts);
  CHECK(items.back().ws == pfe::Workspace::Help);
  for (const auto& it : items) CHECK(pfe::railItemOf(it.ws) != nullptr);
}

TEST(with_no_map_or_under_the_start_page_the_rail_has_only_help) {
  for (const auto& items : {pfe::railItems(pfe::DocKind::None), pfe::railItems(pfe::DocKind::Map, true), pfe::railItems(pfe::DocKind::ModProject, true)}) {
    CHECK_SAME(items.size(), size_t(1));
    CHECK(items[0].ws == pfe::Workspace::Help);
  }
}

TEST(ctrl_and_a_digit_opens_the_item_at_that_place) {
  CHECK_SAME(pfe::railKeyCommand(1), std::string("view.rail1"));
  CHECK_SAME(pfe::railKeyCommand(9), std::string("view.rail9"));
  CHECK(pfe::railKeyCommand(0).empty() && pfe::railKeyCommand(10).empty());
  CHECK_SAME(pfe::railKeyPlace("view.rail3"), 3);
  CHECK_SAME(pfe::railKeyPlace("view.rail10"), 0);
  CHECK_SAME(pfe::railKeyPlace("view.grid"), 0);
  const auto items = pfe::railItems(pfe::DocKind::Map);
  CHECK(pfe::railItemAt(items, 2)->ws == pfe::Workspace::Data);
  CHECK(pfe::railItemAt(items, 6)->ws == pfe::Workspace::Help);
  CHECK(pfe::railItemAt(items, 7) == nullptr && pfe::railItemAt(items, 0) == nullptr);
  CHECK_SAME(pfe::railPlaceOf(items, pfe::Workspace::Properties), 3);
  // With no map, Help is Ctrl+1, and the map's places have nothing.
  const auto none = pfe::railItems(pfe::DocKind::None);
  CHECK(pfe::railItemAt(none, 1)->ws == pfe::Workspace::Help);
  CHECK(pfe::railItemAt(none, 2) == nullptr);
}

TEST(each_map_page_has_one_place_in_a_workspace) {
  int seen = 0;
  for (pfe::Workspace ws : {pfe::Workspace::Data, pfe::Workspace::Properties}) {
    const auto pages = pfe::mapPagesOf(ws);
    for (size_t tab = 0; tab < pages.size(); ++tab) {
      const pfe::PagePlace p = pfe::placeOfMapPage(pages[tab]);
      CHECK(p.ws == ws);
      CHECK_SAME(p.tab, int(tab));
      ++seen;
    }
  }
  CHECK_SAME(seen, int(pfe::kMapPageCount));
  CHECK(pfe::mapPagesOf(pfe::Workspace::Map).empty());
  CHECK(pfe::mapPagesOf(pfe::Workspace::AiScripts).empty());
}

TEST(a_map_page_opens_its_workspace_at_its_tab_and_help_is_never_shown) {
  pfe::Workspaces w;
  CHECK(w.shown() == pfe::Workspace::Map);
  w.showPage(pfe::kMapPagePlayers);
  CHECK(w.shown() == pfe::Workspace::Properties);
  CHECK_SAME(w.tab(pfe::Workspace::Properties), 1);
  w.showPage(pfe::kMapPageRestrictions);
  CHECK(w.shown() == pfe::Workspace::Data);
  CHECK_SAME(w.tab(pfe::Workspace::Data), 2);
  CHECK_SAME(w.tab(pfe::Workspace::Properties), 1);  // (each workspace keeps its tab)
  w.show(pfe::Workspace::Help);
  CHECK(w.shown() == pfe::Workspace::Data);
  w.setTab(pfe::Workspace::Data, 7);
  CHECK_SAME(w.tab(pfe::Workspace::Data), 2);
  w.setTab(pfe::Workspace::Triggers, 9);  // (tabs of its own, no map pages)
  CHECK_SAME(w.tab(pfe::Workspace::Triggers), pfe::kTriggersTabs - 1);
}

TEST(a_page_with_edits_marks_its_workspace_until_applied_or_reverted) {
  pfe::Workspaces w;
  CHECK(!w.edited(pfe::Workspace::Data));
  w.setEdited(pfe::kMapPageUnits, true);  // (not made: nothing to mark)
  CHECK(!w.edited(pfe::kMapPageUnits));
  w.read(pfe::kMapPageUnits, 4);
  w.read(pfe::kMapPagePlayers, 4);
  w.setEdited(pfe::kMapPageUnits, true);
  CHECK(w.edited(pfe::Workspace::Data));
  CHECK(!w.edited(pfe::Workspace::Properties));
  CHECK(w.anyEdited());
  // The map changed (an undo): the page with edits keeps them, the other reads the map again.
  CHECK(!w.stale(pfe::kMapPageUnits, 5));
  CHECK(w.stale(pfe::kMapPagePlayers, 5));
  CHECK(!w.stale(pfe::kMapPagePlayers, 4));
  CHECK(!w.stale(pfe::kMapPageUpgrades, 5));  // (never made: nothing to read again)
  // Apply: the page reads the map it changed.
  w.read(pfe::kMapPageUnits, 6);
  CHECK(!w.edited(pfe::Workspace::Data));
  // Revert: the page goes and is made again when it shows.
  w.setEdited(pfe::kMapPageUnits, true);
  w.forget(pfe::kMapPageUnits);
  CHECK(!w.made(pfe::kMapPageUnits));
  CHECK(!w.anyEdited());
}
