#include "palette_state.h"

namespace pfe {

using pfwin::Mode;
using pfwin::Tool;

namespace {

std::string baseOf(const std::string& id) { return id.substr(0, id.find('#')); }
bool isCopy(const std::string& id) { return id.find('#') != std::string::npos; }

// The tool a panel of mode `m` goes back to when its own is not one of the mode's.
Tool defaultTool(Mode m) { return m == Mode::kTerrain ? Tool::kPaint : m == Mode::kMovement ? Tool::kWalkable : m == Mode::kLocation ? Tool::kLocation : Tool::kSelect; }
Tool toolFor(Mode m, Tool t) { return Editor::ModeOfTool(t) == m ? t : defaultTool(m); }

const char* originalOf(Mode m) { return m == Mode::kUnit ? "units" : m == Mode::kMovement ? "movement" : m == Mode::kLocation ? "locations" : "terrain"; }

}  // namespace

PaletteKind paletteKindOf(const std::string& panelId) {
    const std::string b = baseOf(panelId);
    if (b == "terrain") return PaletteKind::Terrain;
    if (b == "units") return PaletteKind::Units;
    if (b == "movement") return PaletteKind::Movement;
    if (b == "customTerrain") return PaletteKind::CustomTerrain;
    if (b == "locations") return PaletteKind::Locations;
    return PaletteKind::None;
}

Mode paletteMode(PaletteKind k) {
    return k == PaletteKind::Units ? Mode::kUnit : k == PaletteKind::Movement ? Mode::kMovement : k == PaletteKind::Locations ? Mode::kLocation : Mode::kTerrain;
}

PaletteState PaletteState::of(const Editor& e) {
    PaletteState s;
    s.mode = e.mode(), s.tool = e.tool();
    s.brushIndex = e.brush_index, s.customTile = e.custom_tile, s.brushSize = e.brush_size, s.brushShape = e.brush_shape;
    s.mixShades = e.mix_shades, s.paintDark = e.paint_dark;
    s.placingType = e.placing_type, s.placingOwner = e.placing_owner;
    s.movementValue = e.movement_value, s.movementFromTerrain = e.movement_from_terrain;
    s.stamping = e.stamping(), s.stamp = e.stamp();
    return s;
}

void PaletteState::restore(Editor& e) const {
    e.brush_index = brushIndex, e.custom_tile = customTile, e.brush_size = brushSize, e.brush_shape = brushShape;
    e.mix_shades = mixShades, e.paint_dark = paintDark;
    e.placing_type = placingType, e.placing_owner = placingOwner;
    e.movement_value = movementValue, e.movement_from_terrain = movementFromTerrain;
    e.RestoreToolState(mode, tool, stamping, stamp);
}

void PaletteState::keep(PaletteKind k, const Editor& e) {
    mode = paletteMode(k);
    if (Editor::ModeOfTool(e.tool()) == mode && e.mode() == mode) tool = e.tool();
    switch (k) {
    case PaletteKind::Terrain:
        brushIndex = e.brush_index, customTile = e.custom_tile, brushSize = e.brush_size, brushShape = e.brush_shape;
        mixShades = e.mix_shades, paintDark = e.paint_dark;
        break;
    case PaletteKind::Movement:
        movementValue = e.movement_value, movementFromTerrain = e.movement_from_terrain;
        brushSize = e.brush_size, brushShape = e.brush_shape;
        break;
    case PaletteKind::Units:
        placingType = e.placing_type, placingOwner = e.placing_owner;
        break;
    case PaletteKind::CustomTerrain:
        // What is armed is this panel's while the map is in its mode; another mode put the stamp down.
        if (e.mode() == Mode::kTerrain) stamping = e.stamping(), stamp = e.stamp();
        break;
    case PaletteKind::Locations:
    case PaletteKind::None: break;
    }
}

void PaletteState::apply(PaletteKind k, Editor& e, bool tools) const {
    const Mode m = paletteMode(k);
    switch (k) {
    case PaletteKind::Terrain:
        e.brush_index = brushIndex, e.custom_tile = customTile, e.brush_size = brushSize, e.brush_shape = brushShape;
        e.mix_shades = mixShades, e.paint_dark = paintDark;
        break;
    case PaletteKind::Movement:
        e.movement_value = movementValue, e.movement_from_terrain = movementFromTerrain;
        e.brush_size = brushSize, e.brush_shape = brushShape;
        break;
    case PaletteKind::Units:
        e.placing_type = placingType, e.placing_owner = placingOwner;
        break;
    case PaletteKind::CustomTerrain:
    case PaletteKind::Locations:
    case PaletteKind::None: break;
    }
    if (!tools || k == PaletteKind::None) return;
    if (k == PaletteKind::CustomTerrain) {
        if (stamping && stamp.w > 0) e.ArmStamp(stamp);
        else if (e.stamping()) e.DisarmStamp();
        if (e.mode() != m) e.SetMode(m);
        return;
    }
    if (e.stamping()) e.DisarmStamp();
    // Only a change: SetTool drops a terrain selection, which touching the panel it belongs to must not.
    const Tool t = toolFor(m, tool);
    if (e.mode() != m || e.tool() != t) e.SetTool(t);
}

void PaletteState::show(PaletteKind k, Editor& e) const {
    apply(k, e, false);
    const Mode m = paletteMode(k);
    if (k == PaletteKind::CustomTerrain) e.RestoreToolState(m, Tool::kPaint, stamping, stamp);
    else e.RestoreToolState(m, toolFor(m, tool), false, e.stamp());
}

// ------------------------------------------------------------------ the states

std::string PaletteStates::active(Doc doc) const {
    auto it = active_.find(doc);
    return it == active_.end() ? std::string() : it->second;
}

bool PaletteStates::has(const std::string& panel, Doc doc) const {
    auto it = states_.find(panel);
    return it != states_.end() && it->second.count(doc);
}

PaletteState& PaletteStates::state(const std::string& panel, Doc doc, const Editor& e) {
    const PaletteKind k = paletteKindOf(panel);
    auto& byDoc = states_[panel];
    auto it = byDoc.find(doc);
    if (it == byDoc.end()) {
        PaletteState s = PaletteState::of(e);
        s.mode = paletteMode(k);
        s.tool = toolFor(s.mode, s.tool);
        if (k != PaletteKind::CustomTerrain) s.stamping = false;
        it = byDoc.emplace(doc, std::move(s)).first;
    } else if (active(doc).empty() && !isCopy(panel)) {
        // No panel was touched in this map yet: the originals are what the editor has, whatever changed it.
        it->second.keep(k, e);
    }
    return it->second;
}

bool PaletteStates::activate(const std::string& panel, Doc doc, Editor& e) {
    const PaletteKind k = paletteKindOf(panel);
    if (k == PaletteKind::None) return false;
    const std::string was = active(doc);
    if (was == panel) {
        lastOfMode_[doc][int(paletteMode(k))] = panel;
        return false;
    }
    if (!was.empty()) state(was, doc, e).keep(paletteKindOf(was), e);
    PaletteState& s = state(panel, doc, e);
    active_[doc] = panel;
    s.apply(k, e, true);
    lastOfMode_[doc][int(paletteMode(k))] = panel;
    return true;
}

bool PaletteStates::modeChanged(Doc doc, Editor& e) {
    const std::string was = active(doc);
    if (!was.empty() && paletteMode(paletteKindOf(was)) == e.mode()) return false;
    std::string next = lastOfMode_[doc][int(e.mode())];
    if (next.empty() || !states_.count(next)) next = originalOf(e.mode());
    if (!was.empty()) state(was, doc, e).keep(paletteKindOf(was), e);
    PaletteState& s = state(next, doc, e);
    active_[doc] = next;
    s.apply(paletteKindOf(next), e, false);
    lastOfMode_[doc][int(e.mode())] = next;
    return true;
}

void PaletteStates::sync(Doc doc, const Editor& e) {
    const std::string a = active(doc);
    if (!a.empty()) state(a, doc, e).keep(paletteKindOf(a), e);
}

void PaletteStates::copy(const std::string& from, const std::string& to, Doc doc, const Editor& e) {
    if (active(doc) == from) sync(doc, e);
    state(from, doc, e);
    for (const auto& [d, s] : states_[from]) states_[to][d] = s;
}

void PaletteStates::forgetPanel(const std::string& panel) {
    states_.erase(panel);
    for (auto it = active_.begin(); it != active_.end();) {
        if (it->second == panel) it = active_.erase(it);
        else ++it;
    }
    for (auto& [doc, modes] : lastOfMode_)
        for (auto& [m, id] : modes)
            if (id == panel) id.clear();
}

void PaletteStates::forgetDoc(Doc doc) {
    for (auto& [id, byDoc] : states_) byDoc.erase(doc);
    active_.erase(doc);
    lastOfMode_.erase(doc);
}

PaletteStates::Scope::Scope(PaletteStates& s, const std::string& panel, Doc doc, Editor* e) {
    const PaletteKind k = paletteKindOf(panel);
    if (!e || k == PaletteKind::None || s.active(doc) == panel) return;
    // Before any panel was touched the originals are the editor's: nothing to show of their own.
    if (s.active(doc).empty() && !isCopy(panel)) return;
    target_ = &s.state(panel, doc, *e);
    kind_ = k;
    e_ = e;
    saved_ = PaletteState::of(*e);
    target_->show(k, *e);
}

PaletteStates::Scope::~Scope() {
    if (!target_) return;
    // keep() takes the tool only in the panel's mode, which show() gave the editor.
    target_->keep(kind_, *e_);
    saved_.restore(*e_);
}

}  // namespace pfe
