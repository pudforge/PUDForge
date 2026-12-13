#include "app.h"

#include "build_info.h"
#include "version.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <ctime>
#include <cwchar>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "dialogs.h"
#include "file_write.h"
#include "main_window.h"
#include "mods/project_tab.h"
#include "panel.h"
#include "native_shell.h"
#include "options.h"
#include "recent_files.h"
#include "sdl_host.h"
#include "sound.h"
#include "terrain_panel.h"
#include "text.h"
#include "ui_text.h"
#include "workspace_view.h"

namespace pfapp {

namespace {
App* gApp = nullptr;

std::string nameOf(const std::string& path) {
    const size_t s = path.find_last_of("\\/");
    return s == std::string::npos ? path : path.substr(s + 1);
}
}  // namespace

App& app() { return *gApp; }
App* appIfAny() { return gApp; }

std::string settingsPath() {
    char* pref = SDL_GetPrefPath("", "PUDForge");
    std::string dir = pref ? pref : "";
    SDL_free(pref);
    return dir + "settings.json";
}

std::string dataDir() {
    char* pref = SDL_GetPrefPath("", "PUDForge");
    std::string dir = pref ? pref : "";
    SDL_free(pref);
    return dir;
}

Document::~Document() {
    project.reset();
    workspaces.reset();  // (the pages hold the map)
    ed.reset();
    if (sprites) pf_sprite_set_free(sprites);
    if (hdSprites) pf_sprite_set_free(hdSprites);
    if (map) pf_map_free(map);
}

App::App() {
    gApp = this;
    settings_ = std::make_unique<pfe::Settings>(pathOf(settingsPath()));
}

App::~App() {
    docs.clear();
    gApp = nullptr;
}

// ------------------------------------------------------------------ settings

int App::number(const std::string& name, int fallback) const {
    const auto v = settings_->number(name);
    return v ? int(*v) : fallback;
}

std::string App::text(const std::string& name, const std::string& fallback) const {
    const auto v = settings_->text(name);
    return v ? *v : fallback;
}

void App::setNumber(const std::string& name, int v) {
    if (!settingsOff) settings_->set(name, int64_t(v));
}

void App::setText(const std::string& name, const std::string& v) {
    if (!settingsOff) settings_->set(name, v);
}

bool App::restoreGameData() {
    // What was chosen last time, and nothing else on a second run: the choice between two installed products is the
    // person's, so a remembered folder that has gone asks again rather than quietly switching to the other one.
    if (const std::string chosen = text("Game/Path"); !chosen.empty() && data.adoptTree(chosen)) return true;
    if (data.searchNearProgram()) return true;
    if (!text("Game/Path").empty()) return false;
    return data.searchUsualPlaces();
}

// ------------------------------------------------------------------ documents

pf_tileset_art* App::art() {
    Document* d = doc();
    return d ? data.tileset(pf_map_tileset(d->map)) : nullptr;
}

void App::adoptMap(pf_map* map, const std::string& path, const std::string& name) {
    if (!map) return;
    auto d = std::make_unique<Document>();
    d->path = path;
    d->name = name.empty() ? (path.empty() ? std::string("Untitled") : nameOf(path)) : name;
    attachMap(*d, map, d->name);
    // An untouched blank map gives its tab to the map that opens (SHL-50): File > New then Open is one tab, not two.
    if (Document* cur = doc(); cur && cur->blank && cur->path.empty() && !cur->ed->Dirty() && !cur->ed->CanUndo() && !cur->ed->CanRedo()) {
        if (main) main->forgetDocument(cur);
        docs[size_t(active)] = std::move(d);
        activate(active);
        return;
    }
    docs.push_back(std::move(d));
    activate(int(docs.size()) - 1);
}

void App::attachMap(Document& d, pf_map* map, const std::string& symmetryName) {
    d.map = map;
    pf_map_clear_history(map);  // a freshly opened file has nothing to undo back to
    d.ed = std::make_unique<Editor>(map);
    for (const Editor::Option& o : Editor::SavedOptions()) o.set(*d.ed, number(std::string("Editor/") + o.name, o.fallback));
    // Symmetry is kept per map name in the user's settings (symmetry_window.cpp), never in the PUD.
    d.ed->LoadSymmetrySettings(text("Symmetry/" + symmetryName));
    // And its protected tiles, the same way (terrain_extras.cpp).
    prepareTerrainExtras(d);
    d.sprites = pf_sprite_set_create();
    if (d.sprites) data.addMissingSprites(map, d.sprites);
    d.ed->MarkClean();
    pf_map_set_tileset_art(map, data.tileset(pf_map_tileset(map)));
}

bool App::openPath(const std::string& path) {
    // A mod project (its file or its folder) or a .w2mod (mods/project_tab.cpp), and a map in a project's content folder,
    // which opens in that project's Map workspace (PRJ-75; mods/project_map.cpp).
    if (const int r = openModPath(path); r >= 0) return r != 0;
    if (const int r = openProjectMapPath(path); r >= 0) return r != 0;
    // An open map is shown again rather than opened twice: two editors on one file save over each other.
    for (size_t i = 0; i < docs.size(); ++i)
        if (!docs[i]->path.empty() && pathOf(docs[i]->path) == pathOf(path)) {
            activate(int(i));
            status(format(pfe::tr(L"Showed %ls, which is open already"), widen(docs[i]->name).c_str()));
            return true;
        }
    pf_status st = PF_OK;
    pf_map* m = pf_map_open_file(path.c_str(), &st);
    if (!m) {
        const std::wstring why = widen(pf_status_message(st));
        log(format(L"Could not open %ls: %ls", widen(path).c_str(), why.c_str()), 2);
        if (main) message(pfe::tr(L"Open"), format(pfe::tr(L"Could not open %ls.\n\n%ls"), widen(nameOf(path)).c_str(), why.c_str()), true);
        return false;
    }
    adoptMap(m, path, {});
    addRecent(path);
    status(format(pfe::tr(L"Opened %ls"), widen(nameOf(path)).c_str()));
    log(format(L"Opened %ls", widen(path).c_str()));
    return true;
}

bool App::openDropped(const std::string& path) {
    // Only a map opens; any other file says why rather than a parse error about bytes it never was (SHL-51).
    std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : std::string();
    for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (isModPath(path)) return openPath(path);
    std::error_code ec;
    if (ext != ".pud" || std::filesystem::is_directory(pathOf(path), ec)) {
        status(format(pfe::tr(L"Did not open %ls: the file is not a Warcraft II map (.pud)"), widen(nameOf(path)).c_str()), 1);
        return false;
    }
    return openPath(path);
}

bool App::openBytes(const std::vector<uint8_t>& bytes, const std::string& name) {
    pf_status st = PF_OK;
    pf_map* m = pf_map_open(bytes.data(), bytes.size(), &st);
    if (!m) {
        status(format(pfe::tr(L"Could not open %ls: %ls"), widen(name).c_str(), widen(pf_status_message(st)).c_str()), 2);
        return false;
    }
    // Never saved over: a map out of an archive has no file of its own.
    adoptMap(m, {}, name);
    status(format(pfe::tr(L"Opened %ls"), widen(name).c_str()));
    return true;
}

void App::newMap(int width, int height, int tileset) {
    pf_status st = PF_OK;
    if (pf_map* m = pf_map_create(width, height, tileset, &st)) {
        adoptMap(m, {}, {});
        if (Document* d = doc()) d->blank = true;
        status(pfe::tr(L"Made a new map"));
    }
}

bool App::save(Document& d, const std::string& path) {
    size_t len = 0;
    pf_status st = PF_OK;
    // REGM is what the AI reads to decide whether a target needs a transport. The core relabels only when terrain
    // changes, so that an open and a save with nothing between are byte for byte; a save is the other moment, where
    // the right answer matters more than the identical one.
    pf_map_rebuild_regions(d.map);
    uint8_t* bytes = pf_map_save(d.map, &len, &st);
    if (!bytes) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not save the map: %ls"), widen(pf_status_message(st)).c_str()), true);
        return false;
    }
    std::string error;
    const bool ok = pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(bytes), len), error);
    pf_buffer_free(bytes);
    if (!ok) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not write %ls.\n\n%ls"), widen(path).c_str(), widen(error).c_str()), true);
        return false;
    }
    d.path = path;
    d.name = nameOf(path);
    d.ed->MarkClean();
    addRecent(path);
    status(format(pfe::tr(L"Saved %ls"), widen(d.name).c_str()));
    log(format(L"Saved %ls", widen(path).c_str()));
    updateTitle();
    if (main) main->documentsChanged();
    return true;
}

