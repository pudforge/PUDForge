#pragma once
// The terrain ring (radial.cpp): the brushes round the pointer, picked by direction.

#include "view.h"

namespace pfapp {

// View > Terrain Ring (quick_pick.cpp defines the command): the ring under the pointer.
void openTerrainRing();
// Space on the map (map_view.cpp passes every Space key it gets). A tap opens the ring; Space held for the hand does not.
void terrainRingSpace(const ui::draw::KeyEvent& k);
// A button went down while Space was held: that Space was the hand (a pan), not a tap.
void terrainRingSpaceUsed();

}  // namespace pfapp
