#pragma once

// What PUDForge takes from RuneFoundry's settings on the first run that finds them (docs/MOD_PROJECTS.md 3.9), as
// win32_settings.* takes the Win32 client's: read once, never written or deleted.
//
// Taken: the game folder (only a Remastered install, and only when PUDForge has no game folder yet), the recent
// projects (after PUDForge's own recent files), how to launch the game, the campaign's language file, the watcher's
// ticks a second and the last AI script. Not taken: the map editor (the Map workspace is the map editor now), the theme
// (PUDForge has its own), and the campaign rules' consent, which PUDForge asks again because it is a different program
// asking for the same risk (3.10).

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "mods/rf_settings.h"
#include "settings.h"

namespace pfe::mods {

// The setting that says the import ran (it runs once, whatever it found).
constexpr const char* kRfImportedSetting = "Mods/RuneFoundryImported";

// The settings to set, by name. `recent`: PUDForge's recent files now (newest first); `gameFolderSet`: PUDForge has a
// game folder; `isRemastered`: whether a folder is a Warcraft II Remastered install (one with x86/Data).
std::vector<std::pair<std::string, Settings::Value>> rfSettingsImport(const RfSettings& rf, const std::vector<std::string>& recent, bool gameFolderSet,
                                                                      const std::function<bool(const std::string&)>& isRemastered);

}  // namespace pfe::mods
