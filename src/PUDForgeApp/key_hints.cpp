#include "key_hints.h"

#include <algorithm>

#include "app.h"
#include "app_commands.h"
#include "location_tool.h"
#include "native_shell.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {
// The key a command has now, as the keymap names it (the user's key; empty: none).
std::wstring keyOf(const std::string& id) {
    const auto& keys = app().keymap.keys(id);
    return keys.empty() ? std::wstring() : widen(pfe::keysText(keys.front()));
}
}  // namespace

std::vector<KeyHint> mapKeyHints() {
    std::vector<KeyHint> out;
    Editor* e = app().ed();
    if (!e) return out;
    auto add = [&](const std::wstring& keys, const std::wstring& what, unsigned mod = 0) {
        if (out.size() < 5 && !keys.empty()) out.push_back({keysText(keys), what, mod});
    };
    if (e->pasting()) {
        add(L"R", pfe::tr(L"Turn"));
        add(L"F", pfe::tr(L"Flip"));
        add(L"M", pfe::tr(L"Mirror"));
        add(pfe::tr(L"1 to 8"), pfe::tr(L"Player"));
        add(pfe::tr(L"Esc"), pfe::tr(L"Cancel"));
        return out;
    }
    switch (e->mode()) {
    case Mode::kTerrain:
        if (Editor::IsTerrainSelectTool(e->tool())) {
            // The wand is a click; the rectangle and the lasso are drags.
            const bool click = e->tool() == Tool::kWand;
            if (!e->terrain_selection().empty()) add(pfe::tr(L"Drag inside"), pfe::tr(L"Move tiles"));
            add(click ? L"Shift+click" : L"Shift+drag", pfe::tr(L"Add to selection"), draw::kShift);
            add(click ? L"Alt+click" : L"Alt+drag", pfe::tr(L"Take from selection"), draw::kAlt);
            if (!e->terrain_selection().empty()) add(keyOf("view.zoomSel"), pfe::tr(L"Zoom to selection"));
            else add(L"Ctrl+click", pfe::tr(L"Use this terrain"), draw::kCtrl);
            add(L"Alt+wheel", pfe::tr(L"Tile variation"), draw::kAlt);
            break;
        }
        if (e->tool() == Tool::kMeasure) {
            if (e->measure_kind == pfwin::MeasureKind::kPolygon) {
                add(pfe::tr(L"Enter"), pfe::tr(L"Close"));
                add(pfe::tr(L"Backspace"), pfe::tr(L"Drop corner"));
            }
            add(pfe::tr(L"Esc"), pfe::tr(L"Clear"));
            add(L"Alt+wheel", pfe::tr(L"Tile variation"), draw::kAlt);
            break;
        }
        if (e->tool() == Tool::kShape && (e->shape_kind == pfwin::ShapeKind::kPolygon || e->shape_kind == pfwin::ShapeKind::kPolygonFilled)) {
            add(pfe::tr(L"Click"), pfe::tr(L"Corner"));
            add(pfe::tr(L"Enter"), pfe::tr(L"Close"));
            add(pfe::tr(L"Backspace"), pfe::tr(L"Drop corner"));
            add(pfe::tr(L"Esc"), pfe::tr(L"Stop"));
            break;
        }
        if (e->tool() == Tool::kShape && (e->shape_kind == pfwin::ShapeKind::kContour || e->shape_kind == pfwin::ShapeKind::kContourFilled)) {
            add(pfe::tr(L"Drag"), pfe::tr(L"Draw outline"));
            add(pfe::tr(L"Esc"), pfe::tr(L"Stop"));
            add(L"Ctrl+click", pfe::tr(L"Use this terrain"), draw::kCtrl);
            add(L"Alt+wheel", pfe::tr(L"Brush size"), draw::kAlt);
            break;
        }
        if (e->tool() == Tool::kShape) {
            // StarDraft's TER-34: Shift locks a line's angle, makes a box square and an ellipse round.
            const pfwin::ShapeKind k = e->shape_kind;
            add(pfe::tr(L"Shift"), k == pfwin::ShapeKind::kLine ? pfe::tr(L"Lock angle")
                          : k == pfwin::ShapeKind::kRect || k == pfwin::ShapeKind::kRectFilled ? pfe::tr(L"Square")
                                                                                              : pfe::tr(L"Circle"),
                draw::kShift);
            add(pfe::tr(L"Esc"), pfe::tr(L"Stop"));
            add(L"Ctrl+click", pfe::tr(L"Use this terrain"), draw::kCtrl);
            add(L"Alt+wheel", pfe::tr(L"Brush size"), draw::kAlt);
            break;
        }
        if (e->stamping()) {
            add(L"Ctrl+click", pfe::tr(L"Use this terrain"), draw::kCtrl);
            add(pfe::tr(L"Right-click"), pfe::tr(L"Stop"));
            break;
        }
        if (e->brush_shape == Editor::kShapeFill && !e->BrushIsCustom()) add(L"Shift+click", pfe::tr(L"Fill all of this terrain"), draw::kShift);
        else if (e->brush_shape == PF_BRUSH_SQUARE || e->brush_shape == PF_BRUSH_CIRCLE) add(L"Shift+drag", pfe::tr(L"Straight line"), draw::kShift);
        add(L"Ctrl+click", pfe::tr(L"Use this terrain"), draw::kCtrl);
        add(pfe::tr(L"Alt"), pfe::tr(L"Other shade"), draw::kAlt);
        add(L"Alt+wheel", pfe::tr(L"Brush size"), draw::kAlt);
        add(pfe::tr(L"Space"), pfe::tr(L"Terrain ring"));
        break;
    case Mode::kUnit:
        if (e->tool() == Tool::kSelect) add(L"Shift+click", pfe::tr(L"Add to selection"), draw::kShift);
        if (e->HasSelection()) add(pfe::tr(L"Arrows"), pfe::tr(L"Move units"));
        if (e->HasSelection()) add(keyOf("view.zoomSel"), pfe::tr(L"Zoom to selection"));
        add(L"Ctrl+click", pfe::tr(L"Use this unit"), draw::kCtrl);
        add(pfe::tr(L"1 to 8"), pfe::tr(L"Player"));
        add(keyOf("view.quickPick"), pfe::tr(L"Quick picker"));
        add(pfe::tr(L"Space"), pfe::tr(L"Unit ring"));
        break;
    case Mode::kMovement:
        add(L"Ctrl+click", pfe::tr(L"Use this movement"), draw::kCtrl);
        add(L"Alt+wheel", pfe::tr(L"Brush size"), draw::kAlt);
        add(pfe::tr(L"Space"), pfe::tr(L"Whole map"));
        break;
    case Mode::kLocation:
        add(pfe::tr(L"Drag"), pfe::tr(L"New location"));
        add(L"Shift+click", pfe::tr(L"Add to selection"), draw::kShift);
        add(L"Alt+drag", pfe::tr(L"Select by box"), draw::kAlt);
        if (!app().doc()->locations.empty()) {
            add(pfe::tr(L"Arrows"), pfe::tr(L"Move"));
            add(pfe::tr(L"Enter"), pfe::tr(L"Rename"));
        }
        break;
    }
    // (the wheel zooms at the mouse with or without Ctrl: VIEW-21, pfe::MapCamera)
    add(pfe::tr(L"Wheel"), pfe::tr(L"Zoom"));
    const bool stops = e->tool() == Tool::kPlace || e->tool() == Tool::kPaint || e->tool() == Tool::kWalkable || e->tool() == Tool::kShape;
    add(pfe::tr(L"Right-click"), stops ? pfe::tr(L"Stop") : pfe::tr(L"Menu"));
    add(L"Shift+F10", pfe::tr(L"Menu"));  // (the Menu key too)
    return out;
}

