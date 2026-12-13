#pragma once

// View > Mod Graphics (docs/MOD_PROJECTS.md 3.5; StarDraft's VIEW-72 to VIEW-76): a mod project's map drawn with the
// project's own unit art. A Remastered mod replaces the sheets under Art/hd, which the map draws with View > Remastered
// Artwork on, so the project's art is a second Remastered cache cut from the project's Art/hd over the game's: a file
// the project has is read in place of the game's, each file on its own (a sheet whose pixels changed and whose frame
// table did not has only its PNG in the project, DAT-88). Terrain and placement keep the game's data (VIEW-75).
//
// The app builds that cache on a thread per project tab and never keeps it in the shared hd-<px>.cache file
// (PUDForgeApp/mods/mod_graphics.cpp). The rules are here, window-free and tested (Tests/test_mod_workspaces.cpp).
// C++17: compiled into pf_tests as well as the editor library.

#include <filesystem>
#include <string>
#include <vector>

#include "mods/mod_project.h"

namespace pfe::mods {

// The project's own unit art: the files under Art/hd/unit it replaces (game paths, sorted without case).
std::vector<std::string> unitArtOverrides(const ModProject& project);
// Mod Graphics' default: on when the project replaces a unit sheet (the classic art the map draws at 100% and below is
// never a Remastered mod's).
bool modGraphicsDefault(const ModProject& project);
// The user's setting for a project: "ModGraphics/" and the project file's path, compared as PRJ-77 compares open
// documents (absolute, forward slashes, letter case ignored on Windows), so one project is one setting however it was
// opened. Kept in the user's settings, not in the .w2proj: it is how one person looks at the project.
std::string modGraphicsSetting(const std::filesystem::path& projectPath);
// What the project's unit art is now: its files with their sizes and times. A cache built for another stamp is made
// again (a step of the project's history that changes a sheet, an undo of one, a file dropped in with the file manager).
std::string unitArtStamp(const ModProject& project);

// The Remastered sheets of one folder under Art/hd (`sub`: "unit") whose names end in `suffix` ("_sprites.json"), the
// game's and the overlay's (the project's Art/hd) by name, each once, sorted by name. An empty overlay: the game's.
std::vector<std::string> hdSheetNames(const std::filesystem::path& gameArt, const std::filesystem::path& overlayArt, const std::string& sub,
                                      const std::string& suffix);
// The file to read for a path under Art/hd ("unit/x_sprites.png"): the overlay's when it has it, else the game's.
std::filesystem::path hdSheetFile(const std::filesystem::path& gameArt, const std::filesystem::path& overlayArt, const std::string& relative);

}  // namespace pfe::mods
