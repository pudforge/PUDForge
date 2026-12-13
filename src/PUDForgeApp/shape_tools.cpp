// StarDraft's shape tools and selection tools on the map, for square tiles (its TER-30 and TER-32 to TER-35): Line,
// Rectangle and Ellipse (each outlined or filled) paint at the release as one undo step, with their footprint drawn
// while the drag goes on; Lasso and Magic Wand select tiles. Which tiles each takes is the Editor's (ShapeCells,
// ShapeFootprint, SelectPolygon, SelectConnected), so it is tested; this is the pointer and the drawing.

#include <algorithm>
#include <cmath>

#include "app_commands.h"
#include "main_window.h"
#include "map_view.h"
#include "terrain_panel.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;
using pfwin::ShapeKind;
using pfwin::WandMatch;

namespace {
constexpr draw::Color kWhite = draw::rgb(255, 255, 255);

Editor::Pick pickOf(unsigned mods) {
    return (mods & draw::kShift) ? Editor::Pick::kAdd : (mods & draw::kAlt) ? Editor::Pick::kSubtract : Editor::Pick::kReplace;
}

std::wstring selectedText(const Editor& e) {
    const int n = e.terrain_selected_count();
    return n ? format(pfe::tr(n == 1 ? L"Selected %d tile. Shift adds, Alt takes away." : L"Selected %d tiles. Shift adds, Alt takes away."), n)
             : std::wstring(pfe::tr(L"Cleared the tile selection."));
}
}  // namespace

void MapView::mapPoint(draw::Point p, double& fx, double& fy) const {
    const double px = std::max(1, pf_view_tile_px(view_));
    const draw::Point o = centring();
    fx = pf_view_scroll_x(view_) + (p.x - o.x) / px;
    fy = pf_view_scroll_y(view_) + (p.y - o.y) / px;
}

void MapView::shapePress(const draw::MouseEvent& m, int tx, int ty) {
    Editor* e = ed();
    switch (e->tool()) {
    case Tool::kShape: {
        drag_ = Drag::Shape;
        shapeX_ = tx, shapeY_ = ty;
        // The terrain's own picture under the footprint, so the ghost says what as well as where.
        shapePicture_ = e->BrushIsCustom() ? nullptr : terrainPicture(app().art(), e->TerrainOfBrush(), pf_map_tileset(map()));
        break;
    }
    case Tool::kLasso: {
        drag_ = Drag::Lasso;
        rectPick_ = pickOf(m.mods);
        double fx = 0, fy = 0;
        mapPoint(m.pt, fx, fy);
        lasso_ = {fx, fy};
        break;
    }
    case Tool::kWand: {
        host()->capture(*this, false);
        const WandMatch match = app().number("Terrain/WandMatchesTile", 0) ? WandMatch::kTile : WandMatch::kTerrain;
        e->SelectConnected(tx, ty, match, pickOf(m.mods));
        app().status(selectedText(*e));
        app().editorChanged();
        break;
    }
    default:
        break;
    }
    invalidate();
}

void MapView::shapeEnd(int& x, int& y) const {
    x = shapeX_, y = shapeY_;
    if (host() && (host()->modifiers() & draw::kShift)) Editor::ConstrainShape(ed()->shape_kind, anchorX_, anchorY_, x, y);
}

void MapView::shapeRelease(Drag d) {
    Editor* e = ed();
    if (d == Drag::Shape) {
        shapePicture_.reset();
        int x = 0, y = 0;
        shapeEnd(x, y);
        const Editor::ShapeResult r = e->PaintShape(e->shape_kind, anchorX_, anchorY_, x, y);
        if (r.stranded > 0) app().status(format(L"%ls removed: the new terrain could not hold them.", plural(r.stranded, L"unit", L"units").c_str()), 1);
        if (r.painted > 0) app().mapEdited();
    } else if (d == Drag::Lasso) {
        // A click with no line is a point: it selects nothing, and replaces the selection with nothing as a click
        // with the rectangle tool does.
        e->SelectPolygon(lasso_, rectPick_);
        lasso_.clear();
        app().status(selectedText(*e));
        app().editorChanged();
    }
}

bool MapView::cancelShape() {
    if (drag_ != Drag::Shape && drag_ != Drag::Lasso) return false;
    drag_ = Drag::None;
    lasso_.clear();
    shapePicture_.reset();
    if (host()) host()->capture(*this, false);
    app().status(pfe::tr(L"Stopped. The map was not changed."));
    invalidate();
    return true;
}

