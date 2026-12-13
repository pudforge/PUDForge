#pragma once
// The command table (app_commands.cpp) and the menus made from it.

#include <functional>
#include <string>
#include <vector>

#include "commands.h"
#include "menu.h"

namespace pfapp {

// Adds a command. Commands are listed in their menu in the order they are added; `keys` are its default keys.
bool haveDocument();
void defineCommand(std::string id, std::string label, std::string menu, std::vector<std::string> keys, std::function<void()> run,
                   std::function<bool()> enabled = haveDocument, std::function<bool()> checked = {}, bool radio = false,
                   pfe::KeyScope scope = pfe::KeyScope::Everywhere);

void registerCommands();
// The commands of the dialogs and tools: each file adds its own with a static Commands registrar, so a new dialog
// needs no line anywhere else. registerCommands calls them after the core commands, in no particular order.
struct MoreCommands {
    explicit MoreCommands(void (*add)());
};
void registerMoreCommands();

// A line in the menu before this command, or before this submenu (its path: "Units/Neutral").
void menuGapBefore(const std::string& idOrMenu);
std::vector<ui::kit::MenuGroup> buildMenus();

// The dialogs the core commands open.
void showNewMap();
void showGenerate();
void showOpenFromArchive();
void showAbout();

}  // namespace pfapp
