// The project's map in a Mod Project tab's Map workspace (docs/MOD_PROJECTS.md 3.5; StarDraft's PRJ-70, PRJ-74,
// PRJ-75): the tab holds one map at a time (Document::map), picked in the strip over the map from the campaign's
// missions and the project's own maps, or sent here by the Campaign workspace's Edit Map, Files' Open and an open of a
// .pud inside the project's content folder. A mission the project has no copy of is read from the game; its first
// save puts it in the project (copy on write), so looking at one changes nothing. A save is a step of the project's
// history, as every other change to its files is.

#include <algorithm>

#include "dialogs.h"
#include "file_write.h"
#include "dropdown.h"
#include "label.h"
#include "main_window.h"
#include "mods/mod_workspaces.h"
#include "mods/project_data.h"
#include "mods/project_maps.h"
#include "mods/project_tab.h"
#include "recent_files.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "workspace_view.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

namespace {

std::string languagePath() {
    const std::string chosen = app().text("Mods/CampaignLocale");
    return chosen.empty() ? std::string("Strings/enUS.json") : chosen;
}

// The maps the strip offers, with the mission names in the language the project ships.
std::vector<mods::ProjectMap> mapsOf(const ProjectTab& t) {
    std::string bytes;
    mods::readProjectOrStock(t.project, projectGameFiles(), languagePath(), bytes);
    pf_status st = PF_OK;
    pf_game_strings* text = bytes.empty() ? nullptr : pf_game_strings_open_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st);
    std::vector<mods::ProjectMap> maps = mods::projectMaps(t.project, text);
    pf_game_strings_free(text);
    return maps;
}

std::vector<kit::DropdownItem> itemsOf(const std::vector<mods::ProjectMap>& maps, bool withNone) {
    std::vector<kit::DropdownItem> items;
    if (withNone) items.push_back({pfe::tr(L"Select a map")});
    bool missions = false, own = false;
    for (const mods::ProjectMap& m : maps) {
        if (m.mission && !missions) {
            kit::DropdownItem h{pfe::tr(L"Campaign missions")};
            h.heading = true;
            items.push_back(h);
            missions = true;
        }
        if (!m.mission && !own) {
            kit::DropdownItem h{pfe::tr(L"The project's other maps")};
            h.heading = true;
            items.push_back(h);
            own = true;
        }
        kit::DropdownItem i{trEnglish(m.label)};
        i.icon = int(m.own ? UiIcon::Project : UiIcon::Map);
        items.push_back(i);
    }
    return items;
}

// The index in the items of the map (the headings and "Select a map" counted), or -1.
int itemOf(const std::vector<mods::ProjectMap>& maps, int map, bool withNone) {
    if (map < 0) return withNone ? 0 : -1;
    int i = withNone ? 1 : 0;
    bool missions = false, own = false;
    for (int k = 0; k < int(maps.size()); ++k) {
        if (maps[size_t(k)].mission && !missions) ++i, missions = true;
        if (!maps[size_t(k)].mission && !own) ++i, own = true;
        if (k == map) return i;
        ++i;
    }
    return -1;
}

// The map of an item index, or -1 (a heading, "Select a map").
int mapOfItem(const std::vector<mods::ProjectMap>& maps, int item, bool withNone) {
    for (int k = 0; k < int(maps.size()); ++k)
        if (itemOf(maps, k, withNone) == item) return k;
    return -1;
}

// "the project's copy" or what a save does to the game's.
std::wstring whereText(const ProjectTab& t) {
    if (t.mapPath.empty()) return {};
    return t.project.hasOverride(t.mapPath) ? std::wstring(pfe::tr(L"The project's copy: a save writes it"))
                                            : std::wstring(pfe::tr(L"The game's map: the first save puts a copy in the project"));
}

