// What a mod project's data and art workspaces share (mod_workspaces.h): their pages in the tab, a change as one step
// of the project's history, and Edit > Undo and Redo in a project tab.

#include "mods/mod_workspaces.h"

#include "dialogs.h"
#include "main_window.h"
#include "mods/mod_package.h"
#include "mods/project_maps.h"
#include "recent_files.h"
#include "text.h"
#include "ui_text.h"
#include "workspace_view.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace fs = std::filesystem;

std::wstring trEnglish(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

mods::GameFiles projectGameFiles() {
    mods::GameFiles g;
    const fs::path root = remasteredRoot();
    if (!root.empty()) g.gameData = mods::gameDataFolder(root);
    g.vault = modVault();
    return g;
}

void toBitmap(const mods::RgbaPicture& p, draw::Bitmap& out) {
    out.resize(p.width, p.height);
    uint32_t* dst = out.pixels();
    for (size_t i = 0; i < p.pixels.size(); ++i) {
        const uint32_t c = p.pixels[i], a = c >> 24;
        // Premultiplied, as the canvas takes them.
        const uint32_t r = (c & 0xFF) * a / 255, g = ((c >> 8) & 0xFF) * a / 255, b = ((c >> 16) & 0xFF) * a / 255;
        dst[i] = r | (g << 8) | (b << 16) | (a << 24);
    }
    out.changed();
}

void workspaceButton(draw::View& parent, ui::kit::IconButton& b, int icon, const wchar_t* tip, std::function<void()> run) {
    b.setGlyph(ui::kit::IconGlyph::ofIcon(icon));
    b.setStyle(ui::kit::IconStyle::Boxed);
    b.setTip(pfe::tr(tip));
    // After the event: the action may open a dialog or change the page under the button.
    b.onClick = [run] { app().later(run); };
    parent.add(b, {});
}

void enableButton(ui::kit::IconButton& b, bool on) {
    if (b.enabled() != on) b.setEnabled(on);
}

namespace {

// A step that writes the map on screen drops what the map holds that is not saved: asked first (false: stay).
bool mapStepAllowed(Document& d, const std::vector<std::string>& paths, const std::string& name) {
    ProjectTab& t = *d.project;
    if (t.savingMap || !d.map || !d.ed || !mods::stepTouchesMap(paths, t.mapPath)) return true;
    if (!d.ed->Dirty() && !workspaceEdited(d, pfe::Workspace::Data) && !workspaceEdited(d, pfe::Workspace::Properties)) return true;
    const int r = ask(pfe::tr(L"Unsaved changes"),
                      format(pfe::tr(L"%ls changes %ls, which has changes that are not saved. The map is read again from the project, "
                                     L"and those changes are lost."),
                             trEnglish(name).c_str(), widen(pfe::fileNameOf(t.mapPath)).c_str()),
                      {{pfe::tr(L"&Go On"), 1}, {pfe::tr(L"Cancel"), 0, true, true}});
    return r == 1;
}

// After the step: the map on screen as the project has it now.
void mapStepDone(Document& d, const std::vector<std::string>& paths) {
    if (!d.project->savingMap && d.map && mods::stepTouchesMap(paths, d.project->mapPath)) reloadProjectMap(d);
}

}  // namespace

bool projectChange(Document& d, const std::string& name, const std::vector<std::string>& paths, const std::function<bool(std::string&)>& run,
                   const std::wstring& done) {
    ProjectTab& t = *d.project;
    if (!mapStepAllowed(d, paths, name)) return false;
    std::string error;
    const bool ok = t.history->record(t.project, name, paths, [&] { return run(error); });
    ++t.revision;
    if (ok) mapStepDone(d, paths);
    if (!ok) {
        app().status(format(pfe::tr(L"Could not change the project: %ls"), trEnglish(error.empty() ? "nothing was written" : error).c_str()), 2);
        return false;
    }
    if (!done.empty()) app().status(done);
    if (app().main) app().main->invalidate();
    return true;
}

bool projectArtChange(Document& d, const std::string& name, const std::vector<mods::ArtWrite>& writes, const std::wstring& done) {
    std::vector<std::string> paths;
    for (const mods::ArtWrite& w : writes) paths.push_back(w.path);
    const mods::GameFiles game = projectGameFiles();
    return projectChange(d, name, paths, [&](std::string& error) { return mods::writeArt(d.project->project, game, writes, error); }, done);
}

// ------------------------------------------------------------------ the pages in the tab

draw::View* projectDataPage(Document& d, pfe::Workspace ws) {
    if (!d.project) return nullptr;
    auto& page = d.project->dataPages[int(ws)];
    if (!page) {
        switch (ws) {
        case pfe::Workspace::Units: page = makeDatWorkspace(d, PF_DAT_UNITS); break;
        case pfe::Workspace::Upgrades: page = makeDatWorkspace(d, PF_DAT_UPGRADES); break;
        case pfe::Workspace::AiScripts: page = makeAiWorkspace(d); break;
        case pfe::Workspace::Icons: page = makeIconsWorkspace(d); break;
        case pfe::Workspace::Sprites: page = makeSpritesWorkspace(d); break;
        case pfe::Workspace::Media: page = makeMediaWorkspace(d); break;
        default: return nullptr;
        }
    }
    return page.get();
}

namespace {

WorkspacePage* editablePage(const Document& d, int ws) {
    if (!d.project) return nullptr;
    const auto it = d.project->dataPages.find(ws);
    return it == d.project->dataPages.end() ? nullptr : dynamic_cast<WorkspacePage*>(it->second.get());
}

Document* activeProjectDoc() {
    Document* d = app().activeDoc();
    return d && d->project ? d : nullptr;
}

}  // namespace

bool projectDataPageEdited(Document& d, pfe::Workspace ws) {
    const WorkspacePage* p = editablePage(d, int(ws));
    return p && p->edited();
}

bool projectDataEdited(const Document& d) {
    if (!d.project) return false;
    for (const auto& [ws, page] : d.project->dataPages)
        if (const WorkspacePage* p = editablePage(d, ws); p && p->edited()) return true;
    return false;
}

bool applyProjectData(Document& d) {
    if (!d.project) return true;
    bool ok = true;
    for (const auto& [ws, page] : d.project->dataPages)
        if (WorkspacePage* p = editablePage(d, ws); p && p->edited()) {
            p->apply();
            ok = ok && !p->edited();
        }
    return ok;
}

// ------------------------------------------------------------------ Edit > Undo and Redo

// (the map's own workspaces undo the map, as in a map's tab)
bool projectEditActive() { return activeProjectDoc() && !pfe::isMapWorkspace(shownWorkspace()); }

bool projectCanStep(bool redo) {
    Document* d = activeProjectDoc();
    if (!d) return false;
    if (!redo)
        if (WorkspacePage* p = editablePage(*d, int(shownWorkspace())); p && p->edited()) return true;
    return redo ? d->project->history->canRedo() : d->project->history->canUndo();
}

void projectStep(bool redo) {
    Document* d = activeProjectDoc();
    if (!d) return;
    ProjectTab& t = *d->project;
    // The newest change of the workspace that shows is the one not applied yet.
    if (!redo)
        if (WorkspacePage* p = editablePage(*d, int(shownWorkspace())); p && p->edited()) {
            p->revert();
            app().status(pfe::tr(L"Dropped the changes that were not applied"));
            if (app().main) app().main->invalidate();
            return;
        }
    const std::string name = redo ? t.history->redoName() : t.history->undoName();
    if (name.empty()) return;
    const std::vector<std::string> paths = redo ? t.history->redoPaths() : t.history->undoPaths();
    if (!mapStepAllowed(*d, paths, name)) return;
    std::string error;
    const bool ok = redo ? t.history->redo(t.project, error) : t.history->undo(t.project, error);
    ++t.revision;
    if (ok) mapStepDone(*d, paths);
    if (!ok) {
        app().status(format(redo ? pfe::tr(L"Could not redo %ls: %ls") : pfe::tr(L"Could not undo %ls: %ls"), trEnglish(name).c_str(),
                            trEnglish(error).c_str()),
                     2);
        return;
    }
    app().status(format(redo ? pfe::tr(L"Redid %ls") : pfe::tr(L"Undid %ls"), trEnglish(name).c_str()));
    if (app().main) app().main->invalidate();
}

}  // namespace pfapp
