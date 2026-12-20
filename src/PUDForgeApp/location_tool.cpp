// Locations mode on the map (StarDraft's OBJ-63 to OBJ-69, in tiles): a drag on free ground makes a location, a drag on
// one moves the selected ones, and the edges and corners of the selected one resize it. A drag shows what it makes and
// is one undo step when the button comes up. Any other mode draws the locations and leaves them alone.

#include "location_tool.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>

#include "app_commands.h"
#include "dialogs.h"
#include "dialog_kit.h"
#include "main_window.h"
#include "map_view.h"
#include "text.h"
#include "theme.h"
#include "triggers_ui.h"
#include "ui_text.h"
#include "workspace_view.h"

namespace pfapp {
namespace kit = ui::kit;
namespace trig = pfe::triggers;
using draw::Rect;

namespace {
constexpr draw::Color kLocation = draw::rgb(90, 200, 220);
constexpr int kReach = 6;       // how near an edge takes it, in pixels at 100 %
constexpr int kStartsDrag = 4;  // a press that moves less is a click

std::vector<trig::Location>& clip() {
    static std::vector<trig::Location> c;
    return c;
}

// The locations to change. False: the map's triggers cannot be read, and writing them would lose them.
bool openTriggers(Document& d, trig::Document& out) {
    if (const auto now = mapTriggers(d)) return out = *now, true;
    if (pf_map_triggers_state(d.map) == PF_TRIGGERS_NONE) return true;
    app().status(pfe::tr(L"Could not change the locations because the map's triggers cannot be read"), 1);
    return false;
}

std::vector<trig::Location> selectedOf(Document& d) {
    std::vector<trig::Location> out;
    if (const auto doc = mapTriggers(d))
        for (const trig::Location& l : doc->locations)
            if (selectedLocations(d).count(l.id)) out.push_back(l);
    return out;
}

std::wstring countText(int n) { return plural(n, L"location", L"locations"); }

// The dialog waits for the event that asked for it to end (the map can close meanwhile).
void renameLater(Document& d, int id) {
    app().later([&d, id] {
        if (app().doc() == &d) renameLocation(d, id);
    });
}

// A name on a dark plate: the map under it is any color.
void drawName(draw::Canvas& c, const Rect& r, const std::wstring& name) {
    const int pad = kit::px(4), h = kit::px(18), w = std::min(c.measure(name) + 2 * pad, std::max(kit::px(24), r.width()));
    const Rect box{r.left, r.top, r.left + w, r.top + h};
    c.fill(box, draw::rgb(0, 0, 0), 170);
    c.text({box.left + pad, box.top, box.right - pad / 2, box.bottom}, name, draw::rgb(235, 250, 252), draw::kMiddle | draw::kEllipsis);
}
}  // namespace

bool locationMode() { return app().doc() && app().ed() && app().ed()->mode() == Mode::kLocation; }

trig::LocationRoom locationRoom(const Document& d) { return {std::min(128, pf_map_width(d.map)), std::min(128, pf_map_height(d.map))}; }

const std::set<int>& selectedLocations(Document& d) {
    if (d.locations.empty()) return d.locations;
    const auto doc = mapTriggers(d);
    for (auto it = d.locations.begin(); it != d.locations.end();) it = doc && doc->location(*it) ? std::next(it) : d.locations.erase(it);
    return d.locations;
}

void selectLocations(Document& d, std::set<int> ids) {
    if (ids == d.locations) return;
    d.locations = std::move(ids);
    app().editorChanged();
}

void renameLocation(Document& d, int id) {
    const auto now = mapTriggers(d);
    const trig::Location* l = now ? now->location(id) : nullptr;
    if (!l) return;
    std::wstring name = widen(l->name);
    TextPromptOptions o;
    o.check = [](const std::wstring& t) { return narrow(t).size() > 64 ? std::wstring(pfe::tr(L"The name is too long")) : std::wstring(); };
    if (!promptText(pfe::tr(L"Rename location"), pfe::tr(L"Name"), name, o) || app().doc() != &d) return;
    trig::Document doc;
    if (!openTriggers(d, doc)) return;
    for (trig::Location& x : doc.locations)
        if (x.id == id) x.name = narrow(name);
    storeTriggers(d, doc, "Rename location");
    app().status(format(pfe::tr(L"Renamed the location to %ls"), name.c_str()));
}

// ------------------------------------------------------------------ the commands

namespace {

bool anySelected(Document& d) { return !selectedLocations(d).empty(); }
bool anyLocation(Document& d) {
    const auto doc = mapTriggers(d);
    return doc && !doc->locations.empty();
}

void addLocations(Document& d, const std::vector<trig::Location>& from, int dx, int dy, const char* step, const wchar_t* said) {
    trig::Document doc;
    if (!openTriggers(d, doc)) return;
    const std::set<int> made = trig::addCopies(doc, from, dx, dy, locationRoom(d));
    if (made.empty()) return app().status(format(pfe::tr(L"Could not add the locations because a map can have %d"), trig::kMaxLocations), 1);
    if (!storeTriggers(d, doc, step)) return;
    selectLocations(d, made);
    app().status(format(said, countText(int(made.size())).c_str()));
}

bool duplicateSelected(Document& d) {
    addLocations(d, selectedOf(d), 1, 1, "Duplicate locations", pfe::tr(L"Duplicated %ls"));
    return true;
}

bool deleteSelected(Document& d) {
    trig::Document doc;
    if (!openTriggers(d, doc)) return true;
    const std::set<int> were = selectedLocations(d);
    const std::set<int> kept = trig::deleteLocations(doc, were);
    const int gone = int(were.size() - kept.size());
    if (gone) storeTriggers(d, doc, gone == 1 ? "Delete location" : "Delete locations");
    selectLocations(d, kept);
    if (kept.empty()) app().status(format(pfe::tr(L"Deleted %ls"), countText(gone).c_str()));
    else if (kept.size() == 1)
        app().status(format(pfe::tr(L"Could not delete \"%ls\" because the triggers use it"), widen(doc.location(*kept.begin())->name).c_str()), 1);
    else app().status(format(pfe::tr(L"Could not delete %ls because the triggers use them"), countText(int(kept.size())).c_str()), 1);
    return true;
}

bool copySelected(Document& d) {
    clip() = selectedOf(d);
    app().status(format(pfe::tr(L"Copied %ls"), countText(int(clip().size())).c_str()));
    return true;
}

// The copies' middle goes to the tile under the mouse; with the mouse elsewhere, beside where they were.
bool paste(Document& d) {
    if (clip().empty()) return false;
    const MapView& v = app().main->mapView();
    int dx = 1, dy = 1;
    if (v.hoverX() >= 0) {
        trig::Location all = clip().front();
        for (const trig::Location& x : clip()) {
            all.left = std::min(all.left, x.left), all.top = std::min(all.top, x.top);
            all.right = std::max(all.right, x.right), all.bottom = std::max(all.bottom, x.bottom);
        }
        dx = v.hoverX() - (all.left + all.right - 1) / 2, dy = v.hoverY() - (all.top + all.bottom - 1) / 2;
    }
    addLocations(d, clip(), dx, dy, "Paste locations", pfe::tr(L"Pasted %ls"));
    return true;
}

bool selectFrom(Document& d, bool invert) {
    std::set<int> ids;
    const std::set<int> were = selectedLocations(d);
    if (const auto doc = mapTriggers(d))
        for (const trig::Location& l : doc->locations)
            if (!invert || !were.count(l.id)) ids.insert(l.id);
    selectLocations(d, std::move(ids));
    return true;
}

bool selectNone(Document& d) {
    if (!app().main->mapView().leaveActiveTool()) selectLocations(d, {});
    return true;
}

}  // namespace

const LocationCommand* locationCommand(const std::string& id) {
    static const std::pair<const char*, LocationCommand> kAll[] = {
        {"edit.delete", {anySelected, deleteSelected}},
        {"edit.duplicate", {anySelected, duplicateSelected}},
        {"edit.copy", {anySelected, copySelected}},
        {"edit.cut", {anySelected, [](Document& d) { return copySelected(d), deleteSelected(d); }}},
        {"edit.paste", {[](Document&) { return !clip().empty(); }, paste}},
        {"edit.selectAll", {anyLocation, [](Document& d) { return selectFrom(d, false); }}},
        {"edit.invert", {anyLocation, [](Document& d) { return selectFrom(d, true); }}},
        {"edit.selectNone", {[](Document&) { return true; }, selectNone}},
        {"unit.properties", {anySelected, [](Document& d) { return renameLater(d, *selectedLocations(d).begin()), true; }}},
    };
    for (const auto& [name, c] : kAll)
        if (id == name) return &c;
    return nullptr;
}

std::vector<kit::MenuItem> locationMenu(Document& d) {
    std::vector<kit::MenuItem> items;
    const auto sep = [&] { items.push_back({}), items.back().separator = true; };
    const std::vector<trig::Location> sel = selectedOf(d);
    const auto item = [&](std::wstring label, std::function<void()> run) {
        kit::MenuItem m;
        m.label = std::move(label), m.run = std::move(run);
        items.push_back(std::move(m));
    };
    if (!sel.empty()) {
        const int id = sel.front().id;
        if (sel.size() == 1) {
            item(pfe::tr(L"Rename\x2026"), [&d, id] { renameLater(d, id); });
            item(pfe::tr(L"Show in Triggers"), [id] {
                app().later([id] {
                    if (TriggersView* v = showTriggers(kLocationsTab)) v->showLocation(id);
                });
            });
            sep();
        }
        // What the locations hold. The last one stays on: a location with none would hold nothing.
        const std::pair<std::wstring, unsigned> layers[] = {
            {pfe::tr(L"Land units"), trig::kLand}, {pfe::tr(L"Ships"), trig::kSea}, {pfe::tr(L"Flying units"), trig::kAir}};
        for (const auto& [label, bit] : layers) {
            const bool on = std::all_of(sel.begin(), sel.end(), [bit = bit](const trig::Location& l) { return (l.layers & bit) != 0; });
            item(label, [&d, on, bit = bit] {
                trig::Document doc;
                if (app().doc() != &d || !openTriggers(d, doc)) return;
                for (trig::Location& l : doc.locations) {
                    if (!selectedLocations(d).count(l.id)) continue;
                    if (const unsigned next = on ? l.layers & ~bit : l.layers | bit) l.layers = next;
                    else app().status(pfe::tr(L"A location needs land units, ships or flying units"), 1);
                }
                storeTriggers(d, doc, "Change location");
            });
            items.back().checked = on;
        }
        sep();
    }
    for (const char* id : {"edit.cut", "edit.copy", "edit.paste", "edit.duplicate", "edit.delete"}) items.push_back(app().item(id));
    sep();
    items.push_back(app().item("edit.selectAll")), items.back().label = pfe::tr(L"Select all");  // (its own label is about units)
    items.push_back(app().item("edit.selectNone")), items.back().label = pfe::tr(L"Select none");
    return items;
}

// ------------------------------------------------------------------ the map

// A drag in Locations mode: the locations as it leaves them, which the map shows until the button comes up.
struct MapView::LocationDrag {
    enum class Kind { Make, Move, Size, Box } kind = Kind::Make;
    trig::Document before, now;  // (only their locations)
    trig::LocationGrip grip = trig::LocationGrip::None;
    draw::Point pressAt{};
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool moved = false;
    std::set<int> was;  // Box: what was selected, which Shift and Ctrl add to
};

void MapView::locationPress(const draw::MouseEvent& e, int tx, int ty) {
    using Kind = LocationDrag::Kind;
    trig::Document doc;
    if (!openTriggers(*doc_, doc)) return host()->capture(*this, false);
    auto drag = std::make_shared<LocationDrag>();
    LocationDrag& d = *drag;
    d.before.locations = d.now.locations = doc.locations;
    d.pressAt = e.pt;
    d.x0 = d.x1 = tx, d.y0 = d.y1 = ty;
    const bool add = (e.mods & (draw::kShift | draw::kCtrl)) != 0, alt = (e.mods & draw::kAlt) != 0;
    std::set<int> sel = selectedLocations(*doc_);
    const int hit = trig::locationAt(doc, tx, ty);
    if (!add && !alt && (d.grip = locationGrip(e.pt)) != trig::LocationGrip::None) {
        d.kind = Kind::Size;
    } else if (alt || (add && !hit)) {
        d.kind = Kind::Box;
        if (add) d.was = sel;
        else sel.clear();
    } else if (add) {
        if (!sel.erase(hit)) sel.insert(hit);
        host()->capture(*this, false);
        return selectLocations(*doc_, std::move(sel));
    } else if (hit) {
        d.kind = Kind::Move;
        if (!sel.count(hit)) sel = {hit};
    } else {
        sel.clear();
    }
    locDrag_ = std::move(drag);
    drag_ = Drag::Location;
    selectLocations(*doc_, std::move(sel));
    invalidate();
}

void MapView::locationMove(draw::Point p) {
    using Kind = LocationDrag::Kind;
    if (!locDrag_) return;
    LocationDrag& d = *locDrag_;
    if (!d.moved && std::max(std::abs(p.x - d.pressAt.x), std::abs(p.y - d.pressAt.y)) < kit::px(kStartsDrag)) return;
    d.moved = true;
    const trig::LocationRoom room = locationRoom(*doc_);
    double fx = 0, fy = 0;
    mapPoint(p, fx, fy);
    const int tx = int(std::floor(fx)), ty = int(std::floor(fy));
    // (off the map too: the edge stops what is dragged there)
    d.x1 = std::clamp(tx, 0, room.w - 1), d.y1 = std::clamp(ty, 0, room.h - 1);
    d.now.locations = d.before.locations;
    switch (d.kind) {
    case Kind::Make: break;
    case Kind::Move: trig::moveLocations(d.now, doc_->locations, tx - d.x0, ty - d.y0, room); break;
    case Kind::Size:
        for (trig::Location& l : d.now.locations)
            if (doc_->locations.count(l.id)) l = trig::resized(l, d.grip, int(std::lround(fx)), int(std::lround(fy)), room);
        break;
    case Kind::Box: {
        std::set<int> in = trig::locationsIn(d.now, std::min(d.x0, d.x1), std::min(d.y0, d.y1), std::max(d.x0, d.x1), std::max(d.y0, d.y1));
        in.insert(d.was.begin(), d.was.end());
        selectLocations(*doc_, std::move(in));
        break;
    }
    }
    invalidate();
}

void MapView::locationRelease() {
    using Kind = LocationDrag::Kind;
    const std::shared_ptr<LocationDrag> d = std::move(locDrag_);
    if (!d || !d->moved || d->kind == Kind::Box) return;
    if (d->kind == Kind::Make) {
        const int id = setLocationRect(*doc_, 0, std::min(d->x0, d->x1), std::min(d->y0, d->y1), std::max(d->x0, d->x1) + 1, std::max(d->y0, d->y1) + 1);
        if (id < 0) return;
        if (!id) return app().status(format(pfe::tr(L"Could not add a location because the map has %d"), trig::kMaxLocations), 1);
        selectLocations(*doc_, {id});
        return app().status(pfe::tr(L"Added a location"));
    }
    trig::Document doc;
    if (!openTriggers(*doc_, doc)) return;
    doc.locations = d->now.locations;
    storeTriggers(*doc_, doc, d->kind == Kind::Move ? "Move location" : "Resize location");
}

bool MapView::cancelLocationDrag() {
    if (drag_ != Drag::Location) return false;
    const std::shared_ptr<LocationDrag> d = std::move(locDrag_);
    drag_ = Drag::None;  // (before the capture goes, which ends a drag)
    host()->capture(*this, false);
    if (d && d->kind == LocationDrag::Kind::Box) selectLocations(*doc_, d->was);
    app().status(pfe::tr(L"Canceled the drag"));
    invalidate();
    return true;
}

trig::LocationGrip MapView::locationGrip(draw::Point p) const {
    if (!doc_ || selectedLocations(*doc_).size() != 1) return trig::LocationGrip::None;
    const auto doc = mapTriggers(*doc_);
    const trig::Location* l = doc ? doc->location(*doc_->locations.begin()) : nullptr;
    if (!l) return trig::LocationGrip::None;
    double fx = 0, fy = 0;
    mapPoint(p, fx, fy);
    return trig::gripAt(*l, fx, fy, kit::px(kReach) / double(std::max(1, cam_.tilePx())));
}

draw::Cursor MapView::locationCursor(draw::Point p) const {
    using G = trig::LocationGrip;
    const LocationDrag* d = drag_ == Drag::Location ? locDrag_.get() : nullptr;
    switch (d ? d->grip : locationGrip(p)) {
    case G::Left:
    case G::Right: return draw::Cursor::SizeWE;
    case G::Top:
    case G::Bottom: return draw::Cursor::SizeNS;
    case G::TopLeft:
    case G::BottomRight: return draw::Cursor::SizeNWSE;
    case G::TopRight:
    case G::BottomLeft: return draw::Cursor::SizeNESW;
    case G::None: break;
    }
    if (d) return d->kind == LocationDrag::Kind::Move ? draw::Cursor::SizeAll : draw::Cursor::Cross;
    int tx = 0, ty = 0;
    if (!tileAt(p, tx, ty)) return draw::Cursor::Arrow;
    const auto doc = mapTriggers(*doc_);
    const int hit = doc ? trig::locationAt(*doc, tx, ty) : 0;
    return !hit ? draw::Cursor::Cross : doc_->locations.count(hit) ? draw::Cursor::SizeAll : draw::Cursor::Arrow;
}

bool MapView::locationArrowKey(const draw::KeyEvent& k) {
    if (!locationMode() || drag_ != Drag::None || selectedLocations(*doc_).empty()) return false;
    int dx = 0, dy = 0;
    switch (k.key) {
    case draw::Key::Left: dx = -1; break;
    case draw::Key::Right: dx = 1; break;
    case draw::Key::Up: dy = -1; break;
    case draw::Key::Down: dy = 1; break;
    default: return false;
    }
    const int step = (k.mods & draw::kShift) ? 4 : 1;  // (as the units' arrows)
    trig::Document doc;
    if (!openTriggers(*doc_, doc) || !trig::moveLocations(doc, doc_->locations, dx * step, dy * step, locationRoom(*doc_))) return true;
    // One undo step for a burst of presses with no other edit between them (as pfe::Nudger).
    const uint64_t now = SDL_GetTicks();
    const bool burst = locNudgeDoc_ == doc_ && locNudgeRevision_ == ed()->revision() && now - locNudgeAt_ < 1000;
    storeTriggers(*doc_, doc, "Move location", burst);
    locNudgeDoc_ = doc_, locNudgeRevision_ = ed()->revision(), locNudgeAt_ = now;
    return true;
}

void MapView::drawLocations(draw::Canvas& c) {
    const bool mode = locationMode();
    const LocationDrag* d = drag_ == Drag::Location ? locDrag_.get() : nullptr;
    if (!showLocations && !locating_.on && !mode) return;
    const std::set<int> sel = mode ? selectedLocations(*doc_) : std::set<int>{};
    const auto one = [&](const trig::Location& l, bool on) {
        const Rect r = tileRect(l.left, l.top, l.right - l.left, l.bottom - l.top);
        if (r.right < 0 || r.bottom < 0 || r.left > width() || r.top > height()) return;
        c.fill(r, kLocation, on ? 60 : 28);
        c.frame(r, on ? draw::rgb(255, 255, 255) : kLocation, on ? 2 : 1);
        drawName(c, r, widen(l.name));
        // The handles of the one that resizes, where there is room for them.
        if (!on || !mode || sel.size() != 1 || std::min(r.width(), r.height()) < kit::px(20)) return;
        const int h = kit::px(3), mx = (r.left + r.right) / 2, my = (r.top + r.bottom) / 2;
        for (const int x : {r.left, mx, r.right})
            for (const int y : {r.top, my, r.bottom}) {
                if (x == mx && y == my) continue;
                const Rect box{x - h, y - h, x + h + 1, y + h + 1};
                c.fill(box, draw::rgb(255, 255, 255));
                c.frame(box, draw::rgb(0, 0, 0), 1);
            }
    };
    // The selected ones last, over what they overlap.
    const auto doc = mapTriggers(*doc_);
    if (const std::vector<trig::Location>* all = d ? &d->now.locations : doc ? &doc->locations : nullptr)
        for (const bool on : {false, true})
            for (const trig::Location& l : *all) {
                if (locating_.on && locating_.down && l.id == locating_.id) continue;
                const bool marked = sel.count(l.id) || (locating_.on && l.id == locating_.id);
                if (marked == on) one(l, on);
            }
    const auto rubber = [&](int x0, int y0, int x1, int y1, bool location) {
        const int x = std::min(x0, x1), y = std::min(y0, y1), w = std::abs(x1 - x0) + 1, h = std::abs(y1 - y0) + 1;
        const Rect r = tileRect(x, y, w, h);
        c.fill(r, location ? kLocation : kit::theme().accent, location ? 60 : 40);
        c.frame(r, draw::rgb(255, 255, 255), location ? 2 : 1, draw::LineStyle::Dash);
        if (location) drawName(c, r, format(L"%d x %d", w, h));
    };
    if (locating_.on && locating_.down) rubber(locating_.x0, locating_.y0, locating_.x1, locating_.y1, true);
    if (d && d->moved && (d->kind == LocationDrag::Kind::Make || d->kind == LocationDrag::Kind::Box))
        rubber(d->x0, d->y0, d->x1, d->y1, d->kind == LocationDrag::Kind::Make);
}

}  // namespace pfapp
