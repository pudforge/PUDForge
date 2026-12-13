// A placeholder for a part of the rewrite not done yet (docs/REWRITE.md). Delete this file when the real one lands.

#include "app_commands.h"
#include "dialogs.h"
#include "panel.h"
#include "placeholder.h"
#include "text.h"

namespace pfapp {

std::unique_ptr<Panel> makeUnitsPanel() { return makePlaceholder("units", L"Units"); }
std::unique_ptr<Panel> makeInspectorPanel() { return makePlaceholder("inspector", L"Inspector"); }

}  // namespace pfapp
