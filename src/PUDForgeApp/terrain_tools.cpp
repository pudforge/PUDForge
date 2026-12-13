// The whole-map terrain edits: Replace Terrain and Decorate with a Terrain. Both work on the terrain selection when
// there is one and on the whole map otherwise (the Editor's rule), and both say what they would touch before the press.

#include <SDL3/SDL.h>

#include "app_commands.h"
#include "dialog.h"
#include "dropdown.h"
#include "form.h"
#include "label.h"
#include "main_window.h"
#include "slider.h"
#include "terrain_panel.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// Terrains rather than tiles: the bulk edits work in terrain classes, which is what makes "replace water with grass" a
// sentence and not a tile hunt.
struct TerrainList {
    std::vector<int> terrains;
    std::vector<kit::DropdownItem> items;
    explicit TerrainList(int tileset) {
        const pf_tileset_art* art = app().art();
        for (int i = 0; i < pf_brush_count(); ++i) {
            const int terrain = pf_brush_terrain(i);
            terrains.push_back(terrain);
            kit::DropdownItem it;
            const char* name = pf_terrain_name(terrain, tileset);
            it.label = name ? widen(name) : L"?";
            it.image = terrainPicture(art, terrain, tileset);
            items.push_back(std::move(it));
        }
    }
    int rowOf(int terrain) const {
        for (size_t i = 0; i < terrains.size(); ++i)
            if (terrains[i] == terrain) return int(i);
        return 0;
    }
};

std::wstring terrainName(int terrain, int tileset) {
    const char* n = pf_terrain_name(terrain, tileset);
    return n ? widen(n) : std::wstring();
}

std::wstring scopeWord(const Editor& e) { return e.terrain_selection().empty() ? pfe::tr(L"the whole map") : pfe::tr(L"the selected tiles"); }

// A form with a note under it that changes as the choices do.
class SheetView : public draw::View {
public:
    SheetView() {
        form.setLabelWidth(100);
        note.setWrap(true);
        note.setTone(kit::LabelTone::Dim);
        add(form, {});
        add(note, {});
    }
    void resized() override {
        form.setFrame({0, 0, width(), height()});
        const int top = form.contentHeight() + kit::px(8);
        note.setFrame({0, top, width(), std::max(top, height())});
    }
    kit::Form form;
    kit::Label note;
};

// A slider and the value it stands at, as one field of a form.
class PercentField : public draw::View {
public:
    PercentField() {
        add(slider, {});
        add(value, {});
    }
    void resized() override {
        const int vw = kit::px(44);
        slider.setFrame({0, 0, std::max(0, width() - vw), height()});
        value.setFrame({width() - vw + kit::px(8), 0, width(), height()});
    }
    kit::Slider slider;
    kit::Label value;
};

