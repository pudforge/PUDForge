// The program's commands: each user action once, with its label, its menu and its default keys. The menus, the tool
// bar, the context menus and the keyboard all run them by id (pfe::Commands, pfe::Keymap).

#include "app_commands.h"
#include "mods/project_tab.h"

#include <algorithm>
#include <map>

#include "custom_terrain_ui.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "location_tool.h"
#include "main_window.h"
#include "recent_files.h"
#include "symmetry_window.h"
#include "text.h"
#include "ui_text.h"
#include "unit_icons.h"
#include "workspace_view.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

bool haveDoc() { return app().doc() != nullptr; }
Editor& E() { return *app().ed(); }
MapView& view() { return app().main->mapView(); }

// A command and its default keys (the keymap's: the user can change them).
struct Def {
    pfe::Command cmd;
    std::vector<std::string> keys;
    pfe::KeyScope scope = pfe::KeyScope::Everywhere;
};
std::vector<Def>& defs() {
    static std::vector<Def> d;
    return d;
}

}  // namespace

bool haveDocument() { return app().doc() != nullptr; }

namespace {
std::vector<void (*)()>& registrars() {
    static std::vector<void (*)()> r;
    return r;
}
}  // namespace

MoreCommands::MoreCommands(void (*add)()) { registrars().push_back(add); }

namespace {
std::vector<std::string>& gaps() {
    static std::vector<std::string> g;
    return g;
}
}  // namespace

void menuGapBefore(const std::string& idOrMenu) { gaps().push_back(idOrMenu); }

namespace {
std::map<std::string, std::function<std::string()>>& whys() {
    static std::map<std::string, std::function<std::string()>> w;
    return w;
}
}  // namespace

void commandWhyNot(const std::string& id, std::function<std::string()> why) {
    whys()[id] = std::move(why);
    if (const pfe::Command* c = app().commands.find(id)) {
        pfe::Command copy = *c;
        copy.whyNot = whys()[id];
        app().commands.add(std::move(copy));
    }
}

std::wstring commandTip(const std::string& id) {
    const pfe::Command* c = app().commands.find(id);
    if (!c) return {};
    std::wstring label = widen(c->label);
    label.erase(std::remove(label.begin(), label.end(), L'&'), label.end());
    while (!label.empty() && label.back() == L'\x2026') label.pop_back();
    const auto& keys = app().keymap.keys(c->id);
    if (!keys.empty()) label += L" (" + widen(pfe::keysText(keys.front())) + L")";
    if (const std::wstring why = app().whyNot(id); !why.empty()) label += L"\n" + why;
    return label;
}

void registerMoreCommands() {
    for (auto add : registrars()) add();
}

void defineCommand(std::string id, std::string label, std::string menu, std::vector<std::string> keys, std::function<void()> run,
                   std::function<bool()> enabled, std::function<bool()> checked, bool radio, pfe::KeyScope scope) {
    Def d;
    d.cmd.id = std::move(id);
    d.cmd.label = std::move(label);
    d.cmd.menu = std::move(menu);
    d.cmd.run = std::move(run);
    d.cmd.enabled = std::move(enabled);
    d.cmd.checked = std::move(checked);
    d.cmd.radio = radio;
    d.keys = std::move(keys);
    d.scope = scope;
    defs().push_back(std::move(d));
}

