// The Tools menu: Convert Units, AI Scripts, Export to a PNG, Log, Select Warcraft II Data and Options; and the offer
// of start locations before a save.

#include <algorithm>
#include <cstring>
#include <memory>

#include "app_commands.h"
#include "check_box.h"
#include "immersive.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "file_write.h"
#include "form.h"
#include "hd_art.h"
#include "label.h"
#include "list_view.h"
#include "text.h"
#include "text_field.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

bool haveDoc() { return app().doc() != nullptr; }

// ------------------------------------------------------------------ convert units

void showConvertUnits() {
    Document* doc = app().doc();
    if (!doc) return;
    Editor& ed = *doc->ed;
    // The units a map may hold, in the palette's order.
    std::vector<int> ids;
    std::vector<kit::DropdownItem> items;
    int at = 0;
    for (int id = 0; id < PF_UNIT_COUNT; ++id) {
        if (pf_unit_is_unused(id) || pf_unit_never_offered(id)) continue;
        if (id == ed.placing_type) at = int(ids.size());
        ids.push_back(id);
        const char* name = pf_unit_name(id);
        kit::DropdownItem item{name ? widen(name) : L"?"};
        item.image = unitIcon(id, 0).bitmap;
        items.push_back(std::move(item));
    }
    kit::Dropdown from(items, at), to(items, at);
    from.searchable = to.searchable = true;
    // Off by default: the whole map is what this tool is for, and a scope that silently followed a selection made
    // somewhere else is how you convert three units and wonder where the rest went.
    kit::CheckBox selectedOnly(L"Only the selected units", false);
    selectedOnly.setEnabled(ed.HasSelection());
    kit::Label note;
    note.setWrap(true);
    note.setTone(kit::LabelTone::Dim);
    kit::Form form;
    form.setLabelWidth(90);
    form.addRow(L"Turn every", from);
    form.addRow(L"into", to);
    form.addRow(L"", selectedOnly);

    kit::Dialog d;
    auto refresh = [&] {
        const int f = ids[size_t(std::max(0, from.value()))], t = ids[size_t(std::max(0, to.value()))];
        if (f == t) {
            note.setText(L"Select two different unit types.");
            d.setEnabledFor(1, false);
            return;
        }
        // The count is the editor's, and so is the conversion, so the two cannot disagree about the scope.
        const int n = ed.CountUnitsOfType(f, selectedOnly.on());
        const char* name = pf_unit_name(f);
        note.setText(format(selectedOnly.on() ? L"The selection holds %d %ls." : L"The map holds %d %ls.", n, name ? widen(name).c_str() : L""));
        d.setEnabledFor(1, n > 0);
    };
    from.onChange = to.onChange = [&](int) { refresh(); };
    selectedOnly.onChange = [&](bool) { refresh(); };

    Pane pane;
    pane.add(form, {});
    pane.add(note, {});
    const int w = kit::px(400);
    form.setFrame({0, 0, w, 0});
    const int fh = form.contentHeight();
    pane.place = [&](Pane& p) {
        form.setFrame({0, 0, p.width(), fh});
        note.setFrame({0, fh + kit::px(4), p.width(), p.height()});
    };
    d.setContent(pane);
    d.setButtons({{L"Convert", 1, true}, {L"Cancel", 0, false, true}});
    refresh();
    if (runDialog(d, L"Convert Units", w, fh + kit::px(44)) != 1) return;
    const int f = ids[size_t(from.value())], t = ids[size_t(to.value())];
    const Editor::BulkResult r = ed.ReplaceUnitType(f, t, selectedOnly.on());
    const char* name = pf_unit_name(f);
    if (r.changed > 0) {
        app().status(format(L"Converted %d %ls; %d could not stand there.", r.changed, name ? widen(name).c_str() : L"", r.skipped));
        app().mapEdited();
    } else {
        app().status(L"Nothing converted.", 1);
    }
}

// ------------------------------------------------------------------ AI scripts

// The core hands back the full length so a caller can size a buffer and ask again; this is that, once.
std::wstring aiText(int (*fn)(const pf_ai_scripts*, int, char*, int), const pf_ai_scripts* s, int i) {
    const int need = fn(s, i, nullptr, 0);
    if (need <= 0) return {};
    std::string buf(size_t(need) + 1, '\0');
    fn(s, i, buf.data(), int(buf.size()));
    buf.resize(std::strlen(buf.c_str()));
    return widen(buf);
}