void replaceTerrain() {
    Document* d = app().doc();
    if (!d || !app().main) return;
    Editor& e = *d->ed;
    const int tileset = pf_map_tileset(d->map);
    TerrainList list(tileset);
    SheetView view;
    kit::Dropdown from(list.items, list.rowOf(e.TerrainOfBrush())), to(list.items, list.rowOf(e.TerrainOfBrush()));
    view.form.addRow(pfe::tr(L"Replace every"), from);
    view.form.addRow(L"with", to);
    kit::Dialog dlg;
    dlg.setContent(view);
    dlg.setButtons({{pfe::tr(L"Replace"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    bool can = false;
    // Says what it would touch before it touches anything: a whole-map repaint is not a small change, and the count
    // is the only warning worth giving.
    auto update = [&] {
        const int a = list.terrains[size_t(std::max(0, from.value()))], b = list.terrains[size_t(std::max(0, to.value()))];
        if (a == b) {
            view.note.setText(L"Select two different terrains.");
            can = false;
        } else {
            const int n = e.CountTerrain(a);
            view.note.setText(n ? format(L"This would repaint %d tiles of %ls in %ls.", n, terrainName(a, tileset).c_str(), scopeWord(e).c_str())
                                : format(L"There is no %ls in %ls.", terrainName(a, tileset).c_str(), scopeWord(e).c_str()));
            can = n > 0;
        }
        dlg.setEnabledFor(1, can);
    };
    from.onChange = [&](int) { update(); };
    to.onChange = [&](int) { update(); };
    dlg.setAllow([&](int r) { return r != 1 || can; });
    update();
    if (dlg.run(*app().main, L"Replace Terrain", {kit::px(440), kit::px(220)}) != 1) return;
    const int a = list.terrains[size_t(from.value())], b = list.terrains[size_t(to.value())];
    const int n = e.ReplaceTerrain(a, b);
    if (n > 0) app().mapEdited();
    // Nothing replaced is a refusal rather than a result, hence the warning colour.
    app().status(n ? format(pfe::tr(L"Replaced %d tiles of %ls with %ls"), n, terrainName(a, tileset).c_str(), terrainName(b, tileset).c_str())
                   : std::wstring(pfe::tr(L"Nothing replaced")),
                 n ? 0 : 1);
}

void decorateTerrain() {
    Document* d = app().doc();
    if (!d || !app().main) return;
    Editor& e = *d->ed;
    const int tileset = pf_map_tileset(d->map);
    TerrainList list(tileset);
    SheetView view;
    kit::Dropdown terrain(list.items, list.rowOf(e.TerrainOfBrush()));
    PercentField density;
    density.slider.setRange(1, 40);
    density.slider.setValue(app().number("Decorate/Density", 8));
    auto update = [&] {
        density.value.setText(format(L"%d%%", density.slider.value()));
        view.note.setText(format(L"Scattered across %ls.", scopeWord(e).c_str()));
    };
    density.slider.onChange = [&](int) { update(); };
    update();
    view.form.addRow(pfe::tr(L"Scatter"), terrain);
    view.form.addRow(pfe::tr(L"Density"), density);
    kit::Dialog dlg;
    dlg.setContent(view);
    dlg.setButtons({{pfe::tr(L"Decorate"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (dlg.run(*app().main, L"Decorate with a Terrain", {kit::px(440), kit::px(220)}) != 1) return;
    app().setNumber("Decorate/Density", density.slider.value());
    const int t = list.terrains[size_t(std::max(0, terrain.value()))];
    // A fresh seed per press, so pressing again gives another scatter, and one that can be reproduced from the seed.
    const uint32_t seed = uint32_t(SDL_GetTicks()) | 1u;
    const Editor::BulkResult r = e.DecorateTerrain(t, density.slider.value() / 100.0, seed);
    if (r.changed) app().mapEdited();
    const std::wstring what = terrainName(t, tileset);
    if (!r.changed) app().status(pfe::tr(L"Nothing scattered"), 1);
    // Said now, while the undo step is the one at the top: scattering trees over a base deletes it.
    else if (r.removed)
        app().status(format(r.removed == 1 ? pfe::tr(L"Scattered %d tiles of %ls, removing %d unit that could no longer stand")
                                           : pfe::tr(L"Scattered %d tiles of %ls, removing %d units that could no longer stand"),
                            r.changed, what.c_str(), r.removed),
                     1);
    else app().status(format(pfe::tr(L"Scattered %d tiles of %ls"), r.changed, what.c_str()));
}

void addCommands() {
    // Later, so a key or the panel's button does not open a window from inside the event that asked for it.
    defineCommand("tools.replaceTerrain", "&Replace Terrain...", "Tools", {}, [] { app().later(replaceTerrain); });
    defineCommand("tools.decorateTerrain", "&Decorate with a Terrain...", "Tools", {}, [] { app().later(decorateTerrain); });
    // The panel's Size row by key. Both modes that paint: the movement brush is the same brush.
    auto paints = [] { return haveDocument() && app().ed()->mode() != Mode::kUnit; };
    for (int dir : {-1, 1}) {
        defineCommand(dir < 0 ? "brush.smaller" : "brush.bigger", dir < 0 ? "Smaller Brush" : "Bigger Brush", "", {dir < 0 ? "[" : "]"},
                      [dir] {
                          const int size = app().ed()->StepBrushSize(dir);
                          if (size < 0) return;
                          app().editorChanged();
                          app().status(size == PF_BRUSH_SIZE_CORNER ? std::wstring(L"Brush: one corner") : format(L"Brush: %d x %d", size, size));
                      },
                      paints, {}, false, pfe::KeyScope::Map);
    }
}

MoreCommands reg(addCommands);

}  // namespace
}  // namespace pfapp