// The strip over the map and the Map workspace's page with no map: the dropdown, and a line on what a save does.
class MapPicker : public draw::View {
public:
    MapPicker(Document* d, bool page) : doc_(d), page_(page) {
        pick_.searchable = true;
        pick_.setTip(pfe::tr(L"The map the Map workspace shows: a campaign mission (the project's copy or the game's) or a map of the project's own"));
        pick_.onChange = [this](int item) {
            const int k = mapOfItem(maps_, item, page_);
            Document* d = doc();
            if (!d || k < 0) return;
            const std::string path = maps_[size_t(k)].path;
            app().later([d, path] { showProjectMap(*d, path); });
        };
        add(pick_, {});
        where_.setTone(kit::LabelTone::Dim);
        add(where_, {});
    }

    void resized() override {
        refresh();
        place();
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        Document* d = doc();
        // The tab, its map or its files changed since the list was made: make it again.
        if (d && d->project && (d != shownFor_ || d->project->mapPath != pathFor_ || d->project->revision != revisionFor_))
            app().later([this] {
                refresh();
                place();
            });
        if (page_) {
            const int w = width(), is = kit::px(48), colW = std::min(w, kit::px(560)), x1 = (w - colW) / 2;
            int y = std::max(kit::px(24), height() / 4);
            c.icon({(w - is) / 2, y, (w + is) / 2, y + is}, int(UiIcon::Map), t.faint, is);
            y += is + kit::px(16);
            const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(17), true}));
            c.text({x1, y, x1 + colW, y + kit::px(26)}, pfe::tr(L"No map open"), t.text, draw::kCenter | draw::kMiddle | draw::kEllipsis);
            c.setFont(was);
            y += kit::px(34);
            c.text({x1, y, x1 + colW, y + kit::px(60)},
                   pfe::tr(L"Select a mission or a map of the project's. A mission the project has no copy of opens from the game, and "
                           L"its first save puts a copy in the project."),
                   t.dim, draw::kCenter | draw::kWrap);
        } else {
            c.fill({0, 0, width(), height()}, t.panel);
            c.fill({0, height() - 1, width(), height()}, t.border);
            c.text({kit::px(12), 0, kit::px(12) + kit::px(60), height()}, pfe::tr(L"Map"), t.dim, draw::kMiddle);
        }
    }

private:
    Document* doc() const {
        if (doc_) return doc_;
        Document* d = app().activeDoc();
        return d && d->project ? d : nullptr;
    }

    void refresh() {
        Document* d = doc();
        if (!d || !d->project) return;
        const ProjectTab& t = *d->project;
        shownFor_ = d, pathFor_ = t.mapPath, revisionFor_ = t.revision;
        maps_ = mapsOf(t);
        pick_.setItems(itemsOf(maps_, page_));
        pick_.setValue(itemOf(maps_, mods::findProjectMap(maps_, t.mapPath), page_));
        where_.setText(whereText(t));
        invalidate();
    }

    void place() {
        const int fh = kit::px(kit::kFieldH);
        if (page_) {
            const int w = width(), colW = std::min(w - kit::px(32), kit::px(420));
            const int y = std::max(kit::px(24), height() / 4) + kit::px(48 + 16 + 34 + 64);
            pick_.setFrame({(w - colW) / 2, y, (w + colW) / 2, y + fh});
            where_.setFrame({});
        } else {
            const int x = kit::px(12 + 48), h = height(), pw = std::min(kit::px(380), std::max(kit::px(160), width() / 3));
            pick_.setFrame({x, (h - fh) / 2, x + pw, (h - fh) / 2 + fh});
            where_.setFrame({x + pw + kit::px(12), 0, width() - kit::px(12), h});
        }
    }

    Document* doc_ = nullptr;  // the page's tab; null: the strip follows the active tab
    bool page_ = false;
    std::vector<mods::ProjectMap> maps_;
    const Document* shownFor_ = nullptr;
    std::string pathFor_;
    int revisionFor_ = -1;
    kit::Dropdown pick_;
    kit::Label where_;
};

