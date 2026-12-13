#pragma once
// Finding Warcraft II and reading its artwork, on every system.
//
// The artwork is not ours to ship, so the editor reads it out of the copy the
// user already owns. Two products, and the folder the data is in is not the
// folder the game is installed in, so everything here adopts a *tree*: the
// folder offered, then the handful of places inside it a copy of the data is
// known to sit (the empty suffix first: BNE keeps War2Dat.mpq in its root).

#include <array>
#include <atomic>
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

// ------------------------------------------------- the Remastered artwork
//
// Warcraft II Remastered ships its artwork as PNG atlases (docs/hd_art.md). An import cuts out of them the frames an
// editor draws, at the tile size asked for, into a cache the core draws from; the cache is kept between runs, so the
// import (seconds, hundreds of megabytes read) happens once per game build.

struct HdRequest {
    std::string dir;        // the install's Art/hd
    std::string cachePath;  // where the cache is kept between runs; empty: not kept
    std::string stamp;      // what it was built from, so a patched game imports again
    int tilePx = 0;
    int iconW = 0, iconH = 0;  // the command icons' box, twice the game's own; 0: no icons
    // A mod project's Art/hd, read before the game's file by file (View > Mod Graphics, mods/mod_graphics.h); empty:
    // the game's alone.
    std::string overlay;
    bool unitsOnly = false;  // the unit sheets and their team colours alone: no terrain, no icons
};

// How far an import has got, for the status bar; `cancel` stops it between two sheets.
struct HdProgress {
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::atomic<bool> fromCache{false};
};

// The Art/hd folder beside a data folder, or empty.
std::string findHdArtIn(const std::string& dataFolder);
// The cache kept from last time, or an import of the atlases (kept for next time). Reads files and nothing else, so it
// runs on a thread of its own. Null: no artwork found, or cancelled.
pf_hd_cache* buildHdArt(const HdRequest& request, HdProgress* progress);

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
    // Every sprite the map uses that `set` does not hold yet; `hd`: the Remastered sprites where there are any, from
    // `from` (a mod project's own, View > Mod Graphics) or else the cache in use.
    // @return added
    int addMissingSprites(const pf_map* map, pf_sprite_set* set, bool hd = false, const pf_hd_cache* from = nullptr) const;
    // One file out of the archives (a .wav); empty when it is not there.
    std::vector<uint8_t> readFile(const std::string& path) const;
    // The AI script table, or null. Caller frees.
    pf_ai_scripts* openAiScripts() const;

    // The Remastered artwork: where it is (beside this data, else in a Remastered install found on this machine; looked
    // for once per folder, because finding the installs opens each one), and the cache in use.
    const std::string& hdFolder();
    bool prepareHd(int tilePx, HdRequest& out);
    // Draws from `cache` from now on (takes it); null: the game's own artwork again.
    void adoptHd(pf_hd_cache* cache);
    bool hdReady() const { return hd_ != nullptr; }
    const pf_hd_cache* hd() const { return hd_; }
    // The tile size the cache in use was cut for; 0 without one.
    int hdTilePx() const { return hd_ ? pf_hd_cache_tile_px(hd_) : 0; }
    // Changes with every adoptHd, so a holder of Remastered sprites knows they are stale.
    int hdGeneration() const { return hdGen_; }

private:
    void useGameStrings();
    pf_hd_cache* hd_ = nullptr;
    int hdGen_ = 0;
    std::string hdFolder_, hdFolderFor_;
    bool hdLooked_ = false;
    std::string folder_;
    pf_data_source* source_ = nullptr;
    pf_strings* strings_ = nullptr;  // the core borrows it (pf_use_strings)
    std::array<pf_tileset_art*, 4> arts_{};
    std::array<pf_sprite*, 4> portraits_{};
};

}  // namespace pfapp
