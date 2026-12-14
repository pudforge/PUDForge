// A Mod Project tab (project_tab.h): opening a project, the tab it gets, the pages of the workspaces that are not
// built yet, and the commands (File > New Mod Project, Import a Project, Build .w2mod, Show Project Folder).

#include "mods/project_tab.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "app_commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "main_window.h"
#include "mods/mods_app.h"
#include "mods/path_safety.h"
#include "mods/rf_settings_import.h"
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

ProjectTab::~ProjectTab() = default;

namespace {

// English from the editor library, in the language in use.
std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

Document* activeProject() {
    Document* d = app().activeDoc();
    return d && d->project ? d : nullptr;
}

// The history's copies of large files: a folder of this run's own, never in the project.
fs::path spillFolder() {
    static std::atomic<int> next{0};
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path(ec);
    if (ec || app().settingsOff) return {};
    return tmp / "PUDForge-undo" / (std::to_string(SDL_GetTicks()) + "-" + std::to_string(++next));
}

// A page that says why it is empty: an icon, a line and what to do.
class NotePage : public draw::View {
public:
    NotePage(UiIcon icon, std::wstring head, std::wstring text) : icon_(icon), head_(std::move(head)), text_(std::move(text)) {}
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int w = width(), is = kit::px(48), colW = std::min(w, kit::px(560));
        const int x1 = (w - colW) / 2;
        int y = std::max(kit::px(24), height() / 4);
        c.icon({(w - is) / 2, y, (w + is) / 2, y + is}, int(icon_), t.faint, is);
        y += is + kit::px(16);
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(17), true}));
        c.text({x1, y, x1 + colW, y + kit::px(26)}, head_, t.text, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        y += kit::px(34);
        c.text({x1, y, x1 + colW, height()}, text_, t.dim, draw::kCenter | draw::kWrap);
    }

private:
    UiIcon icon_;
    std::wstring head_, text_;
};

UiIcon workspaceIcon(pfe::Workspace ws) {
    switch (ws) {
    case pfe::Workspace::Campaign: return UiIcon::Briefing;
    case pfe::Workspace::Units: return UiIcon::DatUnits;
    case pfe::Workspace::Upgrades: return UiIcon::DatUpgrades;
    case pfe::Workspace::Icons: return UiIcon::DatPortraits;
    case pfe::Workspace::Sprites: return UiIcon::DatSprites;
    case pfe::Workspace::Media: return UiIcon::Sound;
    case pfe::Workspace::AiScripts: return UiIcon::Flow;
    default: return UiIcon::Project;
    }
}

const wchar_t* workspaceWill(pfe::Workspace ws) {
    switch (ws) {
    case pfe::Workspace::Campaign: return L"The missions, their briefings, objectives and scenario rules will be here.";
    case pfe::Workspace::Units: return L"The units' stats, sounds and names (unitdata.dat) will be here.";
    case pfe::Workspace::Upgrades: return L"The upgrades' costs and effects (upgrades.dat) will be here.";
    case pfe::Workspace::Icons: return L"The portraits and command buttons will be here.";
    case pfe::Workspace::Sprites: return L"The frames of units and buildings, by season, will be here.";
    case pfe::Workspace::Media: return L"The pictures, movies, music and sound cues will be here.";
    case pfe::Workspace::AiScripts: return L"The game's AI scripts, as blocks and as text, will be here.";
    default: return L"";
    }
}

