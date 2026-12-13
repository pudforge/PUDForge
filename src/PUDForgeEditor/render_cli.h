#pragma once

// The map as a picture without a window: `PUDForge --render map.pud` and `--tilesheet <0-3>`, as the Win32 client had
// them (its Capture.cpp), and the composition Tools > Export to a PNG shares with them. Window-free: the arguments and
// the pixels are decided here (Tests/test_cli.cpp); PUDForgeApp/cli_render.cpp finds the game and writes the file.

#include <cstdint>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfe {

// The options. The defaults are the Win32 client's.
struct RenderArgs {
    std::string map;                  // --render
    std::string out = "render.png";   // --out
    std::string data;                 // --data: the Warcraft II folder (empty: the usual search)
    int x = 0, y = 0, w = 0, h = 0;   // --tiles x,y,w,h
    bool haveRect = false;
    int scale = 1;                    // --scale: whole pixels, 1 to 8
    int overlay = PF_OVERLAY_NONE;    // --overlay: art, movement, regions, tiles
    int columns = 16;                 // --columns: the tilesheet's megatiles a row
    int tilesheet = -1;               // --tilesheet
    bool units = true;                // --no-units
    bool grid = false;                // --grid
};

// What the command line asks for. Run: draw (a map, or a tilesheet when `tilesheet` >= 0; the program checks the
// rest once it has the game). Print: write `text` and exit with `code` (the usage, the version, or what was wrong).
struct RenderCommand {
    enum class Kind { None, Run, Print };
    Kind kind = Kind::None;
    RenderArgs args;
    std::string text;
    int code = 0;
};

// The usage text (--help).
const char* renderUsage();
// Whether the arguments (without the program's name) are a headless run: --render, --tilesheet, --help or --version
// anywhere. Anything else is the editor's.
bool wantsRenderCli(const std::vector<std::string>& args);
// The arguments read in order, as the Win32 client read them: an unknown option, an option without its value, a bad
// --tiles or a --scale outside 1 to 8 is code 2; --help and --version answer at once. `version`: the program's.
RenderCommand parseRenderCli(const std::vector<std::string>& args, const std::string& version);

// Scales by whole pixels, nearest neighbour: the artwork is pixel art, and smoothing it would be a lie about the map.
std::vector<uint32_t> magnifyPixels(const std::vector<uint32_t>& px, int w, int h, int scale);

// The tiles x0, y0, cols, rows of the map as the core composes them (32 px a tile) and scaled by `scale`: every unit
// facing the same way and the special units' placeholders drawn, so two pictures of one map can be compared. `out`
// holds outW x outH 0xAARRGGBB pixels. False: the rectangle is not inside the map or the core composed nothing.
struct MapImage {
    int x0 = 0, y0 = 0, cols = 0, rows = 0;
    int scale = 1;
    const pf_tileset_art* art = nullptr;
    const pf_sprite_set* sprites = nullptr;  // null: no units
    int overlay = PF_OVERLAY_NONE;
    bool grid = false;
};
bool composeMapImage(const pf_map* map, const MapImage& what, std::vector<uint32_t>& out, int& outW, int& outH);

// Every megatile of a tileset in a grid of `columns` (32 px each, black between), scaled by `scale`.
bool composeTilesheet(const pf_tileset_art* art, int columns, int scale, std::vector<uint32_t>& out, int& outW, int& outH, int& count);

}  // namespace pfe
