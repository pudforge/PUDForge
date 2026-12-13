// Starting Warcraft II Remastered (RuneFoundry's GameLauncher). What to start and with what is window-free
// (PUDForgeEditor/mods/game_launch.*); this starts it and waits for it to be there.
//
// Through Battle.net, as its Play button does: the client must be up first (from cold, its bootstrapper swallows
// --exec), so it is started and given time to sign in before it is asked. A mission skips the menus and needs its
// arguments on the game's own command line, so it starts the executable directly.

#include <chrono>
#include <thread>

#include "app.h"
#include "mods/mods_app.h"
#include "text.h"
#include "ui_text.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#endif

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;

#ifdef _WIN32
namespace {

bool processRunning(const wchar_t* exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e)) found = _wcsicmp(e.szExeFile, exeName) == 0;
    CloseHandle(snap);
    return found;
}

// Waits up to `seconds` for a process by that name.
bool waitFor(const wchar_t* exeName, int seconds) {
    for (int k = 0; k < seconds * 2; ++k) {
        if (processRunning(exeName)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    return processRunning(exeName);
}

bool start(const fs::path& exe, const std::wstring& args, const fs::path& folder) {
    std::wstring line = L"\"" + exe.wstring() + L"\"";
    if (!args.empty()) line += L" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

}  // namespace
#endif

bool gameRunning() {
#ifdef _WIN32
    return processRunning(L"Warcraft II.exe");
#else
    return false;
#endif
}

bool launchGame(const pfe::mods::GameFolder& game, const std::string& scenario, std::string& why) {
#ifdef _WIN32
    if (runningElevated()) {
        why = narrow(pfe::tr(L"PUDForge is running as an administrator, and a game started from it cannot reach Battle.net. Start PUDForge "
                             L"normally and press Play again."));
        return false;
    }
    if (!mods::checkLaunchable(game, why)) return false;
    if (gameRunning()) {
        why = narrow(pfe::tr(L"The game is running already."));
        return false;
    }
    const auto client = mods::findBattleNet();
    if (!scenario.empty() || !client) {
        if (!start(game.executable(), widen(mods::launchArguments(scenario)), game.root)) {
            why = narrow(format(pfe::tr(L"Could not start %ls (error %lu)."), game.executable().wstring().c_str(), GetLastError()));
            return false;
        }
    } else {
        if (!processRunning(L"Battle.net.exe")) {
            const auto launcher = mods::findBattleNetLauncher();
            if (!start(launcher ? *launcher : *client, L"", (launcher ? *launcher : *client).parent_path()) || !waitFor(L"Battle.net.exe", 90)) {
                why = narrow(pfe::tr(L"Battle.net did not start. Start it, sign in and press Play again."));
                return false;
            }
            // (signed in and listening before it is asked; RuneFoundry measured this)
            std::this_thread::sleep_for(std::chrono::seconds(5));
        }
        if (!start(*client, L"--exec=\"launch W2R\"", client->parent_path())) {
            why = narrow(pfe::tr(L"Could not ask Battle.net to start the game."));
            return false;
        }
    }
    if (!waitFor(L"Warcraft II.exe", 60)) {
        why = narrow(pfe::tr(L"The game did not start within a minute. Check that Warcraft II Remastered is installed and up to date in Battle.net."));
        return false;
    }
    return true;
#else
    (void)game, (void)scenario;
    why = narrow(pfe::tr(L"Warcraft II Remastered runs on Windows only."));
    return false;
#endif
}

}  // namespace pfapp
