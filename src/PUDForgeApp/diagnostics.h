#pragma once
// Options > Appearance > Diagnostics (StarDraft's SHL-90): frames a second and the program's memory, as a cell of the
// status bar, measured once a second while the option is on.

#include <string>

namespace pfapp {

// The status bar's cell ("60 fps  212 MB"); empty while the option is off. Starts the measuring when it is on.
std::wstring diagnosticsCell();

}  // namespace pfapp
