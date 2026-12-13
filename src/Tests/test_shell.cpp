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
