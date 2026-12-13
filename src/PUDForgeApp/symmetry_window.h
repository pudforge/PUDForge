#pragma once
// Symmetry: the commands of Edit > Symmetry and the Symmetry Options window. The settings and the arithmetic are the
// Editor's (Editor::SymmetrySettings, Symmetry.hpp); this keeps them per map name in the user's settings.

namespace pfapp {

// After any change of the symmetry settings: saves them under the map's name, says a refusal, redraws.
void symmetryChanged();
// Opens the options window for the active map.
void showSymmetryOptions();

}  // namespace pfapp
