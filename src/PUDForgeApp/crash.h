#pragma once
// Crash reports (StarDraft's SVC-29 to SVC-37 and SVC-100; its apps/common/crash_win32.cpp and crash_posix.cpp): a
// crash writes report.txt into <the settings folder>/crashes/<time>/ (the version, the system, where it crashed, the
// stack, the open map's name, the last log lines; the user's folder made "~"), and the next start asks whether to send
// it, with a note, through Report an Issue's channel. The text and the folders are pfe's (crash_report.h, tested).

#include <string>

namespace pfapp {

// Catches what ends the program: the system's crash (an access violation, a stack overflow...), and the C and C++
// libraries' own errors (abort, terminate, a pure virtual call, an invalid parameter). `folder` empty: the settings
// folder's crashes/.
void installCrashHandler(const std::string& folder = {});

// --crash-test [<folder>]: crashes on purpose after the handler is in, so the report can be checked without a window.
[[noreturn]] void crashTest();

// At the start: a report that was not sent yet is asked about (Send, Always Send, Do Not Send), with a text box for
// what the user did. With Always Send chosen before, it is sent without the question.
void askAboutCrashes();

// Report an Issue's channel (help_dialogs.cpp): posts an issue; true and its address in `url` when it was filed, else
// why not in `why`.
bool sendReport(const std::string& summary, const std::string& log, std::wstring& url, std::wstring& why);

}  // namespace pfapp
