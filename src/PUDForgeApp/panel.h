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
};

// The panels, made once by the main window (each kind in its own file).
std::unique_ptr<Panel> makeMinimapPanel();
std::unique_ptr<Panel> makeTerrainPanel();
std::unique_ptr<Panel> makeUnitsPanel();
std::unique_ptr<Panel> makeMovementPanel();
std::unique_ptr<Panel> makeInspectorPanel();
std::unique_ptr<Panel> makeHistoryPanel();
std::unique_ptr<Panel> makeLogPanel();

}  // namespace pfapp
