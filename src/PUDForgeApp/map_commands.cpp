// The Map menu: the six pages of the map window, and the three edits of the whole map that open no window (place the
// start locations, randomize light and dark, check the map).

#include <SDL3/SDL_timer.h>

#include <algorithm>

#include "app_commands.h"
#include "dialog.h"
#include "dialogs.h"
#include "list_view.h"
#include "main_window.h"
#include "map_window.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

void placeStarts() {
    Document* d = app().doc();
    if (!d) return;
    d->ed->Checkpoint("Place Start Locations");
    const int placed = pf_map_place_start_locations(d->map, PF_MIRROR_NONE);
    // An operation that did nothing must not take an undo step.
    if (placed <= 0) pf_map_undo(d->map);
    else d->ed->MarkMapChanged();
    app().status(format(placed == 1 ? pfe::tr(L"Placed %d start location") : pfe::tr(L"Placed %d start locations"), std::max(0, placed)));
    app().mapEdited();
}

void randomizeShades() {
    Document* d = app().doc();
    if (!d) return;
    d->ed->Checkpoint("Randomize Shades");
    // The terrain rectangle when there is one, else the whole map (a rectangle of 0 x 0).
    const pfwin::TileRect& box = d->ed->terrain_selection();
    const int changed = pf_map_randomize_shades(d->map, box.x, box.y, box.w, box.h, uint32_t(SDL_GetTicks()));
    if (changed <= 0) pf_map_undo(d->map);
    else d->ed->MarkMapChanged();
    app().mapEdited();
}

// The findings in a list, errors first (the core's order). A finding with a place on the map goes there on a double
// click, so "a start location with no mine in reach" is one click from the start location.
void checkMap() {
    Document* d = app().doc();
    if (!d) return;
    const int total = pf_map_validate(d->map, nullptr, 0);
    if (total <= 0) return message(pfe::tr(L"Check Map"), pfe::tr(L"No problems found."));
    std::vector<pf_issue> issues(static_cast<size_t>(total));
    pf_map_validate(d->map, issues.data(), total);

    kit::ListView list;
    list.setColumns({{L"", 90}, {pfe::tr(L"Finding"), 0}});
    list.setCount(total);
    list.cell = [&](int i, size_t k) -> std::wstring {
        const pf_issue& is = issues[size_t(i)];
        if (k == 0) return is.severity == PF_SEVERITY_ERROR ? pfe::tr(L"Error") : is.severity == PF_SEVERITY_WARNING ? pfe::tr(L"Warning") : pfe::tr(L"Note");
        return widen(is.message);
    };
    list.paintRow = [&](draw::Canvas& c, int i, draw::Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        const pf_issue& is = issues[size_t(i)];
        if (s.selected) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.sel, t.sel, float(kit::px(6)));
        else if (s.hot) c.roundBox({r.left + 2, r.top + 1, r.right - 2, r.bottom - 1}, t.rowHot, t.rowHot, float(kit::px(6)));
        const draw::Color tone = is.severity == PF_SEVERITY_ERROR ? t.bad : is.severity == PF_SEVERITY_WARNING ? t.warn : t.dim;
        const int split = r.left + kit::px(90);
        c.text({r.left + kit::px(8), r.top, split, r.bottom}, list.cell(i, 0), tone, draw::kMiddle);
        std::wstring text = widen(is.message);
        if (is.x >= 0 && is.y >= 0) text += format(L"  (%d, %d)", is.x, is.y);
        c.text({split, r.top, r.right - kit::px(8), r.bottom}, text, t.text, draw::kMiddle | draw::kEllipsis);
        if (s.focused) c.frame(r, t.accent);
    };
    kit::Dialog dlg;
    int go = -1;
    list.onActivate = [&](int i) {
        if (issues[size_t(i)].x < 0) return;
        go = i;
        dlg.close(1);
    };
    dlg.setContent(list);
    dlg.setButtons({{pfe::tr(L"Close"), 0, true, true}});
    dlg.setResizable(true);
    const int rows = std::min(total, 14);
    dlg.run(*app().main, format(total == 1 ? L"Check Map: %d finding" : L"Check Map: %d findings", total),
            {kit::px(720), kit::px(26 + rows * kit::kRowH + 16 + 24 + 28 + 16 + 8)});
    if (go >= 0) {
        app().main->mapView().centreOn(issues[size_t(go)].x, issues[size_t(go)].y);
        app().viewChanged();
    }
}

void open(int page) {
    // After the event: a key or a menu that closes first, then the window.
    app().later([page] { showMapWindow(page); });
}

void addMapCommands() {
    defineCommand("map.properties", "Map &Properties...", "Map", {"Ctrl+Shift+P"}, [] { open(kPageMap); });
    defineCommand("map.players", "Pla&yer Properties...", "Map", {"Ctrl+Shift+Y"}, [] { open(kPagePlayers); });
    defineCommand("map.units", "&Unit Properties...", "Map", {"Ctrl+Shift+U"}, [] { open(kPageUnits); });
    defineCommand("map.upgrades", "Up&grade Properties...", "Map", {"Ctrl+Shift+G"}, [] { open(kPageUpgrades); });
    defineCommand("map.restrictions", "Restrictio&ns...", "Map", {"Ctrl+Shift+N"}, [] { open(kPageRestrictions); });
    defineCommand("map.statistics", "Map Stat&istics...", "Map", {"Ctrl+Shift+I", "Ctrl+I"}, [] { open(kPageStatistics); });
    defineCommand("map.placeStarts", "Place &Start Locations", "Map", {}, placeStarts);
    defineCommand("map.randomShades", "Randomize &Light and Dark", "Map", {}, randomizeShades);
    defineCommand("map.check", "&Check Map", "Map", {}, [] { app().later(checkMap); });
}

MoreCommands reg(addMapCommands);

}  // namespace

}  // namespace pfapp
