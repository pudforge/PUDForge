#pragma once

// Custom terrain: named sets of tiles the user keeps, one file each in the user's own folder (not in a map), to place
// again on any map of the same tileset. The Custom Terrain panel lists them; a terrain selection makes one (Save as
// Custom Terrain), and the map places one as a stamp brush.
//
// The file is <root>/<tileset>/<folders>/<file name>.pfterrain, JSON, version 1, StarDraft's custom terrain with
// Warcraft II's tilesets, so either editor's reader can follow the other's:
//
//   {"version": 1, "name": "Coast_Bay_Left", "tileset": "Forest", "created": 1792310400, "width": 3, "height": 2,
//    "tiles": [80, 81, 0, 96, 97, 98], "mask": "110111"}
//
// tiles: width x height MTXM values, row by row. mask: one character a tile, "1" in the stamp, "0" not (the map keeps
// its own tile there); written only when some tile is not in it. created: seconds since 1970 (UTC). A reader takes a
// newer version when these fields are there.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pfe {

struct CustomTerrain {
    std::string name;             // UTF-8 (customTerrainNameOk)
    int tileset = 0;              // 0 Forest, 1 Winter, 2 Wasteland, 3 Swamp
    int width = 0, height = 0;    // tiles
    std::vector<uint16_t> tiles;  // width x height, row by row
    std::vector<uint8_t> mask;    // width x height: 1 in the stamp, 0 not
    int64_t created = 0;          // seconds since 1970 (UTC)
    std::filesystem::path file;   // where it was read from or written to
    std::string folder;           // its folder under the tileset's: names with "/" between; empty: none

    bool has(int x, int y) const {
        return x >= 0 && y >= 0 && x < width && y < height && mask[size_t(y) * size_t(width) + size_t(x)];
    }
    int count() const;
};

constexpr int kCustomTerrainVersion = 1;
constexpr size_t kCustomTerrainNameMax = 64;       // characters
constexpr size_t kCustomTerrainFileNameMax = 120;  // the file name's bytes (customTerrainFileName), without ".pfterrain"
constexpr int kCustomTerrainSizeMax = 128;         // tiles across and down: Warcraft II's largest map side
constexpr const char* kCustomTerrainExtension = ".pfterrain";

// The folder name and the "tileset" field: Forest, Winter, Wasteland, Swamp. -1 / "" for anything else.
const char* customTerrainTilesetName(int tileset);
int customTerrainTilesetFromName(const std::string& name);  // case does not count

// 1 to kCustomTerrainNameMax characters: letters, digits, spaces, "_" and "-", no space at the start or the end, and a file
// name of at most kCustomTerrainFileNameMax bytes. `why` says what is wrong, in words for the user.
bool customTerrainNameOk(const std::string& name, std::string& why);
// The file's name for a stamp name (no folder, no extension): ASCII letters (lower case), digits, "_" and "-" as they
// are, each other byte %XX, and a Windows device name (CON, NUL, COM1...) with its first letter %XX. Two names that
// differ only in case get one file, because Windows and macOS would not tell them apart.
std::string customTerrainFileName(const std::string& name);
bool customTerrainSameName(const std::string& a, const std::string& b);
// A file or folder name on the disk back to the name: each %XX as its byte.
std::string customTerrainNameFromFile(const std::string& fileName);

std::filesystem::path customTerrainFolderPath(const std::filesystem::path& root, int tileset, const std::string& sub);
std::filesystem::path customTerrainPath(const std::filesystem::path& root, int tileset, const std::string& name, const std::string& sub = {});

std::string customTerrainText(const CustomTerrain& s);  // the file's text, also what Copy as Text puts on the clipboard
// From the file's text (text round the outermost braces, as a chat's code block, is ignored). out.file stays empty.
bool parseCustomTerrain(const std::string& text, CustomTerrain& out, std::string& error);
bool readCustomTerrain(const std::filesystem::path& file, CustomTerrain& out, std::string& error);
// Writes to customTerrainPath(root, s.tileset, s.name, s.folder), making the folders, and sets s.file.
bool writeCustomTerrain(const std::filesystem::path& root, CustomTerrain& s, std::string& error);

// Every readable stamp of a tileset under `root`, each with its folder, by name. Files that cannot be read are left out.
std::vector<CustomTerrain> listCustomTerrain(const std::filesystem::path& root, int tileset);
// Every folder of a tileset (the empty ones too), as CustomTerrain::folder has them, by name.
std::vector<std::string> customTerrainFolders(const std::filesystem::path& root, int tileset);
// The stamp of that name in any folder of the tileset (a name is there once per tileset), or nothing.
bool findCustomTerrain(const std::filesystem::path& root, int tileset, const std::string& name, CustomTerrain& out);

// Renames a stamp in place (a new file, then the old one goes). A name another stamp has is refused.
bool renameCustomTerrain(const std::filesystem::path& root, CustomTerrain& s, const std::string& name, std::string& error);
bool deleteCustomTerrain(const CustomTerrain& s, std::string& error);
bool makeCustomTerrainFolder(const std::filesystem::path& root, int tileset, const std::string& sub, std::string& error);
// Only an empty folder goes: a stamp is never deleted by deleting the folder it is in.
bool removeCustomTerrainFolder(const std::filesystem::path& root, int tileset, const std::string& sub, std::string& error);

// The parts of a name between "_" ("Coast_Bay_Left": Coast, Bay, Left), empty ones left out.
std::vector<std::string> customTerrainNameParts(const std::string& name);
// Where the panel lists a stamp: its folder, then the "_" groups of its name before the last part.
// "Coast_Bay_Left" in no folder is "Coast/Bay"; "Ford" in folder "Rivers" is "Rivers".
std::string customTerrainGroup(const CustomTerrain& s);
// By name (case does not count), or newest first (then by name).
void sortCustomTerrain(std::vector<CustomTerrain>& stamps, bool newestFirst);

}  // namespace pfe
