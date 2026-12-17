#pragma once
// Locations mode: a map's locations made, moved and resized on the map (location_tool.cpp), and the Locations panel's
// list of them (locations_panel.cpp). The rules are PUDForgeEditor/location_edit.*.

#include <set>
#include <string>
#include <vector>

#include "app.h"
#include "location_edit.h"
#include "menu.h"

namespace pfapp {

// The map in front is in Locations mode.
bool locationMode();
pfe::triggers::LocationRoom locationRoom(const Document& d);
// The selected locations that the map still has (an undo can take one away).
const std::set<int>& selectedLocations(Document& d);
void selectLocations(Document& d, std::set<int> ids);
// Asks for another name.
void renameLocation(Document& d, int id);
// The menu on the selected locations, on the map and in the list.
std::vector<ui::kit::MenuItem> locationMenu(Document& d);

// The Edit and Select menus' commands do the locations' part in Locations mode. Null: the command has none.
struct LocationCommand {
    bool (*can)(Document& d);
    // False: nothing here for it, and the map's own command runs (a paste with no location copied).
    bool (*run)(Document& d);
};
const LocationCommand* locationCommand(const std::string& id);

}  // namespace pfapp
