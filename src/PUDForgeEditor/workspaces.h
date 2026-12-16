#pragma once

// The rail of workspaces (StarDraft's SHL-11 to SHL-17, views_rail.inc there): the column at the window's left edge
// that shows the workspaces of the active tab, top down, and the map pages that the workspaces hold. Window-free, so
// the rules have tests (Tests/test_shell.cpp); the app draws the rail and shows the workspaces (workspace_view.*).

#include <cstddef>
#include <string>
#include <vector>

namespace pfe {

// What the active tab holds. Each kind has its own rail (kRails in workspaces.cpp): a new kind of document is a row
// there and its workspaces, nothing else.
enum class DocKind { None, Map, ModProject };

// Every workspace a rail can show. A map's are Map, Data, Properties, Triggers and AI Scripts; Help is in every rail. A mod
// project's tab has the map's Map, Data, Properties and Triggers (its map) and its own, which come after them (docs/MOD_PROJECTS.md): keep the order, a workspace's number is kept in no file.
enum class Workspace {
    Map,
    Data,        // the map's unit stats, upgrades and restrictions (the Map window's Units, Upgrades, Restrictions)
    Properties,  // the map's properties, players and statistics (the Map window's other pages)
    Triggers,    // the map's triggers, locations and variables (PUDForgeEditor/triggers.h)
    AiScripts,   // the game's AI scripts
    // A mod project's own (docs/MOD_PROJECTS.md 3.6). Campaign is phase 7's: until then its page says what it will
    // hold.
    Project,     // the mod's details, its cover and Build .w2mod
    Files,       // every game file, the project's overrides, Copy and edit
    Campaign,    // missions, briefings, objectives, rules
    Units,       // unitdata.dat
    Upgrades,    // upgrades.dat
    Icons,       // portraits and command buttons
    Sprites,     // the units' and buildings' frames
    Media,       // pictures, movies, music, sound cues
    Help,        // not a page: its item opens the user guide
    Count
};

// One item of the rail: the workspace, the command its click runs, its icon (a UI icon's id, as ui_icons.h names it:
// "map"), the label under the icon and the tooltip (English, as pfe::tr takes them).
struct RailItem {
    Workspace ws;
    const char* command;
    const char* icon;
    const wchar_t* label;
    const wchar_t* tip;
};

// Whether a workspace of a kind of tab has its page yet (false: the page says what it will hold; phase 7 of
// docs/MOD_PROJECTS.md fills Campaign). A mod project's AI Scripts is the project's ai.bin, not the map's viewer.
bool workspaceBuilt(DocKind kind, Workspace ws);

// The workspaces that show the map of the tab: Map, the map's pages (Data, Properties) and Triggers. In a mod project's tab the
// map's commands are for these only, as the map's keys are (MOD_PROJECTS.md 3.6); elsewhere they are gray.
bool isMapWorkspace(Workspace ws);

// The rail's items for the active tab, in their order: Help is the last, at the bottom. With no document, or while the
// start page covers it (`covered`), only Help (SHL-13).
std::vector<RailItem> railItems(DocKind kind, bool covered = false);
// The item of a workspace (null: no rail has it).
const RailItem* railItemOf(Workspace ws);

// Ctrl+1 to Ctrl+9 open the first nine items in their order (SHL-14): the commands "view.rail1" to "view.rail9" run the
// item at their place. Their number from 1; 0: not such a command, or past 9.
constexpr int kRailKeys = 9;
std::string railKeyCommand(int place);
int railKeyPlace(const std::string& command);
// The item at a place from 1 (null: none there).
const RailItem* railItemAt(const std::vector<RailItem>& items, int place);
// The place of a workspace in the rail from 1 (0: not in it).
int railPlaceOf(const std::vector<RailItem>& items, Workspace ws);

// The map pages (the Map window's six pages, map_window.h's MapPage order) and where each is now: its workspace and
// its tab there.
enum MapPageId { kMapPageProperties, kMapPagePlayers, kMapPageUnits, kMapPageUpgrades, kMapPageRestrictions, kMapPageStatistics, kMapPageCount };
struct PagePlace {
    Workspace ws;
    int tab;
};
PagePlace placeOfMapPage(int page);
// The pages of a workspace in their tabs' order (none: a workspace with no map pages).
std::vector<int> mapPagesOf(Workspace ws);
// How many tabs a workspace has (0: none): its map pages, or Triggers' own.
constexpr int kTriggersTabs = 4;
int tabsOf(Workspace ws);

// A tab's workspaces: the one that shows, the tab each shows, and the working copies' state (VIEW-67). A page reads
// the map when it is made and holds its edits until Apply puts them in the map or Revert drops them.
class Workspaces {
public:
    Workspace shown() const { return shown_; }
    // Shows a workspace (Help has no page: it is never shown).
    void show(Workspace ws);
    // Shows the workspace of a map page, at its tab.
    void showPage(int page);
    int tab(Workspace ws) const { return tab_[size_t(ws)]; }
    void setTab(Workspace ws, int tab);

    // A page was made from the map at `revision` (or read it again).
    void read(int page, int revision);
    void forget(int page);  // the page went (Revert, a map that changed under it)
    bool made(int page) const { return page >= 0 && page < kMapPageCount && read_[page] >= 0; }
    // The page holds edits that Apply would put in the map.
    void setEdited(int page, bool edited);
    bool edited(int page) const { return made(page) && edited_[page]; }
    // A workspace holds edits (its rail item's dot, its Apply and Revert).
    bool edited(Workspace ws) const;
    bool anyEdited() const;
    // The map changed since the page read it and the page has no edits: read it again. An edited page keeps the user's
    // edits; Apply puts them over the map's.
    bool stale(int page, int revision) const { return made(page) && !edited_[page] && read_[page] != revision; }

private:
    Workspace shown_ = Workspace::Map;
    int tab_[size_t(Workspace::Count)] = {};
    int read_[kMapPageCount] = {-1, -1, -1, -1, -1, -1};
    bool edited_[kMapPageCount] = {};
};

}  // namespace pfe
