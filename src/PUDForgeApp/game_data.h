#pragma once
// Finding Warcraft II and reading its artwork, on every system.
//
// The artwork is not ours to ship, so the editor reads it out of the copy the
// user already owns. Two products, and the folder the data is in is not the
// folder the game is installed in, so everything here adopts a *tree*: the
// folder offered, then the handful of places inside it a copy of the data is
// known to sit (the empty suffix first: BNE keeps War2Dat.mpq in its root).

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfapp {

struct GameInstall {
    std::string label;  // "War2Combat", "Warcraft II Remastered", ...
    std::string path;   // UTF-8, the folder the data is in
};

// Every install this machine admits to, best evidence first, each verified by
// opening a tileset out of it. Slow enough to notice: run on setup, not on
// every start.
std::vector<GameInstall> findGameInstalls();
// The data folder inside an installation, or empty.
std::string findDataIn(const std::string& root);

class GameData {
public:
    GameData() = default;
    ~GameData();
    GameData(const GameData&) = delete;
    GameData& operator=(const GameData&) = delete;

    // Point at a folder (the data folder itself); verifies it holds the game.
    bool adopt(const std::string& folder);
    // The folder, then the places inside it the data is known to sit.
    bool adoptTree(const std::string& root) { return adopt(findDataIn(root)); }
    // Beside the program and up its tree (dropping the exe into the game folder works).
    bool searchNearProgram();
    // The usual install folders.
    bool searchUsualPlaces();

    bool ready() const { return source_ != nullptr; }
    const std::string& folder() const { return folder_; }
    const pf_data_source* source() const { return source_; }

    // The tileset's artwork, kept for the program's life (four at most).
    pf_tileset_art* tileset(int tileset);
    // One unit's sprite, with the forest fallback. Caller frees.
    pf_sprite* openUnitSprite(int unit, int tileset) const;
    // The command-button icon sheet of a tileset, kept.
    const pf_sprite* portraits(int tileset);
    // Every sprite the map uses that `set` does not hold yet. @return added
    int addMissingSprites(const pf_map* map, pf_sprite_set* set) const;
    // One file out of the archives (a .wav); empty when it is not there.
    std::vector<uint8_t> readFile(const std::string& path) const;
    // The AI script table, or null. Caller frees.
    pf_ai_scripts* openAiScripts() const;

private:
    void useGameStrings();
    std::string folder_;
    pf_data_source* source_ = nullptr;
    pf_strings* strings_ = nullptr;  // the core borrows it (pf_use_strings)
    std::array<pf_tileset_art*, 4> arts_{};
    std::array<pf_sprite*, 4> portraits_{};
};

}  // namespace pfapp
