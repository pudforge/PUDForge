#pragma once
// What the terrain panel shares with the whole-map terrain tools (terrain_tools.cpp): a terrain's picture, so a
// dropdown of terrains and the palette show the same tile for the same name.

#include <memory>

#include "app.h"

namespace pfapp {

// The solid tile `terrain` paints, 32 x 32 from the tileset's artwork, or its flat colour when there is no artwork to
// draw it with (the renderer's own fallback).
std::shared_ptr<draw::Bitmap> terrainPicture(const pf_tileset_art* art, int terrain, int tileset);

}  // namespace pfapp