void MapView::drawShapeGhost(draw::Canvas& c) {
    Editor* e = ed();
    if (drag_ == Drag::Lasso && lasso_.size() >= 4) {
        const double px = std::max(1, pf_view_tile_px(view_));
        const draw::Point o = centring();
        std::vector<draw::Point> pts;
        for (size_t i = 0; i + 1 < lasso_.size(); i += 2)
            pts.push_back({int(std::lround(o.x + (lasso_[i] - pf_view_scroll_x(view_)) * px)), int(std::lround(o.y + (lasso_[i + 1] - pf_view_scroll_y(view_)) * px))});
        pts.push_back(pts.front());  // closed, as the release closes it
        c.polyline(pts.data(), int(pts.size()), draw::rgb(0, 0, 0), 3);
        c.polyline(pts.data(), int(pts.size()), kWhite, 1, draw::LineStyle::Dash);
        return;
    }
    if (drag_ != Drag::Shape) return;
    int x = 0, y = 0;
    shapeEnd(x, y);
    const std::vector<std::pair<int, int>> tiles = e->ShapeFootprint(e->shape_kind, anchorX_, anchorY_, x, y, true);
    if (tiles.empty()) return;
    const int w = pf_map_width(map()), h = pf_map_height(map());
    std::vector<uint8_t> in(size_t(w) * size_t(h), 0);
    for (const auto& [tx, ty] : tiles) in[size_t(ty) * size_t(w) + size_t(tx)] = 1;
    auto at = [&](int tx, int ty) { return tx >= 0 && ty >= 0 && tx < w && ty < h && in[size_t(ty) * size_t(w) + size_t(tx)]; };
    const int px = pf_view_tile_px(view_);
    for (const auto& [tx, ty] : tiles) {
        const Rect r = tileRect(tx, ty, 1, 1);
        if (shapePicture_ && shapePicture_->width() > 0)
            c.bitmap(*shapePicture_, {0, 0, shapePicture_->width(), shapePicture_->height()}, r, px < shapePicture_->width(), 170);
        else c.fill(r, kit::theme().accent, 90);
    }
    // The edge of what will change, as the brush's outline is drawn.
    for (const auto& [tx, ty] : tiles) {
        const Rect r = tileRect(tx, ty, 1, 1);
        if (!at(tx, ty - 1)) c.line(r.left, r.top, r.right, r.top, kWhite, 2);
        if (!at(tx, ty + 1)) c.line(r.left, r.bottom - 1, r.right, r.bottom - 1, kWhite, 2);
        if (!at(tx - 1, ty)) c.line(r.left, r.top, r.left, r.bottom, kWhite, 2);
        if (!at(tx + 1, ty)) c.line(r.right - 1, r.top, r.right - 1, r.bottom, kWhite, 2);
    }
}


namespace {

void pickShape(ShapeKind k) {
    Editor* e = app().ed();
    e->shape_kind = k;
    e->SetTool(Tool::kShape);
    app().editorChanged();
}

bool shapeOn(ShapeKind k) {
    Editor* e = app().ed();
    return e && e->tool() == Tool::kShape && e->shape_kind == k;
}

void growSelection(int by) {
    Editor* e = app().ed();
    if (!e || !e->GrowTerrainSelection(by)) return app().status(pfe::tr(L"The tile selection did not change."), 1);
    app().status(selectedText(*e));
    app().editorChanged();
}

void addCommands() {
    // StarDraft's keys (TER-18): I Line, N Rectangle, C Ellipse (Shift: filled), K Lasso, W Magic wand. On the map, so
    // they type into a text field as letters.
    struct Shape {
        const char* id;
        const char* label;
        ShapeKind kind;
        const char* key;
    };
    static const Shape kShapes[] = {{"tool.line", "Line", ShapeKind::kLine, "I"},
                                    {"tool.rectangle", "Rectangle", ShapeKind::kRect, "N"},
                                    {"tool.rectangleFilled", "Filled Rectangle", ShapeKind::kRectFilled, "Shift+N"},
                                    {"tool.ellipse", "Ellipse", ShapeKind::kEllipse, "C"},
                                    {"tool.ellipseFilled", "Filled Ellipse", ShapeKind::kEllipseFilled, "Shift+C"}};
    for (const Shape& s : kShapes) {
        const ShapeKind k = s.kind;
        defineCommand(s.id, s.label, "", {s.key}, [k] { pickShape(k); }, haveDocument, [k] { return shapeOn(k); }, true, pfe::KeyScope::Map);
    }
    auto toolOn = [](Tool t) { return [t] { return haveDocument() && app().ed()->tool() == t; }; };
    defineCommand("tool.lasso", "&Lasso", "Select", {"K"}, [] { app().ed()->SetTool(Tool::kLasso), app().editorChanged(); }, haveDocument,
                  toolOn(Tool::kLasso), true, pfe::KeyScope::Map);
    defineCommand("tool.wand", "Magic &Wand", "Select", {"W"}, [] { app().ed()->SetTool(Tool::kWand), app().editorChanged(); }, haveDocument,
                  toolOn(Tool::kWand), true, pfe::KeyScope::Map);
    // StarDraft matches the same tile or the same terrain; here the choice is the user's, and kept.
    defineCommand("select.wandTile", "Magic Wand Matches the Exact &Tile", "Select", {}, [] {
            app().setNumber("Terrain/WandMatchesTile", app().number("Terrain/WandMatchesTile", 0) ? 0 : 1);
            app().status(app().number("Terrain/WandMatchesTile", 0) ? pfe::tr(L"The magic wand takes tiles with the same terrain in each quarter.")
                                                                   : pfe::tr(L"The magic wand takes the same terrain, its edges included."));
            app().editorChanged();
        },
        [] { return true; }, [] { return app().number("Terrain/WandMatchesTile", 0) != 0; });
    auto haveTiles = [] { return haveDocument() && !app().ed()->terrain_selection().empty(); };
    defineCommand("select.grow", "&Grow the Tile Selection", "Select", {}, [] { growSelection(1); }, haveTiles);
    defineCommand("select.shrink", "S&hrink the Tile Selection", "Select", {}, [] { growSelection(-1); }, haveTiles);
    menuGapBefore("tool.lasso");
}

MoreCommands reg(addCommands);

}  // namespace

}  // namespace pfapp
