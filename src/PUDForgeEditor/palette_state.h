#pragma once
// Each palette panel's own state (StarDraft's panel_state.inc). A palette panel (Terrain, Units, Movement, Custom
// Terrain, and each copy of one: "terrain#2") keeps its own pick, tool, brush and player. The panel the user touched
// last is the active one: its state is the editor's, so the map's tools use it, and the others keep theirs here. Each
// open map has its own: the editor is the map's.
//
// Window-free, so the swaps are tested without a window (src/Tests/test_dock.cpp); the program says when a panel was
// touched and asks for a moment of a panel's state in the editor while that panel shows it (Scope).

#include <map>
#include <string>

#include "Editor.hpp"

namespace pfe {

using pfwin::Editor;

// What a palette panel holds. None: the panel has no state of its own (the minimap, the log).
enum class PaletteKind { None, Terrain, Units, Movement, CustomTerrain, Locations };
PaletteKind paletteKindOf(const std::string& panelId);
pfwin::Mode paletteMode(PaletteKind k);

struct PaletteState {
    pfwin::Mode mode = pfwin::Mode::kTerrain;
    pfwin::Tool tool = pfwin::Tool::kPaint;
    int brushIndex = 2, customTile = -1, brushSize = 1, brushShape = PF_BRUSH_SQUARE;
    bool mixShades = false, paintDark = false;
    int placingType = 0, placingOwner = 0;
    int movementValue = 1;
    bool movementFromTerrain = false;
    bool stamping = false;
    Editor::StampBrush stamp;

    // Every field, as the editor has it now.
    static PaletteState of(const Editor& e);
    // Every field back into the editor, as it was (no SetMode or SetTool on the way).
    void restore(Editor& e) const;
    // The fields a panel of kind `k` keeps, from the editor (its tool only while it is one of the kind's).
    void keep(PaletteKind k, const Editor& e);
    // The kind's fields into the editor. `tools`: the panel becomes the active one, so the mode and the tool become its
    // own too (SetTool, ArmStamp); false: only the picks (the mode was changed some other way and the tool is that).
    void apply(PaletteKind k, Editor& e, bool tools) const;
    // The kind's fields into the editor for a moment, as they are (the mode and tool raw: RestoreToolState).
    void show(PaletteKind k, Editor& e) const;
};

// The states of the palette panels, for each open map (`doc`: the map's key, as the program has it).
class PaletteStates {
public:
    using Doc = const void*;

    // The active panel of the map ("" none yet).
    std::string active(Doc doc) const;
    // The panel was touched: it becomes the active one. The one before keeps the editor's state, and the editor gets
    // this one's (with its mode and tool). false: it was the active one already, or it has no state.
    bool activate(const std::string& panel, Doc doc, Editor& e);
    // The mode changed some other way (a key, the tool bar): the panel of that mode used last becomes the active one,
    // with its picks but the mode and tool as they are. false: nothing changed.
    bool modeChanged(Doc doc, Editor& e);
    // The active panel keeps what the editor has now (after any change of the editor's state).
    void sync(Doc doc, const Editor& e);
    // The state of a panel in a map (made from the editor's when the panel has none there yet).
    PaletteState& state(const std::string& panel, Doc doc, const Editor& e);
    bool has(const std::string& panel, Doc doc) const;
    // A copy of `from` starts with its state in each map (the active one's as the editor has it).
    void copy(const std::string& from, const std::string& to, Doc doc, const Editor& e);
    void forgetPanel(const std::string& panel);
    void forgetDoc(Doc doc);

    // A panel that is not the active one shows its own state through the editor, for as long as this lives; then the
    // editor has its own again. What changed in the editor meanwhile (a refresh may correct a pick) is the panel's.
    class Scope {
    public:
        Scope(PaletteStates& s, const std::string& panel, Doc doc, Editor* e);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        PaletteState* target_ = nullptr;
        PaletteKind kind_ = PaletteKind::None;
        Editor* e_ = nullptr;
        PaletteState saved_;
    };

private:
    std::map<std::string, std::map<Doc, PaletteState>> states_;
    std::map<Doc, std::string> active_;
    std::map<Doc, std::map<int, std::string>> lastOfMode_;  // by int(Mode)
};

}  // namespace pfe
