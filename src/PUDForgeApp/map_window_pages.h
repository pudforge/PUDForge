#pragma once
// The map pages (map_window.cpp, map_window_tables.cpp), shown in the Data and Properties workspaces
// (workspace_view.cpp). Each page reads the map when it is made, edits its own copy, and writes it back only in
// apply(), which the workspace's Apply calls (StarDraft's VIEW-67).

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "button.h"
#include "check_box.h"
#include "dropdown.h"
#include "form.h"
#include "label.h"
#include "list_view.h"
#include "scroll_view.h"
#include "text_field.h"

namespace pfapp::mapwin {

namespace kit = ui::kit;

// ------------------------------------------------------------------ helpers

// The slots the game plays (the eight players and neutral); the others are never shown.
const std::vector<int>& playerSlots();
std::wstring playerName(int player);
draw::Color playerColor(int player);
// A field's name as a label: `buildTime` becomes "Build Time" (the core's rule).
std::wstring fieldLabel(const char* name);
std::wstring tilesetName(int tileset);

// A one-line text field that takes a whole number in lo..hi. `onValue` runs on each edit with the number clamped
// into the range; the text is put right when the field loses the focus.
class NumberField : public kit::TextField {
public:
    NumberField(int64_t lo, int64_t hi);
    std::function<void(int64_t)> onValue;
    void setValue(int64_t v);
    int64_t value() const;

private:
    int64_t lo_, hi_;
};

// Holds one view at most `w100` wide (at 100 %), at its left: a dropdown in a form row needs no 600 px.
class Narrow : public draw::View {
public:
    Narrow(draw::View& v, int w100) : v_(v), w_(w100) { add(v, {0, 0, 0, 0}); }
    void resized() override;

private:
    draw::View& v_;
    int w_;
};

// A wrapped text whose height follows its text at the width it is given (a note under a field).
class Note : public kit::Label {
public:
    Note() { setWrap(true), setTone(kit::LabelTone::Dim); }
    // The height the text needs at `width` (estimated before a canvas measures it).
    int heightFor(int width) const;
};

// The command-button icons, cut out of the game's icon sheet once each.
class Icons {
public:
    // The icon of a frame of the sheet (pf_unit_icon, or an upgrade's icon field); null without the game.
    draw::Bitmap* frame(int frame);

private:
    std::map<int, std::unique_ptr<draw::Bitmap>> cache_;
};

// What Apply did beyond the map's bytes: the workspace tells the views.
struct Outcome {
    bool resized = false, tilesetChanged = false;
    int droppedUnits = 0;
    bool resizeFailed = false;
    std::vector<int> racesChanged;
};

class Page : public draw::View {
public:
    // Writes the page's changes to the map, each change its own undo step. Returns how many steps it took (0:
    // nothing changed) and the status line in `note`.
    virtual int apply(pf_map* map, Editor& ed, std::wstring& note, Outcome& out) = 0;
    // The page became the one shown (the first time: after the window has its size).
    virtual void shown() {}
    // The page holds changes that Apply would write (its tab shows the changed dot, StarDraft's VIEW-67).
    virtual bool edited() const { return false; }
    // Puts the page on a row: the player in a slot (Players), the unit type (Units).
    virtual void selectRow(int) {}
};

// Writes the pages' changes to the map of `d`, each page its own undo step, and tells the views and the status bar.
// Returns how many pages changed the map.
int applyPages(Document& d, const std::vector<Page*>& pages);

std::unique_ptr<Page> makePropertiesPage(pf_map* map);
std::unique_ptr<Page> makePlayersPage(pf_map* map, int startSlot);
std::unique_ptr<Page> makeUnitsPage(pf_map* map, Icons& icons, int startUnit);
std::unique_ptr<Page> makeUpgradesPage(pf_map* map, Icons& icons);
std::unique_ptr<Page> makeRestrictionsPage(pf_map* map);
std::unique_ptr<Page> makeStatisticsPage(pf_map* map);

// The section files (.un, .up, .alo) a page reads and writes.
bool importSection(pf_map* map, int expect);
void exportSection(pf_map* map, int component);

}  // namespace pfapp::mapwin