// Read-only: a PUD stores the script *number*, not the script, so this shows the game's own table, which is what makes
// "what does AI 12 actually do" answerable.
void showAiScripts() {
    pf_ai_scripts* scripts = app().data.openAiScripts();
    if (!scripts) {
        message(L"AI Scripts", L"The AI scripts live in the game's own files. Point PUDForge at Warcraft II first.");
        return;
    }
    const int count = pf_ai_scripts_count(scripts);
    kit::ListView list;
    list.setCount(count);
    list.label = [](int i) {
        const char* name = pf_ai_name(i);
        return format(L"%3d  %ls", i, name ? widen(name).c_str() : L"");
    };
    kit::TextField summary, listing;
    for (kit::TextField* f : {&summary, &listing}) f->setMultiline(true), f->setReadOnly(true);
    summary.setWrap(true);
    listing.setWrap(false);
    listing.setFont({draw::Face::Mono});
    auto show = [&] {
        const int i = list.cursor();
        if (i < 0 || i >= count) return;
        summary.setText(aiText(&pf_ai_script_summary, scripts, i));
        listing.setText(aiText(&pf_ai_script_listing, scripts, i));
        // From the top: setText leaves the caret, and the view, at the end.
        summary.scrollToLine(0);
        listing.scrollToLine(0);
    };
    list.onSelect = show;
    Pane pane;
    pane.add(list, {});
    pane.add(summary, {});
    pane.add(listing, {});
    pane.place = [&](Pane& p) {
        const int lw = kit::px(220), g = kit::px(12), sh = kit::px(110);
        list.setFrame({0, 0, lw, p.height()});
        summary.setFrame({lw + g, 0, p.width(), sh});
        listing.setFrame({lw + g, sh + kit::px(8), p.width(), p.height()});
    };
    if (count > 0) list.selectOnly(0), show();
    kit::Dialog d;
    d.setContent(pane);
    d.setResizable(true);
    d.setButtons({{L"Close", 0, true, true}});
    runDialog(d, L"AI Scripts", kit::px(820), kit::px(500));
    pf_ai_scripts_free(scripts);
}

// ------------------------------------------------------------------ export to a PNG

