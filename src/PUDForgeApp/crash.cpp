// The crash handler and the question at the next start (crash.h). The handler is StarDraft's (apps/common/crash_win32.cpp,
// crash_posix.cpp) without the minidump: report.txt alone goes to a public issue, and a dump holds memory nobody read.

#include "crash.h"

#include <SDL3/SDL.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "app.h"
#include "crash_report.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "text.h"
#include "text_field.h"
#include "version.h"
#include "ui_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#else
#include <dlfcn.h>
#include <signal.h>
#include <sys/utsname.h>
#include <unistd.h>
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define PF_HAS_BACKTRACE 1
#endif
#endif

namespace fs = std::filesystem;

namespace pfapp {
namespace kit = ui::kit;

namespace {

// Made when the handler goes in: little is safe to work out after a crash.
fs::path gFolder;
std::string gHome, gVersion, gSystem;

fs::path crashFolder() { return pathOf(dataDir()) / "crashes"; }

std::string systemName() {
#ifdef _WIN32
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    RTL_OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (auto f = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) f(&v);
    return "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." + std::to_string(v.dwBuildNumber);
#else
    utsname u{};
    if (uname(&u) == 0) return std::string(u.sysname) + " " + u.release + " " + u.machine;
    return "Unix";
#endif
}

// The facts the program knows: the map in front (its name, not its path) and the last lines of the log.
void addProgramFacts(pfe::CrashFacts& f) {
    f.version = gVersion;
    f.system = gSystem;
    App* a = appIfAny();
    if (!a) return;
    if (a->doc()) f.map = a->doc()->name;
    const auto& lines = a->logLines();
    const size_t from = lines.size() > 40 ? lines.size() - 40 : 0;
    for (size_t i = from; i < lines.size(); ++i) f.log.push_back((lines[i].level > 0 ? "! " : "  ") + narrow(lines[i].text));
}

std::string stampNow() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    return pfe::crashFolderName(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
}

void writeReport(pfe::CrashFacts& f) {
    std::error_code ec;
    fs::create_directories(gFolder, ec);
    fs::path dir = gFolder / stampNow();
    for (int n = 2; !fs::create_directory(dir, ec) && n < 100; ++n) dir = gFolder / (stampNow() + "-" + std::to_string(n));  // (two in a second)
    std::ofstream(dir / "report.txt", std::ios::binary) << pfe::crashReportText(f, gHome);
    std::fprintf(stderr, "PUDForge: crash report written to %s\n", utf8Of(dir / "report.txt").c_str());
}

#ifdef _WIN32

const char* exceptionName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case 0xE06D7363: return "C++ exception";
    case 0xE5D0000A: return "abort";
    case 0xE5D0000B: return "C++ exception not caught (terminate)";
    case 0xE5D0000C: return "pure virtual call";
    case 0xE5D0000D: return "invalid parameter to the C library";
    default: return "exception";
    }
}

// "PUDForge.exe+0x1A2B3C" for an address.
std::string where(DWORD64 address) {
    HMODULE m = nullptr;
    char b[64];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(address), &m) || !m) {
        std::snprintf(b, sizeof b, "0x%llX", static_cast<unsigned long long>(address));
        return b;
    }
    wchar_t name[MAX_PATH];
    GetModuleFileNameW(m, name, MAX_PATH);
    std::snprintf(b, sizeof b, "+0x%llX", static_cast<unsigned long long>(address - reinterpret_cast<DWORD64>(m)));
    return utf8Of(fs::path(name).filename()) + b;
}

void writeCrash(EXCEPTION_POINTERS* ep, HANDLE thread) {
    pfe::CrashFacts f;
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    char line[256];
    std::snprintf(line, sizeof line, "Exception 0x%08lX (%s) at %s", code, exceptionName(code),
                  where(reinterpret_cast<DWORD64>(ep->ExceptionRecord->ExceptionAddress)).c_str());
    f.exception = line;
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
        const ULONG_PTR kind = ep->ExceptionRecord->ExceptionInformation[0], addr = ep->ExceptionRecord->ExceptionInformation[1];
        std::snprintf(line, sizeof line, ", %s 0x%llX", kind == 0 ? "reading" : kind == 1 ? "writing" : "running", static_cast<unsigned long long>(addr));
        f.exception += line;  // (crashTitle leaves it out: it differs each time)
    }
    // The stack, walked from the crash's own context.
    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 sf{};
    sf.AddrPC.Offset = ctx.Rip, sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Offset = ctx.Rbp, sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Offset = ctx.Rsp, sf.AddrStack.Mode = AddrModeFlat;
    HANDLE proc = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    const bool syms = SymInitialize(proc, nullptr, TRUE);
    for (int i = 0; i < 48; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, thread, &sf, &ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            !sf.AddrPC.Offset)
            break;
        std::string s = where(sf.AddrPC.Offset);
        alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO), sym->MaxNameLen = 255;
        DWORD64 off = 0;
        if (syms && SymFromAddr(proc, sf.AddrPC.Offset, &off, sym)) s += std::string("  ") + sym->Name;
        f.stack.push_back(s);
    }
    addProgramFacts(f);
    writeReport(f);
}

