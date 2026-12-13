#pragma once

// RuneFoundry's own settings.json, read for the one-time import of docs/MOD_PROJECTS.md 3.9 and never written or
// deleted, as win32_settings.* reads the Win32 client's registry. What the import takes from it is phase 5's.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace pfe::mods {

// %APPDATA%\RuneFoundry\settings.json (or RuneFoundryStudio\, its earlier name).
struct RfSettings {
    std::string gameRoot;
    std::string lastProject;
    std::vector<std::string> recentProjects;  // newest first
    int launchMethod = 0;                     // 0 Battle.net, 1 the executable directly
    int ticksPerSecond = 52;
    std::string campaignLocale;               // "Strings/enUS.json"
    std::string mapEditor;
    int lastAiScript = 0;                     // -1: the shared routine
    std::string theme = "system";
    std::string campaignRulesConsent;         // "allow", "skip" or empty; PUDForge asks again (3.10), so it is not taken

    // As RuneFoundry read it: a file that does not read gives the defaults.
    static bool fromJson(std::string_view text, RfSettings& out);
};

// The settings file RuneFoundry would read under `appData` (%APPDATA%), or empty when it has none.
std::filesystem::path findRfSettings(const std::filesystem::path& appData);
bool loadRfSettings(const std::filesystem::path& appData, RfSettings& out);

}  // namespace pfe::mods