// The tab's map put away: its editor, its sprites and the pages made from it go with it.
void dropMap(Document& d) {
    forgetMapPages(d);
    d.ed.reset();
    if (d.sprites) pf_sprite_set_free(d.sprites), d.sprites = nullptr;
    if (d.hdSprites) pf_sprite_set_free(d.hdSprites), d.hdSprites = nullptr;
    d.hdGeneration = d.hdModGeneration = -1;
    if (d.map) pf_map_free(d.map), d.map = nullptr;
    d.placed = false;
    d.recentUnits.clear();
}

std::wstring mapName(const std::string& gamePath) { return widen(pfe::fileNameOf(gamePath)); }

}  // namespace

bool confirmProjectMapDiscard(Document& d) {
    if (!d.project || !d.map || !d.ed) return true;
    if (!confirmUnapplied(d)) return false;  // (the Data and Properties pages first: Apply puts them in the map)
    if (!d.ed->Dirty()) return true;
    const int r = ask(pfe::tr(L"Unsaved changes"),
                      format(pfe::tr(L"Save the changes to %ls in the project?"), mapName(d.project->mapPath).c_str()),
                      {{pfe::tr(L"&Save"), 1, true}, {pfe::tr(L"Do &not save"), 2}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (r == 0) return false;
    return r == 2 || saveProjectMap(d);
}

bool showProjectMap(Document& d, const std::string& gamePath) {
    if (!d.project || gamePath.empty()) return false;
    ProjectTab& t = *d.project;
    const auto showIt = [&d] {
        showDocWorkspace(d, pfe::Workspace::Map);
        app().updateTitle();
        if (app().main) {
            app().main->documentsChanged();
            app().main->workspaceChanged();
        }
    };
    if (d.map && mods::sameGamePath(t.mapPath, gamePath)) {
        showIt();
        return true;
    }
    std::string bytes;
    bool own = false;
    if (!mods::readProjectOrStock(t.project, projectGameFiles(), gamePath, bytes, own) || bytes.empty()) {
        app().status(format(pfe::tr(L"Could not open %ls: the project and the game have no such map"), widen(gamePath).c_str()), 2);
        return false;
    }
    pf_status st = PF_OK;
    pf_map* m = pf_map_open(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st);
    if (!m) {
        app().status(format(pfe::tr(L"Could not open %ls: %ls"), widen(gamePath).c_str(), widen(pf_status_message(st)).c_str()), 2);
        return false;
    }
    if (!confirmProjectMapDiscard(d)) {
        pf_map_free(m);
        return false;
    }
    dropMap(d);
    // (the symmetry and protected tiles are kept per map: the project's name and the map's path)
    app().attachMap(d, m, d.name + "/" + gamePath);
    t.mapPath = gamePath;
    showIt();
    app().status(own ? format(pfe::tr(L"Opened the project's %ls"), mapName(gamePath).c_str())
                     : format(pfe::tr(L"Opened the game's %ls: the first save puts a copy in the project"), mapName(gamePath).c_str()));
    return true;
}

bool reloadProjectMap(Document& d) {
    if (!d.project || !d.map || d.project->mapPath.empty()) return false;
    ProjectTab& t = *d.project;
    std::string bytes;
    bool own = false;
    pf_status st = PF_OK;
    pf_map* m = mods::readProjectOrStock(t.project, projectGameFiles(), t.mapPath, bytes, own) && !bytes.empty()
                    ? pf_map_open(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st)
                    : nullptr;
    if (!m) {
        app().status(format(pfe::tr(L"Could not read %ls again: the map on screen is the one from before"), mapName(t.mapPath).c_str()), 2);
        return false;
    }
    // The view keeps its place: it is the same map, as the project now has it.
    const bool placed = d.placed;
    const double camX = d.camX, camY = d.camY;
    const int zoom = d.zoom;
    dropMap(d);
    app().attachMap(d, m, d.name + "/" + t.mapPath);
    d.placed = placed, d.camX = camX, d.camY = camY, d.zoom = zoom;
    if (app().main) {
        app().main->documentsChanged();
        app().main->workspaceChanged();
    }
    app().updateTitle();
    return true;
}

bool saveProjectMap(Document& d) {
    if (!d.project || !d.map || d.project->mapPath.empty()) return false;
    ProjectTab& t = *d.project;
    pf_map_rebuild_regions(d.map);  // (as App::save: what the AI reads is right in a saved map)
    size_t len = 0;
    pf_status st = PF_OK;
    uint8_t* raw = pf_map_save(d.map, &len, &st);
    if (!raw) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not save the map: %ls"), widen(pf_status_message(st)).c_str()), true);
        return false;
    }
    const std::string bytes(reinterpret_cast<const char*>(raw), len);
    pf_buffer_free(raw);
    const std::string path = t.mapPath;
    const bool first = !t.project.hasOverride(path);
    // A map saved as the game has it is no change: the project keeps no copy of it (DAT-88).
    t.savingMap = true;
    const bool saved = projectChange(d, "Save " + pfe::fileNameOf(path), {path}, [&](std::string& error) {
            bool kept = false;
            return mods::writeOrDropOverride(t.project, projectGameFiles(), path, bytes, kept, error);
        }, {});
    t.savingMap = false;
    if (!saved) return false;
    d.ed->MarkClean();
    app().status(first && t.project.hasOverride(path) ? format(pfe::tr(L"Saved %ls: the project has its own copy now"), mapName(path).c_str())
                                                      : format(pfe::tr(L"Saved %ls in the project"), mapName(path).c_str()));
    app().log(format(L"Saved %ls in %ls", widen(path).c_str(), widen(d.name).c_str()));
    app().updateTitle();
    if (app().main) app().main->documentsChanged();
    return true;
}

bool saveProjectMapCopy(Document& d) {
    if (!d.project || !d.map) return false;
    const std::string path = saveFileDialog(pfe::fileNameOf(d.project->mapPath));
    if (path.empty()) return false;
    pf_map_rebuild_regions(d.map);
    size_t len = 0;
    pf_status st = PF_OK;
    uint8_t* raw = pf_map_save(d.map, &len, &st);
    if (!raw) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not save the map: %ls"), widen(pf_status_message(st)).c_str()), true);
        return false;
    }
    std::string error;
    const bool ok = pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(raw), len), error);
    pf_buffer_free(raw);
    if (!ok) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not write %ls.\n\n%ls"), widen(path).c_str(), widen(error).c_str()), true);
        return false;
    }
    // (the tab keeps the project's map, and its changes stay to be saved there)
    app().status(format(pfe::tr(L"Saved a copy of %ls as %ls"), mapName(d.project->mapPath).c_str(), widen(pfe::fileNameOf(path)).c_str()));
    return true;
}

