// The running game as a GameProcess (PUDForgeEditor/mods/game_memory.h): the one real process the watcher reads and,
// through MemoryWrites only, writes (docs/MOD_PROJECTS.md 3.10; RuneFoundry's GameMemory). A read handle is held for
// the session; a write opens a handle with write rights for that one write and closes it, so nothing holds the game
// open for writing between the rare moments it is written. Not on other systems: the game is Windows-only.

#include <iterator>
#include <memory>
#include <string>

#include "mods/game_memory.h"
#include "mods/mods_app.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")
#endif
#endif

namespace pfapp {
namespace mods = pfe::mods;

#ifdef _WIN32
namespace {

constexpr uint32_t kLinkedBase = 0x00400000;  // where the executable was linked (PreferredBase)

class WinGameProcess : public mods::GameProcess {
public:
    WinGameProcess(DWORD pid, HANDLE read, int64_t slide) : pid_(pid), read_(read), slide_(slide) {}
    ~WinGameProcess() override { CloseHandle(read_); }

    bool read(uint32_t address, void* out, size_t size) override { return readAbsolute(uint64_t(int64_t(address) + slide_), out, size); }

    bool readAbsolute(uint64_t address, void* out, size_t size) override {
        SIZE_T got = 0;
        return address && ReadProcessMemory(read_, reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(address)), out, size, &got) && got == size;
    }

    bool write(uint32_t address, const void* data, size_t size) override {
        HANDLE h = OpenProcess(PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, pid_);
        if (!h) return false;
        SIZE_T put = 0;
        const bool ok = WriteProcessMemory(h, reinterpret_cast<LPVOID>(static_cast<uintptr_t>(int64_t(address) + slide_)), data, size, &put) && put == size;
        CloseHandle(h);
        return ok;
    }

    int64_t slide() const override { return slide_; }

    bool running() override {
        DWORD code = 0;
        return GetExitCodeProcess(read_, &code) && code == STILL_ACTIVE;
    }

private:
    DWORD pid_;
    HANDLE read_;
    int64_t slide_;
};

int64_t fileTimeToUnixMs(const FILETIME& ft) {
    const uint64_t t = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return int64_t(t / 10000) - 11644473600000LL;  // 100 ns since 1601 -> ms since 1970
}

DWORD findGame() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    DWORD pid = 0;
    for (BOOL more = Process32FirstW(snap, &e); more && !pid; more = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, L"Warcraft II.exe") == 0) pid = e.th32ProcessID;
    CloseHandle(snap);
    return pid;
}

}  // namespace

std::unique_ptr<mods::GameProcess> openGameProcess(GameProcessInfo& info) {
    const DWORD pid = findGame();
    if (!pid) return nullptr;
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) return nullptr;
    // The main module's base: the slide is where it loaded less where it was linked.
    HMODULE module = nullptr;
    DWORD needed = 0;
    MODULEINFO mi{};
    if (!EnumProcessModules(h, &module, sizeof module, &needed) || !GetModuleInformation(h, module, &mi, sizeof mi)) {
        CloseHandle(h);
        return nullptr;
    }
    wchar_t path[MAX_PATH * 2] = {};
    DWORD n = DWORD(std::size(path));
    if (QueryFullProcessImageNameW(h, 0, path, &n)) info.executable = std::filesystem::path(path);
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(h, &created, &exited, &kernel, &user)) info.startedUtcMs = fileTimeToUnixMs(created);
    info.pid = int(pid);
    const int64_t slide = int64_t(reinterpret_cast<uintptr_t>(mi.lpBaseOfDll)) - int64_t(kLinkedBase);
    return std::make_unique<WinGameProcess>(pid, h, slide);
}

#else

std::unique_ptr<mods::GameProcess> openGameProcess(GameProcessInfo&) { return nullptr; }

#endif

}  // namespace pfapp
