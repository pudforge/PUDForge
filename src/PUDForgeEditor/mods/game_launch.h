#pragma once

// What starting Warcraft II Remastered needs to know, window-free (RuneFoundry's GameLauncher, LaunchTargets and
// RunAsAdmin). The starting itself is the program's (PUDForgeApp/mods/game_launch_win.cpp); this is what it decides
// with, so the tests can reach it.
//
// Measured by RuneFoundry on a real install: a native launch is `"...\Warcraft II.exe" -uid w2r` under
// `Battle.net.exe --from-launcher`. Without -uid the game loads and then says "Lost connection to Battle.net". The
// game is asked of the client with `Battle.net.exe --exec="launch W2R"` (upper case: "launch w2r" is accepted and
// ignored), with the client already running: from cold, the bootstrapper swallows the argument.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pfe::mods {

struct GameFolder;

// Blizzard's product code for Warcraft II Remastered (.product.db and the uninstall entry).
constexpr const char* kProductCode = "w2r";

enum class LaunchMethod {
    BattleNet,  // the client starts the game, exactly as its Play button does
    Direct,     // the executable with the client's own arguments: an escape hatch
};

// Something Play can start: the game's front end (no scenario) or one mission.
struct LaunchTarget {
    std::string label;
    std::string scenario;  // "human01"; empty: the main menu
};
// The main menu, then the four campaigns' fourteen missions each.
std::vector<LaunchTarget> launchTargets();

// The executable's arguments: "-uid w2r", and "title tigerlily <scenario>" to skip the menus and open a mission. Only
// a direct start can carry a scenario (through Battle.net the client writes the command line), so a chosen mission
// starts the executable directly whatever the method.
std::string launchArguments(const std::string& scenario);

// False with what is missing when the game cannot be started from this folder at all.
bool checkLaunchable(const GameFolder& game, std::string& error);

// Battle.net.exe from its registered protocol handler, then the usual folders; "Battle.net Launcher.exe" beside it,
// the bootstrapper that brings the client up (starting Battle.net.exe itself is not the same).
std::optional<std::filesystem::path> findBattleNet();
std::optional<std::filesystem::path> findBattleNetLauncher();

// "Run this program as an administrator" (the Compatibility tab). PUDForge runs as the desktop user, and Windows does
// not let an ordinary program read an elevated one: with the box ticked on the game or on the client that starts it,
// the files still apply but the game's rules cannot be watched, and asking the client to start the game can stall.
// The setting is invisible from inside the program, so it is looked up where the tab keeps it (HKCU, and HKLM for
// "Change settings for all users", AppCompatFlags\Layers) and named.
//
// Whether a Layers value turns elevation on: flags apart by spaces, maybe led by "~" or "$" ("~ RUNASADMIN HIGHDPIAWARE").
bool requestsElevation(std::string_view layers);
// The programs among `exes` that are set to run as administrator.
std::vector<std::filesystem::path> flaggedRunAsAdmin(const std::vector<std::filesystem::path>& exes);
// The game and the Battle.net programs, wherever they are.
std::vector<std::filesystem::path> flaggedRunAsAdmin(const GameFolder& game);

}  // namespace pfe::mods