void showExportPng() {
    Document* doc = app().doc();
    if (!doc) return;
    const pf_map* map = doc->map;
    const pfwin::TileRect sel = doc->ed->terrain_selection();
    kit::CheckBox units(L"Units", true), grid(L"Tile grid", false), onlySel(L"Only the terrain rectangle", false);
    // Only offered when there is one to offer.
    onlySel.setEnabled(!sel.empty());
    std::vector<kit::DropdownItem> scales;
    for (int i = 1; i <= 4; ++i) scales.push_back({format(L"%d x", i)});
    kit::Dropdown scale(scales, 0);
    kit::Label size;
    size.setTone(kit::LabelTone::Dim);
    auto region = [&] {
        const bool useSel = onlySel.on() && !sel.empty();
        return pfwin::TileRect{useSel ? sel.x : 0, useSel ? sel.y : 0, useSel ? sel.w : pf_map_width(map), useSel ? sel.h : pf_map_height(map)};
    };
    auto refresh = [&] {
        const pfwin::TileRect r = region();
        const int s = scale.value() + 1;
        size.setText(format(L"%d x %d pixels", r.w * 32 * s, r.h * 32 * s));
    };
    onlySel.onChange = [&](bool) { refresh(); };
    scale.onChange = [&](int) { refresh(); };
    refresh();
    kit::Form form;
    form.setLabelWidth(70);
    form.addRow(L"", units);
    form.addRow(L"", grid);
    form.addRow(L"", onlySel);
    form.addRow(L"Scale", scale);
    form.addRow(L"", size);
    const int w = kit::px(340);
    form.setFrame({0, 0, w, 0});
    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{L"Export...", 1, true}, {L"Cancel", 0, false, true}});
    if (runDialog(d, L"Export the Map to a PNG", w, form.contentHeight()) != 1) return;

    const pfwin::TileRect r = region();
    const int s = scale.value() + 1;
    pf_render_options o{};
    o.x0 = r.x, o.y0 = r.y, o.cols = r.w, o.rows = r.h;
    o.art = app().art();
    o.sprites = units.on() ? doc->sprites : nullptr;
    o.overlay = PF_OVERLAY_NONE;
    o.grid = grid.on() ? 1 : 0;
    o.placeholders = 1;
    // Every unit facing the same way, so two exports of one map can be compared.
    o.vary_facing = 0;
    const int needed = pf_map_compose_region(map, &o, nullptr, 0);
    std::vector<uint32_t> px(size_t(std::max(0, needed)));
    if (needed <= 0 || pf_map_compose_region(map, &o, px.data(), px.size()) != needed) return app().status(L"Could not write the image.", 2);
    const int pw = r.w * 32, ph = r.h * 32, ow = pw * s, oh = ph * s;
    if (s > 1) {
        // Nearest neighbour, by whole pixels: the artwork is pixel art, and smoothing it would be a lie about the map.
        std::vector<uint32_t> big(size_t(ow) * size_t(oh));
        for (int y = 0; y < oh; ++y) {
            const uint32_t* in = px.data() + size_t(y / s) * size_t(pw);
            uint32_t* row = big.data() + size_t(y) * size_t(ow);
            for (int x = 0; x < ow; ++x) row[x] = in[x / s];
        }
        px.swap(big);
    }
    const std::string stem = doc->name.substr(0, doc->name.find_last_of('.'));
    std::string path = saveFileDialog((stem.empty() ? std::string("map") : stem) + ".png", {{"PNG images (*.png)", "png;PNG"}, {"All files", "*"}});
    if (path.empty()) return;
    if (path.find('.', path.find_last_of("\\/") + 1) == std::string::npos) path += ".png";
    size_t len = 0;
    uint8_t* png = pf_png_encode(px.data(), ow, oh, &len);
    std::string error;
    const bool ok = png && pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(png), len), error);
    if (png) pf_buffer_free(png);
    if (!ok) return app().status(L"Could not write the image.", 2);
    app().status(format(L"Wrote %ls, %d x %d pixels.", widen(path).c_str(), ow, oh));
    app().log(format(L"Exported %ls", widen(path).c_str()));
}

// ------------------------------------------------------------------ select Warcraft II data

// Everything drawn from the old folder's artwork, again from the new one.
void gameDataChanged() {
    forgetUnitIcons();
    for (auto& d : app().docs) {
        if (d->sprites) pf_sprite_set_free(d->sprites);
        d->sprites = pf_sprite_set_create();
        if (d->sprites) app().data.addMissingSprites(d->map, d->sprites);
    }
    if (app().main) {
        app().main->mapChanged(true);
        app().main->editorChanged();
        app().main->menusChanged();
    }
    app().status(L"Warcraft II data: " + widen(app().data.folder()));
    app().log(L"Warcraft II data: " + widen(app().data.folder()));
}

