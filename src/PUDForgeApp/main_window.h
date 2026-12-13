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
#include "icon_button.h"
#include "map_view.h"
#include "menu.h"
#include "panel.h"
#include "tab_strip.h"

namespace pfapp {

class DockGroupView;
class Splitter;
class Toolbar;
class StatusBar;
class FloatFrame;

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
    void menusChanged();
    void saveLayout();

    // The panels.
    void showPanel(const std::string& id);
    void togglePanel(const std::string& id);
    void resetLayout();
    void applyLayout();
    bool barsShown() const { return barsShown_; }
    void setBarsShown(bool on);

    // A tab dragged out of a group: the window follows the pointer and shows where it lands.
    void beginPanelDrag(const std::string& id, draw::Point rootPt);
    void floatPanel(const std::string& id, draw::Point screenPt);
    void dockFloating(const std::string& id);

    void paint(draw::Canvas& c) override;
    void paintOver(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    void resized() override { layout(); }
    bool closeRequested() override;

private:
    void layout();
    void rebuildDocks();
    pfe::DockTarget targetAt(draw::Point p, draw::Rect& mark) const;
    bool runShortcut(const draw::KeyEvent& e);

    ui::kit::MenuBar menuBar_;
    std::unique_ptr<Toolbar> toolbar_;
    ui::kit::TabStrip docTabs_;
    MapView map_;
    std::unique_ptr<StatusBar> status_;
    std::vector<std::unique_ptr<Panel>> panels_;
    pfe::DockLayout dock_;
    Mode lastMode_ = Mode::kTerrain;
    std::vector<std::unique_ptr<DockGroupView>> groups_;
    std::vector<std::unique_ptr<Splitter>> splitters_;
    std::map<std::string, std::unique_ptr<FloatFrame>> floats_;
    draw::Rect leftCol_, rightCol_, center_;
    bool barsShown_ = true;

    // A tab drag.
    std::string dragging_;
    pfe::DockTarget dropTarget_;
    draw::Rect dropMark_;
    draw::Point dragPt_;
    // The first key of a two-key shortcut, waiting for the second.
    std::optional<pfe::KeyChord> pendingChord_;
};

// The chord a key press is, as the keymap names it; nothing for a key no shortcut can have.
std::optional<pfe::KeyChord> chordOf(const draw::KeyEvent& e);

}  // namespace pfapp