namespace {
void def(std::string id, std::string label, std::string menu, std::vector<std::string> keys, std::function<void()> run,
         std::function<bool()> enabled = haveDocument, std::function<bool()> checked = {}, bool radio = false,
         pfe::KeyScope scope = pfe::KeyScope::Everywhere) {
    defineCommand(std::move(id), std::move(label), std::move(menu), std::move(keys), std::move(run), std::move(enabled), std::move(checked), radio,
                  scope);
}

void edited() { app().mapEdited(); }
void changed() { app().editorChanged(); }

void setMode(Mode m) {
    E().SetMode(m);
    changed();
}
void setTool(Tool t) {
    E().SetTool(t);
    changed();
}

void copyOrCut(bool cut, Editor::Grab what) {
    Editor& e = E();
    const int captured = cut ? e.Cut() : e.Copy(what);
    if (captured < 0) return app().status(widen(e.last_refusal), 1);
    const pfwin::TileRect f = e.ClipboardBounds();
    if (cut) {
        app().status(format(pfe::tr(L"Cut %ls"), plural(captured, L"unit", L"units").c_str()));
        edited();
    } else if (e.ClipboardHasTerrain()) {
        app().status(format(pfe::tr(L"Copied %d x %d tiles. Paste with Ctrl+V."), f.w, f.h));
    } else {
        app().status(format(pfe::tr(L"Copied %ls. Paste with Ctrl+V."), plural(captured, L"unit", L"units").c_str()));
    }
    changed();
}

void openMap() {
    const std::string last = app().text("File/Folder");
    // (a map, or a mod project's .w2proj: docs/MOD_PROJECTS.md 3.7)
    static const std::vector<FileFilter> filters = {{"Maps and mod projects (*.pud, *.w2proj)", "pud;PUD;w2proj"},
                                                    {"Warcraft II maps (*.pud)", "pud;PUD"},
                                                    {"Mod projects (*.w2proj)", "w2proj"},
                                                    {"All files", "*"}};
    const std::string path = openFileDialog(filters, last);
    if (path.empty()) return;
    const size_t slash = path.find_last_of("\\/");
    if (slash != std::string::npos) app().setText("File/Folder", path.substr(0, slash));
    app().openPath(path);
}

// The tab's map, in whatever workspace shows: a project's Save writes its map into the project from any of them.
Document* tabMap() {
    Document* d = app().activeDoc();
    return d && d->map ? d : nullptr;
}

void saveAs() {
    Document* d = tabMap();
    if (d && d->project) return void(saveProjectMapCopy(*d));  // (the tab keeps the project's map: mods/project_map.cpp)
    if (!d || !offerStartLocations(*d)) return;
    const std::string path = saveFileDialog(d->name.find('.') == std::string::npos ? d->name + ".pud" : d->name);
    if (!path.empty()) app().save(*d, path);
}

void save() {
    Document* d = tabMap();
    if (!d) return;
    if (d->project) return void(saveProjectMap(*d));  // into the project, a step of its history
    if (d->path.empty()) return saveAs();
    if (!offerStartLocations(*d)) return;
    app().save(*d, d->path);
}

void undo(bool redo) {
    Editor& e = E();
    // A stroke is one step when the button comes up: taking back half of it would leave the other half to land after.
    if (view().stroking()) return app().status(pfe::tr(L"Release the mouse button first: undo and redo wait for the end of the stroke"), 1);
    if (redo ? e.Redo() : e.Undo()) {
        app().status(redo ? pfe::tr(L"Redone") : pfe::tr(L"Undone"));
        edited();
        changed();
    }
}

void zoomTo(int percent) { view().zoomTo(percent), app().viewChanged(); }

}  // namespace