// A list rather than a folder picker on its own: the two products carry different drawings of the same units and a
// machine can have both, so this is a choice, not a search. Browse is still there for a copy nowhere near where an
// installer would have put it.
void showGameData() {
    // One folder can be found twice, by the registry with one kind of slash and by the usual places with the other.
    auto key = [](std::string p) {
        for (char& c : p) c = c == '\\' ? '/' : (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
        while (!p.empty() && p.back() == '/') p.pop_back();
        return p;
    };
    std::vector<GameInstall> found;
    for (const GameInstall& g : findGameInstalls())
        if (std::none_of(found.begin(), found.end(), [&](const GameInstall& k) { return key(k.path) == key(g.path); })) found.push_back(g);
    // The folder in use belongs in the list even where the search cannot see it (a copy beside the program).
    const std::string current = app().data.folder();
    if (!current.empty() && std::none_of(found.begin(), found.end(), [&](const GameInstall& g) { return key(g.path) == key(current); }))
        found.insert(found.begin(), {"In use", current});
    kit::Label head(found.empty() ? L"PUDForge draws maps with Warcraft II's own artwork, read from the copy you already own. None was "
                                    L"found here: use Browse to point at one."
                                  : L"PUDForge draws maps with Warcraft II's own artwork, read from the copy you already own. Choose "
                                    L"which one to use.");
    head.setWrap(true);
    kit::Label note(L"Choosing an installation reloads the artwork straight away. Closing this keeps the one already in use.",
                    kit::LabelTone::Dim);
    note.setWrap(true);
    kit::ListView list;
    list.setColumns({{L"Installation", 190}, {L"Folder", 0}});
    list.cell = [&](int i, size_t k) { return widen(k == 0 ? found[size_t(i)].label : found[size_t(i)].path); };
    list.setEmptyHint(L"No installation found");
    list.setCount(int(found.size()));
    // On the folder in use, so that OK confirms the current choice rather than switching to whichever is listed first.
    for (int i = 0; i < int(found.size()); ++i)
        if (key(found[size_t(i)].path) == key(current) || i == 0) list.selectOnly(i);
    kit::Dialog d;
    enum { kCancel = 0, kOk = 1, kBrowse = 2 };
    list.onActivate = [&](int) { d.close(kOk); };
    list.onSelect = [&] { d.setEnabledFor(kOk, list.cursor() >= 0); };
    Pane pane;
    pane.add(head, {});
    pane.add(list, {});
    pane.add(note, {});
    pane.place = [&](Pane& p) {
        const int hh = kit::px(44), nh = kit::px(40), g = kit::px(10);
        head.setFrame({0, 0, p.width(), hh});
        list.setFrame({0, hh + g, p.width(), p.height() - nh - g});
        note.setFrame({0, p.height() - nh, p.width(), p.height()});
    };
    d.setContent(pane);
    d.setButtons({{L"Browse...", kBrowse, false, false, true, 0, true}, {L"OK", kOk, true}, {L"Cancel", kCancel, false, true}});
    d.setEnabledFor(kOk, !found.empty());
    d.stepped = [&](int) {
        const std::string folder = pickFolder(current);
        if (folder.empty()) return;
        const std::string data = findDataIn(folder);
        if (data.empty()) return message(L"Select Warcraft II Data", L"No Warcraft II data in that folder. Point at the folder the game is installed in.", true);
        found.push_back({"Chosen", data});
        list.setCount(int(found.size()));
        list.selectOnly(int(found.size()) - 1);
        list.ensureVisible(int(found.size()) - 1);
        d.setEnabledFor(kOk, true);
    };
    if (runDialog(d, L"Select Warcraft II Data", kit::px(560), kit::px(300)) != kOk) return;
    const int row = list.cursor();
    if (row < 0 || row >= int(found.size())) return;
    const std::string chosen = found[size_t(row)].path;
    if (key(chosen) == key(current)) return;
    if (!app().data.adoptTree(chosen)) {
        message(L"Select Warcraft II Data", L"No Warcraft II data in that folder. Point at the folder the game is installed in.", true);
        return;
    }
    app().setText("Game/Path", chosen);
    app().attachArt();
    gameDataChanged();
}

// ------------------------------------------------------------------ options

const Editor::Option* option(const char* name) {
    for (const Editor::Option& o : Editor::SavedOptions())
        if (std::string(o.name) == name) return &o;
    return nullptr;
}

// What the options show when no map is open: the saved value, as the next map gets it.
int savedOption(const Editor::Option& o) {
    if (Editor* e = app().ed()) return o.get(*e);
    return app().number(std::string("Editor/") + o.name, o.fallback);
}

void setOption(const Editor::Option& o, int v) {
    app().setNumber(std::string("Editor/") + o.name, v);
    for (auto& d : app().docs) o.set(*d->ed, v);
}

// Forgets the settings file's every value, so a setting added later cannot be the one thing a reset forgets to forget,
// and writes nothing more this session: the running window keeps its layout (moving everything mid-edit is worse than
// waiting for the restart), but writing it all back on the way out would undo the reset.
void forgetEverything() {
    pfe::Settings& s = app().settings();
    for (const std::string& name : s.names()) s.remove(name);
    app().settingsOff = true;
    if (app().main) app().main->menusChanged();  // the recent files are a menu
}

void showOptions() {
    struct Tick {
        const char* option;  // an Editor option, or null for a View/ setting
        const char* setting;
        int fallback;
        std::unique_ptr<kit::CheckBox> box;
    };
    auto editorTick = [](const char* name, const wchar_t* label) {
        Tick t{name, nullptr, 0, std::make_unique<kit::CheckBox>(label)};
        t.box->setPlainLabel(true);
        if (const Editor::Option* o = option(name)) t.fallback = o->fallback, t.box->setOn(savedOption(*o) != 0);
        return t;
    };
    auto viewTick = [](const char* setting, int fallback, const wchar_t* label) {
        Tick t{nullptr, setting, fallback, std::make_unique<kit::CheckBox>(label)};
        t.box->setPlainLabel(true);
        t.box->setOn(app().number(setting, fallback) != 0);
        return t;
    };
    std::vector<Tick> terrain, placement, display;
    terrain.push_back(editorTick("FitEdges", L"Adjust surrounding terrain when editing"));
    terrain.push_back(editorTick("FitPasted", L"Adjust edges when pasting"));
    terrain.push_back(editorTick("KeepStranded", L"Keep units the terrain no longer supports"));
    placement.push_back(editorTick("AllowIllegal", L"Allow placing units at illegal positions"));
    placement.push_back(editorTick("AllowStacked", L"Allow units on top of each other"));
    placement.push_back(editorTick("MarkSpecial", L"Mark special units"));
    display.push_back(viewTick("View/VaryFacing", 1, L"Vary rotation"));
    // Off unless asked for: the clips are read out of the game's archives like every other byte of artwork.
    display.push_back(viewTick("View/UnitSounds", 0, L"Play unit sounds"));
    // With it off the palette follows the chosen player and handing a unit to the other race converts it.
    display.push_back(editorTick("ShowAllRaces", L"Unit Toolbar: Show units from all races"));
    // A warning rather than a preference: five of these are slots the game has no unit for, and a map that places one
    // crashes it.
    display.push_back(editorTick("OfferUnusedUnits", L"Offer unused and special units (may crash the game)"));
    kit::Dropdown art({{L"Command icons"}, {L"Unit sprites"}}, std::clamp(app().number("View/UnitArt", 0), 0, 1));
    // Hidden until the About window's logo unlocks it: shown, but disabled and "Locked".
    // Offered only where it can do something: on most installs (War2Combat alone) a tick here would change nothing.
    const bool hdAvailable = hdArtAvailable();
    kit::CheckBox remastered(L"Remastered artwork when zoomed in", hdArtWanted() && hdAvailable);
    remastered.setPlainLabel(true);
    remastered.setEnabled(hdAvailable);
    kit::CheckBox immersive(L"Immersive mode", immersiveOn());
    immersive.setPlainLabel(true);
    immersive.setEnabled(immersiveUnlocked());

    kit::Form form;
    form.setLabelWidth(100);
    // A changed setting's label is green, so what differs from a new install shows at a glance.
    auto mark = [](Tick& t) { t.box->setChanged(int(t.box->on()) != t.fallback); };
    auto rows = [&](const wchar_t* section, std::vector<Tick>& ticks) {
        form.addSection(section);
        for (Tick& t : ticks) {
            mark(t);
            kit::CheckBox* box = t.box.get();
            box->onChange = [&t, mark](bool) { mark(t); };
            form.addRow(L"", *box);
        }
    };
    rows(L"Terrain", terrain);
    rows(L"Unit placement", placement);
    form.addSection(L"Unit display");
    art.setChanged(art.value() != 0);
    art.onChange = [&](int v) { art.setChanged(v != 0); };
    form.addRow(L"Unit artwork", art);
    for (Tick& t : display) {
        mark(t);
        t.box->onChange = [&t, mark](bool) { mark(t); };
        form.addRow(L"", *t.box);
    }
    form.addSection(L"Artwork");
    remastered.setChanged(remastered.on());
    remastered.onChange = [&](bool on) { remastered.setChanged(on); };
    form.addRow(L"", remastered, hdAvailable ? kit::RowMark::Normal : kit::RowMark::Disabled);
    if (!hdAvailable) form.addNote(L"Needs Warcraft II Remastered, which is not installed on this computer.");
    form.addSection(L"Feedback");
    immersive.setChanged(immersive.on());
    immersive.onChange = [&](bool on) { immersive.setChanged(on); };
    form.addRow(immersiveUnlocked() ? L"" : L"Locked", immersive, immersiveUnlocked() ? kit::RowMark::Normal : kit::RowMark::Disabled);
    const int w = kit::px(470);
    form.setFrame({0, 0, w, 0});

    kit::Dialog d;
    enum { kCancel = 0, kOk = 1, kReset = 2 };
    d.setContent(form);
    // At the other side of the row: the one button here that discards something.
    d.setButtons({{L"Reset Everything...", kReset, false, false, true, 0, true}, {L"OK", kOk, true}, {L"Cancel", kCancel, false, true}});
    d.stepped = [&](int) {
        if (ask(L"Reset PUDForge",
                L"Forget everything PUDForge has remembered?\n\n- Options and editing preferences\n- Window size, panels, tool bar and view "
                L"settings\n- The list of recent maps\n- Where Warcraft II is installed\n\nThe maps you have open are not touched, and no file "
                L"on disk is deleted.",
                {{L"Reset", 1}, {L"Cancel", 0, true, true}}) != 1)
            return;
        forgetEverything();
        message(L"Reset PUDForge",
                L"PUDForge has forgotten its settings.\n\nThey go back to the defaults the next time it starts, and it will ask again where "
                L"Warcraft II is installed.");
        // Closed rather than left open: OK would write the very settings that were just deleted back out.
        d.close(kCancel);
    };
    if (runDialog(d, L"Options", w, form.contentHeight()) != kOk) return;
    for (auto* list : {&terrain, &placement, &display})
        for (Tick& t : *list) {
            if (t.option) {
                if (const Editor::Option* o = option(t.option)) setOption(*o, t.box->on() ? 1 : 0);
            } else {
                app().setNumber(t.setting, t.box->on() ? 1 : 0);
            }
        }
    app().setNumber("View/UnitArt", std::max(0, art.value()));
    if (immersiveUnlocked()) setImmersiveOn(immersive.on());
    if (hdAvailable && remastered.on() != hdArtWanted()) setHdArt(remastered.on());
    // What a unit looks like, not anything about the map: nothing here marks it changed.
    if (app().main) {
        app().main->mapChanged(false);
        app().main->editorChanged();
        app().main->menusChanged();
    }
}

void addToolsCommands() {
    auto always = [] { return true; };
    defineCommand("tools.convert", "&Convert Units...", "Tools", {}, showConvertUnits, haveDoc);
    defineCommand("tools.ai", "AI &Scripts...", "Tools", {}, showAiScripts, [] { return app().data.ready(); });
    defineCommand("tools.png", "&Export to a PNG...", "Tools", {}, showExportPng, haveDoc);
    defineCommand("tools.log", "&Log", "Tools", {"Ctrl+L"}, [] {
        if (app().main) app().main->showPanel("log");
    }, always);
    defineCommand("tools.data", "Select Warcraft II &Data...", "Tools", {}, showGameData, always);
    defineCommand("tools.options", "&Options...", "Tools", {}, showOptions, always);
}
MoreCommands registerTools(addToolsCommands);

}  // namespace

