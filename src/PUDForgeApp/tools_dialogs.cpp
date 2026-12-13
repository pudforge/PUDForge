// The Tools menu: Convert Units, AI Scripts, Export to a PNG, Log and Select Warcraft II Data; and the offer
// of start locations before a save.

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <thread>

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
#include "link.h"
#include "list_view.h"
#include "render_cli.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "ui_text.h"
#include "unit_icons.h"
#include "work_pill.h"
#include "workspace_view.h"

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
    kit::CheckBox selectedOnly(pfe::tr(L"Only the selected units"), false);
    selectedOnly.setEnabled(ed.HasSelection());
    kit::Label note;
    note.setWrap(true);
    note.setTone(kit::LabelTone::Dim);
    kit::Form form;
    form.setLabelWidth(90);
    form.addRow(pfe::tr(L"Turn every"), from);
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
    d.setButtons({{pfe::tr(L"Convert"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    refresh();
    if (runDialog(d, L"Convert Units", w, fh + kit::px(44)) != 1) return;
    const int f = ids[size_t(from.value())], t = ids[size_t(to.value())];
    const Editor::BulkResult r = ed.ReplaceUnitType(f, t, selectedOnly.on());
    const char* name = pf_unit_name(f);
    if (r.changed > 0) {
        app().status(format(pfe::tr(L"Converted %d %ls; %d could not stand there"), r.changed, name ? widen(name).c_str() : L"", r.skipped));
        app().mapEdited();
    } else {
        app().status(pfe::tr(L"Nothing converted"), 1);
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
class AiScriptsPane : public AiScriptsView {
public:
    explicit AiScriptsPane(pf_ai_scripts* scripts) : scripts_(scripts), count_(scripts ? pf_ai_scripts_count(scripts) : 0) {
        list_.setCount(count_);
        list_.label = [](int i) {
            const char* name = pf_ai_name(i);
            return format(L"%3d  %ls", i, name ? widen(name).c_str() : L"");
        };
        for (kit::TextField* f : {&summary_, &listing_}) f->setMultiline(true), f->setReadOnly(true);
        summary_.setWrap(true);
        listing_.setWrap(false);
        listing_.setFont({draw::Face::Mono});
        list_.onSelect = [this] { show(); };
        add(list_, {});
        add(summary_, {});
        add(listing_, {});
        if (!scripts_) {
            none_.setWrap(true);
            none_.setTone(kit::LabelTone::Dim);
            none_.setText(pfe::tr(L"The AI scripts live in the game's own files. Point PUDForge at Warcraft II first."));
            add(none_, {});
        }
        select(0);
    }
    ~AiScriptsPane() override {
        if (scripts_) pf_ai_scripts_free(scripts_);
    }
    void resized() override {
        const int lw = kit::px(220), g = kit::px(12), sh = kit::px(110);
        list_.setFrame({0, 0, lw, height()});
        summary_.setFrame({lw + g, 0, width(), sh});
        listing_.setFrame({lw + g, sh + kit::px(8), width(), height()});
        none_.setFrame({0, 0, width(), kit::px(60)});
        list_.setVisible(scripts_ != nullptr), summary_.setVisible(scripts_ != nullptr), listing_.setVisible(scripts_ != nullptr);
    }
    // At the script asked for (the Players page's): where somebody goes when the two lines there are not enough.
    void select(int script) override {
        if (count_ <= 0) return;
        const int at = script >= 0 && script < count_ ? script : 0;
        list_.selectOnly(at), list_.ensureVisible(at), show();
    }
    void focusList() override { list_.focus(); }

private:
    void show() {
        const int i = list_.cursor();
        if (i < 0 || i >= count_) return;
        summary_.setText(aiText(&pf_ai_script_summary, scripts_, i));
        listing_.setText(aiText(&pf_ai_script_listing, scripts_, i));
        // From the top: setText leaves the caret, and the view, at the end.
        summary_.scrollToLine(0);
        listing_.scrollToLine(0);
    }
    pf_ai_scripts* scripts_;
    int count_;
    kit::ListView list_;
    kit::TextField summary_, listing_;
    kit::Label none_;
};

}  // namespace

std::unique_ptr<AiScriptsView> makeAiScriptsView() { return std::make_unique<AiScriptsPane>(app().data.ready() ? app().data.openAiScripts() : nullptr); }

// With a map open, the AI Scripts workspace (workspace_view.cpp); with none, a window of its own.
void showAiScriptsWindow(int start) {
    pf_ai_scripts* scripts = app().data.openAiScripts();
    if (!scripts) {
        message(pfe::tr(L"AI Scripts"), pfe::tr(L"The AI scripts live in the game's own files. Point PUDForge at Warcraft II first."));
        return;
    }
    AiScriptsPane pane(scripts);
    pane.select(start);
    kit::Dialog d;
    d.setContent(pane);
    d.setResizable(true);
    d.setButtons({{pfe::tr(L"Close"), 0, true, true}});
    runDialog(d, L"AI Scripts", kit::px(820), kit::px(500));
}

namespace {

// ------------------------------------------------------------------ export to a PNG

// An export on its thread (showExportPng).
struct Export {
    std::atomic<bool> done{false}, stop{false};
    bool ok = false;
    int w = 0, h = 0;
    std::string error;
};

void exportDone(const Export& job, const std::string& path) {
    if (job.stop) return app().status(pfe::tr(L"Stopped the export"));
    if (!job.ok) return app().status(pfe::tr(L"Could not write the image"), 2);
    app().status(format(pfe::tr(L"Wrote %ls, %d x %d pixels"), widen(path).c_str(), job.w, job.h));
}

void pollExport(std::shared_ptr<Export> job, int pill, std::string path) {
    if (!job->done) {
        if (app().host) app().host->timer(100, [job, pill, path] { pollExport(job, pill, path); });
        return;
    }
    endWork(pill);
    exportDone(*job, path);
}

void showExportPng() {
    Document* doc = app().doc();
    if (!doc) return;
    const pf_map* map = doc->map;
    const pfwin::TileRect sel = doc->ed->terrain_selection();
    kit::CheckBox units(pfe::tr(L"Units"), true), grid(pfe::tr(L"Tile grid"), false), onlySel(pfe::tr(L"Only the terrain rectangle"), false);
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
    form.addRow(pfe::tr(L"Scale"), scale);
    form.addRow(L"", size);
    const int w = kit::px(340);
    form.setFrame({0, 0, w, 0});
    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{pfe::tr(L"Export..."), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (runDialog(d, L"Export the Map to a PNG", w, form.contentHeight()) != 1) return;

    const pfwin::TileRect r = region();
    const std::string stem = doc->name.substr(0, doc->name.find_last_of('.'));
    std::string path = saveFileDialog((stem.empty() ? std::string("map") : stem) + ".png", {{"PNG images (*.png)", "png;PNG"}, {"All files", "*"}});
    if (path.empty()) return;
    if (path.find('.', path.find_last_of("\\/") + 1) == std::string::npos) path += ".png";
    // The picture is made on a thread from a copy of the map and units of its own, so the map can be edited (or
    // closed) meanwhile; a progress pill shows it, and its Stop drops the picture (UX-44).
    size_t savedLen = 0;
    pf_status st = PF_OK;
    uint8_t* saved = pf_map_save(map, &savedLen, &st);
    pf_map* copy = saved ? pf_map_open(saved, savedLen, &st) : nullptr;
    if (saved) pf_buffer_free(saved);
    if (!copy) return app().status(pfe::tr(L"Could not write the image"), 2);
    auto job = std::make_shared<Export>();
    // The picture `PUDForge --render` draws too (render_cli.h): every unit facing the same way, so two exports of one
    // map can be compared, scaled by whole pixels.
    pfe::MapImage what;
    what.x0 = r.x, what.y0 = r.y, what.cols = r.w, what.rows = r.h;
    what.scale = scale.value() + 1;
    what.art = app().art();
    pf_sprite_set* sprites = nullptr;
    if (units.on() && what.art && (sprites = pf_sprite_set_create())) app().data.addMissingSprites(copy, sprites);
    what.sprites = sprites;
    what.grid = grid.on();
    auto work = [job, copy, sprites, what, path] {
        std::vector<uint32_t> px;
        int ow = 0, oh = 0;
        if (pfe::composeMapImage(copy, what, px, ow, oh) && !job->stop) {
            size_t len = 0;
            uint8_t* png = pf_png_encode(px.data(), ow, oh, &len);
            job->ok = png && !job->stop && pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(png), len), job->error);
            if (png) pf_buffer_free(png);
        }
        job->w = ow, job->h = oh;
        pf_map_free(copy);
        if (sprites) pf_sprite_set_free(sprites);
        job->done = true;
    };
    // A snapshot or a test has no loop to hear back on: it waits.
    if (!app().host || app().settingsOff) {
        work();
        return exportDone(*job, path);
    }
    const int pill = beginWork(pfe::tr(L"Exporting the map to a PNG"), [job] { job->stop = true; });
    std::thread(work).detach();
    pollExport(job, pill, path);
}

// ------------------------------------------------------------------ select Warcraft II data

// Everything drawn from the old folder's artwork, again from the new one.
void gameDataChanged() {
    forgetUnitIcons();
    for (auto& d : app().docs) {
        if (!d->map) continue;  // (a mod project tab)
        if (d->sprites) pf_sprite_set_free(d->sprites);
        d->sprites = pf_sprite_set_create();
        if (d->sprites) app().data.addMissingSprites(d->map, d->sprites);
    }
    if (app().main) {
        app().main->mapChanged(true);
        app().main->editorChanged();
        app().main->menusChanged();
    }
    app().status(pfe::tr(L"Warcraft II data: ") + widen(app().data.folder()));
    app().log(L"Warcraft II data: " + widen(app().data.folder()));
}

// A list rather than a folder picker on its own: the two products carry different drawings of the same units and a
// machine can have both, so this is a choice, not a search. Browse is still there for a copy nowhere near where an
// installer would have put it. `required` (the first run, or a remembered folder that has gone): the game is needed, so
// closing it closes the program, and the guide is a link away. True: a folder is in use (the one chosen, or the same).
bool chooseGameData(bool required) {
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
    kit::Label head(found.empty() && required ? pfe::tr(L"Welcome to PUDForge. It draws maps with Warcraft II's own artwork, read from the copy you "
                                                L"already own. None was found here: use Browse to point at the folder the game is in.")
                    : required ? pfe::tr(L"Welcome to PUDForge. It draws maps with Warcraft II's own artwork, read from the copy you already "
                                 L"own. Choose which one to use.")
                    : found.empty() ? pfe::tr(L"PUDForge draws maps with Warcraft II's own artwork, read from the copy you already own. None was "
                                    L"found here: use Browse to point at one.")
                                  : pfe::tr(L"PUDForge draws maps with Warcraft II's own artwork, read from the copy you already own. Choose "
                                    L"which one to use."));
    head.setWrap(true);
    kit::Label note(required ? pfe::tr(L"PUDForge needs Warcraft II: War2Combat, Warcraft II Battle.net Edition or Warcraft II Remastered. Quit "
                               L"closes PUDForge.")
                             : pfe::tr(L"Choosing an installation reloads the artwork straight away. Closing this keeps the one already in use."),
                    kit::LabelTone::Dim);
    note.setWrap(true);
    kit::Link guide(pfe::tr(L"How to set up PUDForge (User Guide)"), [] { app().run("help.guide"); });
    kit::ListView list;
    list.setColumns({{pfe::tr(L"Installation"), 190}, {pfe::tr(L"Folder"), 0}});
    list.cell = [&](int i, size_t k) { return widen(k == 0 ? found[size_t(i)].label : found[size_t(i)].path); };
    list.setEmptyHint(pfe::tr(L"None"));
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
    pane.add(guide, {});
    pane.place = [&](Pane& p) {
        const int hh = kit::px(44), nh = kit::px(40), g = kit::px(10), lh = kit::px(22);
        head.setFrame({0, 0, p.width(), hh});
        list.setFrame({0, hh + g, p.width(), p.height() - nh - lh - 2 * g});
        note.setFrame({0, p.height() - nh - lh - g, p.width(), p.height() - lh - g});
        guide.setFrame({0, p.height() - lh, p.width(), p.height()});
    };
    d.setContent(pane);
    d.setButtons({{pfe::tr(L"Browse..."), kBrowse, false, false, true, 0, true}, {pfe::tr(L"OK"), kOk, true}, {required ? pfe::tr(L"Quit") : pfe::tr(L"Cancel"), kCancel, false, true}});
    d.setEnabledFor(kOk, !found.empty());
    d.stepped = [&](int) {
        const std::string folder = pickFolder(current);
        if (folder.empty()) return;
        const std::string data = findDataIn(folder);
        if (data.empty()) return message(pfe::tr(L"Select Warcraft II Data"), pfe::tr(L"No Warcraft II data in that folder. Point at the folder the game is installed in."), true);
        found.push_back({"Chosen", data});
        list.setCount(int(found.size()));
        list.selectOnly(int(found.size()) - 1);
        list.ensureVisible(int(found.size()) - 1);
        d.setEnabledFor(kOk, true);
    };
    if (runDialog(d, required ? L"Welcome to PUDForge" : L"Select Warcraft II Data", kit::px(560), kit::px(required ? 330 : 322)) != kOk)
        return !required && app().data.ready();
    const int row = list.cursor();
    if (row < 0 || row >= int(found.size())) return chooseGameData(required);
    const std::string chosen = found[size_t(row)].path;
    if (key(chosen) == key(current) && app().data.ready()) {
        app().setText("Game/Path", chosen);  // (the first run's answer: the folder that was found is the one)
        return true;
    }
    if (!app().data.adoptTree(chosen)) {
        message(pfe::tr(L"Select Warcraft II Data"), pfe::tr(L"No Warcraft II data in that folder. Point at the folder the game is installed in."), true);
        return chooseGameData(required);
    }
    app().setText("Game/Path", chosen);
    app().attachArt();
    gameDataChanged();
    return true;
}

void showGameData() { chooseGameData(false); }

void addToolsCommands() {
    auto always = [] { return true; };
    defineCommand("tools.convert", "&Convert Units...", "Tools", {}, showConvertUnits, haveDoc);
    // In a mod project tab, the project's own ai.bin: its AI Scripts workspace, not the game's.
    defineCommand("tools.ai", "AI &Scripts", "Tools", {}, [] {
            Document* d = app().activeDoc();
            if (d && d->project) showWorkspace(pfe::Workspace::AiScripts);
            else showAiScripts();
        },
        [] {
            Document* d = app().activeDoc();
            return (d && d->project) || app().data.ready();
        });
    defineCommand("tools.png", "&Export to a PNG...", "Tools", {}, showExportPng, haveDoc);
    defineCommand("tools.log", "&Log", "Tools", {"Ctrl+L"}, [] {
        if (app().main) app().main->showPanel("log");
    }, always);
    defineCommand("tools.data", "Select Warcraft II &Data...", "Tools", {}, showGameData, always);
    // (Options: options_dialog.cpp)
}
MoreCommands registerTools(addToolsCommands);

}  // namespace

// A map with units on it and fewer than two places to start from is one the game will not begin a match on, and
// nothing about opening it says so; saving is the moment it stops being a work in progress. Asked rather than done:
// a campaign map really can have one start location.
bool showGameSetup(bool required) { return chooseGameData(required); }

bool offerStartLocations(Document& d) {
    const int units = pf_map_unit_count(d.map);
    int starts = 0;
    for (int i = 0; i < units; ++i) {
        pf_unit u{};
        if (pf_map_unit(d.map, i, &u) == PF_OK && pf_unit_in_group(u.type, PF_GROUP_START_LOCATIONS)) ++starts;
    }
    if (units == 0 || starts >= 2 || app().number("Save/AskStartLocations", 1) == 0) return true;
    enum { kCancel = 0, kPlace = 1, kAnyway = 2 };
    bool quiet = false;
    const int r = askWithCheck(pfe::tr(L"Start Locations"),
                               format(pfe::tr(L"This map has %d units but only %d start locations, so the game cannot start a match on it.\n\n"
                                              L"Place the missing start locations before saving?"),
                                      units, starts),
                               {{pfe::tr(L"&Place Them"), kPlace, true}, {pfe::tr(L"Save &Anyway"), kAnyway}, {pfe::tr(L"Cancel"), kCancel, false, true}},
                               pfe::tr(L"Do not ask again"), quiet, MsgIcon::Warning);
    if (r == kCancel || r == ui::kit::kDialogClosed) return false;
    // (a Cancel keeps asking: only an answer is remembered; Options > General asks again)
    if (quiet) app().setNumber("Save/AskStartLocations", 0);
    if (r != kPlace) return true;
    pf_map_checkpoint(d.map), pf_map_set_step_name(d.map, "Place Start Locations");
    const int placed = pf_map_place_start_locations(d.map, PF_MIRROR_NONE);
    // An operation that did nothing must not take an undo step.
    if (placed <= 0) pf_map_undo(d.map);
    app().status(placed == 1 ? pfe::tr(L"Placed 1 start location") : format(pfe::tr(L"Placed %d start locations"), std::max(0, placed)));
    app().mapEdited();
    return true;
}

}  // namespace pfapp
