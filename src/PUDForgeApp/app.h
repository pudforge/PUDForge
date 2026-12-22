#pragma once
// The program's state: the settings, the game data, the open maps, the commands. One App, reached with app(); the
// views hold no state that outlives them and ask it what to show. Window-free state that needs tests lives in
// PUDForgeEditor (the Editor, the settings, the keymap), not here.

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Editor.hpp"
#include "commands.h"
#include "game_data.h"
#include "settings.h"
#include "menu.h"
#include "view.h"

namespace ui::kit_sdl {
class SdlHost;
}

namespace pfapp {

namespace draw = ui::draw;
using pfwin::Editor;
using pfwin::Mode;
using pfwin::Tool;

class MainWindow;
struct DocWorkspaces;  // workspace_view.cpp
struct ProjectTab;     // mods/project_tab.h

// One open map, or a mod project (`project` set, no map: docs/MOD_PROJECTS.md 3.5).
struct Document {
    pf_map* map = nullptr;
    std::unique_ptr<Editor> ed;
    std::string path;      // UTF-8; empty: never saved (a new map, or one from an archive)
    std::string name;      // what the title and the tab say
    pf_sprite_set* sprites = nullptr;
    // The Remastered sprites, for the map drawn zoomed in (hd_art.cpp); made when first wanted, and again when the
    // artwork changes (GameData::hdGeneration).
    pf_sprite_set* hdSprites = nullptr;
    int hdGeneration = -1;
    int hdModGeneration = -1;  // the project's own art they were cut from (View > Mod Graphics); 0: the game's
    // The view's place, kept per map.
    double camX = 0, camY = 0;
    double zoom = 1;  // 1: the game's 32 pixels a tile (pfe::MapCamera)
    bool placed = false;  // the camera was set (a new map fits itself first)
    // File > New made it and nothing was done to it yet: an open takes its place (StarDraft's SHL-50).
    bool blank = false;
    // File > Surprise map made it: the next surprise takes its place while it is untouched; an open does not.
    bool surprise = false;
    // Its copy for a crash (recovery_app.h), and the revision the copy has.
    std::string recoveryKey;
    int recoveryRevision = -1;
    // The triggers as the file has them: a save that leaves them alone is not held up by what is wrong with them.
    std::string triggersInFile;
    // The units last picked for this map, newest first (the Units palette's Recent row; pfe::recentPicked).
    std::vector<int> recentUnits;
    // The locations selected on the map, by number (location_tool.h: read them with selectedLocations).
    std::set<int> locations;
    // The workspace that shows and the map pages' working copies (workspace_view.cpp): each tab its own.
    std::shared_ptr<DocWorkspaces> workspaces;
    // A mod project tab's project and pages (mods/project_tab.h); null for a map.
    std::shared_ptr<ProjectTab> project;
    ~Document();
};

// A line of the log: what the program did, for the Log panel and reports (StarDraft's SHL-118).
struct LogLine {
    std::wstring text;
    int level = 0;   // 0 info, 1 warning, 2 error
    int64_t time = 0;  // seconds since 1970 (the last time it came)
    int count = 1;   // the same message again and again is one line with a count
};

class App {
public:
    App();
    ~App();

    // --- settings
    pfe::Settings& settings() { return *settings_; }
    int number(const std::string& name, int fallback) const;
    std::string text(const std::string& name, const std::string& fallback = {}) const;
    void setNumber(const std::string& name, int v);
    void setText(const std::string& name, const std::string& v);
    // Test runs and snapshots touch no settings file.
    bool settingsOff = false;

    // --- game data
    GameData data;
    bool restoreGameData();

    // --- documents
    std::vector<std::unique_ptr<Document>> docs;
    int active = -1;
    // The active map: null while the active tab is a mod project with no map, so everything that edits a map is gray
    // there.
    Document* doc() {
        Document* d = activeDoc();
        return d && d->map && !mapAside_ ? d : nullptr;
    }
    // The active tab, a map or a mod project.
    Document* activeDoc() { return active >= 0 && active < int(docs.size()) ? docs[size_t(active)].get() : nullptr; }
    Editor* ed() {
        Document* d = doc();
        return d ? d->ed.get() : nullptr;
    }
    // Adopts a map (takes it), shows it, and makes it the active document.
    void adoptMap(pf_map* map, const std::string& path, const std::string& name, bool surprise = false);
    // Gives `d` a map (takes it) with its editor and sprites: a new tab's, or a mod project's (mods/project_map.cpp).
    // `symmetryName` keys the map's symmetry settings.
    void attachMap(Document& d, pf_map* map, const std::string& symmetryName);
    bool openPath(const std::string& utf8Path);
    // A file dropped on the window: a map opens, anything else says why in the status bar.
    bool openDropped(const std::string& utf8Path);
    bool openBytes(const std::vector<uint8_t>& bytes, const std::string& name);
    void newMap(int width, int height, int tileset);
    bool save(Document& d, const std::string& path);
    void closeDocument(int index);
    void activate(int index);
    // Ask about unsaved changes of `d` (true: go on).
    bool confirmDiscard(Document& d);
    void requestQuit();

