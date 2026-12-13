#pragma once
// The Warcraft II Remastered artwork (docs/hd_art.md): the setting, the import on a thread of its own with its progress
// in the status bar, and the cache kept between runs, one for each tile size. The map view draws from it when it is
// zoomed in past 100 % (MapView::composeTilePx), the placement and paste ghosts with it; the terrain palettes and the
// unit icons whenever it is on. The minimap keeps the game's own colours: it is one pixel a tile, a tile's mean colour,
// and the game's own minimap is what those colours are measured against.

namespace pfapp {

// The tile sizes the artwork can be cut for: twice the game's, so a map stays crisp to 200 % and is filtered rather than
// blocky above it; or three times, crisp to 300 %, for about twice the memory (docs/hd_art.md has the table).
constexpr int kHdTilePx = 64;
constexpr int kHdTilePxLarge = 96;
// The size asked for (Options > Artwork), whether or not the artwork is on.
int hdTilePx();
// Another size: imported (or the kept cache for it read) if the artwork is on.
void setHdTilePx(int px);

// The setting: whether the Remastered artwork is asked for.
bool hdArtWanted();
// Whether this computer has the Remastered artwork (beside the game data in use, or in a Remastered install).
bool hdArtAvailable();
// Turns it on or off: an import (or the kept cache) on a thread, or the game's own artwork back at once.
void setHdArt(bool on);
// At start: the setting from last time. A snapshot draws the game's own art unless a command asks.
void restoreHdArt();

}  // namespace pfapp