int openProjectMapPath(const std::string& utf8Path) {
    const fs::path file = pathOf(utf8Path);
    if (!mods::sameGamePath(utf8Of(file.extension()), ".pud")) return -1;
    fs::path projectFile;
    if (!mods::projectHolding(file, projectFile)) return -1;
    const auto tabOf = [&]() -> Document* {
        std::error_code ec;
        for (auto& d : app().docs)
            if (d->project && fs::equivalent(d->project->project.projectPath, projectFile, ec)) return d.get();
        return nullptr;
    };
    Document* d = tabOf();
    if (!d) {
        if (openModPath(utf8Of(projectFile)) != 1) return -1;  // (a project that does not open: the map opens on its own)
        d = tabOf();
        if (!d) return -1;
    }
    const std::string gamePath = mods::contentPathOf(d->project->project, file);
    if (gamePath.empty()) return -1;
    for (size_t i = 0; i < app().docs.size(); ++i)
        if (app().docs[i].get() == d) app().activate(int(i));
    return showProjectMap(*d, gamePath) ? 1 : 0;
}

std::unique_ptr<draw::View> makeProjectMapBar() { return std::make_unique<MapPicker>(nullptr, false); }

std::unique_ptr<draw::View> makeProjectMapPage(Document& d) { return std::make_unique<MapPicker>(&d, true); }

bool projectMapBarShown() {
    const Document* d = app().activeDoc();
    return d && d->project && d->map && mapAreaShown();
}

}  // namespace pfapp
