// File > New Map: the tileset and the size, asked before the map exists, because changing the tileset afterwards
// repaints every tile.

#include <algorithm>

#include "app_commands.h"
#include "dialog_kit.h"
#include "dropdown.h"
#include "form.h"
#include "text.h"

namespace pfapp {
namespace kit = ui::kit;

void showNewMap() {
    static const int kSizes[] = {32, 64, 96, 128};
    // The open map's tileset: a second map is usually for the same campaign.
    const int tileset = app().doc() ? pf_map_tileset(app().doc()->map) : PF_TILESET_FOREST;

    std::vector<kit::DropdownItem> sets, sizes;
    for (int t = 0; t < 4; ++t) sets.push_back({tilesetName(t)});
    for (int s : kSizes) sizes.push_back({format(L"%d x %d tiles", s, s)});
    kit::Dropdown setField(sets, tileset), sizeField(sizes, 1);

    kit::Form form;
    form.setLabelWidth(80);
    form.addRow(L"Tileset", setField);
    form.addRow(L"Size", sizeField);
    const int w = kit::px(300);
    form.setFrame({0, 0, w, 0});

    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{L"Create", 1, true}, {L"Cancel", 0, false, true}});
    if (runDialog(d, L"New Map", w, form.contentHeight()) != 1) return;
    const int size = kSizes[std::clamp(sizeField.value(), 0, 3)];
    app().newMap(size, size, std::max(0, setField.value()));
}

}  // namespace pfapp
