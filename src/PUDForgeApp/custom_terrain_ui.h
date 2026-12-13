#pragma once
// Custom terrain in the program: where the files live, the picture of one, and the steps the map, the panel and the
// commands share (custom_terrain_tool.cpp). The files themselves are PUDForgeEditor/custom_terrain.h's.

#include <filesystem>
#include <memory>

#include "app.h"
#include "custom_terrain.h"

namespace pfapp {

// <prefs>/CustomTerrain, beside settings.json. Empty in a snapshot, which touches no user folder, unless
// PUDFORGE_CUSTOM_TERRAIN_DIR names one (the headless checks seed a folder of their own with it).
std::filesystem::path customTerrainRoot();
// Bumped by every change of the files, so the panel knows to read the folder again.
int customTerrainRevision();
void customTerrainChanged();

// Holds custom terrain as the stamp brush (a tileset other than the map's is refused, said in the status bar).
bool armCustomTerrain(const pfe::CustomTerrain& t);
// Ctrl+V of custom terrain's text arms it; false when the clipboard holds none, or the editor's own copy is newer.
bool pasteCustomTerrainText();
// Asks a name (and a folder) for the terrain selection and saves it.
void showSaveCustomTerrain();
// A name for new or renamed custom terrain, checked as it is typed. Empty: cancelled.
std::string askCustomTerrainName(const std::wstring& title, const std::string& start, const std::wstring& ok);

// The tiles drawn `tilePx` pixels each with the tileset's artwork; the tiles outside the mask are clear. `hd`: from the
// Remastered tiles where the tileset has them.
std::shared_ptr<draw::Bitmap> customTerrainPicture(const pfe::CustomTerrain& t, const pf_tileset_art* art, int tilePx, bool hd = false);

}  // namespace pfapp