struct CrashJob {
    EXCEPTION_POINTERS* ep;
    DWORD threadId;
};
DWORD WINAPI crashWork(void* p) {
    const CrashJob& job = *static_cast<const CrashJob*>(p);
    HANDLE thread = OpenThread(THREAD_ALL_ACCESS, FALSE, job.threadId);
    writeCrash(job.ep, thread ? thread : GetCurrentThread());
    if (thread) CloseHandle(thread);
    return 0;
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* ep) {
    static LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_EXECUTE_HANDLER;
    // A thread with a stack of its own writes the report (after a stack overflow the crashed thread has too little
    // left). A crash inside the heap can leave its lock taken, and the report would wait for it forever: after 60 s
    // the program ends without it.
    CrashJob job{ep, GetCurrentThreadId()};
    if (HANDLE worker = CreateThread(nullptr, 1u << 20, crashWork, &job, 0, nullptr)) {
        if (WaitForSingleObject(worker, 60000) == WAIT_TIMEOUT) TerminateProcess(GetCurrentProcess(), ep->ExceptionRecord->ExceptionCode);
        CloseHandle(worker);
    } else {
        writeCrash(ep, GetCurrentThread());
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

// Errors the C library and C++ report in their own ways, made into exceptions so onCrash writes them down too.
void raiseCode(DWORD code) { RaiseException(code, EXCEPTION_NONCONTINUABLE, 0, nullptr); }

void installSystemHandler() {
    ULONG guarantee = 64 * 1024;  // (the stack the handler has after a stack overflow, to start the report's thread)
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(onCrash);
    std::set_terminate([] { raiseCode(0xE5D0000B); });
    _set_purecall_handler([] { raiseCode(0xE5D0000C); });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { raiseCode(0xE5D0000D); });
    signal(SIGABRT, [](int) { raiseCode(0xE5D0000A); });
#ifdef _MSC_VER  // (MinGW's runtime libraries don't export it, and its abort() shows no dialog to turn off)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
}

#else

volatile sig_atomic_t gTerminate = 0, gOnce = 0;

const char* signalName(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV (segmentation fault)";
    case SIGBUS: return "SIGBUS (bus error)";
    case SIGILL: return "SIGILL (illegal instruction)";
    case SIGFPE: return "SIGFPE (arithmetic error)";
    case SIGABRT: return gTerminate ? "SIGABRT (C++ exception not caught: terminate)" : "SIGABRT (abort)";
    case SIGTRAP: return "SIGTRAP (trap)";
    default: return "signal";
    }
}

std::string where(const void* address) {
    char b[64];
    Dl_info info{};
    if (address && dladdr(address, &info) && info.dli_fname && info.dli_fbase) {
        std::snprintf(b, sizeof b, "+0x%llX",
                      static_cast<unsigned long long>(static_cast<const char*>(address) - static_cast<const char*>(info.dli_fbase)));
        std::string r = fs::path(info.dli_fname).filename().string() + b;
        if (info.dli_sname) r += std::string("  ") + info.dli_sname;
        return r;
    }
    std::snprintf(b, sizeof b, "0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(address)));
    return b;
}

void onSignal(int sig, siginfo_t* info, void*) {
    if (!gOnce) {
        gOnce = 1;
        alarm(60);  // (a crash inside the heap can make the report wait for a lock forever)
        pfe::CrashFacts f;
        f.exception = std::string("Exception ") + signalName(sig);
        if ((sig == SIGSEGV || sig == SIGBUS) && info) {
            char line[64];
            std::snprintf(line, sizeof line, ", reading or writing 0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info->si_addr)));
            f.exception += line;
        }
#ifdef PF_HAS_BACKTRACE
        void* frames[48];
        const int n = backtrace(frames, 48);
        for (int i = 0; i < n; ++i) f.stack.push_back(where(frames[i]));
#endif
        addProgramFacts(f);
        writeReport(f);
    }
    // The program ends with the signal, as without the handler (the system's own crash report, the exit status).
    signal(sig, SIG_DFL);
    raise(sig);
}

void installSystemHandler() {
#ifdef PF_HAS_BACKTRACE
    void* first[2];
    backtrace(first, 2);  // (loads its library now, not in the handler)
#endif
    static char altStack[256 * 1024];  // (a stack overflow leaves the handler none of its own)
    stack_t ss{};
    ss.ss_sp = altStack, ss.ss_size = sizeof altStack;
    sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_sigaction = onSignal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(sig, &sa, nullptr);
    std::set_terminate([] {
        gTerminate = 1;
        std::abort();
    });
}

#endif

std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), {});
}

