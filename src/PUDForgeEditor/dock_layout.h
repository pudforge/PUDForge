#pragma once
// Where the panels are: two columns beside the map, each a stack of tabbed groups, and the panels that float in
// windows of their own. Only data and the moves a drag makes, so the rules are tested without a window
// (src/Tests/test_dock.cpp) and the window only draws what this says.

#include <string>
#include <vector>

namespace pfe {

enum class DockSide { Left, Right };

struct DockGroup {
    std::vector<std::string> panels;  // the tabs, in order
    int selected = 0;                 // index into panels
    int height = 0;                   // at 100 %; 0: an equal share. The last group takes what is left.
};

struct DockColumn {
    std::vector<DockGroup> groups;
    int width = 280;  // at 100 %
};

struct FloatingPanel {
    std::string panel;
    int x = 0, y = 0, w = 300, h = 400;  // screen points; w 0: not placed yet
    DockSide home = DockSide::Right;     // where it goes back to when its window closes
    bool collapsed = false;              // the window is its title strip alone
};

// Where a dragged panel lands.
struct DockTarget {
    enum class Kind { None, Tab, Above, Below, Column, Float } kind = Kind::None;
    DockSide side = DockSide::Left;
    int group = 0;  // Tab, Above, Below: the group; Column: ignored (a new group at the end)
    int index = -1; // Tab: the place among the tabs (-1: the end)
};

class DockLayout {
public:
    DockColumn left, right;
    std::vector<FloatingPanel> floating;
    std::vector<std::string> hidden;  // panels the user closed (View > Panels brings them back)

    DockColumn& column(DockSide s) { return s == DockSide::Left ? left : right; }
    const DockColumn& column(DockSide s) const { return s == DockSide::Left ? left : right; }

    // The program's first layout: terrain and units on the left, the minimap and the inspector on the right.
    static DockLayout defaults();

    // Where a panel is now. false: hidden or not known.
    bool find(const std::string& panel, DockSide& side, int& group, int& tab) const;
    bool isFloating(const std::string& panel) const;
    bool isHidden(const std::string& panel) const;
    bool isDocked(const std::string& panel) const {
        DockSide s;
        int g, t;
        return find(panel, s, g, t);
    }

    // Takes the panel out of wherever it is (an empty group goes with it). true: it was somewhere.
    bool remove(const std::string& panel);
    // Moves the panel to `target` (Float: into `floating`, at x, y). A drop onto its own lone group does nothing.
    void move(const std::string& panel, const DockTarget& target, int x = 0, int y = 0);
    // Shows the panel's tab (it was hidden: back in the column it came from, else the right one).
    void show(const std::string& panel);
    void hide(const std::string& panel);
    // Brings the panel's tab to the front of its group.
    void select(const std::string& panel);

    // Every panel the program knows is somewhere exactly once; one the layout does not name goes to `fallback` (a
    // panel added in a newer version), one it names twice or does not know is dropped. A copy ("terrain#2") stays when
    // its original is one of `copyable`; it is never added.
    void normalize(const std::vector<std::string>& known, DockSide fallback = DockSide::Right,
                   const std::vector<std::string>& copyable = {});

    // Copies of a panel: "terrain#2" is the second Terrain panel, a panel of its own (with its own state) that the
    // user made with Duplicate. The original is number 1 and has no "#".
    static std::string baseOf(const std::string& panel);
    static int copyNumber(const std::string& panel);
    static bool isCopy(const std::string& panel) { return copyNumber(panel) > 1; }
    // The layout holds the panel: docked, floating or hidden.
    bool holds(const std::string& panel) const { return isDocked(panel) || isFloating(panel) || isHidden(panel); }
    // Every copy the layout holds, in the order of the layout.
    std::vector<std::string> copies() const;
    // A new copy of `panel`, beside it: a tab after it in its group (and shown), or a window by its window. Its id has
    // the lowest number no panel of the layout has. Empty: `panel` is not shown anywhere.
    std::string duplicate(const std::string& panel);
    // The panel's close box or Close: a copy goes for good, an original is hidden (View > Panels brings it back).
    void close(const std::string& panel);

    // The settings text, and back. A text that does not parse gives the defaults.
    std::string toText() const;
    static DockLayout fromText(const std::string& text);
};

}  // namespace pfe
