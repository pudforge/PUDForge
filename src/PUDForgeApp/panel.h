#pragma once
// A dockable panel: a view with a name the layout knows it by, a title for its tab, and the refreshes the main window
// gives every panel when the map, the editor or the view changes. Panels read the app's state; they keep none of it.

#include <memory>
#include <string>
#include <vector>

#include "app.h"

namespace pfapp {

class Panel : public draw::View {
public:
    virtual std::string id() const = 0;
    virtual std::wstring title() const = 0;
    virtual int icon() const { return -1; }
    // The active document changed (or there is none).
    virtual void documentChanged() { refresh(); }
    // The map changed (full: anything, not only a paint stroke).
    virtual void mapChanged(bool full) {
        if (full) refresh();
    }
    // The editor's mode, tool, brush or selection changed.
    virtual void editorChanged() { refresh(); }
    // The camera moved.
    virtual void viewChanged() {}
    virtual void hoverChanged(int, int) {}
    virtual void refresh() { invalidate(); }
    // The size the panel would like in a group of its own (at 100 %); 0: any.
    virtual int preferredHeight() const { return 0; }
    // The pixels the content needs at `width` (0: it takes any height). A docked group that was not dragged takes no
    // more than this, so the space below a short palette goes to the next group rather than to a gap.
    virtual int fitHeight(int /*width*/) const { return 0; }

    // A copy (Duplicate) is a panel of the same kind with a number: "terrain#2" in the layout, "Terrain 2" on its tab.
    // id() and title() are the kind's; key() and name() are this panel's.
    std::string key() const { return copy_ > 1 ? id() + "#" + std::to_string(copy_) : id(); }
    std::wstring name() const { return copy_ > 1 ? title() + L" " + std::to_wstring(copy_) : title(); }
    void setCopyNumber(int n) { copy_ = n; }

private:
    int copy_ = 1;
};

// How a palette panel sizes its cells: false, the column count holds and the cells share the width (a texture big
// enough to recognise); true, the cell holds at the artwork's size and the width decides the count (more of them, none
// stretched). Kept per panel under "Palette/<id>".
bool paletteScaled(const std::string& panelId);
// The right button on a palette: `lead` (what the pointer is over) first, then the two sizings. `changed` runs after a
// pick, to lay the palette out again.
void paletteMenu(draw::View& from, draw::Point at, const std::string& panelId, std::function<void()> changed,
                 std::vector<ui::kit::MenuItem> lead = {});

// The panels, made once by the main window (each kind in its own file).
std::unique_ptr<Panel> makeMinimapPanel();
// The minimap's height for the map in front at `width` pixels, its frame's padding in (the column's layout).
int minimapHeightFor(int width);
std::unique_ptr<Panel> makeUnitsListPanel();
std::unique_ptr<Panel> makeTerrainPanel();
std::unique_ptr<Panel> makeUnitsPanel();
std::unique_ptr<Panel> makeMovementPanel();
std::unique_ptr<Panel> makeLocationsPanel();
std::unique_ptr<Panel> makeInspectorPanel();
std::unique_ptr<Panel> makeHistoryPanel();
std::unique_ptr<Panel> makeLogPanel();
std::unique_ptr<Panel> makeCustomTerrainPanel();

}  // namespace pfapp
