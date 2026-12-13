#pragma once
// A Mod Project tab (docs/MOD_PROJECTS.md 3.5 to 3.7; StarDraft's PRJ-1 to PRJ-17, PRJ-70 to PRJ-86, SHL-42 to
// SHL-55): a Document with a project and no map. The rules are window-free in PUDForgeEditor/mods/project_doc.*; this
// is what the tab holds and the pages that show it (project_tab.cpp: opening, the tab, the commands; project_page.cpp:
// the Project workspace and Build; files_workspace.cpp: Files; new_project_page.cpp; import_wizard.cpp).

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "mods/mod_project.h"
#include "mods/project_doc.h"
#include "mods/project_history.h"
#include "mods/vault.h"
#include "view.h"
#include "workspaces.h"

namespace pfapp {

// A workspace page with a working copy: Apply writes it, Revert drops it (the bar at the bottom of the workspace, and
// the rail's dot while it holds changes; VIEW-67).
class WorkspacePage : public draw::View {
public:
    virtual bool edited() const = 0;
    virtual void apply() = 0;
    virtual void revert() = 0;
    // Apply's tooltip: what it writes.
    virtual std::wstring applyTip() const = 0;
    // The keys to the page.
    virtual void focusFirst() {}
};

struct ModArt;  // mods/mod_graphics.cpp

// What a mod project tab holds (Document::project).
struct ProjectTab {
    pfe::mods::ModProject project;
    std::unique_ptr<pfe::mods::ProjectHistory> history;
    // The workspaces' pages, made when they first show.
    std::unique_ptr<WorkspacePage> projectPage;
    std::unique_ptr<draw::View> filesPage, mapPage;
    std::map<int, std::unique_ptr<draw::View>> comingPages;
    std::unique_ptr<WorkspacePage> campaignPage;
    // The mission Save and Test starts at ("human03"), the one the Campaign workspace shows; empty: the main menu.
    std::string testScenario;
    // Units, Upgrades, AI Scripts, Icons, Sprites and Media (mod_workspaces.h), by workspace.
    std::map<int, std::unique_ptr<draw::View>> dataPages;
    // Counts the changes to the project's files (a step, an undo), so a page reads them again when it next shows.
    int revision = 0;
    // The last build (the Project workspace shows it).
    std::string lastBuild;                  // the .w2mod written; empty: none yet
    std::vector<std::string> lastProblems;  // what refused it, one line each
    bool building = false;
    // The map the Map workspace shows (Document::map), as its game path; empty: none (project_map.cpp).
    std::string mapPath;
    // A save of that map is the step being written: the map on screen is its source, not to be read again.
    bool savingMap = false;
    // View > Mod Graphics: the project's own unit art, cut on a thread (mods/mod_graphics.cpp).
    std::shared_ptr<ModArt> modArt;
    ~ProjectTab();
};

// The Warcraft II Remastered install that mod projects work on (its root, with x86/Data): the one the game data is
// read from, else the Remastered artwork's. Empty: none (the Mod Project card is gray).
std::filesystem::path remasteredRoot();
// The backup vault RuneFoundry and PUDForge keep stock files in, when there is one on this computer (read only here).
const pfe::mods::Vault* modVault();

// A .w2proj, a project folder or a .w2mod.
bool isModPath(const std::string& utf8Path);
// Opens a .w2proj or a project folder (its tab, or the tab it has already), or hands a .w2mod to the Mods window.
// -1: the path is none of them (App::openPath goes on with a map).
int openModPath(const std::string& utf8Path);
// A .w2mod opened or dropped: the Mods window's install flow (phase 4 sets it; until then the import is offered).
std::function<bool(const std::string&)>& modPackageOpener();
// Adopts a project as a new tab, in its Project workspace.
void adoptProject(pfe::mods::ModProject project);

// The tab's page for a workspace (WorkspaceView shows it).
draw::View* projectWorkspace(Document& d, pfe::Workspace ws);
// A workspace of the tab holds changes not applied (the rail's dot).
bool projectWorkspaceEdited(Document& d, pfe::Workspace ws);
// The tab has changes that are not written (the tab's dot, the title's star).
bool projectDirty(const Document& d);
// Closing the tab or the program with changes not written: write them, or not, or stay. False: stay.
bool confirmProjectDiscard(Document& d);
// Phase 6's pages (mod_workspaces.cpp): the page of a data or art workspace, whether it holds changes not applied,
// and whether any of them does.
draw::View* projectDataPage(Document& d, pfe::Workspace ws);
bool projectDataPageEdited(Document& d, pfe::Workspace ws);
bool projectDataEdited(const Document& d);
// Applies every data page's changes; false when one was refused (it stays edited).
bool applyProjectData(Document& d);
// Edit > Undo and Redo in a project tab outside the Map workspace (3.6): the shown page's changes not applied, else
// the newest step of the project's history.
bool projectEditActive();
bool projectCanStep(bool redo);
void projectStep(bool redo);

// The tab's name: "Mod name (mod project)" (SHL-43).
std::string projectTabName(const pfe::mods::ModProject& p);
// The details changed (Apply): the tab's name and the title follow.
void projectRenamed(Document& d);

// The pages (their files).
std::unique_ptr<WorkspacePage> makeProjectPage(Document& d);
std::unique_ptr<draw::View> makeFilesWorkspace(Document& d);
// A JSON file as a table of keys and values (the Files workspace's preview of a .json).
std::unique_ptr<draw::View> makeJsonTable(Document& d, const std::string& gamePath, const std::filesystem::path& file, bool editable);
// A file's preview (file_preview.cpp): a picture, a table, text or what it is; `show` changes the file it shows.
std::unique_ptr<draw::View> makeFilePreview(Document& d);
void showFilePreview(draw::View& preview, const std::string& gamePath);

// Build .w2mod (Ctrl+B): the save question for the details, the steps on a thread, the problems in the Log.
void buildProject(Document& d);
// The same steps into `dest` (empty: asks where), then `then` with the file written.
void buildProjectTo(Document& d, std::string dest, std::function<void(const std::string&)> then);
// The Campaign workspace (campaign_workspace.cpp): the missions, their briefings, objectives and rules.
std::unique_ptr<WorkspacePage> makeCampaignWorkspace(Document& d);

// The project's map in the tab's Map workspace (project_map.cpp; docs/MOD_PROJECTS.md 3.5, PRJ-70, PRJ-74, PRJ-75,
// VIEW-72 to VIEW-76): one at a time, picked in the workspace's strip, the Campaign workspace (Edit Map) or Files. A
// stock map is read from the game and goes in the project at its first save (copy on write).
// Shows `gamePath` there; asks the save question for the map it replaces. False: it did not (cancelled, unreadable).
bool showProjectMap(Document& d, const std::string& gamePath);
// A step of the project's history wrote the map that shows (an undo of its save, a reset, a unit table): it is read
// again from the project, or the game's when the project has none now; the view keeps its place. False: unreadable.
bool reloadProjectMap(Document& d);
// File > Save in a project tab: the map into the project, one step of its history.
bool saveProjectMap(Document& d);
// File > Save As in a project tab: a copy of the map elsewhere; the tab keeps the project's.
bool saveProjectMapCopy(Document& d);
// The map has unsaved changes: save them into the project, or not, or stay. False: stay.
bool confirmProjectMapDiscard(Document& d);
// A .pud in the content folder of a mod project: that project's tab (opened if need be) shows it. -1: not in one.
int openProjectMapPath(const std::string& utf8Path);
// The strip over a project's map: its name and the dropdown of the project's maps (MainWindow places it).
std::unique_ptr<draw::View> makeProjectMapBar();
// The bar shows: the active tab is a mod project whose Map workspace shows its map.
bool projectMapBarShown();
// The Map workspace while no map is picked: the dropdown and what it does.
std::unique_ptr<draw::View> makeProjectMapPage(Document& d);

// View > Mod Graphics (mod_graphics.cpp): whether the tab's map is drawn with the project's own unit art (the user's
// choice for the project, else on when the project has some), and that art: the Remastered sprites cut from the
// project's Art/hd over the game's, for the map view's sprites (null: the game's cache; also while the first cut is
// made). `generation` changes with each cut, so a holder of sprites cut from it knows they are stale (0: none).
bool modGraphicsOn(Document& d);
const pf_hd_cache* modGraphicsArt(Document& d, int& generation);

// File > New Mod Project: the New page over the start page (SHL-73 to SHL-75); `start` 0 empty, 1 a RuneFoundry
// project, 2 a .w2mod.
void showNewProjectPage(int start = 0);
void closeNewProjectPage();
std::unique_ptr<draw::View> makeNewProjectPage(int start);
void focusNewProjectPage(draw::View& page);
// File > Import a Project: the wizard (Project, Parts, Summary; PRJ-96). `source` empty: the first step asks.
void showImportWizard(const std::string& source = {}, const pfe::mods::NewProjectChoice* target = nullptr);

// RuneFoundry's settings, once, on the first run that finds them (3.9; rf_settings_import.h).
void importRuneFoundrySettings(App& a);

}  // namespace pfapp
