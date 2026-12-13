#pragma once
// What the terrain panel shares with the whole-map terrain tools (terrain_tools.cpp): a terrain's picture, so a
// dropdown of terrains and the palette show the same tile for the same name.

#include <memory>

#include "app.h"

namespace pfapp {

// The solid tile `terrain` paints, 32 x 32 from the tileset's artwork, or its flat colour when there is no artwork to
// draw it with (the renderer's own fallback).
std::shared_ptr<draw::Bitmap> terrainPicture(const pf_tileset_art* art, int terrain, int tileset);

// A tile's own picture (a variation, a custom tile), or null when the artwork has none for it.
std::shared_ptr<draw::Bitmap> tileBitmap(const pf_tileset_art* art, int tile);

// --- StarDraft's terrain extras (terrain_extras.cpp)
// The variation strip's tile under the mouse, which the map shows over the selected tiles of its group; -1: none.
int& variationPreview();
// Whether the artwork of the active map draws a tile: the Editor's tile_drawable.
bool activeTileDrawable(int tile);
// The active map's protected tiles into the user's settings, under the map's name (never in the PUD).
void saveProtection();
// The terrain flag the map shows (pfwin::TerrainFlag), or -1 (View > Display > Terrain Flags; one at a time).
int& terrainFlagView();
const wchar_t* terrainFlagName(int flag);
// A map's editor made ready for them: its protected tiles from the settings, the artwork's drawable tiles, the patch size.
void prepareTerrainExtras(Document& d);

}  // namespace pfapp
