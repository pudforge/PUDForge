#pragma once
// Installing mods into the game and starting it (docs/MOD_PROJECTS.md 3.8, phase 4): the Mods window
// (mods_window.cpp), the elevated helper `--mod-apply` (mod_elevated.cpp), the game and the vault in use
// (game_install.cpp) and starting the game (game_launch_win.cpp). What is installed and how is window-free, in
// PUDForgeEditor/mods/install_apply.*; this is the program around it.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "mods/game_launch.h"
#include "mods/game_memory.h"
#include "mods/install_apply.h"
#include "mods/vault.h"

namespace pfapp {

// --- the Mods window (Game > Mods)
void showModsWindow();
// A .w2mod opened, dropped on the window or given on the command line: asks, adds it to the library and shows it.
bool offerModInstall(const std::string& utf8Path);

// --- the game and the vault (game_install.cpp)
// The Warcraft II Remastered install mods go into: the one chosen in the Mods window, else the game data's, else
// the one the vault was last used with. False with why when there is none.
bool modGame(pfe::mods::GameFolder& out, std::string& why);
// Remembers the install chosen in the Mods window.
void setModGame(const std::filesystem::path& root);
// The backup vault (%ProgramData%\RuneFoundry, as RuneFoundry keeps it). A snapshot uses PUDFORGE_MOD_VAULT, or a
// vault that does not exist, so it never reads the user's.
pfe::mods::Vault modVaultInUse();

// --- elevation (mod_elevated.cpp)
// `PUDForge --mod-apply <request.json>`: the helper's run, before SDL starts and without a window.
bool wantsModApply(int argc, char** argv);
int runModApply(int argc, char** argv);
// This program runs with an administrator's rights.
bool runningElevated();
// The apply done by the helper with Windows' permission: asks once (ERROR_CANCELLED: the user said no, and nothing
// changed). The caller holds the vault lock across it. `modId` empty: vanilla.
pfe::mods::ApplyResult applyElevated(const pfe::mods::GameFolder& game, const pfe::mods::Vault& vault, const std::string& modId);

// --- starting the game (game_launch_win.cpp)
// Starts the game and waits until its process is there (up to a minute and a half for Battle.net to come up). On a
// thread of its own: it waits. False with why.
bool launchGame(const pfe::mods::GameFolder& game, const std::string& scenario, std::string& why);
// The game's process is running.
bool gameRunning();

// --- the running game's memory (phase 7: game_process_win.cpp, game_watch.cpp, consent_dialog.cpp, save_and_test.cpp)
struct GameProcessInfo {
    int pid = 0;
    int64_t startedUtcMs = 0;
    std::filesystem::path executable;
};
// The running Warcraft II.exe, read-only but for MemoryWrites (PUDForgeEditor/mods/game_memory.h); null when it is not
// running or cannot be opened (and on other systems).
std::unique_ptr<pfe::mods::GameProcess> openGameProcess(GameProcessInfo& info);
// After a launch with `modId` playing: applies its campaign objectives and targets and watches its own rules, when
// the build is the exact one known and the player allowed it (asked here, never taken from RuneFoundry). Nothing for
// a mod with nothing for the running game.
void startGameWatch(const pfe::mods::GameFolder& game, const std::string& modId);
void stopGameWatch();
// One line for the Mods window: what the watcher is doing; empty when nothing is watched.
std::wstring gameWatchLine();
// PUDForge's own question before it changes the running game (3.10): the setting when the player chose to be
// remembered, else the dialog. `watches`: the mod has rules of its own, which the dialog then explains.
pfe::mods::Consent askCampaignConsent(bool watches);
// Save and Test (Ctrl+F5): the package built, then added to the library, applied and started, at `scenario`.
void startModTest(const std::filesystem::path& package, const std::string& scenario);

}  // namespace pfapp
