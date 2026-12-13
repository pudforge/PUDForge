#pragma once
// The pie palettes (radial.cpp): the terrain ring (the brushes round the pointer, picked by direction) and the Units
// pie (the palette's groups, then the group's units).

#include "view.h"

namespace pfapp {

class MapView;

// View > Terrain Ring (quick_pick.cpp defines the command): the ring under the pointer, up until a click or a key.
void openTerrainRing();
// The command: by its key Space, still held (the map did not have the keyboard), the held pie; else openTerrainRing.
void terrainRingCommand();
// Space held on the map (StarDraft's VIEW-10): the mode's pie at the mouse (Terrain: the terrain ring; Units: the units
// by the palette's groups) until Space goes up, which picks what the mouse aims at. False: this mode has none (Space is
// the overview there), or Space is no longer the ring's key.
bool openHeldPalette(MapView& map);

}  // namespace pfapp