    // After the map changed outside a stroke (a dialog's Apply, a bulk edit).
    void mapEdited();
    // Gives each open map the artwork of its tileset, so painting picks the tiles the game has (after a change of
    // tileset or of game folder: a map must never keep the artwork of another one).
    void attachArt();
    // After any change of the editor's state that the views show (mode, brush, selection).
    void editorChanged();
    // The tileset artwork the active map is drawn with.
    pf_tileset_art* art();

    // The views' reports: the pointer's tile, the camera, a paint stroke (cheaper than mapEdited: no history list).
    void hoverChanged(int tx, int ty);
    void viewChanged();
    void mapStroke();
    // The game's voice for a unit (kind: pf_sound_kind), when sounds are on.
    void unitSound(int type, int kind);

    // --- recent files
    std::vector<std::string> recent() const;
    void addRecent(const std::string& path);
    void removeRecent(const std::string& path);
    // A recent entry: opened, or, when its file has gone, taken off the list with a message (SHL-28).
    bool openRecent(const std::string& path);

    // --- commands, menus, keys
    pfe::Commands commands;
    pfe::Keymap keymap;
    void run(const std::string& id);
    // Whether a command can run now, as the menus, the tool bar, Find Command and the keys show it. A mod project's tab
    // that shows a workspace other than its map's (Map, Data, Properties) grays the map's commands there, as their keys
    // are by scope (MOD_PROJECTS.md 3.6): a command that can run only with the map is one the map's absence grays.
    bool canRun(const std::string& id);
    // The active tab is a mod project that has its map aside: another workspace shows.
    bool mapAside();
    // Why a command cannot run now, as what to do (StarDraft's UX-41): its own reason, else "open a map" while none is
    // open. Empty while it can run, or when there is no more to say than the gray item.
    std::wstring whyNot(const std::string& id);
    // A shortcut found its command gray: its reason in the status bar (SHL-22).
    void refused(const std::string& id);
    // A menu item for a command: its label, shortcut, check and whether it can run now.
    ui::kit::MenuItem item(const std::string& id);

    // --- status and log
    void status(const std::wstring& text, int level = 0);
    const std::wstring& statusText() const { return status_; }
    int statusLevel() const { return statusLevel_; }
    // Adds a line (a message equal to the line before is counted on it, but an error is always a line of its own); an
    // error opens the Log panel.
    void log(const std::wstring& text, int level = 0);
    const std::vector<LogLine>& logLines() const { return log_; }
    void clearLog() { log_.clear(), logErrors_ = 0; }
    // The errors in the log (its tab shows them).
    int logErrors() const { return logErrors_; }
    // A line as a report and Copy All show it: "12:03:04  ! text (x3)".
    static std::wstring logText(const LogLine& l);

    // --- the shell
    ui::kit_sdl::SdlHost* host = nullptr;
    SDL_GPUDevice* device = nullptr;
    MainWindow* main = nullptr;
    void updateTitle();
    // Runs `fn` after the current event (a command from a menu that closes, a dialog from a key).
    void later(std::function<void()> fn);
    void runLater();

private:
    int mapAside_ = 0;  // canRun asks a command with the map aside: doc() is null meanwhile
    std::unique_ptr<pfe::Settings> settings_;
    std::wstring status_;
    int statusLevel_ = 0;
    std::vector<LogLine> log_;
    int logErrors_ = 0;
    std::vector<std::function<void()>> later_;
};

App& app();
// The App, or null before it is made and after it goes (a crash report, a file another program sent at the start).
App* appIfAny();

// The settings file: %APPDATA%/PUDForge/settings.json, ~/Library/Application Support/PUDForge, $XDG_CONFIG_HOME/PUDForge.
std::string settingsPath();
// --settings <file>: the run's settings file in place of the user's (a demo recording: tools/video/demo_video.py).
void useSettingsFile(const std::string& path);
// The folder for crash reports and caches (the user's local data).
std::string dataDir();

}  // namespace pfapp
