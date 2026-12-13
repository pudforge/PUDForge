#pragma once

// The game's files as a mod project's data workspaces read them (docs/MOD_PROJECTS.md, phase 6): the project's own
// copy of a file when it has one, else the game's stock copy (the vault's original before the game folder's, never
// another mod's, RuneFoundry's StockFile). And the one rule every workspace writes by (StarDraft's DAT-88): a file is
// kept in the project only while it differs from the game's, so putting every value back leaves no override behind.
//
// C++17: compiled into pf_tests as well as the editor library.

#include <filesystem>
#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "mods/vault.h"

namespace pfe::mods {

// Where the game's own files are: the install's x86/Data and the backup vault (either may be missing).
struct GameFiles {
    std::filesystem::path gameData;
    const Vault* vault = nullptr;

    // The stock copy of a game path, or empty when the game has none.
    std::filesystem::path stockPath(const std::string& path) const;
    bool readStock(const std::string& path, std::string& bytes) const;
};

// The project's copy of `path` (`own` true), else the stock copy. False when neither exists.
bool readProjectOrStock(const ModProject& project, const GameFiles& game, const std::string& path, std::string& bytes, bool& own);
inline bool readProjectOrStock(const ModProject& project, const GameFiles& game, const std::string& path, std::string& bytes) {
    bool own = false;
    return readProjectOrStock(project, game, path, bytes, own);
}

// Writes `bytes` as the project's copy of `path`, or removes the copy when the bytes are the game's own (DAT-88).
// `kept`: the project holds the file afterwards.
bool writeOrDropOverride(ModProject& project, const GameFiles& game, const std::string& path, const std::string& bytes, bool& kept,
                         std::string& error);

// A whole file's bytes, as a string (the project's API takes strings, the core's buffers).
bool readFileBytes(const std::filesystem::path& file, std::string& bytes);

}  // namespace pfe::mods