void registerCommands() {
    defs().clear();
    auto always = [] { return true; };
    // ---- File
    def("file.new", "&New map", "File", {"Ctrl+N"}, [] { showNewMap(); }, always);
    def("file.generate", "&Generate map…", "File", {"Ctrl+G"}, [] { showGenerate(); }, always);
    def("file.open", "&Open…", "File", {"Ctrl+O"}, openMap, always);
    def("file.archive", "Open from &archive…", "File", {}, [] { showOpenFromArchive(); }, [] { return app().data.ready(); });
    def("file.save", "&Save", "File", {"Ctrl+S"}, save, [] { return tabMap() != nullptr; });
    def("file.saveAs", "Save &as…", "File", {"Ctrl+Shift+S"}, saveAs, [] { return tabMap() != nullptr; });
    def("file.close", "&Close", "File", {"Ctrl+W"}, [] { app().closeDocument(app().active); }, [] { return app().activeDoc() != nullptr; });
    def("file.exit", "E&xit", "File", {"Alt+F4"}, [] { app().requestQuit(); }, always);

    // ---- Edit
    // In a project tab, the project's: the Map workspace alone undoes the map (docs/MOD_PROJECTS.md 3.6).
    def("edit.undo", "&Undo", "Edit", {"Ctrl+Z"}, [] { projectEditActive() ? projectStep(false) : undo(false); },
        [] { return projectEditActive() ? projectCanStep(false) : haveDoc() && E().CanUndo(); });
    def("edit.redo", "&Redo", "Edit", {"Ctrl+Y", "Ctrl+Shift+Z"}, [] { projectEditActive() ? projectStep(true) : undo(true); },
        [] { return projectEditActive() ? projectCanStep(true) : haveDoc() && E().CanRedo(); });
    def("edit.cut", "Cu&t", "Edit", {"Ctrl+X"}, [] { copyOrCut(true, Editor::Grab::kUnits); }, [] { return haveDoc() && E().HasSelection(); });
    def("edit.copy", "&Copy", "Edit", {"Ctrl+C"}, [] { copyOrCut(false, Editor::Grab::kByMode); },
        [] { return haveDoc() && (E().HasSelection() || !E().terrain_selection().empty()); });
    def("edit.copyTerrain", "Copy t&errain", "Edit", {}, [] { copyOrCut(false, Editor::Grab::kTerrain); });
    def("edit.copyUnits", "Copy u&nits", "Edit", {}, [] { copyOrCut(false, Editor::Grab::kUnits); });
    def("edit.paste", "&Paste", "Edit", {"Ctrl+V"}, [] {
            // Custom terrain's text (Copy as Text, or from someone else) is held as the stamp brush.
            if (pasteCustomTerrainText()) return;
            if (!E().HasClipboard()) return app().status(pfe::tr(L"The clipboard holds no map fragment and no custom terrain"), 1);
            // Armed, not pasted: only the pointer knows where it lands, so the map shows it under the cursor.
            E().BeginPaste();
            app().status(pfe::tr(L"Click where the paste goes. R turns it, F flips it, M mirrors it, 1 to 8 select the player, Esc cancels."));
            changed();
        },
        [] { return haveDoc() && (E().HasClipboard() || SDL_HasClipboardText()); });
    def("edit.flipClip", "&Flip left to right", "Edit/Turn the paste", {"Ctrl+H"}, [] { E().FlipClipboard(), changed(); },
        [] { return haveDoc() && E().HasClipboard(); });
    def("edit.mirrorClip", "&Mirror top to bottom", "Edit/Turn the paste", {"Ctrl+J"}, [] { E().MirrorClipboard(), changed(); },
        [] { return haveDoc() && E().HasClipboard(); });
    def("edit.rotateClip", "&Rotate quarter turn", "Edit/Turn the paste", {"Ctrl+R"}, [] { E().RotateClipboard(1), changed(); },
        [] { return haveDoc() && E().HasClipboard(); });
    def("edit.fitPaste", "Blend paste into s&urroundings", "Options", {}, [] { E().fit_pasted_edges = !E().fit_pasted_edges, changed(); },
        haveDoc, [] { return haveDoc() && E().fit_pasted_edges; });
    def("edit.fill", "F&ill terrain selection", "Edit", {}, [] {
            const int n = E().FillTerrainSelection();
            app().status(n > 0 ? format(pfe::tr(L"Filled %d tiles"), n) : std::wstring(pfe::tr(L"Nothing changed")), n == 0);
            if (n > 0) edited();
        },
        [] { return haveDoc() && !E().terrain_selection().empty(); });
    // Every slot the game supports, Neutral too, named by the core. Enabled on a map rather than on a selection: with
    // nothing selected the item says who the next unit placed is for, as the number keys do.
    for (int p : playerSlots())
        def("edit.assign." + std::to_string(p), playerMenuLabel(p), "Edit/&Assign to player", {}, [p] { giveToPlayer(p); });
    // Ticked for the selection's state (none when it is mixed); the count is of what changed, resources never.
    auto setActivity = [](bool active) {
        int moved = 0;
        for (int index : E().selected()) {
            pf_unit u{};
            if (pf_map_unit(E().map(), index, &u) == PF_OK && pf_unit_resource(u.type) == 0 && (pf_unit_value_is_passive(u.value) == 0) != active) ++moved;
        }
        if (!E().SetSelectedActivity(active ? 1 : 0)) return;
        app().status(format(pfe::tr(active ? (moved == 1 ? L"Made %d unit active" : L"Made %d units active")
                                           : (moved == 1 ? L"Made %d unit passive" : L"Made %d units passive")),
                            moved));
        edited();
    };
    def("edit.activate", "Set acti&ve", "Edit", {"Ctrl+Shift+A"}, [setActivity] { setActivity(true); },
        [] { return haveDoc() && E().HasSelection(); }, [] { return haveDoc() && E().SelectedActivity() == 1; });
    def("edit.deactivate", "Set &passive", "Edit", {"Ctrl+Shift+D"}, [setActivity] { setActivity(false); },
        [] { return haveDoc() && E().HasSelection(); }, [] { return haveDoc() && E().SelectedActivity() == 0; });
    def("edit.selectTiles", "Select &tiles", "Edit", {"Ctrl+T"}, [] { setTool(Tool::kRect); }, haveDoc,
        [] { return haveDoc() && E().tool() == Tool::kRect; });
    def("edit.selectUnits", "Se&lect units", "Edit", {"Ctrl+U"}, [] { setTool(Tool::kSelect); }, haveDoc,
        [] { return haveDoc() && E().tool() == Tool::kSelect; });
    def("edit.duplicate", "D&uplicate selection", "Edit", {"Ctrl+D"}, [] {
            if (E().PickUnitTypeOf(E().SelectedUnit()) >= 0) {
                E().SetMode(Mode::kUnit);
                E().SetTool(Tool::kPlace);
                if (const char* n = pf_unit_name(E().placing_type)) app().status(widen(n));
            }
            changed();
        },
        [] { return haveDoc() && E().HasSelection(); });
    def("edit.delete", "&Delete selection", "Edit", {"Del"}, [] { if (E().DeleteSelected()) edited(); },
        [] { return haveDoc() && E().HasSelection(); });

    // ---- View
    def("mode.terrain", "&Terrain", "View/Mode", {"T"}, [] { setMode(Mode::kTerrain); }, haveDoc,
        [] { return haveDoc() && E().mode() == Mode::kTerrain; }, true, pfe::KeyScope::Map);
    def("mode.units", "&Units", "View/Mode", {"U"}, [] { setMode(Mode::kUnit); }, haveDoc, [] { return haveDoc() && E().mode() == Mode::kUnit; },
        true, pfe::KeyScope::Map);
    def("mode.movement", "&Movement", "View/Mode", {"M"}, [] { setMode(Mode::kMovement); }, haveDoc,
        [] { return haveDoc() && E().mode() == Mode::kMovement; }, true, pfe::KeyScope::Map);
    def("mode.locations", "&Locations", "View/Mode", {"L"}, [] { setMode(Mode::kLocation); }, haveDoc,
        [] { return haveDoc() && E().mode() == Mode::kLocation; }, true, pfe::KeyScope::Map);
    def("tool.paint", "Paint", "", {"B"}, [] { setTool(Tool::kPaint); }, haveDoc, [] { return haveDoc() && E().tool() == Tool::kPaint; }, true,
        pfe::KeyScope::Map);
    def("tool.rect", "Select tiles", "", {}, [] { setTool(Tool::kRect); }, haveDoc, [] { return haveDoc() && E().tool() == Tool::kRect; }, true);
    def("tool.select", "Select units", "", {}, [] { setTool(Tool::kSelect); }, haveDoc, [] { return haveDoc() && E().tool() == Tool::kSelect; }, true);
    def("tool.place", "Place units", "", {"P"}, [] { setTool(Tool::kPlace); }, haveDoc, [] { return haveDoc() && E().tool() == Tool::kPlace; },
        true, pfe::KeyScope::Map);
    def("tool.erase", "Erase units", "", {}, [] { setTool(Tool::kErase); }, haveDoc, [] { return haveDoc() && E().tool() == Tool::kErase; }, true);
    struct Filter {
        const char* id;
        const char* label;
        int value;
    };
    static const Filter kFilters[] = {{"all", "&All", PF_UNITS_ALL}, {"none", "&None", PF_UNITS_NONE}, {"ground", "&Ground", PF_UNITS_GROUND},
                                      {"air", "&Flying", PF_UNITS_AIR}, {"buildings", "&Buildings", PF_UNITS_BUILDINGS}};
    for (const Filter& f : kFilters) {
        const int v = f.value;
        def(std::string("view.units.") + f.id, f.label, "View/Show &units", {}, [v] { E().unit_filter = v, changed(); }, haveDoc,
            [v] { return haveDoc() && E().unit_filter == v; }, true);
    }
    static const Filter kLayers[] = {{"none", "&None", PF_OVERLAY_NONE}, {"regions", "&Regions", PF_OVERLAY_REGIONS}, {"tiles", "&Tile IDs", PF_OVERLAY_TILES}};
    for (const Filter& f : kLayers) {
        const int v = f.value;
        def(std::string("view.layer.") + f.id, f.label, "View/&Layer", {}, [v] { E().overlay = v, changed(); }, haveDoc,
            [v] { return haveDoc() && E().overlay == v; }, true);
    }
    def("view.grid", "Tile &grid", "View", {"G"}, [] { E().show_grid = !E().show_grid, changed(); }, haveDoc,
        [] { return haveDoc() && E().show_grid; }, false, pfe::KeyScope::Map);
    def("view.special", "Mark &resources and start locations", "View", {}, [] { E().mark_special_units = !E().mark_special_units, changed(); },
        haveDoc, [] { return haveDoc() && E().mark_special_units; });
    def("view.activity", "&Active and passive", "View", {"A"}, [] { E().show_activity = !E().show_activity, changed(); }, haveDoc,
        [] { return haveDoc() && E().show_activity; }, false, pfe::KeyScope::Map);
    def("view.water", "Animate &water", "View", {}, [] {
            view().setWaterAnimated(!view().waterAnimated());
            app().setNumber("View/AnimateWater", view().waterAnimated());
        },
        always, [] { return view().waterAnimated(); });
    def("view.reach", "Sight and range of s&elected units", "View", {}, [] {
            view().showReach = !view().showReach;
            app().setNumber("View/Reach", view().showReach);
            view().invalidate();
        },
        always, [] { return view().showReach; });
    def("view.fit", "&Fit map", "View/&Zoom", {"0"}, [] { view().fit(), app().viewChanged(); }, haveDoc, {}, false, pfe::KeyScope::Map);
    def("view.zoomSel", "Zoom to &selection", "View/&Zoom", {"Ctrl+E"}, [] {
            const pfwin::TileRect r = E().SelectionBounds();
            if (r.w > 0) view().fitRect(r.x, r.y, r.w, r.h), app().viewChanged();
        },
        [] { return haveDoc() && E().SelectionBounds().w > 0; });
    def("view.zoomIn", "Zoom &in", "View/&Zoom", {"+", "=", "Ctrl+="}, [] { view().zoomStep(1), app().viewChanged(); }, haveDoc, {}, false,
        pfe::KeyScope::Map);
    def("view.zoomOut", "Zoom &out", "View/&Zoom", {"-", "Ctrl+-"}, [] { view().zoomStep(-1), app().viewChanged(); }, haveDoc, {}, false,
        pfe::KeyScope::Map);
    for (int z : {50, 100, 200, 400})
        def("view.zoom" + std::to_string(z), std::to_string(z) + "%", "View/&Zoom", z == 100 ? std::vector<std::string>{"Ctrl+0"} : std::vector<std::string>{},
            [z] { zoomTo(z); }, haveDoc,
            [z] { return haveDoc() && view().zoomPercent() == z; }, true);
    def("view.bars", "Tool bar and &status bar", "View", {}, [] { app().main->setBarsShown(!app().main->barsShown()); }, always,
        [] { return app().main->barsShown(); });
    def("view.keyHints", "&Key hints in status bar", "Options", {}, [] { app().main->setKeyHintsShown(!app().main->keyHintsShown()); },
        always, [] { return app().main->keyHintsShown(); });
    def("view.mapOnly", "&Map only", "View", {"F11"}, [] { app().main->setMapOnly(!app().main->mapOnly()); }, always,
        [] { return app().main->mapOnly(); });
    // Brings the History tab to the front rather than toggling it, so it is also a way to script a look at it.
    def("view.history", "Undo &history", "View/&Panels", {}, [] { app().main->showPanel("history"); }, always);
    def("view.resetLayout", "&Reset panels", "View/&Panels", {}, [] { app().main->resetLayout(); }, always);
    // A second palette of the same kind beside the one in use, with a pick of its own (StarDraft's duplicate box).
    def("view.duplicatePalette", "&Duplicate palette in use", "View/&Panels", {}, [] { app().main->duplicatePanel(app().main->activePalette()); },
        haveDoc);

    // ---- Symmetry
    // The mirrors first, so the submenu sits here in Edit; the turns, the centre and the options window follow from
    // symmetry_window.cpp.
    struct Mirror {
        const char* id;
        const char* label;
        int flag;
        const char* key;
    };
    static const Mirror kMirrors[] = {{"sym.lr", "Mirror &left and right", PF_MIRROR_LEFT_RIGHT, "F5"},
                                      {"sym.tb", "Mirror &top and bottom", PF_MIRROR_TOP_BOTTOM, "F6"},
                                      {"sym.d1", "Mirror across the &diagonal", PF_MIRROR_DIAG_NW_SE, "F7"},
                                      {"sym.d2", "Mirror across the &other diagonal", PF_MIRROR_DIAG_SW_NE, "F8"}};
    for (const Mirror& m : kMirrors) {
        const int f = m.flag;
        def(m.id, m.label, "Edit/&Symmetry", {m.key}, [f] { E().ToggleMirror(f), symmetryChanged(); }, haveDoc,
            [f] { return haveDoc() && (E().mirrors & f); });
    }

    // ---- Select
    def("edit.selectAll", "&All units", "Select", {"Ctrl+A"}, [] {
            if (E().mode() == Mode::kTerrain) E().SelectAllTerrain();
            else {
                E().SetMode(Mode::kUnit);
                E().SetTool(Tool::kSelect);
                E().SelectAll();
            }
            changed();
        });
    def("edit.selectNone", "&None", "Select", {"Esc"}, [] {
            // Esc puts the tool in hand down first: it is the loudest thing the key can be asked about.
            if (view().leaveActiveTool()) return;
            if (E().HasSelection()) E().ClearSelection();
            else E().ClearTerrainSelection();
            changed();
        });
    // In Terrain mode the tiles (the selection tools keep what it gives), else the units.
    def("edit.invert", "&Invert selection", "Select", {}, [] {
            if (E().mode() == Mode::kTerrain) {
                if (!Editor::IsTerrainSelectTool(E().tool())) E().SetTool(Tool::kRect);
                E().InvertTerrainSelection();
            } else {
                E().InvertSelection();
            }
            changed();
        });
    def("edit.sameType", "Same &type as selection", "Select", {}, [] { E().SelectSameType(), changed(); },
        [] { return haveDoc() && E().HasSelection(); });
    def("edit.sameOwner", "Same &player as selection", "Select", {}, [] { E().SelectSameOwner(), changed(); },
        [] { return haveDoc() && E().HasSelection(); });
    for (int p : playerSlots()) def("select.owner." + std::to_string(p), playerMenuLabel(p), "Select/By &player", {}, [p] { selectByPlayer(p); });

    registerMoreCommands();
    for (const char* g : {"file.save", "file.close", "edit.cut", "edit.fill", "edit.activate", "edit.selectTiles", "view.fit", "view.bars",
                          "map.placeStarts", "Units/Neutral", "edit.invert", "tools.replaceTerrain", "tools.ai", "tools.data", "help.update",
                          "help.about"})
        menuGapBefore(g);

    // Last, so it is at the bottom of Help, under what the other files add.
    def("help.about", "&About PUDForge…", "Help", {}, [] { showAbout(); }, always);

    // The reasons a gray command gives (UX-41): the common ones here, the rest beside their commands.
    const auto selectUnits = [] { return std::string("Select units first: Ctrl+U, then click or drag over them"); };
    const auto clip = [] { return std::string("Copy part of the map first (Ctrl+C)"); };
    for (const char* id : {"edit.cut", "edit.duplicate", "edit.delete", "edit.activate", "edit.deactivate", "edit.sameType", "edit.sameOwner"})
        whys().emplace(id, [selectUnits] { return haveDoc() ? selectUnits() : std::string(); });
    for (const char* id : {"edit.flipClip", "edit.mirrorClip", "edit.rotateClip"})
        whys().emplace(id, [clip] { return haveDoc() ? clip() : std::string(); });
    whys().emplace("edit.copy", [] { return haveDoc() ? std::string("Select tiles or units first") : std::string(); });
    whys().emplace("edit.undo", [] { return haveDoc() ? std::string("Nothing to undo on this map") : std::string(); });
    whys().emplace("edit.redo", [] { return haveDoc() ? std::string("Nothing to redo: Undo something first") : std::string(); });
    whys().emplace("edit.paste", [] {
        return haveDoc() ? std::string("The clipboard holds no map fragment and no custom terrain: copy something first (Ctrl+C)") : std::string();
    });
    whys().emplace("edit.fill", [] { return haveDoc() ? std::string("Select tiles first: Ctrl+T, then drag over the map") : std::string(); });
    whys().emplace("view.zoomSel", [] { return haveDoc() ? std::string("Select tiles or units first") : std::string(); });
    whys().emplace("file.archive", [] { return std::string("Select the Warcraft II data first (Tools > Select Warcraft II Data)"); });
    for (Def& d : defs())
        if (auto w = whys().find(d.cmd.id); w != whys().end() && !d.cmd.whyNot) d.cmd.whyNot = w->second;
    // In Locations mode the same commands are about the locations (location_tool.cpp).
    for (Def& d : defs())
        if (const LocationCommand* l = locationCommand(d.cmd.id)) {
            d.cmd.run = [l, run = d.cmd.run] {
                if (!locationMode() || !l->can(*app().doc()) || !l->run(*app().doc())) run();
            };
            d.cmd.enabled = [l, id = d.cmd.id, can = d.cmd.enabled] {
                const bool own = locationMode();
                if (own && l->can(*app().doc())) return true;
                return (!own || id == "edit.paste") && (!can || can());
            };
            d.cmd.whyNot = [why = d.cmd.whyNot] { return locationMode() ? std::string("Select a location first") : why ? why() : std::string(); };
        }
    for (const Def& d : defs()) app().commands.add(d.cmd);
    std::vector<pfe::KeyCommand> keys;
    for (const Def& d : defs()) {
        pfe::KeyCommand k;
        k.id = d.cmd.id;
        k.scope = d.scope;
        for (const std::string& t : d.keys)
            if (auto s = pfe::parseKeys(t)) k.defaults.push_back(*s);
        keys.push_back(k);
    }
    // A two-key shortcut for every menu command with no key (StarDraft's SHL-32): Ctrl+K the View menu's, Ctrl+Shift+K
    // File, Tools and Help, Ctrl+Shift+L Edit and Select, Ctrl+Shift+J Map and Units.
    pfe::addChordDefaults(keys, app().commands,
                          {{"View", "Ctrl+K"}, {"File", "Ctrl+Shift+K"}, {"Tools", "Ctrl+Shift+K"}, {"Help", "Ctrl+Shift+K"},
                           {"Edit", "Ctrl+Shift+L"}, {"Select", "Ctrl+Shift+L"}, {"Map", "Ctrl+Shift+J"}, {"Units", "Ctrl+Shift+J"}},
                          app().keymap.fixed());
    app().keymap.setCommands(keys);
    // The user's own keys (Tools > Keyboard Shortcuts).
    std::map<std::string, std::vector<std::string>> changes;
    for (const std::string& name : app().settings().names("Keys/"))
        if (auto l = app().settings().list(name)) changes[name.substr(5)] = *l;
    app().keymap.loadOverrides(changes);
}