void paintKeyHints(draw::Canvas& c, draw::Rect room, unsigned mods) {
    const std::vector<KeyHint> hints = mapKeyHints();
    if (hints.empty() || room.width() <= 0) return;
    const kit::Theme& t = kit::theme();
    const int h = room.height(), capH = std::min(kit::px(18), h - kit::px(4)), gap = kit::px(12), capPad = kit::px(5);
    struct Item {
        std::wstring keys, what;
        int capW, textW;
        bool on;
    };
    std::vector<Item> items;
    int w = 0;
    for (const KeyHint& k : hints) {
        Item it{k.keys, k.what, 0, 0, k.mod && (mods & k.mod)};
        it.capW = c.measure(it.keys) + 2 * capPad, it.textW = c.measure(it.what);
        const int iw = it.capW + kit::px(5) + it.textW + (items.empty() ? 0 : gap);
        if (w + iw > room.width()) break;
        w += iw;
        items.push_back(std::move(it));
    }
    if (items.empty()) return;
    const bool anyOn = std::any_of(items.begin(), items.end(), [](const Item& i) { return i.on; });
    int x = room.left + (room.width() - w) / 2;
    for (size_t i = 0; i < items.size(); ++i) {
        const Item& it = items[i];
        if (i) x += gap;
        const draw::Rect cap{x, room.top + (h - capH) / 2, x + it.capW, room.top + (h - capH) / 2 + capH};
        c.roundBox(cap, it.on ? t.sel : t.ctl, it.on ? t.accentLine : t.borderStrong, float(kit::px(3)));
        c.text(cap, it.keys, it.on ? t.accent : t.text, draw::kCenter | draw::kMiddle);
        x += it.capW + kit::px(5);
        c.text({x, room.top, x + it.textW + 1, room.bottom}, it.what, it.on || !anyOn ? t.text : t.dim, draw::kMiddle);
        x += it.textW;
    }
}

