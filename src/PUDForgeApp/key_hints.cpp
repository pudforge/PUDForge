#include "key_hints.h"

#include <algorithm>

#include "app.h"
#include "app_commands.h"
#include "text.h"
#include "theme.h"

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
        if (out.size() < 5 && !keys.empty()) out.push_back({keys, what, mod});
    };
    if (e->pasting()) {
        add(L"R", L"Turn");
        add(L"F", L"Flip");
        add(L"M", L"Mirror");
        add(L"1 to 8", L"Player");
        add(L"Esc", L"Cancel");
        return out;
    }
    switch (e->mode()) {
    case Mode::kTerrain:
        if (Editor::IsTerrainSelectTool(e->tool())) {
            // The wand is a click; the rectangle and the lasso are drags.
            const bool click = e->tool() == Tool::kWand;
            add(click ? L"Shift+click" : L"Shift+drag", L"Add to selection", draw::kShift);
            add(click ? L"Alt+click" : L"Alt+drag", L"Take from selection", draw::kAlt);
            if (!e->terrain_selection().empty()) add(keyOf("view.zoomSel"), L"Zoom to selection");
            else add(L"Ctrl+click", L"Use this terrain", draw::kCtrl);
            break;
        }
        if (e->tool() == Tool::kShape) {
            // StarDraft's TER-34: Shift locks a line's angle, makes a box square and an ellipse round.
            const pfwin::ShapeKind k = e->shape_kind;
            add(L"Shift", k == pfwin::ShapeKind::kLine ? L"Lock angle"
                          : k == pfwin::ShapeKind::kRect || k == pfwin::ShapeKind::kRectFilled ? L"Square"
                                                                                              : L"Circle",
                draw::kShift);
            add(L"Esc", L"Stop");
            add(L"Ctrl+click", L"Use this terrain", draw::kCtrl);
            add(L"Alt+wheel", L"Brush size", draw::kAlt);
            break;
        }
        if (e->stamping()) {
            add(L"Ctrl+click", L"Use this terrain", draw::kCtrl);
            add(L"Right-click", L"Stop");
            break;
        }
        if (e->brush_shape == Editor::kShapeFill && !e->BrushIsCustom()) add(L"Shift+click", L"Fill all of this terrain", draw::kShift);
        else if (e->brush_shape == PF_BRUSH_SQUARE || e->brush_shape == PF_BRUSH_CIRCLE) add(L"Shift+drag", L"Straight line", draw::kShift);
        add(L"Ctrl+click", L"Use this terrain", draw::kCtrl);
        add(L"Alt", L"Other shade", draw::kAlt);
        add(L"Alt+wheel", L"Brush size", draw::kAlt);
        add(L"Space", L"Terrain ring");
        break;
    case Mode::kUnit:
        if (e->tool() == Tool::kSelect) add(L"Shift+click", L"Add to selection", draw::kShift);
        if (e->HasSelection()) add(keyOf("view.zoomSel"), L"Zoom to selection");
        add(L"Ctrl+click", L"Use this unit", draw::kCtrl);
        add(L"1 to 8", L"Player");
        add(keyOf("view.quickPick"), L"Find a unit");
        break;
    case Mode::kMovement:
        add(L"Ctrl+click", L"Use this movement", draw::kCtrl);
        add(L"Alt+wheel", L"Brush size", draw::kAlt);
        break;
    }
    add(L"Ctrl+wheel", L"Zoom", draw::kCtrl);
    const bool stops = e->tool() == Tool::kPlace || e->tool() == Tool::kPaint || e->tool() == Tool::kWalkable || e->tool() == Tool::kShape;
    add(L"Right-click", stops ? L"Stop" : L"Menu");
    add(L"Shift+F10", L"Menu");  // (the Menu key too)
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
    if (e->pasting()) return L"Paste";
    switch (e->mode()) {
    case Mode::kTerrain:
        if (e->tool() == Tool::kRect) return L"Terrain: Select Tiles";
        if (e->tool() == Tool::kLasso) return L"Terrain: Lasso";
        if (e->tool() == Tool::kWand) return L"Terrain: Magic Wand";
        if (e->tool() == Tool::kShape) return L"Terrain: " + widen(Editor::ShapeName(e->shape_kind));
        if (e->stamping()) return L"Terrain: Custom Terrain";
        return e->brush_shape == Editor::kShapeFill ? L"Terrain: Fill" : e->brush_shape == PF_BRUSH_SCATTER ? L"Terrain: Spray" : L"Terrain: Paint";
    case Mode::kUnit:
        return e->tool() == Tool::kSelect ? L"Units: Select" : e->tool() == Tool::kErase ? L"Units: Erase" : L"Units: Place";
    case Mode::kMovement: return L"Movement: Paint";
    }
    return {};
}

std::wstring selectionText() {
    Editor* e = app().ed();
    if (!e) return {};
    if (e->HasSelection()) return plural(int(e->selected().size()), L"unit", L"units") + L" selected";
    const pfwin::TileRect& r = e->terrain_selection();
    // A lasso or a wand makes a region that is not its box: then the count, which is what Fill will paint.
    if (!r.empty() && e->TerrainSelectionIsRect()) return format(L"%d x %d tiles selected", r.w, r.h);
    if (!r.empty()) return plural(e->terrain_selected_count(), L"tile", L"tiles") + L" selected";
    return {};
}

}  // namespace pfapp
