// A map's triggers outside their workspace: the document in the map, the locations drawn over the map and dragged out
// on it, and the check each save makes (the w2r SDK's docs/map-triggers.md, section 12).

#include <algorithm>

#include "app_commands.h"
#include "dialogs.h"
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

// ------------------------------------------------------------------ the document in the map

namespace {
std::string documentText(pf_map* map) {
    size_t n = 0;
    uint8_t* p = pf_map_triggers(map, &n);
    std::string out = p ? std::string(reinterpret_cast<const char*>(p), n) : std::string();
    pf_buffer_free(p);
    return out;
}
void setDocumentText(pf_map* map, const std::string& json) { pf_map_set_triggers(map, reinterpret_cast<const uint8_t*>(json.data()), json.size()); }
}  // namespace

std::shared_ptr<const trig::Document> mapTriggers(const Document& d) {
    if (!d.map || pf_map_triggers_state(d.map) != PF_TRIGGERS_OK) return nullptr;
    // The map view asks at each frame: read again only when the text changed.
    static std::string text;
    static std::shared_ptr<const trig::Document> read;
    std::string now = documentText(d.map);
    if (now != text) {
        auto doc = std::make_shared<trig::Document>();
        trig::Problem why;
        read = trig::read(now, *doc, why) ? doc : nullptr;
        text = std::move(now);
    }
    return read;
}

