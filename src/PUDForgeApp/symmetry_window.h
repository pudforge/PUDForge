#pragma once
// Symmetry: the commands of Edit > Symmetry and the Symmetry Options window. The settings and the arithmetic are the
// Editor's (Editor::SymmetrySettings, Symmetry.hpp); this keeps them per map name in the user's settings.

namespace pfapp {

// After any change of the symmetry settings: saves them under the map's name, says a refusal, redraws.
void symmetryChanged();
// Shows (or closes) the Symmetry Options card over the map; it applies each change at once.
void showSymmetryOptions();
bool symmetryOptionsShown();
// The map in front changed: the card shows its settings.
void symmetryDocumentChanged();

}  // namespace pfapp
