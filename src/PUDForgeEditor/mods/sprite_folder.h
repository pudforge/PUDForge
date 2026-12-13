#pragma once

// A sprite's frames as a folder to paint in, and the way back (RuneFoundry's SpriteSheetIO).
//
// Export lays one sprite out as it reads: a row per facing, a column per animation frame, every frame untrimmed on
// its canvas, plus its team-colour grid and frames.json, which records the shape and where it came from. Import
// trims each cell and packs the frames into the room the old ones leave. The packing is the core's
// (pf_w2r_grid_import); this half owns the files.
//
// C++17: compiled into pf_tests as well as the editor library.

#include <filesystem>
#include <optional>
#include <string>

#include "pudforge/pudforge.h"

namespace pfe {

inline constexpr const char* kSpriteSidecar = "frames.json";

// "peon_" as a file name: "peon". The index spells prefixes with the joining underscore, which a file name would
// just look wrong with.
std::string spriteStem(const std::string& prefix);

// One sheet and its frame table, as bytes the host read. The mask pair may be empty: not every group has one.
struct SheetFiles {
    std::string atlasJson;
    std::string sheetPng;
    std::string maskJson;
    std::string maskPng;
    bool hasMask() const { return !maskJson.empty() && !maskPng.empty(); }
};

struct SpriteExport {
    std::filesystem::path sheet;
    std::optional<std::filesystem::path> mask;
    int columns = 0, rows = 0, frames = 0;
};

// Writes <stem>.png, <stem>_team.png when the sprite has a mask, and frames.json into `folder` (made if missing).
// `sprite` is the classic path ("art/unit/orc/peon.grp"), `atlas` its group and `prefix` its frame prefix, as
// Art/hd/sprites.json gives them.
bool exportSpriteFolder(const std::filesystem::path& folder, const std::string& sprite, const std::string& atlas,
                        const std::string& prefix, const SheetFiles& files, SpriteExport& out, std::string& error);

struct SpriteImport {
    std::string sheetPng, atlasJson;   // to write into the mod
    std::string maskPng, maskJson;     // empty when the folder had no mask or the group has none
    int frames = 0, maskFrames = 0;
    int width = 0, height = 0;
    bool grew = false;
};

// Reads an exported folder back onto `files` (the mod's current sheets, or the game's). Refuses a folder exported
// from another sprite, saying which, since the prefix is the only link back.
bool importSpriteFolder(const std::filesystem::path& folder, const std::string& prefix, const SheetFiles& files,
                        SpriteImport& out, std::string& error);

// One sprite's stock art back into the mod's sheets, which it shares with other sprites.
bool restoreSprite(const std::string& prefix, const SheetFiles& mine, const SheetFiles& stock, SpriteImport& out,
                   std::string& error);

// Where one era's art is, allowing for a folder that holds one copy for every era: the era's own folder, then the
// folder given, then (with more than one era) any folder in it that an export wrote.
std::optional<std::filesystem::path> spriteArtFolder(const std::filesystem::path& root, const std::string& era,
                                                     int eraCount);

// The sidecar's text, indented as RuneFoundry's System.Text.Json wrote it so a folder moves between the two.
std::string spriteSidecarJson(const std::string& sprite, const std::string& atlas, const std::string& prefix,
                              int canvasW, int canvasH, int columns, int rows, int frames, const std::string& sheet,
                              const std::optional<std::string>& mask, int maskFrames);

}  // namespace pfe
