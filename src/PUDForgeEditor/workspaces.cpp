#include "workspaces.h"

#include <algorithm>

namespace pfe {

namespace {

const RailItem kMap{Workspace::Map, "workspace.map", "map", L"Map", L"Map: the terrain and the units"};
const RailItem kData{Workspace::Data, "workspace.data", "data", L"Data", L"Data: the map's unit stats and upgrades, and what each player can build"};
const RailItem kProperties{Workspace::Properties, "workspace.properties", "tag", L"Properties",
                           L"Properties: the map's title, size and tileset, the players and the statistics"};
const RailItem kTriggers{Workspace::Triggers, "workspace.triggers", "triggers", L"Triggers",
                         L"Triggers: what happens in the game and when, and the map's locations and variables"};
const RailItem kAiScripts{Workspace::AiScripts, "workspace.ai", "flow", L"AI Scripts", L"AI Scripts: what each computer player does"};
const RailItem kProject{Workspace::Project, "workspace.project", "project", L"Project",
                        L"Project: the mod's name, version, author, description and cover, and Build .w2mod"};
const RailItem kFiles{Workspace::Files, "workspace.files", "assets", L"Files", L"Files: every game file, and the ones this mod replaces"};
const RailItem kCampaign{Workspace::Campaign, "workspace.campaign", "briefing", L"Campaign",
                         L"Campaign: the missions, their briefings, objectives and rules"};
const RailItem kUnits{Workspace::Units, "workspace.units", "dat-units", L"Units", L"Units: the unit stats, sounds and the sides' names"};
const RailItem kUpgrades{Workspace::Upgrades, "workspace.upgrades", "dat-upgrades", L"Upgrades", L"Upgrades: what each upgrade costs and how long it takes"};
const RailItem kIcons{Workspace::Icons, "workspace.icons", "dat-portraits", L"Icons", L"Icons: the portraits and the command buttons"};
const RailItem kSprites{Workspace::Sprites, "workspace.sprites", "dat-sprites", L"Sprites", L"Sprites: the frames of the units and buildings"};
const RailItem kMedia{Workspace::Media, "workspace.media", "sound", L"Media", L"Media: the game's pictures, movies, music and sound cues"};
const RailItem kHelp{Workspace::Help, "help.guide", "help", L"Help", L"Help: the user guide"};

// Each kind's items, top down, before Help. One order for every kind that has an item, so that an item keeps its place
// (and its Ctrl+ key) from one tab to the next; AI Scripts last, so that the others keep their numbers (SHL-14).
struct Rail {
    DocKind kind;
    std::vector<const RailItem*> items;
};
const std::vector<Rail>& rails() {
    static const std::vector<Rail> r = {
        {DocKind::Map, {&kMap, &kData, &kProperties, &kTriggers, &kAiScripts}},
        // docs/MOD_PROJECTS.md 3.6. The project's map has the map's pages at the map's places (Ctrl+2 to Ctrl+4), as an
        // EUD project's has in StarDraft (SHL-11); the project's own follow, AI Scripts last.
        {DocKind::ModProject, {&kMap, &kData, &kProperties, &kTriggers, &kProject, &kFiles, &kCampaign, &kUnits, &kUpgrades, &kIcons, &kSprites, &kMedia, &kAiScripts}},
    };
    return r;
}

}  // namespace

bool workspaceBuilt(DocKind kind, Workspace ws) {
    (void)kind, (void)ws;  // (every workspace is built: phase 7 was the last; a later one starts gray here)
    return true;
}

bool isMapWorkspace(Workspace ws) {
    return ws == Workspace::Map || ws == Workspace::Data || ws == Workspace::Properties || ws == Workspace::Triggers;
}

std::vector<RailItem> railItems(DocKind kind, bool covered) {
    std::vector<RailItem> out;
    if (!covered)
        for (const Rail& r : rails())
            if (r.kind == kind)
                for (const RailItem* it : r.items) out.push_back(*it);
    out.push_back(kHelp);
    return out;
}

const RailItem* railItemOf(Workspace ws) {
    if (ws == Workspace::Help) return &kHelp;
    for (const Rail& r : rails())
        for (const RailItem* it : r.items)
            if (it->ws == ws) return it;
    return nullptr;
}

std::string railKeyCommand(int place) { return place >= 1 && place <= kRailKeys ? "view.rail" + std::to_string(place) : std::string(); }

int railKeyPlace(const std::string& command) {
    for (int n = 1; n <= kRailKeys; ++n)
        if (command == railKeyCommand(n)) return n;
    return 0;
}

const RailItem* railItemAt(const std::vector<RailItem>& items, int place) {
    return place >= 1 && place <= int(items.size()) ? &items[size_t(place - 1)] : nullptr;
}

int railPlaceOf(const std::vector<RailItem>& items, Workspace ws) {
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].ws == ws) return int(i) + 1;
    return 0;
}

PagePlace placeOfMapPage(int page) {
    switch (page) {
    case kMapPagePlayers: return {Workspace::Properties, 1};
    case kMapPageStatistics: return {Workspace::Properties, 2};
    case kMapPageUnits: return {Workspace::Data, 0};
    case kMapPageUpgrades: return {Workspace::Data, 1};
    case kMapPageRestrictions: return {Workspace::Data, 2};
    default: return {Workspace::Properties, 0};
    }
}

std::vector<int> mapPagesOf(Workspace ws) {
    std::vector<int> out;
    for (int tab = 0;; ++tab) {
        int found = -1;
        for (int p = 0; p < kMapPageCount; ++p)
            if (placeOfMapPage(p).ws == ws && placeOfMapPage(p).tab == tab) found = p;
        if (found < 0) return out;
        out.push_back(found);
    }
}

int tabsOf(Workspace ws) { return ws == Workspace::Triggers ? kTriggersTabs : int(mapPagesOf(ws).size()); }

void Workspaces::show(Workspace ws) {
    if (ws != Workspace::Help && ws != Workspace::Count) shown_ = ws;
}

void Workspaces::showPage(int page) {
    const PagePlace p = placeOfMapPage(page);
    show(p.ws);
    setTab(p.ws, p.tab);
}

void Workspaces::setTab(Workspace ws, int tab) {
    const int n = tabsOf(ws);
    if (ws < Workspace::Count) tab_[size_t(ws)] = n ? std::clamp(tab, 0, n - 1) : 0;
}

void Workspaces::read(int page, int revision) {
    if (page < 0 || page >= kMapPageCount) return;
    read_[page] = std::max(0, revision);
    edited_[page] = false;
}

void Workspaces::forget(int page) {
    if (page < 0 || page >= kMapPageCount) return;
    read_[page] = -1;
    edited_[page] = false;
}

void Workspaces::setEdited(int page, bool edited) {
    if (made(page)) edited_[page] = edited;
}

bool Workspaces::edited(Workspace ws) const {
    for (int p : mapPagesOf(ws))
        if (edited(p)) return true;
    return false;
}

bool Workspaces::anyEdited() const {
    for (int p = 0; p < kMapPageCount; ++p)
        if (edited(p)) return true;
    return false;
}

}  // namespace pfe