bool askUpgrade(const fs::path& file, const mods::ProjectUpgradeCheck& check) {
    const std::wstring name = widen(utf8Of(file.filename()));
    const std::wstring bak = name + L"." + widen(check.fileVersion.empty() ? std::string("0.6.2-or-earlier") : check.fileVersion) + L".bak";
    const int r = ask(pfe::tr(L"Upgrade the Project"),
                      format(pfe::tr(L"%ls was saved by RuneFoundry %ls. PUDForge opens it in the current format and keeps the "
                                     L"file as it was beside it, as %ls.\n\nThe release that wrote it cannot open the upgraded "
                                     L"project. To keep working in RuneFoundry, use File > Import a Project instead: it makes "
                                     L"a copy."),
                             name.c_str(), widen(check.fileVersionText()).c_str(), bak.c_str()),
                      {{pfe::tr(L"&Upgrade and Open"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    return r == 1;
}

}  // namespace

// ------------------------------------------------------------------ the game and the vault

fs::path remasteredRoot() {
    static std::string lastFor;
    static fs::path root;
    GameData& data = app().data;
    const std::string key = data.folder();
    if (key == lastFor && !key.empty()) return root;
    lastFor = key;
    root = key.empty() ? fs::path() : mods::findGameRoot(pathOf(key));
    if (root.empty())
        if (const std::string& hd = data.hdFolder(); !hd.empty()) root = mods::findGameRoot(pathOf(hd));
    return root;
}

const mods::Vault* modVault() {
    static bool looked = false, have = false;
    static mods::Vault vault;
    if (!looked) {
        looked = true;
        vault = modVaultInUse();  // (the Mods window's: a snapshot never reads the user's)
        std::error_code ec;
        have = !vault.root.empty() && fs::is_directory(vault.root, ec);
    }
    return have ? &vault : nullptr;
}

// ------------------------------------------------------------------ open

bool isModPath(const std::string& path) {
    const fs::path p = pathOf(path);
    if (mods::isProjectFile(p) || mods::isModPackageFile(p)) return true;
    std::error_code ec;
    fs::path project;
    std::string error;
    return fs::is_directory(p, ec) && mods::findProjectFile(p, project, error);
}

std::function<bool(const std::string&)>& modPackageOpener() {
    static std::function<bool(const std::string&)> opener;
    return opener;
}

std::string projectTabName(const mods::ModProject& p) {
    const std::string name = p.name.empty() ? utf8Of(p.projectPath.stem()) : p.name;
    return name + narrow(pfe::tr(L" (mod project)"));
}

void adoptProject(mods::ModProject project) {
    App& a = app();
    auto d = std::make_unique<Document>();
    d->project = std::make_shared<ProjectTab>();
    d->project->project = std::move(project);
    d->project->history = std::make_unique<mods::ProjectHistory>(spillFolder());
    d->path = utf8Of(d->project->project.projectPath);
    d->name = projectTabName(d->project->project);
    showDocWorkspace(*d, pfe::Workspace::Project);
    a.docs.push_back(std::move(d));
    a.activate(int(a.docs.size()) - 1);
    a.addRecent(a.docs.back()->path);
}

int openModPath(const std::string& path) {
    App& a = app();
    const fs::path p = pathOf(path);
    if (mods::isModPackageFile(p)) {
        // Installing is the Mods window's (Game > Mods); without it, the package can start a project.
        if (auto& open = modPackageOpener()) return open(path) ? 1 : 0;
        const int r = ask(pfe::tr(L"Open a Mod"),
                          format(pfe::tr(L"%ls is a mod for Warcraft II Remastered. Make a new mod project from it?"), widen(utf8Of(p.filename())).c_str()),
                          {{pfe::tr(L"&Import"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
        if (r == 1) showImportWizard(path);
        return r == 1 ? 1 : 0;
    }
    std::error_code ec;
    if (!mods::isProjectFile(p) && !fs::is_directory(p, ec)) return -1;
    fs::path file;
    std::string error;
    if (!mods::findProjectFile(p, file, error)) {
        if (!mods::isProjectFile(p)) return -1;  // (a folder with no project: not ours)
        a.status(format(pfe::tr(L"Did not open %ls: %ls"), widen(path).c_str(), trText(error).c_str()), 2);
        return 0;
    }
    // A project that is open already shows its tab (PRJ-73).
    std::vector<std::string> open;
    for (auto& d : a.docs) open.push_back(d->project ? d->path : std::string());
    if (const int at = mods::openDocumentOf(open, file); at >= 0) {
        a.activate(at);
        a.status(format(pfe::tr(L"Showed %ls, which is open already"), widen(a.docs[size_t(at)]->name).c_str()));
        return 1;
    }
    mods::ModProject project;
    fs::path backup;
    bool declined = false;
    if (!mods::openProject(file, [&](const mods::ProjectUpgradeCheck& c) { return askUpgrade(file, c); }, project, backup, declined, error)) {
        if (declined) {
            a.status(format(pfe::tr(L"Did not open %ls: it was not upgraded"), widen(utf8Of(file.filename())).c_str()), 1);
            return 0;
        }
        a.log(format(L"Could not open %ls: %ls", widen(utf8Of(file)).c_str(), widen(error).c_str()), 2);
        if (a.main) message(pfe::tr(L"Open"), format(pfe::tr(L"Could not open %ls.\n\n%ls"), widen(utf8Of(file.filename())).c_str(), trText(error).c_str()), true);
        return 0;
    }
    if (!backup.empty()) a.log(format(L"Upgraded %ls and kept the old file as %ls", widen(utf8Of(file)).c_str(), widen(utf8Of(backup)).c_str()));
    adoptProject(std::move(project));
    a.status(format(pfe::tr(L"Opened the mod project %ls"), widen(a.docs.back()->project->project.name).c_str()));
    return 1;
}

// ------------------------------------------------------------------ the tab

draw::View* projectWorkspace(Document& d, pfe::Workspace ws) {
    if (!d.project) return nullptr;
    ProjectTab& t = *d.project;
    switch (ws) {
    case pfe::Workspace::Project:
        if (!t.projectPage) t.projectPage = makeProjectPage(d);
        return t.projectPage.get();
    case pfe::Workspace::Files:
        if (!t.filesPage) t.filesPage = makeFilesWorkspace(d);
        return t.filesPage.get();
    case pfe::Workspace::Campaign:
        if (!t.campaignPage) t.campaignPage = makeCampaignWorkspace(d);
        return t.campaignPage.get();
    case pfe::Workspace::Map:
        // (with a map, the map view and its panels show instead: mapAreaShown)
        if (!t.mapPage) t.mapPage = makeProjectMapPage(d);
        return t.mapPage.get();
    case pfe::Workspace::Units:
    case pfe::Workspace::Upgrades:
    case pfe::Workspace::AiScripts:
    case pfe::Workspace::Icons:
    case pfe::Workspace::Sprites:
    case pfe::Workspace::Media: return projectDataPage(d, ws);
    default: {
        auto& page = t.comingPages[int(ws)];
        if (!page)
            page = std::make_unique<NotePage>(workspaceIcon(ws), pfe::tr(L"Coming in a later version"),
                                              std::wstring(pfe::tr(workspaceWill(ws))) + L"\n\n" +
                                                  pfe::tr(L"Until then, Files has every game file: Copy and Edit puts one in the project."));
        return page.get();
    }
    }
}

bool projectWorkspaceEdited(Document& d, pfe::Workspace ws) {
    if (projectDataPageEdited(d, ws)) return true;
    return d.project && ws == pfe::Workspace::Project && d.project->projectPage && d.project->projectPage->edited();
}

namespace {
bool pagesDirty(const Document& d) {
    return d.project && ((d.project->projectPage && d.project->projectPage->edited()) || projectDataEdited(d));
}
}  // namespace

bool projectDirty(const Document& d) { return pagesDirty(d) || (d.project && d.ed && d.ed->Dirty()); }

bool confirmProjectDiscard(Document& d) {
    if (!d.project) return true;
    if (d.project->building) {
        message(pfe::tr(L"Build"), format(pfe::tr(L"%ls is being built. Wait for the build to end, then close it."), widen(d.name).c_str()));
        return false;
    }
    if (!confirmProjectMapDiscard(d)) return false;  // (the map's own question: save it in the project)
    if (!pagesDirty(d)) return true;
    const bool details = d.project->projectPage && d.project->projectPage->edited();
    const int r = ask(pfe::tr(L"Unapplied changes"),
                      format(details && !projectDataEdited(d) ? pfe::tr(L"The details of %ls have changes that are not applied.\n\nApply them to the project?")
                                                              : pfe::tr(L"%ls has changes that are not applied.\n\nApply them to the project?"),
                             widen(d.name).c_str()),
                      {{pfe::tr(L"&Apply"), 1, true}, {pfe::tr(L"Do&n't apply"), 2}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (r == 0) return false;
    if (r == 1) {
        if (details) d.project->projectPage->apply();
        applyProjectData(d);
    }
    return !(r == 1 && pagesDirty(d));  // (a value Apply refused: stay)
}

void projectRenamed(Document& d) {
    if (!d.project) return;
    d.name = projectTabName(d.project->project);
    app().updateTitle();
    if (app().main) app().main->documentsChanged();
}

// ------------------------------------------------------------------ RuneFoundry's settings

void importRuneFoundrySettings(App& a) {
    if (a.settingsOff || a.settings().has(mods::kRfImportedSetting)) return;
#ifdef _WIN32
    const char* appData = std::getenv("APPDATA");
    if (!appData || !*appData) return;
    mods::RfSettings rf;
    if (!mods::loadRfSettings(pathOf(appData), rf)) return;  // (none: asked again on the next run)
    const auto values = mods::rfSettingsImport(rf, a.recent(), !a.text("Game/Path").empty(), [](const std::string& folder) {
        std::error_code ec;
        return !folder.empty() && fs::is_directory(mods::gameDataFolder(pathOf(folder)), ec);
    });
    for (const auto& [name, value] : values) a.settings().set(name, value);
    a.settings().set(mods::kRfImportedSetting, int64_t(1));
    a.log(format(L"Took %ls from RuneFoundry's settings", plural(int(values.size()), L"setting", L"settings").c_str()));
#endif
}

// ------------------------------------------------------------------ commands

namespace {

bool canMakeProject() { return !remasteredRoot().empty(); }
const char kNeedRemastered[] = "Mod projects are for Warcraft II Remastered only. Select it first (Tools > Warcraft II Data)";

void showProjectFolder() {
    Document* d = activeProject();
    if (!d) return;
    std::string url = utf8Of(d->project->project.projectDirectory());
    for (char& ch : url)
        if (ch == '\\') ch = '/';
    openUrl((url.rfind('/', 0) == 0 ? "file://" : "file:///") + url);
}

void addProjectCommands() {
    defineCommand("file.newModProject", "New Remastered &Mod Project...", "File", {}, [] { showNewProjectPage(0); }, canMakeProject);
    commandWhyNot("file.newModProject", [] { return std::string(kNeedRemastered); });
    defineCommand("file.importProject", "&Import a Remastered Mod Project...", "File", {}, [] { showImportWizard(); }, canMakeProject);
    commandWhyNot("file.importProject", [] { return std::string(kNeedRemastered); });
    defineCommand("project.build", "&Build .w2mod...", "File", {"Ctrl+B"}, [] {
            if (Document* d = activeProject()) buildProject(*d);
        },
        [] { return activeProject() && !activeProject()->project->building; });
    commandWhyNot("project.build", [] {
        return activeProject() ? std::string("A build is running: wait for it to end") : std::string("Open a mod project first");
    });
    defineCommand("project.folder", "Show Project &Folder", "File", {}, showProjectFolder, [] { return activeProject() != nullptr; });
    commandWhyNot("project.folder", [] { return std::string("Open a mod project first"); });
    menuGapBefore("file.newModProject");
    menuGapBefore("project.build");
}
MoreCommands registrar(addProjectCommands);

}  // namespace

}  // namespace pfapp
