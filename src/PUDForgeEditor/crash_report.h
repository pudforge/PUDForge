#pragma once

// Crash reports, the window-free part (StarDraft's SVC-29 to SVC-37 and SVC-100, apps/common/crash_report.*): the
// report's text, the folders the reports are kept in, and what goes to the issue list. The handler that catches the
// crash is the program's (PUDForgeApp/crash.cpp); the send is Help > Report an Issue's.
//
// A report is <crashes>/<time>/report.txt. A folder with a "sent" file is done: sent, or refused (the file says which).

#include <filesystem>
#include <string>
#include <vector>

namespace pfe {

// The text with the user's own folder made "~" and the account's name "<user>" elsewhere (D:\Name\maps), so a report
// on the public issue list names no one. `home`: the user's folder, with either separator, in any case.
std::string withoutUserFolder(const std::string& text, const std::string& home);

// What a report says, in its order; report.txt is crashReportText of these.
struct CrashFacts {
    std::string version;    // "0.2.14 (core 0.1.80)"
    std::string system;     // "Windows 10.0.26200"
    std::string exception;  // "Exception 0xC0000005 (access violation) at PUDForge.exe+0x1A2B, reading 0x0"
    std::string map;        // the active map's name (no path); empty: none open
    std::vector<std::string> stack;  // "PUDForge.exe+0x1A2B  pfapp::App::run"
    std::vector<std::string> log;    // the last lines of the log, oldest first
};
// report.txt: the facts, with `home` taken out of every line (withoutUserFolder).
std::string crashReportText(const CrashFacts& facts, const std::string& home);

// The report's issue title: where it crashed, without the address it read (that differs each time), so the same
// crash has the same title.
std::string crashTitle(const std::string& report);

// What goes to the issue list for a report and the user's note (the text as typed: not changed). `summary` is the
// issue's title; `log` the note, quoted, then the report.
struct CrashIssue {
    std::string summary;
    std::string log;
};
CrashIssue crashIssue(const std::string& report, const std::string& note);

// The report folders under `folder` that are not done, newest first.
std::vector<std::filesystem::path> unsentCrashReports(const std::filesystem::path& folder);
// Marks a report folder done, with the reason ("sent", "not sent: the user said no").
void markCrashReport(const std::filesystem::path& dir, const std::string& reason);
// Deletes the report folders older than `days` (done or not).
void deleteOldCrashReports(const std::filesystem::path& folder, int days = 30);
// "20261213-140502": a report folder's name for a time.
std::string crashFolderName(int year, int month, int day, int hour, int minute, int second);

}  // namespace pfe
