// Crash reports: written when PUDForge stops on an error, offered at the next
// start.

#pragma once

#include <windows.h>

#include <string>

namespace pfwin {

/// Catch what would otherwise end the process without a word: an unhandled
/// exception on any thread, std::terminate, abort, a pure virtual call and the
/// C library's invalid-parameter stop. Each writes a report under
/// %LOCALAPPDATA%\PUDForge\crashes and says so. Call once, first thing.
void InstallCrashHandler();

/// Offer to send the reports earlier runs left behind, then remember the
/// answer. Asked, never automatic: the report becomes a public issue, so the
/// person sees what is in it before it goes.
/// @return a line for the status bar, empty when there was nothing to offer
std::wstring OfferCrashReports(HWND owner);

/// Whether the command line asks for a deliberate crash, which is how the path
/// above gets proved without waiting for a real one.
bool WantsTestCrash(int argc, wchar_t** argv);
[[noreturn]] void TestCrash();

}  // namespace pfwin
