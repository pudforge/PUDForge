#pragma once
// Editing a map's locations where they are drawn (StarDraft's OBJ-63 to OBJ-69): what is under the mouse, and what a
// drag, a paste or a delete makes of the document. In tiles, window-free; MapView asks and shows.

#include <set>
#include <string>
#include <vector>

#include "triggers.h"

namespace pfe::triggers {

// The tiles a location can be on: the map's, as far as the format goes.
struct LocationRoom {
    int w = 128, h = 128;
};

enum class LocationGrip { None, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

// The smallest location on a tile (a location can be inside another); 0: none.
int locationAt(const Document& d, int tx, int ty);
// The edge or the corner of `l` within `reach` tiles of the point (both in tiles, with the fraction). A location too
// small for both sides gives the nearer one.
LocationGrip gripAt(const Location& l, double x, double y, double reach);
// `l` with the gripped edges at the grid lines (ex, ey): on the map, and at least a tile.
Location resized(Location l, LocationGrip grip, int ex, int ey, LocationRoom room);
// Those of `ids` moved together: the map's edge stops all of them, so they keep their distances. False: none moved.
bool moveLocations(Document& d, const std::set<int>& ids, int dx, int dy, LocationRoom room);
// The locations that touch the tiles from (x0, y0) to (x1, y1), both included.
std::set<int> locationsIn(const Document& d, int x0, int y0, int x1, int y1);
// Copies of `from` at (dx, dy) tiles from where they are, kept on the map as one; each has a name of its own ("Gate
// copy"). Returns their numbers: none when the map has no room for all of them.
std::set<int> addCopies(Document& d, const std::vector<Location>& from, int dx, int dy, LocationRoom room);
// Deletes those that no trigger uses. Returns the ones that stay.
std::set<int> deleteLocations(Document& d, const std::set<int>& ids);
// "Gate copy", "Gate copy 2": the first that no location has, in the 64 bytes a name can have.
std::string copyName(const Document& d, const std::string& name);

}  // namespace pfe::triggers
