#pragma once

// The Win32 client's settings (HKCU\Software\PUDForge) brought into the settings file, once: on the first run of this
// program on Windows, when there is no settings file yet. Window-free and registry-free: the app reads the values
// (read-only, win32_import.cpp) and hands them here as a list; what each becomes is decided here, so it has tests
// (Tests/test_cli.cpp).
//
// What the Win32 client wrote, and where it goes:
//   Software\PUDForge          GamePath (text)              Game/Path
//   Software\PUDForge\Recent   File0 .. File9 (text)        Recent (newest first, as File0 is)
//   Software\PUDForge\Settings every Editor::SavedOptions   Editor/<name>
//                              HdArtTilePx                  View/RemasteredArt (the new program's one size, or 0)
//                              UnitArt, VaryFacing,         View/UnitArt, View/VaryFacing,
//                              UnitSounds, Water            View/UnitSounds, View/AnimateWater
//                              ShowToolbar, ShowStatus      View/Bars (one switch for both: shown if either was)
//                              CheckUpdates (earlier        Update/Check
//                              releases)
//                              Placement (WINDOWPLACEMENT)  Window/X, Window/Y, Window/Width, Window/Height,
//                                                           Window/Maximized
// Not brought over, because the new program has nothing they mean: the two docks' sides and widths, ShowDocks,
// ShowMinimap and the palette column counts (the panels are a DockLayout now, and a palette has a scale, not a count),
// SetupSeen (the first-run setup asks its own question), and from earlier releases AllowEdge (a retired option) and
// LastUpdateCheck (a time the new check does not keep that way).

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "settings.h"

namespace pfe {

// One registry value as read: `key` is the subkey under Software\PUDForge ("" for the key itself, "Recent",
// "Settings"), `name` the value's name.
struct Win32Value {
    enum class Kind { Number, Text, Bytes };
    std::string key, name;
    Kind kind = Kind::Number;
    uint32_t number = 0;          // REG_DWORD
    std::string text;             // REG_SZ, as UTF-8
    std::vector<uint8_t> bytes;   // REG_BINARY
};

// The settings the values become, in the order above. Values of the wrong kind and names nothing reads are left out;
// an empty list for no values.
std::vector<std::pair<std::string, Settings::Value>> win32SettingsImport(const std::vector<Win32Value>& values);

}  // namespace pfe
