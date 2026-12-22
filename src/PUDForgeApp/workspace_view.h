#pragma once
// The rail of workspaces at the window's left edge and the workspaces it opens (StarDraft's SHL-11 to SHL-17,
// views_rail.inc and views_map_pages.inc there). The Map workspace is the map with its panels; Data and Properties
// show the map pages (map_window*.cpp) in the document area, each tab of the map its own copies, with Apply and
// Revert (VIEW-67); AI Scripts shows the game's scripts. Which items a tab has is pfe::railItems (workspaces.h).

#include <memory>
#include <vector>

#include "app.h"
#include "button.h"
#include "tab_strip.h"
#include "workspaces.h"

namespace pfapp {

// The active tab's kind, workspace and rail items (Map and only Help with no map, or with the start page over it).
pfe::DocKind activeDocKind();
pfe::Workspace shownWorkspace();
std::vector<pfe::RailItem> activeRailItems();
// Opens a workspace of the active tab (Help: the user guide). Map only ends (SHL-10).
void showWorkspace(pfe::Workspace ws);
// The workspace a tab shows when it is next in front (a new mod project's tab starts in Project).
void showDocWorkspace(Document& d, pfe::Workspace ws);
// The map and its panels fill the document area: the Map workspace of a tab with a map, or the start page.
bool mapAreaShown();
// The pages of `d` that hold changes Apply would write (the rail's dot, the close's question).
bool workspaceEdited(Document& d, pfe::Workspace ws);
// Leaving a map (closing its tab, or the program) with changes that are not applied: apply them, or not, or stay.
// False: stay.
bool confirmUnapplied(Document& d);
// The tab's map goes or is read again (a mod project's map switched or reloaded): the window and the map pages let go
// of it; the pages read the next map when they show.
void forgetMapPages(Document& d);
// The tooltip of a rail item: what it is, and its key (Ctrl+1 to Ctrl+9 by its place).
std::wstring railTip(const std::vector<pfe::RailItem>& items, size_t i);

// The rail: icon over label, top down, Help at the bottom. A click runs the item's command and leaves the keyboard
// where it is; Tab comes to it, Up and Down move, Enter and Space open (SHL-16, SHL-17).
class WorkspacePage;  // mods/project_tab.h

class RailView : public draw::View {
public:
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    std::wstring tip(draw::Point p) override;
    bool hoverTip() const override { return true; }
    bool sameItem(draw::Point a, draw::Point b) const override { return hitAt(a) == hitAt(b); }
    bool focusable() const override { return !hits_.empty(); }
    bool focusOnClick() const override { return false; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override;
    bool tabWithin(bool back) override;
    std::wstring focusedItem() const override;

private:
    struct Hit {
        draw::Rect r;
        std::string command;
        std::wstring tip, name;
    };
    int hitAt(draw::Point p) const;
    void run(size_t i);
    std::vector<Hit> hits_;
    int hot_ = -1, keyAt_ = -1;
};

// The document area of a workspace that is not the Map: its title, its pages' tabs, the page, and the bar with
// Apply and Revert.
class WorkspaceView : public draw::View {
public:
    WorkspaceView();
    // Shows what the active tab's workspace has now (`remake`: a page whose map changed under it is read again).
    void sync(bool remake = true);
    // The map changed: a page with no edits reads it again (after the event: the change may come from the page).
    void mapChanged();
    // The keys to the page: its tabs, else its list.
    void focusPage();
    // The document goes: its pages leave the window first.
    void forget(Document* d);

    void paint(draw::Canvas& c) override;
    void paintOver(draw::Canvas& c) override;
    void resized() override { place(); }

private:
    void place();
    void apply();
    void revert();
    void dropPages();  // the workspace's pages go; they read the map again when they show
    int footerH() const;
    WorkspacePage* ownPage() const;  // a page with Apply and Revert of its own (a mod project's)
    Document* doc_ = nullptr;
    pfe::Workspace ws_ = pfe::Workspace::Map;
    draw::View* content_ = nullptr;
    ui::kit::TabStrip tabs_;
    ui::kit::Button apply_, revert_;
    bool syncQueued_ = false;
};

}  // namespace pfapp
