#pragma once

// The recent maps (StarDraft's SHL-28, SHL-37, SHL-67): the list in the settings, newest first, as the File menu
// numbers it and as the start page sorts it. Window-free, so the rules have tests (Tests/test_shell.cpp).

#include <cstddef>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace pfe {

// The most the list keeps; the File menu shows all of them.
constexpr size_t kRecentMax = 10;

// Two paths name the same file: equal with either separator, and on Windows in any case.
bool samePath(const std::string& a, const std::string& b);

// `path` first, once (an earlier entry of the same file goes), the list cut at `max`.
std::vector<std::string> recentAdded(std::vector<std::string> list, const std::string& path, size_t max = kRecentMax);
// A palette's recent picks (StarDraft's palette "Recent" row): `item` first, once, the list cut at `max` (8 units a map).
constexpr size_t kRecentPicksMax = 8;
std::vector<int> recentPicked(std::vector<int> list, int item, size_t max = kRecentPicksMax);
// The list without `path` (any entry of the same file).
std::vector<std::string> recentRemoved(std::vector<std::string> list, const std::string& path);

// The File menu's label of entry `index` (from 0): "1  name.pud" to "9  name.pud", then "10  name.pud".
std::string recentMenuLabel(size_t index, const std::string& path);
// The message when a recent entry's file is not there any more (SHL-28).
std::string recentGoneMessage(const std::string& path);

// A row of the start page's Recent list.
struct RecentRow {
    std::string path;
    std::string name;    // the file's name
    std::string folder;  // the folder it is in
    bool found = false;
    std::time_t saved = 0;  // when the file was last written (0: not found)
};
// The start page's order: the files that are there by the time they were saved, newest first (equal times: the list's
// order), then the ones that are not ("Not found"), in the list's order. `stat` says whether a file is there and when it
// was saved.
std::vector<RecentRow> recentRows(const std::vector<std::string>& list, const std::function<bool(const std::string&, std::time_t&)>& stat);

// "2026-12-13 14:05" for a time (the computer's time zone); "" for 0.
std::string recentDate(std::time_t t);

// The file's name and its folder, for either separator.
std::string fileNameOf(const std::string& path);
std::string folderOf(const std::string& path);

}  // namespace pfe