// Sends one report with the note; marks it sent. False: it stays for the next start.
bool sendOne(const fs::path& dir, const std::string& note, std::wstring& why) {
    const pfe::CrashIssue issue = pfe::crashIssue(readAll(dir / "report.txt"), note);
    std::wstring url;
    if (!sendReport(issue.summary, issue.log, url, why)) return false;
    pfe::markCrashReport(dir, "sent");
    app().log(L"Crash report sent: " + url);
    return true;
}

}  // namespace

void installCrashHandler(const std::string& folder) {
    gFolder = folder.empty() ? crashFolder() : pathOf(folder);
    const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
    gHome = home ? home : "";
    gVersion = std::string(PF_APP_VERSION_STR) + " (core " + pf_version() + ")";
    gSystem = systemName();
    installSystemHandler();
}

void crashTest() {
    app().log(L"--crash-test: crashing on purpose");
    volatile int* nothing = nullptr;
    *nothing = 1;
    std::abort();  // (not reached)
}

void askAboutCrashes() {
    const fs::path folder = crashFolder();
    pfe::deleteOldCrashReports(folder, 30);
    const std::vector<fs::path> unsent = pfe::unsentCrashReports(folder);
    if (unsent.empty()) return;
    const bool always = app().text("Crash/Send") == "always";
    std::string note;
    if (!always) {
        kit::Label head(pfe::tr(L"PUDForge closed unexpectedly. Send a report?"));
        kit::Label body(pfe::tr(L"The report says where PUDForge stopped, its version, your system, the name of the map in front and the last "
                        L"lines of the message log. It is published to the PUDForge issue list, with your user folder left out."),
                        kit::LabelTone::Dim);
        body.setWrap(true);
        kit::Label ask(pfe::tr(L"What did you do before the crash? (optional)"));
        kit::TextField text;
        text.setMultiline(true);
        text.setWrap(true);
        Pane pane;
        for (draw::View* v : std::initializer_list<draw::View*>{&head, &body, &ask, &text}) pane.add(*v, {});
        pane.place = [&](Pane& p) {
            const int w = p.width(), lh = kit::px(22);
            head.setFrame({0, 0, w, lh});
            body.setFrame({0, lh + kit::px(6), w, lh + kit::px(52)});
            ask.setFrame({0, kit::px(84), w, kit::px(84) + lh});
            text.setFrame({0, kit::px(84) + lh + kit::px(4), w, p.height()});
        };
        kit::Dialog d;
        d.setContent(pane);
        enum { kNo = 0, kSend = 1, kAlways = 2 };
        d.setButtons({{pfe::tr(L"Do not send"), kNo, false, true, true}, {pfe::tr(L"Always send"), kAlways}, {pfe::tr(L"Send"), kSend, true}});
        const int r = runDialog(d, L"PUDForge", kit::px(480), kit::px(220));
        if (r != kSend && r != kAlways) {
            for (const fs::path& dir : unsent) pfe::markCrashReport(dir, "not sent: the user said no");
            return;
        }
        if (r == kAlways) app().setText("Crash/Send", "always");
        note = narrow(text.text());
    }
    // The note is about the newest crash; the older ones go without it.
    std::wstring why;
    for (size_t i = 0; i < unsent.size(); ++i)
        if (!sendOne(unsent[i], i == 0 ? note : std::string(), why)) {
            app().status(pfe::tr(L"The crash report was not sent: ") + why + pfe::tr(L" PUDForge will offer it again at the next start."), 1);
            return;
        }
    app().status(unsent.size() == 1 ? pfe::tr(L"Crash report sent. Thank you.") : pfe::tr(L"Crash reports sent. Thank you."));
}

}  // namespace pfapp
