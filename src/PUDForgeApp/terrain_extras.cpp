// StarDraft's terrain extras that are commands and state rather than a panel: Jumble (TER-25), protected terrain
// (TER-42/43, kept per map name in the user's settings, never in the PUD), the measure tool's kinds (TER-121) and the
// terrain flag views (TER-83). The rules are the Editor's (tested); the map's half is terrain_overlays.cpp.

#include "app_commands.h"
#include "main_window.h"
#include "map_view.h"
#include "terrain_panel.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {

using pfwin::MeasureKind;
using pfwin::TerrainFlag;

int& variationPreview() {
    static int tile = -1;
    return tile;
}

int& terrainFlagView() {
    static int flag = -1;
    return flag;
}

const wchar_t* terrainFlagName(int flag) {
    switch (TerrainFlag(flag)) {
    case TerrainFlag::kWalkable: return L"Walkable";
    case TerrainFlag::kBuildable: return L"Buildable";
    case TerrainFlag::kWater: return L"Water";
    case TerrainFlag::kForest: return L"Forest";
    case TerrainFlag::kRock: return L"Rock";
    case TerrainFlag::kWall: return L"Wall";
    }
    return L"";
}

bool activeTileDrawable(int tile) {
    const pf_tileset_art* art = app().art();
    if (!art) return true;
    const int mega = pf_tileset_art_megatile_for(art, uint16_t(tile));
    return mega >= 0 && !pf_tileset_art_is_blank(art, mega);
}

void saveProtection() {
    Document* d = app().doc();
    if (!d) return;
    app().setText("Protected/" + d->name, d->ed->ProtectionSettings());
}

void prepareTerrainExtras(Document& d) {
    d.ed->LoadProtectionSettings(app().text("Protected/" + d.name));
    d.ed->tile_drawable = activeTileDrawable;
    d.ed->patch_mix = std::clamp(app().number("Terrain/PatchMix", 5), 1, 10);
}

namespace {

Editor& E() { return *app().ed(); }

void protect(bool on) {
    Editor& e = E();
    const int n = e.ProtectTerrainSelection(on);
    saveProtection();
    if (app().main) app().main->mapView().invalidate();
    app().editorChanged();
    if (n == 0) return app().status(on ? pfe::tr(L"Those tiles are protected already") : pfe::tr(L"None of those tiles is protected"), 1);
    app().status(format(on ? pfe::tr(L"Protected %ls: no terrain edit changes them") : pfe::tr(L"Unprotected %ls"),
                        plural(n, L"tile", L"tiles").c_str()));
}

void pickMeasure(MeasureKind k) {
    Editor& e = E();
    e.measure_kind = k;
    e.SetTool(Tool::kMeasure);
    app().editorChanged();
}

void addCommands() {
    // StarDraft's X (TER-18).
    defineCommand("brush.jumble", "Jumble", "", {"X"}, [] {
            Editor& e = E();
            e.brush_shape = Editor::kShapeJumble;
            e.SetTool(Tool::kPaint);
            app().editorChanged();
        },
        haveDocument, [] { return haveDocument() && E().tool() == Tool::kPaint && E().brush_shape == Editor::kShapeJumble; }, true,
        pfe::KeyScope::Map);

    auto haveTiles = [] { return haveDocument() && !E().terrain_selection().empty(); };
    defineCommand("terrain.protect", "&Protect the Selected Tiles", "Edit/&Protected Terrain", {}, [] { protect(true); }, haveTiles);
    defineCommand("terrain.unprotect", "&Unprotect the Selected Tiles", "Edit/&Protected Terrain", {}, [] { protect(false); }, haveTiles);
    defineCommand("terrain.unprotectAll", "Unprotect &All", "Edit/&Protected Terrain", {}, [] {
            E().ClearProtection();
            saveProtection();
            if (app().main) app().main->mapView().invalidate();
            app().editorChanged();
            app().status(pfe::tr(L"Unprotected every tile"));
        },
        [] { return haveDocument() && E().protected_count() > 0; });
    commandWhyNot("terrain.protect", [] { return std::string("Select tiles first."); });
    commandWhyNot("terrain.unprotect", [] { return std::string("Select tiles first."); });

    // The ruler and the three areas (TER-121): R, then the kind.
    struct Kind {
        const char* id;
        const char* label;
        MeasureKind kind;
        std::vector<std::string> keys;
    };
    static const Kind kKinds[] = {{"tool.measure", "Measure a &Line", MeasureKind::kLine, {"R"}},
                                  {"tool.measureBrush", "Measure an Area with the &Brush", MeasureKind::kBrush, {}},
                                  {"tool.measureRect", "Measure an Area in a &Rectangle", MeasureKind::kRect, {}},
                                  {"tool.measurePolygon", "Measure an Area in a &Polygon", MeasureKind::kPolygon, {}}};
    for (const Kind& k : kKinds) {
        const MeasureKind kind = k.kind;
        defineCommand(k.id, k.label, "Tools/&Measure", k.keys, [kind] { pickMeasure(kind); }, haveDocument,
                      [kind] { return haveDocument() && E().tool() == Tool::kMeasure && E().measure_kind == kind; }, true,
                      k.keys.empty() ? pfe::KeyScope::Everywhere : pfe::KeyScope::Map);
    }

    // The terrain flags, one at a time (TER-83): a second pick turns it off.
    static const struct {
        const char* id;
        const char* label;
        TerrainFlag flag;
    } kFlags[] = {{"view.flag.walkable", "&Walkable", TerrainFlag::kWalkable}, {"view.flag.buildable", "&Buildable", TerrainFlag::kBuildable},
                  {"view.flag.water", "W&ater", TerrainFlag::kWater},          {"view.flag.forest", "&Forest", TerrainFlag::kForest},
                  {"view.flag.rock", "&Rock", TerrainFlag::kRock},             {"view.flag.wall", "W&all", TerrainFlag::kWall}};
    for (const auto& f : kFlags) {
        const int flag = int(f.flag);
        defineCommand(f.id, f.label, "View/&Display/Terrain &Flags", {}, [flag] {
                terrainFlagView() = terrainFlagView() == flag ? -1 : flag;
                if (app().main) app().main->mapView().invalidate();
                app().editorChanged();
            },
            haveDocument, [flag] { return terrainFlagView() == flag; }, true);
    }
}

MoreCommands reg(addCommands);

}  // namespace
}  // namespace pfapp
