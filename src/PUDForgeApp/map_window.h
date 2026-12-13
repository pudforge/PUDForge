#pragma once
// The map's six pages (the map's properties and size, the players, the unit table, the upgrade table, the
// restrictions and the statistics), once a modal window, now in the Data and Properties workspaces
// (workspace_view.cpp). Every page edits a copy; Apply writes each page that changed to the map as its own undo step,
// Revert drops the copies.

namespace pfapp {

enum MapPage { kPageMap, kPagePlayers, kPageUnits, kPageUpgrades, kPageRestrictions, kPageStatistics, kPageCount };

// Shows `page` in its workspace. `row` picks the player (Players) or the unit type (Units); -1: the page keeps its own.
void showMapWindow(int page, int row = -1);

}  // namespace pfapp
