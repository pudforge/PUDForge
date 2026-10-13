// Crash reports.
//
// The crashed process does as little as it can: it writes report.txt into a
// folder of its own under %LOCALAPPDATA%\PUDForge\crashes and says what
// happened. Sending waits for the next start, for two reasons. A process that
// has just faulted is a poor place to open a network connection from. And the
// report becomes a public issue, so the person should see it before it goes -
// which needs a window, and a working one.
//
// It goes through SendReport, the same Worker as Report an Issue, so nothing
// secret is compiled in for this either. The stack is module+offset: the exe
// carries no symbols, and an offset together with the version is enough to find
// the line in that release's build.

#include "Crash.hpp"

#include <windows.h>
#include <commctrl.h>
#include <dbghelp.h>
#include <shlobj.h>

#include <csignal>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "Log.hpp"
#include "Report.hpp"
#include "Strings.hpp"
#include "strings.h"
#include "version.h"

namespace pfwin {
namespace {

namespace fs = std::filesystem;

// Codes for the failures that are not exceptions until we make them so.
// Customer bit set (0xE...), so they cannot be mistaken for a system code.
constexpr DWORD kCodeAbort = 0xE0504601;
constexpr DWORD kCodeTerminate = 0xE0504602;
constexpr DWORD kCodePureCall = 0xE0504603;
constexpr DWORD kCodeInvalidParameter = 0xE0504604;

// A report older than this is not worth offering: the bug in it has had a
// month of releases to be fixed or reported by somebody else.
constexpr auto kOldest = std::chrono::hours(24 * 30);

// Read at install, not at the crash: loading a string from a process that has
// just faulted is one more thing that can fault.
fs::path g_folder;
std::wstring g_stopped;
// A deliberate crash proves the report gets written; it does not need to say
// so to whoever is at the keyboard.
bool g_quiet = false;

fs::path CrashFolder() {
  wchar_t* base = nullptr;
  fs::path out;
  if (SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base) == S_OK) {
    out = fs::path(base) / L"PUDForge" / L"crashes";
  }
  CoTaskMemFree(base);
  return out;
}

std::string Utf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()),
                                    nullptr, 0, nullptr, nullptr);
  std::string out(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), n,
                      nullptr, nullptr);
  return out;
}

std::wstring Wide(const std::string& text) {
  if (text.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()),
                                    nullptr, 0);
  std::wstring out(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), n);
  return out;
}

const char* ExceptionName(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case 0xE06D7363: return "C++ exception";
    case kCodeAbort: return "abort";
    case kCodeTerminate: return "C++ exception not caught";
    case kCodePureCall: return "pure virtual call";
    case kCodeInvalidParameter: return "invalid parameter to the C library";
    default: return "exception";
  }
}

/// "PUDForge.exe+0x1A2B3C": the module and the offset into it, which is the
/// same in every run of one build, where the address is not.
std::string Where(DWORD64 address) {
  HMODULE module = nullptr;
  char out[MAX_PATH + 32];
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(address), &module) ||
      !module) {
    std::snprintf(out, sizeof(out), "0x%llX", static_cast<unsigned long long>(address));
    return out;
  }
  wchar_t path[MAX_PATH] = L"";
  GetModuleFileNameW(module, path, MAX_PATH);
  std::snprintf(out, sizeof(out), "%s+0x%llX",
                Utf8(fs::path(path).filename().wstring()).c_str(),
                static_cast<unsigned long long>(address - reinterpret_cast<DWORD64>(module)));
  return out;
}

