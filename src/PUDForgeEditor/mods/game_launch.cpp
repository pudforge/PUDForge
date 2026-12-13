#include "mods/game_launch.h"

#include <algorithm>
#include <cstdio>

#include "mods/install_apply.h"
#include "mods/path_safety.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif
#endif

namespace fs = std::filesystem;

namespace pfe::mods {

std::vector<LaunchTarget> launchTargets() {
    static const std::pair<const char*, const char*> kCampaigns[] = {
        {"human", "Tides of Darkness, Human"},
        {"orc", "Tides of Darkness, Orc"},
        {"xhuman", "Beyond the Dark Portal, Human"},
        {"xorc", "Beyond the Dark Portal, Orc"},
    };
    std::vector<LaunchTarget> out{{"Main menu", ""}};
    for (const auto& [id, name] : kCampaigns)
        for (int mission = 1; mission <= 14; ++mission) {
            char scenario[16], label[96];
            std::snprintf(scenario, sizeof scenario, "%s%02d", id, mission);
            std::snprintf(label, sizeof label, "%s %d (%s)", name, mission, scenario);
            out.push_back({label, scenario});
        }
    return out;
}

std::string launchArguments(const std::string& scenario) {
    std::string args = std::string("-uid ") + kProductCode;
    if (!scenario.empty()) args += " title tigerlily " + scenario;
    return args;
}

bool checkLaunchable(const GameFolder& game, std::string& error) {
    std::error_code ec;
    if (fs::is_regular_file(game.executable(), ec)) return true;
    error = pathUtf8(game.executable()) + " does not exist.";
    return false;
}

bool requestsElevation(std::string_view layers) {
    size_t at = 0;
    while (at < layers.size()) {
        const size_t end = std::min(layers.find(' ', at), layers.size());
        if (equalsIgnoreCase(layers.substr(at, end - at), "RUNASADMIN")) return true;
        at = end + 1;
    }
    return false;
}

#ifdef _WIN32

namespace {

std::wstring readDefault(HKEY root, const wchar_t* sub) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &key) != ERROR_SUCCESS) return {};
    wchar_t buf[2048] = {};
    DWORD size = sizeof buf - sizeof(wchar_t), type = 0;
    const bool ok = RegQueryValueExW(key, nullptr, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS && type == REG_SZ;
    RegCloseKey(key);
    return ok ? std::wstring(buf) : std::wstring();
}

}  // namespace

std::optional<fs::path> findBattleNet() {
    // Kept as: "C:\...\Battle.net.exe" --uri="%1"
    const std::wstring command = readDefault(HKEY_CLASSES_ROOT, L"battlenet\\shell\\open\\command");
    if (!command.empty()) {
        const std::wstring exe = command[0] == L'"' ? command.substr(1, command.find(L'"', 1) - 1) : command.substr(0, command.find(L' '));
        std::error_code ec;
        if (fs::is_regular_file(exe, ec)) return fs::path(exe);
    }
    for (const wchar_t* p : {L"C:\\Program Files (x86)\\Battle.net\\Battle.net.exe", L"C:\\Program Files\\Battle.net\\Battle.net.exe"}) {
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return fs::path(p);
    }
    return std::nullopt;
}

std::vector<fs::path> flaggedRunAsAdmin(const std::vector<fs::path>& exes) {
    std::vector<fs::path> found;
    for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(hive, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers", 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;  // (a key this account may not read says nothing either way)
        for (const fs::path& exe : exes) {
            std::error_code ec;
            const fs::path full = fs::absolute(exe, ec).lexically_normal();
            wchar_t buf[512] = {};
            DWORD size = sizeof buf - sizeof(wchar_t), type = 0;
            // (value names compare without case, as the registry does)
            if (RegQueryValueExW(key, full.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) != ERROR_SUCCESS || type != REG_SZ)
                continue;
            const std::string layers = pathUtf8(fs::path(buf));
            if (requestsElevation(layers) && std::find(found.begin(), found.end(), full) == found.end()) found.push_back(full);
        }
        RegCloseKey(key);
    }
    return found;
}

#else

std::optional<fs::path> findBattleNet() { return std::nullopt; }
std::vector<fs::path> flaggedRunAsAdmin(const std::vector<fs::path>&) { return {}; }

#endif

std::optional<fs::path> findBattleNetLauncher() {
    const auto client = findBattleNet();
    if (!client) return std::nullopt;
    const fs::path launcher = client->parent_path() / "Battle.net Launcher.exe";
    std::error_code ec;
    return fs::is_regular_file(launcher, ec) ? std::optional<fs::path>(launcher) : std::nullopt;
}

std::vector<fs::path> flaggedRunAsAdmin(const GameFolder& game) {
    std::vector<fs::path> exes{game.executable()};
    if (const auto client = findBattleNet()) {
        exes.push_back(*client);
        if (const auto launcher = findBattleNetLauncher()) exes.push_back(*launcher);
    }
    return flaggedRunAsAdmin(exes);
}

}  // namespace pfe::mods