std::wstring modeToolText() {
    Editor* e = app().ed();
    if (!e) return {};
    if (e->pasting()) return pfe::tr(L"Paste");
    switch (e->mode()) {
    case Mode::kTerrain:
        if (e->tool() == Tool::kRect) return pfe::tr(L"Terrain: Select Tiles");
        if (e->tool() == Tool::kLasso) return pfe::tr(L"Terrain: Lasso");
        if (e->tool() == Tool::kWand) return pfe::tr(L"Terrain: Magic Wand");
        if (e->tool() == Tool::kShape) return pfe::tr(L"Terrain: ") + widen(Editor::ShapeName(e->shape_kind));
        if (e->tool() == Tool::kMeasure) return pfe::tr(L"Terrain: Measure");
        if (e->brush_shape == Editor::kShapeJumble) return pfe::tr(L"Terrain: Jumble");
        if (e->stamping()) return pfe::tr(L"Terrain: Custom Terrain");
        return e->brush_shape == Editor::kShapeFill ? pfe::tr(L"Terrain: Fill") : e->brush_shape == PF_BRUSH_SCATTER ? pfe::tr(L"Terrain: Spray") : pfe::tr(L"Terrain: Paint");
    case Mode::kUnit:
        return e->tool() == Tool::kSelect ? pfe::tr(L"Units: Select") : e->tool() == Tool::kErase ? pfe::tr(L"Units: Erase") : pfe::tr(L"Units: Place");
    case Mode::kMovement: return pfe::tr(L"Movement: Paint");
    case Mode::kLocation: return pfe::tr(L"Locations: Select");
    }
    return {};
}

std::wstring selectionText() {
    Editor* e = app().ed();
    if (!e) return {};
    if (locationMode())
        if (const int n = int(selectedLocations(*app().doc()).size())) return plural(n, L"location", L"locations") + L" selected";
    if (e->HasSelection()) return plural(int(e->selected().size()), L"unit", L"units") + L" selected";
    const pfwin::TileRect& r = e->terrain_selection();
    // A lasso or a wand makes a region that is not its box: then the count, which is what Fill will paint.
    if (!r.empty() && e->TerrainSelectionIsRect()) return format(pfe::tr(L"%d x %d tiles selected"), r.w, r.h);
    if (!r.empty()) return plural(e->terrain_selected_count(), L"tile", L"tiles") + L" selected";
    return {};
}

}  // namespace pfapp