std::string WindowsVersion() {
  // RtlGetVersion rather than GetVersionEx, which answers whatever the
  // manifest claims to support rather than what is running.
  using Fn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  RTL_OSVERSIONINFOW v = {sizeof(v)};
  if (auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(
          GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) {
    fn(&v);
  }
  return "Windows " + std::to_string(v.dwMajorVersion) + "." +
         std::to_string(v.dwMinorVersion) + "." + std::to_string(v.dwBuildNumber);
}

/// The first line that is about the crash, and so the issue's title. The same
/// fault in the same build gives the same title, so duplicates sort together.
std::string Headline(DWORD code, DWORD64 at) {
  char line[256];
  std::snprintf(line, sizeof(line), "Crash in %s: %s (0x%08lX) at %s",
                PF_APP_VERSION_STR, ExceptionName(code), static_cast<unsigned long>(code),
                Where(at).c_str());
  return line;
}

LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
  // Once: a fault inside this handler must not write a second report over
  // the first, or loop.
  static LONG entered = 0;
  if (InterlockedExchange(&entered, 1)) return EXCEPTION_EXECUTE_HANDLER;
  if (g_folder.empty()) return EXCEPTION_CONTINUE_SEARCH;

  SYSTEMTIME now;
  GetLocalTime(&now);
  char stamp[32];
  std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d", now.wYear,
                now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
  std::error_code ec;
  const fs::path dir = g_folder / stamp;
  fs::create_directories(dir, ec);

  const DWORD code = info->ExceptionRecord->ExceptionCode;
  const DWORD64 at = reinterpret_cast<DWORD64>(info->ExceptionRecord->ExceptionAddress);
  std::string report = Headline(code, at) + "\n";
  report += std::string("PUDForge ") + PF_APP_VERSION_STR + ", " + WindowsVersion() + "\n";
  if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
    const ULONG_PTR kind = info->ExceptionRecord->ExceptionInformation[0];
    char line[96];
    std::snprintf(line, sizeof(line), "While %s 0x%llX\n",
                  kind == 0 ? "reading" : kind == 1 ? "writing" : "running",
                  static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[1]));
    report += line;
  }

#if defined(_M_X64) || defined(__x86_64__)
  // Walked from the fault's own context, not from here, which would put this
  // handler at the top of every report.
  report += "\nStack:\n";
  CONTEXT context = *info->ContextRecord;
  STACKFRAME64 frame = {};
  frame.AddrPC.Offset = context.Rip;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = context.Rbp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = context.Rsp;
  frame.AddrStack.Mode = AddrModeFlat;
  HANDLE process = GetCurrentProcess();
  SymInitialize(process, nullptr, TRUE);
  for (int i = 0; i < 48; i++) {
    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame,
                     &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64,
                     nullptr) ||
        !frame.AddrPC.Offset) {
      break;
    }
    report += "  " + Where(frame.AddrPC.Offset) + "\n";
  }
#endif

  // The crashed run's own log, its last lines: what the person was doing is
  // the half of a crash a stack cannot say.
  std::wstring log = Log::The().AsText();
  if (log.size() > 6000) log = log.substr(log.size() - 6000);
  if (!log.empty()) report += "\nLog:\n" + Utf8(log);

  std::ofstream(dir / L"report.txt", std::ios::binary) << report;

  if (!g_quiet) {
    MessageBoxW(nullptr, g_stopped.c_str(), L"PUDForge", MB_OK | MB_ICONERROR | MB_TOPMOST);
  }
  return EXCEPTION_EXECUTE_HANDLER;
}

void Raise(DWORD code) { RaiseException(code, EXCEPTION_NONCONTINUABLE, 0, nullptr); }

struct Pending {
  fs::path dir;
  std::string report;
};

/// Reports not yet sent or declined; old ones are deleted on the way.
std::vector<Pending> FindPending() {
  std::vector<Pending> out;
  std::error_code ec;
  const fs::path root = CrashFolder();
  if (root.empty() || !fs::exists(root, ec)) return out;
  const auto oldest = fs::file_time_type::clock::now() - kOldest;
  for (const auto& entry : fs::directory_iterator(root, ec)) {
    const fs::path dir = entry.path();
    if (fs::last_write_time(dir, ec) < oldest) {
      fs::remove_all(dir, ec);
      continue;
    }
    if (fs::exists(dir / L"done", ec)) continue;
    std::ifstream in(dir / L"report.txt", std::ios::binary);
    std::string report((std::istreambuf_iterator<char>(in)), {});
    if (!report.empty()) out.push_back({dir, report});
  }
  return out;
}

