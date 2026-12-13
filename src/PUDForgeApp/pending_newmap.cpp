// A placeholder for a part of the rewrite not done yet (docs/REWRITE.md). Delete this file when the real one lands.

#include "app_commands.h"
#include "dialogs.h"
#include "panel.h"
#include "placeholder.h"
#include "text.h"

namespace pfapp {

void showNewMap() { app().newMap(64, 64, PF_TILESET_FOREST); }
void showGenerate() { app().status(L"Generate is not ported yet.", 1); }
void showOpenFromArchive() { app().status(L"Open from an archive is not ported yet.", 1); }

}  // namespace pfapp
