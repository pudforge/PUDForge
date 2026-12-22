#pragma once
// Two small views over the map, beside what the user looks at rather than at the window's edge:
//  - the selection bar: what can be done with the selected units, the selected tiles or the paste on the cursor, as
//    buttons next to it (each a command, so each has its key in its tooltip);
//  - the notice: a refusal or a warning from the status bar, which is easy to miss at the window's corner.

#include <string>

namespace pfapp {

// Puts both where they belong now, or hides them: after a change of the selection, the camera, the tool or the view's
// size, and when a stroke begins or ends.
void selectionBarPlace();
// View > Selection bar.
bool selectionBarOn();
// A status of level 1 or 2 for a few seconds over the map.
void showNotice(const std::wstring& text, int level);

}  // namespace pfapp