void MarkDone(const fs::path& dir, const char* how) {
  std::ofstream(dir / L"done", std::ios::binary) << how;
}

}  // namespace

void InstallCrashHandler() {
  g_folder = CrashFolder();
  g_stopped = Str(IDS_CRASH_STOPPED);
  SetUnhandledExceptionFilter(OnCrash);
  std::set_terminate([] { Raise(kCodeTerminate); });
  std::signal(SIGABRT, [](int) { Raise(kCodeAbort); });
#ifdef _MSC_VER
  // The MSVC runtime ends the process on these without passing through the
  // filter above, so each is turned into an exception that does.
  _set_purecall_handler([] { Raise(kCodePureCall); });
  _set_invalid_parameter_handler(
      [](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) {
        Raise(kCodeInvalidParameter);
      });
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
}

std::wstring OfferCrashReports(HWND owner) {
  std::vector<Pending> pending = FindPending();
  if (pending.empty()) return {};
  // A crash that repeats on every start leaves one report a run; offering five
  // is enough to see the pattern, and the rest are the same.
  if (pending.size() > 5) {
    for (size_t i = 0; i + 5 < pending.size(); i++) MarkDone(pending[i].dir, "skipped");
    pending.erase(pending.begin(), pending.end() - 5);
  }

  // What will be sent, in full, under "Show the report".
  std::wstring shown;
  for (const auto& p : pending) shown += WithoutHome(Wide(p.report)) + L"\n";

  const std::wstring title = Str(IDS_REPORT_TITLE);
  const std::wstring main = Str(IDS_CRASH_OFFER_MAIN);
  const std::wstring content = Str(IDS_CRASH_OFFER_TEXT);
  const std::wstring details = Str(IDS_CRASH_DETAILS);
  const std::wstring send = Str(IDS_CRASH_SEND);
  const std::wstring keep = Str(IDS_CRASH_DONT_SEND);
  const TASKDIALOG_BUTTON buttons[] = {{IDYES, send.c_str()}, {IDNO, keep.c_str()}};

  TASKDIALOGCONFIG config = {};
  config.cbSize = sizeof(config);
  config.hwndParent = owner;
  config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
  config.pszWindowTitle = title.c_str();
  config.pszMainIcon = TD_WARNING_ICON;
  config.pszMainInstruction = main.c_str();
  config.pszContent = content.c_str();
  config.pszExpandedInformation = shown.c_str();
  config.pszCollapsedControlText = details.c_str();
  config.cButtons = UINT(std::size(buttons));
  config.pButtons = buttons;
  config.nDefaultButton = IDYES;

  int picked = IDNO;
  if (FAILED(TaskDialogIndirect(&config, &picked, nullptr, nullptr))) return {};
  if (picked == IDNO) {
    // Declined is an answer, kept: asking about the same crash every start
    // would turn a refusal into a nag.
    for (const auto& p : pending) MarkDone(p.dir, "declined");
    return {};
  }
  // Closed without an answer: asked again next time.
  if (picked != IDYES) return {};

  HCURSOR was = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
  bool all_sent = true;
  for (const auto& p : pending) {
    const std::string headline = p.report.substr(0, p.report.find('\n'));
    std::wstring answer;
    if (SendReport(Wide(headline), Wide(p.report), answer)) {
      MarkDone(p.dir, "sent");
    } else {
      // Left in place, so the next start offers it again.
      all_sent = false;
    }
  }
  SetCursor(was);
  return Str(all_sent ? IDS_CRASH_SENT : IDS_CRASH_NOT_SENT);
}

bool WantsTestCrash(int argc, wchar_t** argv) {
  for (int i = 1; i < argc; i++) {
    if (_wcsicmp(argv[i], L"--test-crash") == 0) return true;
  }
  return false;
}

void TestCrash() {
  g_quiet = true;
  volatile int* nowhere = nullptr;
  *nowhere = 1;
  ExitProcess(3);   // not reached; here so the compiler believes [[noreturn]]
}

}  // namespace pfwin