// A map with units on it and fewer than two places to start from is one the game will not begin a match on, and
// nothing about opening it says so; saving is the moment it stops being a work in progress. Asked rather than done:
// a campaign map really can have one start location.
void offerStartLocations(Document& d) {
    const int units = pf_map_unit_count(d.map);
    int starts = 0;
    for (int i = 0; i < units; ++i) {
        pf_unit u{};
        if (pf_map_unit(d.map, i, &u) == PF_OK && pf_unit_in_group(u.type, PF_GROUP_START_LOCATIONS)) ++starts;
    }
    if (units == 0 || starts >= 2) return;
    if (ask(L"Start Locations",
            format(L"This map has %d units but only %d start locations, so the game cannot start a match on it.\n\nPlace the missing "
                   L"start locations before saving?",
                   units, starts),
            {{L"Place Them", 1, true}, {L"Save As It Is", 0, false, true}}) != 1)
        return;
    pf_map_checkpoint(d.map), pf_map_set_step_name(d.map, "Place Start Locations");
    const int placed = pf_map_place_start_locations(d.map, PF_MIRROR_NONE);
    // An operation that did nothing must not take an undo step.
    if (placed <= 0) pf_map_undo(d.map);
    app().status(placed == 1 ? L"1 start location placed." : format(L"%d start locations placed.", std::max(0, placed)));
    app().mapEdited();
}

}  // namespace pfapp
