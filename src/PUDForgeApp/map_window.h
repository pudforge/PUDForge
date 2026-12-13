#pragma once
// The map window: one resizable window with six pages (the map's properties and size, the players, the unit table,
// the upgrade table, the restrictions and the statistics). Every page edits a copy; OK writes each page that changed
// to the map as its own undo step, Cancel writes nothing.

namespace pfapp {

enum MapPage { kPageMap, kPagePlayers, kPageUnits, kPageUpgrades, kPageRestrictions, kPageStatistics, kPageCount };

// Opens the window on `page`. `row` picks the player (Players) or the unit type (Units) it opens on; -1: the first.
void showMapWindow(int page, int row = -1);

}  // namespace pfapp
