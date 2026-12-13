#pragma once
// The command line's headless runs (--render, --tilesheet, --help, --version; PUDForgeEditor/render_cli.h), and the
// first run's import of the Win32 client's settings (PUDForgeEditor/win32_settings.h).

#include <string>
#include <vector>

#include "win32_settings.h"

namespace pfapp {

class App;

// When the arguments ask for a headless run: does it (no window, no SDL video), sets the exit code and gives true.
// False: the arguments are the editor's.
bool runRenderCli(int argc, char** argv, int& code);

// The Win32 client's values under HKCU\Software\PUDForge, read and never written (empty off Windows, or with no key).
std::vector<pfe::Win32Value> readWin32Settings();
// On the first run (no settings file yet) on Windows: the Win32 client's settings, brought into the settings file.
// Nothing when settings are off (a snapshot) or the file is there.
void importWin32Settings(App& a);

}  // namespace pfapp
