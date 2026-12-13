#pragma once
// The Display card and the pathing overlay's commands (display_card.cpp).

namespace pfapp {

// Whether an overlay is on (not the grid, the map content or the symmetry axes): the tool bar's eye shows a dot.
bool anyOverlayOn();
// View > Display > Turn Off All Overlays.
void turnOffAllOverlays();
// The Rush Distance card's size follows the routes (the map gained or lost a start location).
void refreshRushCard();

}  // namespace pfapp
