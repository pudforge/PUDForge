#pragma once
// The Warcraft II Remastered artwork on the map (docs/hd_art.md): the setting, the import on a thread of its own with
// its progress in the status bar, and the cache kept between runs. The map view draws from it when it is zoomed in
// past 100 % (MapView::composeTilePx); the palettes and panels keep the game's own art.

namespace pfapp {

// The tile size the artwork is cut for: twice the game's, so a map stays crisp to 200 % and is filtered rather than
// blocky above it, for about 50 MB (docs/hd_art.md has the table).
constexpr int kHdTilePx = 64;

// The setting: whether the Remastered artwork is asked for.
bool hdArtWanted();
// Whether this computer has the Remastered artwork (beside the game data in use, or in a Remastered install).
bool hdArtAvailable();
// Turns it on or off: an import (or the kept cache) on a thread, or the game's own artwork back at once.
void setHdArt(bool on);
// At start: the setting from last time. A snapshot draws the game's own art unless a command asks.
void restoreHdArt();

}  // namespace pfapp