bool confirmTriggerMap() {
    if (app().number(kTriggerMapAsk, 1) == 0) return true;
    bool quiet = false;
    const int r = askWithCheck(pfe::tr(L"W2R map"),
                               pfe::tr(L"This makes the map a W2R map. It opens only in Warcraft II: Remastered with the W2R Mod Loader "
                                       L"(https://w2r.gg/) and its Triggers plugin turned on. Without them, the game does not open the map.\n\n"
                                       L"To make it a standard map again, set Map version to Standard in Map Properties."),
                               {{pfe::tr(L"&Make it a W2R map"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}}, pfe::tr(L"Do not ask again"), quiet,
                               MsgIcon::Warning);
    if (r != 1) return false;
    // (only an answer is remembered; Options > Map editing asks again)
    if (quiet) app().setNumber(kTriggerMapAsk, 0);
    return true;
}

std::wstring triggerContents(pf_map* map) {
    if (pf_map_triggers_state(map) != PF_TRIGGERS_OK) return pfe::tr(L"trigger data that cannot be read");
    trig::Document doc;
    trig::Problem why;
    if (!trig::read(documentText(map), doc, why)) return pfe::tr(L"trigger data that cannot be read");
    std::vector<std::wstring> parts;
    const auto count = [&](size_t n, const wchar_t* one, const wchar_t* many) {
        if (n) parts.push_back(n == 1 ? pfe::tr(one) : format(pfe::tr(many), int(n)));
    };
    count(doc.triggers.size(), L"1 trigger", L"%d triggers");
    count(doc.locations.size(), L"1 location", L"%d locations");
    count(doc.vars.size() + doc.unitVars.size(), L"1 variable", L"%d variables");
    count(doc.switches.size(), L"1 switch name", L"%d switch names");
    if (doc.briefing) parts.push_back(pfe::tr(L"the briefing"));
    if (parts.empty()) return pfe::tr(L"the trigger settings");
    std::wstring out;
    for (size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? L"" : i + 1 == parts.size() ? pfe::tr(L" and ") : L", ") + parts[i];
    return out;
}

bool storeTriggers(Document& d, const trig::Document& doc, const char* step, bool sameStep) {
    const std::string json = doc.empty() ? std::string() : trig::write(doc);
    if (json == documentText(d.map)) return true;
    if (pf_map_triggers_state(d.map) == PF_TRIGGERS_NONE && !confirmTriggerMap()) return false;
    if (!sameStep) d.ed->Checkpoint(step);
    setDocumentText(d.map, json);
    d.ed->MarkMapChanged();
    app().mapEdited();
    return true;
}

int setLocationRect(Document& d, int id, int left, int top, int right, int bottom) {
    trig::Document doc;
    if (const auto now = mapTriggers(d)) doc = *now;
    else if (pf_map_triggers_state(d.map) != PF_TRIGGERS_NONE) return 0;  // (what cannot be read is not written over)
    const bool fresh = !doc.location(id);
    if (fresh) {
        id = trig::freeLocation(doc);
        if (!id) return 0;
        trig::Location l;
        l.id = id;
        l.name = "Location " + std::to_string(id);
        doc.locations.push_back(l);
    }
    for (trig::Location& l : doc.locations)
        if (l.id == id) l.left = left, l.top = top, l.right = right, l.bottom = bottom;
    return storeTriggers(d, doc, fresh ? "Add location" : "Change location") ? id : -1;
}

// ------------------------------------------------------------------ saving

bool mapFileBytes(Document& d, std::string& out) {
    const std::string json = documentText(d.map);
    bool without = false;
    if (pf_map_triggers_state(d.map) == PF_TRIGGERS_OK) {
        trig::Document doc;
        trig::Problem why;
        if (trig::read(json, doc, why) && doc.triggers.empty()) {
            // EDT-01: a map without triggers has no section, so there is nowhere to keep the rest of it.
            if (ask(pfe::tr(L"Save"),
                    pfe::tr(L"The map has no triggers, so its locations, variables and trigger settings cannot be saved in it. Add a trigger to keep them."),
                    {{pfe::tr(L"Save without them"), 1}, {pfe::tr(L"Cancel"), 0, true, true}}, MsgIcon::Warning) != 1)
                return false;
            without = true;
        } else if (const auto p = trig::check(json, pf_map_unit_count(d.map)); p && json != d.triggersInFile) {
            const trig::Place at = trig::placeOf(p->at);
            std::wstring where = at.trigger < 0 ? widen(p->at) : format(pfe::tr(L"Trigger %d"), at.trigger + 1);
            if (at.trigger >= 0 && at.trigger < int(doc.triggers.size())) {
                const trig::Trigger& t = doc.triggers[size_t(at.trigger)];
                if (!t.name.empty()) where += L", " + widen(t.name);
                const auto& list = at.action ? t.actions : t.conditions;
                if (at.index >= 0 && at.index < int(list.size())) where += L"\n" + trig::sentenceText(doc, list[size_t(at.index)]);
            }
            const std::string pointer = p->at;
            if (ask(pfe::tr(L"Save"), format(pfe::tr(L"Could not save the map because the game cannot run its triggers.\n\n%ls\n%ls (%ls)"), where.c_str(), p->text.c_str(),
                                             widen(trig::codeName(p->code)).c_str()),
                    {{pfe::tr(L"Show the problem"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}}, MsgIcon::Error) == 1)
                app().later([pointer] {
                    if (TriggersView* v = showTriggers(kTriggersTab)) v->showAt(pointer);
                });
            return false;
        } else if (pf_map_version(d.map) != 0x14) {
            setDocumentText(d.map, json);  // (a good section under an old version number: PUD-01 wants both)
        }
    }
    // REGM is what the AI reads to decide whether a target needs a transport. The core relabels only when terrain
    // changes, so that an open and a save with nothing between are byte for byte; a save is the other moment, where
    // the right answer matters more than the identical one.
    pf_map_rebuild_regions(d.map);
    if (without) pf_map_set_triggers(d.map, nullptr, 0);
    size_t len = 0;
    pf_status st = PF_OK;
    uint8_t* bytes = pf_map_save(d.map, &len, &st);
    if (without) setDocumentText(d.map, json);  // (the open map keeps them: a trigger can still come)
    if (!bytes) {
        message(pfe::tr(L"Save"), format(pfe::tr(L"Could not save the map: %ls"), widen(pf_status_message(st)).c_str()), true);
        return false;
    }
    out.assign(reinterpret_cast<const char*>(bytes), len);
    pf_buffer_free(bytes);
    d.triggersInFile = without ? std::string() : json;
    return true;
}

// ------------------------------------------------------------------ a location drawn again, or selected for a trigger

void MapView::beginLocation(int id) {
    if (!doc_) return;
    endResize();
    locating_ = {};
    locating_.on = true, locating_.id = id, locating_.doc = doc_;
    app().status(pfe::tr(L"Drag over the tiles of the location. Press Esc to stop."));
    invalidate();
    focus();
}

void MapView::pickLocation(std::function<void(int)> picked) {
    beginLocation(0);
    if (!locating_.on) return;
    locating_.picked = std::move(picked);
    app().status(pfe::tr(L"Select a location on the map. Press Esc to go back."));
}

bool MapView::locateMouse(const draw::MouseEvent& e) {
    if (!locating_.on) return false;
    if (locating_.doc != doc_) return locating_ = {}, false;
    int tx = 0, ty = 0;
    const bool on = tileAt(e.pt, tx, ty);
    const bool inside = on && tx >= 0 && ty >= 0 && tx < pf_map_width(map()) && ty < pf_map_height(map());
    switch (e.kind) {
    case draw::MouseKind::Down:
        if (e.button != 0 || !inside) return false;  // (the right button leaves the tool, the middle one pans)
        focus();
        if (locating_.picked) {
            // The smallest one there: a location can be inside another.
            const trig::Location* best = nullptr;
            const auto triggers = mapTriggers(*doc_);
            const auto area = [](const trig::Location& l) { return (l.right - l.left) * (l.bottom - l.top); };
            for (size_t i = 0; triggers && i < triggers->locations.size(); ++i) {
                const trig::Location& l = triggers->locations[i];
                if (tx >= l.left && tx < l.right && ty >= l.top && ty < l.bottom && (!best || area(l) < area(*best))) best = &l;
            }
            if (!best) return app().status(pfe::tr(L"No location is there"), 1), true;
            app().later([picked = std::move(locating_.picked), id = best->id] { picked(id); });
            locating_ = {};
            invalidate();
            return true;
        }
        host()->capture(*this, true);
        locating_.down = true;
        locating_.x0 = locating_.x1 = tx, locating_.y0 = locating_.y1 = ty;
        invalidate();
        return true;
    case draw::MouseKind::Move:
        if (!locating_.down) return false;
        if (inside) locating_.x1 = tx, locating_.y1 = ty, setHover(tx, ty);
        invalidate();
        return true;
    case draw::MouseKind::Up: {
        if (e.button != 0 || !locating_.down) return false;
        const Locating l = locating_;
        locating_ = {};
        host()->capture(*this, false);
        Document* d = doc_;
        app().later([l, d] {
            if (app().doc() != d) return;
            const int id = setLocationRect(*d, l.id, std::min(l.x0, l.x1), std::min(l.y0, l.y1), std::max(l.x0, l.x1) + 1, std::max(l.y0, l.y1) + 1);
            if (!id) return app().status(pfe::tr(L"Could not add a location because the map has 255"), 1);
            app().status(l.id ? pfe::tr(L"Changed the location") : pfe::tr(L"Added a location"));
            if (TriggersView* v = showTriggers(kLocationsTab)) v->showLocation(id);
        });
        invalidate();
        return true;
    }
    default: return false;
    }
}

bool MapView::leaveLocation() {
    if (!locating_.on) return false;
    if (locating_.down) host()->capture(*this, false);
    const auto picked = std::move(locating_.picked);
    locating_ = {};
    if (picked) app().later([picked] { picked(0); });
    else app().status(pfe::tr(L"Stopped drawing the location"));
    invalidate();
    return true;
}

namespace {
void addTriggerCommands() {
    defineCommand("map.drawLocation", "Draw &location", "Map", {}, [] {
            showWorkspace(pfe::Workspace::Map);
            app().ed()->SetMode(Mode::kLocation);
            app().editorChanged();
            app().status(pfe::tr(L"Drag over the tiles of the location"));
        });
    defineCommand("view.locations", "&Locations", "View/&Display", {}, [] {
            MapView& v = app().main->mapView();
            v.showLocations = !v.showLocations;
            v.invalidate();
        },
        haveDocument, [] { return app().main && app().main->mapView().showLocations; });
}
MoreCommands registrar(addTriggerCommands);
}  // namespace

}  // namespace pfapp