bool App::confirmDiscard(Document& d) {
    if (d.project) return confirmProjectDiscard(d);
    if (!confirmUnapplied(d)) return false;
    if (!d.ed->Dirty()) return true;
    const int r = ask(pfe::tr(L"Unsaved changes"), format(pfe::tr(L"Save the changes to %ls?"), widen(d.name).c_str()),
                      {{pfe::tr(L"&Save"), 1, true}, {pfe::tr(L"Do&n't save"), 2}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (r == 0) return false;
    if (r == 2) return true;
    std::string path = d.path;
    if (path.empty()) path = saveFileDialog(d.name);
    return !path.empty() && save(d, path);
}

void App::closeDocument(int index) {
    if (index < 0 || index >= int(docs.size())) return;
    if (!confirmDiscard(*docs[size_t(index)])) return;
    if (main) main->forgetDocument(docs[size_t(index)].get());
    docs.erase(docs.begin() + index);
    activate(std::min(index, int(docs.size()) - 1));
}

void App::activate(int index) {
    active = index;
    if (Editor* e = ed())
        for (const Editor::Option& o : Editor::SavedOptions()) o.set(*e, number(std::string("Editor/") + o.name, o.fallback));
    updateTitle();
    if (main) main->documentsChanged();
}

void App::requestQuit() {
    for (int i = int(docs.size()) - 1; i >= 0; --i) {
        activate(i);
        if (!confirmDiscard(*docs[size_t(i)])) return;
    }
    saveSession();  // (Options > General: open them again at the next start)
    if (main) main->saveLayout();
    if (host) host->quit();
}

void App::mapEdited() {
    Document* d = doc();
    if (!d) return;
    // Units can appear that no sprite was loaded for (a paste, a placement of a new type).
    if (d->sprites) data.addMissingSprites(d->map, d->sprites);
    // The map window can change the tileset.
    pf_map_set_tileset_art(d->map, data.tileset(pf_map_tileset(d->map)));
    updateTitle();
    if (main) main->mapChanged(true);
}

void App::attachArt() {
    for (auto& d : docs)
        if (d->map) pf_map_set_tileset_art(d->map, data.tileset(pf_map_tileset(d->map)));
}

void App::mapStroke() {
    if (main) main->mapChanged(false);
}

void App::editorChanged() {
    if (Editor* e = ed())
        for (const Editor::Option& o : Editor::SavedOptions()) setNumber(std::string("Editor/") + o.name, o.get(*e));
    if (main) main->editorChanged();
}

void App::hoverChanged(int tx, int ty) {
    if (main) main->hoverChanged(tx, ty);
}

void App::viewChanged() {
    if (main) main->viewChanged();
}

void App::unitSound(int type, int kind) {
    playUnitSound(type, kind);
}

// ------------------------------------------------------------------ recent

std::vector<std::string> App::recent() const {
    // A snapshot's own list (the headless checks of the start page): paths separated by "|".
    if (const char* shot = settingsOff ? std::getenv("PUDFORGE_RECENT") : nullptr) {
        std::vector<std::string> out;
        for (std::string t = shot; !t.empty();) {
            const size_t bar = t.find('|');
            out.push_back(t.substr(0, bar));
            t = bar == std::string::npos ? std::string() : t.substr(bar + 1);
        }
        return out;
    }
    const auto v = settings_->list("Recent");
    return v ? *v : std::vector<std::string>{};
}

void App::addRecent(const std::string& path) {
    if (!settingsOff) settings_->set("Recent", pfe::recentAdded(recent(), path));
    if (main) main->menusChanged();
}

void App::removeRecent(const std::string& path) {
    if (!settingsOff) settings_->set("Recent", pfe::recentRemoved(recent(), path));
    if (main) main->menusChanged();
}

bool App::openRecent(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::exists(pathOf(path), ec)) {
        removeRecent(path);
        status(widen(pfe::recentGoneMessage(path)), 1);
        return false;
    }
    return openPath(path);
}

// ------------------------------------------------------------------ status, log

void App::status(const std::wstring& t, int level) {
    status_ = t;
    statusLevel_ = level;
    if (!t.empty()) log(t, level);  // (every message: SHL-118)
    if (main) main->statusChanged();
}

void App::log(const std::wstring& t, int level) {
    const int64_t now = int64_t(std::time(nullptr));
    if (!log_.empty() && level < 2 && log_.back().text == t && log_.back().level == level) {
        ++log_.back().count;
        log_.back().time = now;
    } else {
        log_.push_back({t, level, now, 1});
        if (level >= 2) ++logErrors_;
    }
    if (log_.size() > 2000) {
        for (auto it = log_.begin(); it != log_.begin() + 500; ++it) logErrors_ -= it->level >= 2;
        log_.erase(log_.begin(), log_.begin() + 500);
    }
    if (level >= 2 && main && !settingsOff) later([] {
        if (app().main) app().main->showPanel("log");
    });
    if (main)
        if (Panel* p = main->panel("log")) p->refresh();
}

std::wstring App::logText(const LogLine& l) {
    wchar_t when[16] = L"";
    const std::time_t t = std::time_t(l.time);
    if (const std::tm* tm = std::localtime(&t)) std::wcsftime(when, 16, L"%H:%M:%S", tm);
    std::wstring s = std::wstring(when) + (l.level >= 2 ? L"  ! " : l.level == 1 ? L"  ? " : L"    ") + l.text;
    if (l.count > 1) s += L" (x" + std::to_wstring(l.count) + L")";
    return s;
}

void App::updateTitle() {
    if (!host || !main) return;
    // The version, the commit and the build's date, so a report or a screenshot says exactly which build it was.
    std::wstring program = L"PUDForge " + widen(PF_APP_VERSION_STR);
    const std::string commit = pfBuildCommit();
    program += L" (" + (commit.empty() ? std::wstring() : widen(commit) + L", ") + widen(pfBuildDate()) + L")";
    std::wstring title = program;
    Document* d = activeDoc();
    const bool dirty = d && (d->project ? projectDirty(*d) : d->ed && d->ed->Dirty());
    // (macOS: the title bar's edited dot says it, not a star; native_shell.h)
    if (d) title = widen(d->name) + (dirty && !nativeMenuBar() ? L" *" : L"") + L" - " + program;
    if (SDL_Window* w = host->sdlWindow(*main)) {
        SDL_SetWindowTitle(w, narrow(title).c_str());
        nativeDocumentChanged(w, d ? d->path : std::string(), dirty);
    }
}

void App::run(const std::string& id) {
    if (!commands.run(id)) return;
}

bool App::mapAside() {
    Document* d = activeDoc();
    return d && d->project && d->map && !pfe::isMapWorkspace(shownWorkspace());
}

bool App::canRun(const std::string& id) {
    const pfe::Command* c = commands.find(id);
    if (!c) return false;
    if (!mapAside()) return c->canRun();
    ++mapAside_;
    const bool can = c->canRun();
    --mapAside_;
    return can;
}

std::wstring App::whyNot(const std::string& id) {
    const pfe::Command* c = commands.find(id);
    if (!c || canRun(id)) return {};
    if (c->canRun()) return pfe::tr(L"Show the project's map first: Map in the rail (Ctrl+1)");
    // (the reasons are English UTF-8 beside their commands, as the labels are: translated here, where they are shown)
    if (std::string r = c->reason(); !r.empty()) {
        const std::wstring en = widen(r);
        return pfe::tr(en.c_str());
    }
    if (!doc()) return pfe::tr(L"Open a map first, or make one with File > New Map");
    return {};
}

void App::refused(const std::string& id) {
    const pfe::Command* c = commands.find(id);
    if (!c) return;
    std::wstring label = widen(c->label);
    label.erase(std::remove(label.begin(), label.end(), L'&'), label.end());
    while (label.size() > 3 && label.compare(label.size() - 3, 3, L"...") == 0) label.resize(label.size() - 3);
    const std::wstring why = whyNot(id);
    status(why.empty() ? format(pfe::tr(L"Did not run %ls: it cannot run now"), label.c_str())
                       : format(pfe::tr(L"Did not run %ls: %ls"), label.c_str(), why.c_str()),
           1);
}

ui::kit::MenuItem App::item(const std::string& id) {
    ui::kit::MenuItem m;
    const pfe::Command* c = commands.find(id);
    if (!c) {
        m.label = widen(id);
        m.enabled = false;
        return m;
    }
    m.label = widen(c->label);
    m.label.erase(std::remove(m.label.begin(), m.label.end(), L'&'), m.label.end());
    const auto& keys = keymap.keys(id);
    m.shortcut = widen(!keys.empty() ? pfe::keysText(keys.front()) : c->shortcut);
    m.enabled = canRun(id);
    if (!m.enabled) m.tip = whyNot(id);
    m.checked = c->isChecked();
    m.radio = c->radio;
    m.run = [id] { app().later([id] { app().run(id); }); };
    return m;
}

void App::later(std::function<void()> fn) {
    later_.push_back(std::move(fn));
    if (host) host->timer(0, [this] { runLater(); });
}

void App::runLater() {
    auto fns = std::move(later_);
    later_.clear();
    for (auto& f : fns) f();
}

}  // namespace pfapp
