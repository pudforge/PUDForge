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
        // The terrain's own picture under the footprint, so the ghost says what as well as where.
        shapePicture_ = e->BrushIsCustom() ? nullptr : terrainPicture(app().art(), e->TerrainOfBrush(), pf_map_tileset(map()));
        if (e->shape_kind == ShapeKind::kContour || e->shape_kind == ShapeKind::kContourFilled) {
            // The drag's own path (TER-33), as the lasso's.
            drag_ = Drag::Contour;
            double fx = 0, fy = 0;
            mapPoint(m.pt, fx, fy);
            lasso_ = {fx, fy};
            break;
        }
        drag_ = Drag::Shape;
        shapeX_ = tx, shapeY_ = ty;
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
        if (r.stranded > 0) app().status(format(L"Removed %ls: the new terrain could not hold them", plural(r.stranded, L"unit", L"units").c_str()), 1);
        if (r.painted > 0) app().mapEdited();
    } else if (d == Drag::Contour) {
        shapePicture_.reset();
        const Editor::ShapeResult r = e->PaintShape(e->shape_kind, lasso_);
        lasso_.clear();
        if (r.stranded > 0) app().status(format(L"Removed %ls: the new terrain could not hold them", plural(r.stranded, L"unit", L"units").c_str()), 1);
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
    // A polygon's corners and the measure's marks go first: Esc stops what was begun (TER-33, TER-121).
    if (!poly_.empty()) {
        poly_.clear();
        app().status(pfe::tr(L"Stopped. The map was not changed."));
        invalidate();
        return true;
    }
    if (drag_ == Drag::None && measureCancel()) return true;
    if (drag_ != Drag::Shape && drag_ != Drag::Lasso && drag_ != Drag::Contour && drag_ != Drag::MoveTiles) return false;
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
    drawMeasure(c);
    drawTileMove(c);
    // A path in the making: the contour's drag, or the polygon's corners and the pointer.
    std::vector<double> path;
    if (drag_ == Drag::Contour) path = lasso_;
    else if (!poly_.empty()) {
        path = poly_;
        double fx = 0, fy = 0;
        mapPoint(pointer_, fx, fy);
        if (e->tool() == Tool::kMeasure) fx = std::round(fx), fy = std::round(fy);
        path.push_back(fx), path.push_back(fy);
    }
    if (!path.empty()) {
        const double px = std::max(1, pf_view_tile_px(view_));
        const draw::Point o = centring();
        std::vector<draw::Point> pts;
        for (size_t i = 0; i + 1 < path.size(); i += 2)
            pts.push_back({int(std::lround(o.x + (path[i] - pf_view_scroll_x(view_)) * px)), int(std::lround(o.y + (path[i + 1] - pf_view_scroll_y(view_)) * px))});
        if (e->tool() == Tool::kShape) drawFootprint(c, e->ShapeFootprint(e->shape_kind, path, true));
        if (pts.size() >= 2) {
            pts.push_back(pts.front());
            c.polyline(pts.data(), int(pts.size()), draw::rgb(0, 0, 0), 3);
            c.polyline(pts.data(), int(pts.size()), kWhite, 1, draw::LineStyle::Dash);
        }
        // The corners, the first bigger: a click on it closes the polygon.
        if (!poly_.empty())
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                const int r = i == 0 ? kit::px(5) : kit::px(3);
                c.fill({pts[i].x - r, pts[i].y - r, pts[i].x + r, pts[i].y + r}, kWhite);
                c.frame({pts[i].x - r, pts[i].y - r, pts[i].x + r, pts[i].y + r}, draw::rgb(0, 0, 0), 1);
            }
        return;
    }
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
    drawFootprint(c, e->ShapeFootprint(e->shape_kind, anchorX_, anchorY_, x, y, true));
}

void MapView::drawFootprint(draw::Canvas& c, const std::vector<std::pair<int, int>>& tiles) {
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
    if (app().main) app().main->mapView().stopPolygon();
    app().editorChanged();
}

bool shapeOn(ShapeKind k) {
    Editor* e = app().ed();
    return e && e->tool() == Tool::kShape && e->shape_kind == k;
}

void growSelection(int by) {
    Editor* e = app().ed();
    if (!e || !e->GrowTerrainSelection(by)) return app().status(pfe::tr(L"The tile selection did not change"), 1);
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
                                    {"tool.ellipseFilled", "Filled Ellipse", ShapeKind::kEllipseFilled, "Shift+C"},
                                    // StarDraft's O; its P places units here, so the polygon is Y.
                                    {"tool.contour", "Contour", ShapeKind::kContour, "O"},
                                    {"tool.contourFilled", "Filled Contour", ShapeKind::kContourFilled, "Shift+O"},
                                    {"tool.polygon", "Polygon", ShapeKind::kPolygon, "Y"},
                                    {"tool.polygonFilled", "Filled Polygon", ShapeKind::kPolygonFilled, "Shift+Y"}};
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
            app().status(app().number("Terrain/WandMatchesTile", 0) ? pfe::tr(L"The magic wand takes tiles with the same terrain in each quarter")
                                                                   : pfe::tr(L"The magic wand takes the same terrain, its edges included"));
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
