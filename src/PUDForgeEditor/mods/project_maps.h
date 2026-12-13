#pragma once

// The maps a mod project's Map workspace can show (docs/MOD_PROJECTS.md 3.5, StarDraft's PRJ-70, PRJ-74, PRJ-75): the
// campaign's 52 missions, each the project's copy or the game's, then every other map the project holds. A stock map
// is copied into the project at its first save, not when it opens (copy on write), so looking at one changes nothing.
//
// Window-free and tested (Tests/test_mod_workspaces.cpp). C++17: compiled into pf_tests as well as the editor library.

#include <filesystem>
#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {

struct ProjectMap {
    std::string path;     // the game path, "Campaign/Human/HUMAN05.PUD"
    std::string label;    // English: "Human 5 · Into the Northlands", or the path for a map of the project's own
    bool own = false;     // the project has its copy
    bool mission = false; // one of the campaign's missions (the game ships it)
};

// Every campaign mission in the game's order, then the project's other maps sorted without case. `text`: the language
// file the mission names come from (the project's copy, else the game's); null leaves the names out.
std::vector<ProjectMap> projectMaps(const ModProject& project, const pf_game_strings* text);
// The entry for a game path (case ignored), or -1.
int findProjectMap(const std::vector<ProjectMap>& maps, const std::string& path);
// Two game paths name the same file (case and slashes ignored, as the game reads them).
bool sameGamePath(const std::string& a, const std::string& b);
// A step of the project's history (its paths) writes the map the Map workspace shows (`shown`; empty: none), so the map
// on screen must be read again: an undo of its save from another workspace, a reset, a unit table written into it.
bool stepTouchesMap(const std::vector<std::string>& paths, const std::string& shown);

// A file inside the project's content folder as its game path ("Campaign/Human/HUMAN05.PUD"); empty when the file is
// not in it.
std::string contentPathOf(const ModProject& project, const std::filesystem::path& file);
// The project file whose content folder holds `file`, looked for up the folders above it (PRJ-75: a map in a project's
// folder opens the project). False when there is none.
bool projectHolding(const std::filesystem::path& file, std::filesystem::path& projectFile);

}  // namespace pfe::mods