std::vector<kit::MenuGroup> buildMenus() {
    // The menus in the order of the bar; each command is in its menu in the order it was added.
    static const char* const kBar[] = {"File", "Edit", "View", "Map", "Units", "Select", "Tools", "Game", "Help"};
    std::vector<kit::MenuGroup> out;
    auto sep = [] {
        kit::MenuItem s;
        s.separator = true;
        return s;
    };
    std::function<std::vector<kit::MenuItem>(const std::string&)> itemsOf = [&](const std::string& menu) {
        std::vector<kit::MenuItem> items;
        std::vector<std::string> subs;
        std::string lastGroup;
        auto gap = [&](const std::string& key) {
            if (!items.empty() && !items.back().separator && std::find(gaps().begin(), gaps().end(), key) != gaps().end()) items.push_back(sep());
        };
        for (const pfe::Command& c : app().commands.all()) {
            if (c.menu == menu) gap(c.id), items.push_back(app().item(c.id));
            else if (c.menu.size() > menu.size() + 1 && c.menu.compare(0, menu.size() + 1, menu + "/") == 0) {
                const std::string sub = c.menu.substr(0, c.menu.find('/', menu.size() + 1));
                if (std::find(subs.begin(), subs.end(), sub) == subs.end()) {
                    subs.push_back(sub);
                    gap(sub);
                    kit::MenuItem m;
                    m.label = widen(sub.substr(menu.size() + 1));
                    m.label.erase(std::remove(m.label.begin(), m.label.end(), L'&'), m.label.end());
                    m.sub = itemsOf(sub);
                    m.enabled = std::any_of(m.sub.begin(), m.sub.end(), [](const kit::MenuItem& i) { return i.enabled || !i.sub.empty(); });
                    items.push_back(std::move(m));
                }
            }
        }
        return items;
    };
    for (const char* name : kBar) {
        kit::MenuGroup g;
        g.label = widen(name);
        g.items = itemsOf(name);
        if (std::string(name) == "File") {
            // The recent files before Exit.
            kit::MenuItem recent;
            recent.label = pfe::tr(L"Recent files");
            // Numbered, newest first (a number key picks one); "None" when empty (SHL-37).
            const std::vector<std::string> list = app().recent();
            for (size_t i = 0; i < list.size(); ++i) {
                kit::MenuItem r;
                const std::string p = list[i];
                r.label = widen(pfe::recentMenuLabel(i, p));
                r.shortcut = widen(pfe::folderOf(p));
                r.tip = widen(p);
                r.run = [p] { app().later([p] { app().openRecent(p); }); };
                recent.sub.push_back(r);
            }
            if (recent.sub.empty()) {
                kit::MenuItem none;
                none.label = pfe::tr(L"None");
                none.enabled = false;
                recent.sub.push_back(none);
            }
            auto exitAt = std::find_if(g.items.begin(), g.items.end(), [](const kit::MenuItem& i) { return i.label == L"Exit"; });
            // Exit last: the commands other files add come after it in the list (the mod project's).
            if (exitAt != g.items.end() && exitAt + 1 != g.items.end()) {
                kit::MenuItem exit = *exitAt;
                exitAt = g.items.erase(exitAt);
                if (exitAt != g.items.begin() && (exitAt - 1)->separator) exitAt = g.items.erase(exitAt - 1);
                g.items.push_back(exit);
                exitAt = g.items.end() - 1;
            }
            exitAt = g.items.insert(exitAt, sep());
            exitAt = g.items.insert(exitAt, recent);
            g.items.insert(exitAt, sep());
        }
        if (std::string(name) == "Edit" && haveDoc()) {
            // "Undo Paint Terrain": which step a press takes back. Rebuilt on every map change, so it follows the history.
            const int at = E().HistoryPosition();
            for (kit::MenuItem& m : g.items) {
                if (m.label == L"Undo" && E().CanUndo()) m.label += L" " + widen(E().HistoryName(at - 1));
                else if (m.label == L"Redo" && E().CanRedo()) m.label += L" " + widen(E().HistoryName(at));
            }
        }
        if (std::string(name) == "View") {
            // The panels, each with a check while it is shown.
            for (kit::MenuItem& m : g.items)
                if (m.label == L"Panels") {
                    std::vector<kit::MenuItem> ps;
                    for (auto& p : app().main->panels()) {
                        kit::MenuItem i;
                        i.label = p->name();
                        const std::string id = p->key();
                        i.checked = !app().main->layoutModel().isHidden(id) &&
                                    (app().main->layoutModel().isDocked(id) || app().main->layoutModel().isFloating(id));
                        i.run = [id] { app().main->togglePanel(id); };
                        ps.push_back(i);
                    }
                    ps.push_back(sep());
                    for (auto& i : m.sub) ps.push_back(i);
                    m.sub = ps;
                    m.enabled = true;
                }
            // The rail's items of the active tab, in its order, each with its key (Ctrl+1 to Ctrl+9 by place, SHL-14).
            kit::MenuItem ws;
            ws.label = L"Workspaces";
            const std::vector<pfe::RailItem> items = activeRailItems();
            const pfe::Workspace on = shownWorkspace();
            for (size_t i = 0; i < items.size(); ++i) {
                kit::MenuItem it;
                it.label = items[i].label;
                const auto& keys = app().keymap.keys(pfe::railKeyCommand(int(i) + 1));
                if (!keys.empty()) it.shortcut = widen(pfe::keysText(keys.front()));
                it.checked = activeDocKind() != pfe::DocKind::None && items[i].ws == on && items[i].ws != pfe::Workspace::Help;
                it.radio = true;
                it.tip = railTip(items, i);
                const std::string id = items[i].command;
                it.run = [id] { app().later([id] { app().run(id); }); };
                ws.sub.push_back(it);
            }
            auto at = std::find_if(g.items.begin(), g.items.end(), [](const kit::MenuItem& i) { return i.label == L"Panels"; });
            g.items.insert(at, ws);
        }
        if (!g.items.empty()) out.push_back(std::move(g));
    }
    // The labels in the language in use (docs/REWRITE.md, "Strings": the commands' labels are English where they are
    // defined and translated here, where the menus are built); after the code above, which finds items by their English.
    std::function<void(std::vector<kit::MenuItem>&)> translate = [&](std::vector<kit::MenuItem>& items) {
        for (kit::MenuItem& m : items) {
            if (!m.label.empty()) m.label = pfe::tr(m.label);
            translate(m.sub);
        }
    };
    for (kit::MenuGroup& g : out) {
        g.label = pfe::tr(g.label);
        translate(g.items);
    }
    return out;
}

}  // namespace pfapp
