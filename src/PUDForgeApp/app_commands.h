#pragma once
// The command table (app_commands.cpp) and the menus made from it.

#include <functional>
#include <string>
#include <vector>

#include "commands.h"
#include "menu.h"

namespace pfapp {

// A public build (cmake -DPF_PUBLIC_BUILD=ON, StarDraft's SHL-78): a tool that waits for a review defines its
// commands only when this is false, so a release never shows it.
#ifdef PF_PUBLIC_BUILD
inline constexpr bool kPublicBuild = true;
#else
inline constexpr bool kPublicBuild = false;
#endif

// Adds a command. Commands are listed in their menu in the order they are added; `keys` are its default keys.
bool haveDocument();
void defineCommand(std::string id, std::string label, std::string menu, std::vector<std::string> keys, std::function<void()> run,
                   std::function<bool()> enabled = haveDocument, std::function<bool()> checked = {}, bool radio = false,
                   pfe::KeyScope scope = pfe::KeyScope::Everywhere);

// Why a command cannot run while it is gray, as what to do: "Select units first." (StarDraft's UX-41). Shown in its
// tooltip, Find Command and the status bar when its key is pressed. A command with none and no map open says "open a
// map" (App::whyNot).
void commandWhyNot(const std::string& id, std::function<std::string()> why);

void registerCommands();
// The commands of the dialogs and tools: each file adds its own with a static Commands registrar, so a new dialog
// needs no line anywhere else. registerCommands calls them after the core commands, in no particular order.
struct MoreCommands {
    explicit MoreCommands(void (*add)());
};
void registerMoreCommands();

// A command's tooltip: its name and its key from the keymap (the user's key, or none), as "Save (Ctrl+S)" (SHL-115).
// Every button that runs a command shows this.
std::wstring commandTip(const std::string& id);

// A line in the menu before this command, or before this submenu (its path: "Units/Neutral").
void menuGapBefore(const std::string& idOrMenu);
std::vector<ui::kit::MenuGroup> buildMenus();

// The dialogs the core commands open.
void showNewMap();
void showGenerate();
void showOpenFromArchive();
void showAbout();
// Select Warcraft II Data (tools_dialogs.cpp): the installs found, Browse and the guide. `required` (the first run, or
// the remembered folder has gone): Quit in place of Cancel. True: a folder is in use.
bool showGameSetup(bool required);
// After the first run's setup (file_types.cpp): asks once whether .pud files open with PUDForge.
void offerFileTypesOnce();

}  // namespace pfapp
