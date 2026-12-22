#pragma once
// The main window: the menu bar, the tool bar, the open maps' tabs over the map, the two dock columns of panels and the
// status bar. The panels' places are a pfe::DockLayout; this draws it, lets the user drag tabs between groups and
// columns or out into windows of their own, and saves it.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "dock_layout.h"
#include "palette_state.h"
#include "icon_button.h"
#include "map_view.h"
#include "menu.h"
#include "panel.h"
#include "start_page.h"
#include "tab_strip.h"

namespace pfapp {

class DockGroupView;
class Splitter;
class Toolbar;
class StatusBar;
class FloatFrame;
class RailView;
class WorkspaceView;

// The round corners and the line of a view on the window's backdrop (a dock group, the map, a workspace), over it.
void paintIsland(draw::Canvas& c, const draw::View& v);

class MainWindow : public draw::View {
public:
    MainWindow();
    ~MainWindow() override;

    MapView& mapView() { return map_; }
    Panel* panel(const std::string& id) const;
    const std::vector<std::unique_ptr<Panel>>& panels() const { return panels_; }
    pfe::DockLayout& layoutModel() { return dock_; }

    // What the app tells the window.
    void documentsChanged();
    void forgetDocument(Document* d);
    void mapChanged(bool full);
    void editorChanged();
    void viewChanged();
    void hoverChanged(int tx, int ty);
    void statusChanged();
    void overviewChanged();  // (overview_card.h: the new answer is there)
    void menusChanged();
    void saveLayout();

    // The start page: shown in the map's place while no map is open, and over an open map until a tab, Esc, a card or
    // an open (File > Start Page, the + after the tabs).
    void showStart(bool on);
    bool startShown() const { return startShown_ && !app().docs.empty(); }
    StartPage& startPage() { return start_; }

    // The rail of workspaces at the left edge (StarDraft's SHL-11), and the workspace that shows in the document area:
    // the Map (the map and its panels) or a page (workspace_view.*). View > Workspace Rail hides the rail.
    void workspaceChanged();
    bool railShown() const { return railShown_; }
    void setRailShown(bool on);

    // The panels.
    void showPanel(const std::string& id);
    void togglePanel(const std::string& id);
    void resetLayout();
    void applyLayout();
    // A group showed another of its tabs: the layout, not the group views (one of them may hold a press).
    void tabSelected();
    bool barsShown() const { return barsShown_; }
    void setBarsShown(bool on);
    // View > Map Only (F11, StarDraft's SHL-10): the map fills the window; the menus, the bars, the tabs and the docked
    // panels go (floating panels stay). F11 or Esc (when Esc has nothing else to do) shows them again.
    bool mapOnly() const { return mapOnly_; }
    void setMapOnly(bool on);
    // The key hints in the status bar (what Shift, Ctrl, Alt and the wheel do with the tool in hand).
    bool keyHintsShown() const { return keyHints_; }
    void setKeyHintsShown(bool on);
    // The modifier keys went down or up: the key hints show which are held.
    void modifiersChanged();

    // A tab dragged out of a group: the window follows the pointer and shows where it lands.
    void beginPanelDrag(const std::string& id, draw::Point rootPt);
    void floatPanel(const std::string& id, draw::Point screenPt);
    void dockFloating(const std::string& id);
    // A floating window dragged by its strip (`local`: the pointer in this window's pixels): the same marks as a tab's
    // drag, and at the end it docks there (`cancel`: it stays where it is).
    void floatDragMove(const std::string& id, draw::Point local);
    void floatDragEnd(const std::string& id, draw::Point local, bool cancel = false);
    void setFloatCollapsed(const std::string& id, bool on);
    // The floating windows open again (a snapshot's input window was made after them: they take its mouse then).
    void reopenFloats();
    // The pointer on the screen, in this window's pixels.
    draw::Point screenToLocal() const;

    // Copies of a palette panel ("terrain#2"), each with a pick of its own; Close takes a copy away for good.
    void duplicatePanel(const std::string& id);
    void closePanel(const std::string& id);
    void dockPanel(const std::string& id, pfe::DockSide side);
    // A panel's menu (its tab's right button, its window's strip): Duplicate, Float, Dock Left, Dock Right, Close.
    void panelMenu(draw::View& from, draw::Point at, const std::string& id);
    // The palette whose state is the editor's, marked while another panel of its kind is open.
    bool isActivePalette(const std::string& id) const;
    // The palette panel in use: the one touched last, else the original of the editor's mode.
    std::string activePalette() const;
    // A palette panel was pressed (or its tab clicked): it becomes the one in use, and the editor takes its mode.
    void panelTouched(Panel& p);
    // Refreshes every panel of a kind, each with its own state.
    void refreshPanels(const std::string& base);
    // A key from a floating panel's window that no view there took.
    bool shortcutFrom(const draw::View& window, const draw::KeyEvent& e);

    void paint(draw::Canvas& c) override;
    void paintOver(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    void resized() override { layout(); }
    bool closeRequested() override;

    // A docked panel's fitHeight changed: lay the columns out again.
    void panelFitChanged() { layout(); }

private:
    void layout();
    void rebuildDocks();
    pfe::DockTarget targetAt(draw::Point p, draw::Rect& mark) const;
    bool runShortcut(const draw::KeyEvent& e, const draw::View* window = nullptr);
    Panel* makeCopy(const std::string& id);
    void dropCopies();  // the copies the layout no longer holds
    void closeFloat(FloatFrame& f);
    void invalidateTree();
    // Runs `f` with the panel's own state in the editor (a palette that is not the active one).
    template <class F>
    void asItself(Panel& p, F&& f);

    ui::kit::MenuBar menuBar_;
    std::unique_ptr<Toolbar> toolbar_;
    ui::kit::TabStrip docTabs_;
    MapView map_;
    StartPage start_;
    bool startShown_ = false;
    std::unique_ptr<RailView> rail_;
    std::unique_ptr<WorkspaceView> work_;
    std::unique_ptr<draw::View> projectBar_;  // a mod project's map strip (mods/project_map.cpp)
    bool railShown_ = true;
    std::unique_ptr<StatusBar> status_;
    std::vector<std::unique_ptr<Panel>> panels_;
    pfe::DockLayout dock_;
    pfe::PaletteStates palettes_;
    Mode lastMode_ = Mode::kTerrain;
    std::vector<std::unique_ptr<DockGroupView>> groups_;
    std::vector<std::unique_ptr<Splitter>> splitters_;
    std::map<std::string, std::unique_ptr<FloatFrame>> floats_;
    draw::Rect leftCol_, rightCol_, center_;
    bool barsShown_ = true;
    bool mapOnly_ = false;
    bool keyHints_ = true;

    // A tab drag.
    std::string dragging_;
    pfe::DockTarget dropTarget_;
    draw::Rect dropMark_;
    draw::Point dragPt_;
    // A floating window dragged by its strip.
    std::string floatDrag_;
    // The first key of a two-key shortcut, waiting for the second.
    std::optional<pfe::KeyChord> pendingChord_;
};

// The chord a key press is, as the keymap names it; nothing for a key no shortcut can have.
std::optional<pfe::KeyChord> chordOf(const draw::KeyEvent& e);

}  // namespace pfapp
