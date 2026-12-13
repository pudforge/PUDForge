// StarDraft's terrain extras on the map: the polygon's corners (TER-32..35), a drag of the selected tiles (TER-30),
// the measure (TER-121), protected tiles (TER-42), the terrain flag view (TER-83), the variation strip's preview and
// Alt+wheel on a tile (TER-47, VIEW-19). The rules are the Editor's; this file is the pointer and the paint.

#include <algorithm>
#include <cmath>

#include "main_window.h"
#include "map_view.h"
#include "terrain_panel.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {

namespace kit = ui::kit;
using draw::Rect;
using pfwin::MeasureKind;
using pfwin::ShapeKind;
using pfwin::TerrainFlag;

namespace {

constexpr draw::Color kWhite = draw::rgb(255, 255, 255);
constexpr draw::Color kBlack = draw::rgb(0, 0, 0);

bool polygonShape(const Editor& e) {
    return e.tool() == Tool::kShape && (e.shape_kind == ShapeKind::kPolygon || e.shape_kind == ShapeKind::kPolygonFilled);
}
bool measuring(const Editor& e, MeasureKind k) { return e.tool() == Tool::kMeasure && e.measure_kind == k; }

std::wstring areaText(const Editor::AreaCount& a) {
    return format(pfe::tr(L"Area: %d tiles; %d walkable, %d buildable, %d clear of units"), a.all, a.walkable, a.buildable, a.clear);
}

// The press a drag of the selected tiles began with: a click that did not move does what the tool's click does.
draw::MouseEvent movePress;

}  // namespace

// ------------------------------------------------------------------ the polygon

bool MapView::polygonPress(const draw::MouseEvent& m) {
    Editor* e = ed();
    if (m.button != 0 || !(polygonShape(*e) || measuring(*e, MeasureKind::kPolygon))) return false;
    host()->capture(*this, false);
    double fx = 0, fy = 0;
    mapPoint(m.pt, fx, fy);
    // The middles of tiles for a shape, the corners of tiles for a measured area: each takes what it encloses.
    if (e->tool() == Tool::kShape) fx = std::floor(fx) + 0.5, fy = std::floor(fy) + 0.5;
    else fx = std::round(fx), fy = std::round(fy);
    const size_t corners = poly_.size() / 2;
    // A double click ends it, and so does a click on the first corner.
    const double px = std::max(1, pf_view_tile_px(view_));
    const bool onFirst = corners >= 3 && std::hypot(fx - poly_[0], fy - poly_[1]) * px <= kit::px(8);
    if ((m.kind == draw::MouseKind::DoubleClick && corners >= 3) || onFirst) {
        finishPolygon();
        return true;
    }
    if (m.kind == draw::MouseKind::DoubleClick) return true;
    if (corners == 0) measure_ = {};
    poly_.push_back(fx), poly_.push_back(fy);
    if (corners == 0)
        app().status(pfe::tr(L"Click the corners. Enter, a double click or the first corner ends it; Backspace drops the last; Esc stops"));
    invalidate();
    return true;
}

bool MapView::polygonKey(const draw::KeyEvent& k) {
    if (poly_.empty() || !k.down) return false;
    if (k.key == draw::Key::Enter) {
        finishPolygon();
        return true;
    }
    if (k.key == draw::Key::Backspace) {
        poly_.resize(poly_.size() - 2);
        invalidate();
        return true;
    }
    return false;
}

void MapView::finishPolygon() {
    Editor* e = ed();
    std::vector<double> xy = std::exchange(poly_, {});
    invalidate();
    if (xy.size() < 6) return;
    if (e->tool() == Tool::kMeasure) {
        measure_.mask = e->PolygonMask(xy);
        measure_.shown = true;
        app().status(areaText(e->MeasureArea(measure_.mask)));
        return;
    }
    const Editor::ShapeResult r = e->PaintShape(e->shape_kind, xy);
    if (r.stranded > 0) app().status(format(L"Removed %ls: the new terrain could not hold them", plural(r.stranded, L"unit", L"units").c_str()), 1);
    if (r.painted > 0) app().mapEdited();
}

// ------------------------------------------------------------------ moving the selected tiles

bool MapView::tileMovePress(const draw::MouseEvent& m, int tx, int ty) {
    Editor* e = ed();
    const Tool t = e->tool();
    if (m.button != 0 || m.mods || (t != Tool::kRect && t != Tool::kLasso && t != Tool::kWand)) return false;
    if (e->terrain_selection().empty() || !e->TerrainSelected(tx, ty)) return false;
    drag_ = Drag::MoveTiles;
    movePress = m;
    moveFromX_ = tx, moveFromY_ = ty, moveDX_ = moveDY_ = 0;
    return true;
}

void MapView::tileMoveRelease() {
    Editor* e = ed();
    if (moveDX_ == 0 && moveDY_ == 0) {
        // No move: the click the tool would have had.
        switch (e->tool()) {
        case Tool::kRect: e->SelectTerrain(moveFromX_, moveFromY_, 1, 1); break;
        case Tool::kLasso: e->ClearTerrainSelection(); break;
        case Tool::kWand: shapePress(movePress, moveFromX_, moveFromY_); break;
        default: break;
        }
        app().editorChanged();
        return;
    }
    const int moved = e->MoveTerrainSelection(moveDX_, moveDY_);
    moveDX_ = moveDY_ = 0;
    if (moved < 0) return app().status(widen(e->last_refusal), 1);
    app().status(format(pfe::tr(L"Moved %ls"), plural(moved, L"tile", L"tiles").c_str()));
    app().mapEdited();
}

void MapView::drawTileMove(draw::Canvas& c) {
    if (drag_ != Drag::MoveTiles || (moveDX_ == 0 && moveDY_ == 0)) return;
    Editor* e = ed();
    const pfwin::TileRect& b = e->terrain_selection();
    const bool fits = b.x + moveDX_ >= 0 && b.y + moveDY_ >= 0 && b.x + b.w + moveDX_ <= pf_map_width(map()) &&
                      b.y + b.h + moveDY_ <= pf_map_height(map());
    const pf_tileset_art* art = app().art();
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x) {
            if (!e->TerrainSelected(x, y)) continue;
            const Rect r = tileRect(x + moveDX_, y + moveDY_, 1, 1);
            if (auto pic = tileBitmap(art, pf_map_tile_at(map(), x, y)))
                c.bitmap(*pic, {0, 0, pic->width(), pic->height()}, r, false, 190);
            else
                c.fill(r, kit::theme().accent, 90);
        }
    c.frame(tileRect(b.x + moveDX_, b.y + moveDY_, b.w, b.h), fits ? kWhite : draw::rgb(240, 70, 60), 2, draw::LineStyle::Dash);
}

// ------------------------------------------------------------------ the measure

bool MapView::measurePress(const draw::MouseEvent& m, int tx, int ty) {
    Editor* e = ed();
    if (e->tool() != Tool::kMeasure || m.button != 0) return false;
    drag_ = Drag::Measure;
    measure_ = {};
    measure_.shown = true;
    measure_.x0 = measure_.x1 = tx, measure_.y0 = measure_.y1 = ty;
    measureMove(tx, ty);
    invalidate();
    return true;
}

void MapView::measureMove(int tx, int ty) {
    if (drag_ == Drag::MoveTiles) {
        if (tx - moveFromX_ != moveDX_ || ty - moveFromY_ != moveDY_) moveDX_ = tx - moveFromX_, moveDY_ = ty - moveFromY_, invalidate();
        return;
    }
    Editor* e = ed();
    measure_.x1 = tx, measure_.y1 = ty;
    const int w = pf_map_width(map()), h = pf_map_height(map());
    switch (e->measure_kind) {
    case MeasureKind::kLine:
        app().status(format(pfe::tr(L"Length: %d tiles (%.1f straight), %d across, %d down"),
                            Editor::MeasureLineTiles(measure_.x0, measure_.y0, tx, ty), Editor::MeasureLength(measure_.x0, measure_.y0, tx, ty),
                            std::abs(tx - measure_.x0) + 1, std::abs(ty - measure_.y0) + 1));
        break;
    case MeasureKind::kBrush:
        // The brush adds what it passes over, as a paint stroke would cover it.
        measure_.mask.resize(size_t(w) * size_t(h), 0);
        for (auto [x, y] : e->BrushFootprint(tx, ty))
            if (x >= 0 && y >= 0 && x < w && y < h) measure_.mask[size_t(y) * size_t(w) + size_t(x)] = 1;
        app().status(areaText(e->MeasureArea(measure_.mask)));
        break;
    case MeasureKind::kRect: {
        measure_.mask.assign(size_t(w) * size_t(h), 0);
        for (int y = std::min(measure_.y0, ty); y <= std::max(measure_.y0, ty); ++y)
            for (int x = std::min(measure_.x0, tx); x <= std::max(measure_.x0, tx); ++x) measure_.mask[size_t(y) * size_t(w) + size_t(x)] = 1;
        app().status(areaText(e->MeasureArea(measure_.mask)));
        break;
    }
    case MeasureKind::kPolygon: break;
    }
    invalidate();
}

void MapView::measureRelease() {
    // What was measured stays on the map until the next measure or Esc: it is read, not drawn in.
    invalidate();
}

bool MapView::measureCancel() {
    if (!measure_.shown) return false;
    measure_ = {};
    invalidate();
    return true;
}

void MapView::drawMeasure(draw::Canvas& c) {
    Editor* e = ed();
    if (!measure_.shown || e->tool() != Tool::kMeasure) return;
    const int w = pf_map_width(map());
    if (e->measure_kind == MeasureKind::kLine) {
        const Rect a = tileRect(measure_.x0, measure_.y0, 1, 1), b = tileRect(measure_.x1, measure_.y1, 1, 1);
        const draw::Point pa{(a.left + a.right) / 2, (a.top + a.bottom) / 2}, pb{(b.left + b.right) / 2, (b.top + b.bottom) / 2};
        c.frame(a, kWhite, 1);
        c.frame(b, kWhite, 1);
        c.line(pa.x, pa.y, pb.x, pb.y, kBlack, 3);
        c.line(pa.x, pa.y, pb.x, pb.y, kWhite, 1);
        const std::wstring label = format(L"%d", Editor::MeasureLineTiles(measure_.x0, measure_.y0, measure_.x1, measure_.y1));
        const int tw = c.measure(label) + kit::px(8), th = c.metrics().height + kit::px(4);
        const Rect box{pb.x + kit::px(10), pb.y - th / 2, pb.x + kit::px(10) + tw, pb.y - th / 2 + th};
        c.roundBox(box, kBlack, kWhite, float(kit::px(3)));
        c.text(box, label, kWhite, draw::kCenter | draw::kMiddle);
        return;
    }
    if (measure_.mask.empty()) return;
    for (size_t i = 0; i < measure_.mask.size(); ++i) {
        if (!measure_.mask[i]) continue;
        const int x = int(i % size_t(w)), y = int(i / size_t(w));
        const Rect r = tileRect(x, y, 1, 1);
        c.fill(r, draw::rgb(80, 190, 255), 70);
        auto in = [&](int nx, int ny) {
            return nx >= 0 && ny >= 0 && nx < w && ny < pf_map_height(map()) && measure_.mask[size_t(ny) * size_t(w) + size_t(nx)];
        };
        if (!in(x, y - 1)) c.line(r.left, r.top, r.right, r.top, kWhite, 1);
        if (!in(x, y + 1)) c.line(r.left, r.bottom - 1, r.right, r.bottom - 1, kWhite, 1);
        if (!in(x - 1, y)) c.line(r.left, r.top, r.left, r.bottom, kWhite, 1);
        if (!in(x + 1, y)) c.line(r.right - 1, r.top, r.right - 1, r.bottom, kWhite, 1);
    }
}

// ------------------------------------------------------------------ protected tiles, the flags, the variations

void MapView::drawTerrainExtras(draw::Canvas& c) {
    Editor* e = ed();
    pf_map* m = map();
    const int w = pf_map_width(m), h = pf_map_height(m);
    const int flag = terrainFlagView();
    const int preview = variationPreview();
    if (e->protected_count() == 0 && flag < 0 && preview < 0) return;
    // Only the tiles in sight.
    const double px = std::max(1, pf_view_tile_px(view_));
    const int x0 = std::max(0, int(std::floor(pf_view_scroll_x(view_)))), y0 = std::max(0, int(std::floor(pf_view_scroll_y(view_))));
    const int x1 = std::min(w, x0 + int(width() / px) + 2), y1 = std::min(h, y0 + int(height() / px) + 2);
    const pf_tileset_art* art = app().art();
    std::shared_ptr<draw::Bitmap> pic = preview >= 0 ? tileBitmap(art, preview) : nullptr;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const Rect r = tileRect(x, y, 1, 1);
            if (pic && e->TerrainSelected(x, y) && (pf_map_tile_at(m, x, y) >> 4) == (preview >> 4))
                c.bitmap(*pic, {0, 0, pic->width(), pic->height()}, r);
            if (flag >= 0 && e->TerrainFlagAt(TerrainFlag(flag), x, y)) c.fill(r, draw::rgb(60, 230, 120), 90);
            if (e->Protected(x, y)) {
                // A hatch: the tiles below still show, and no terrain colour reads as it.
                c.fill(r, draw::rgb(230, 60, 60), 50);
                if (px >= 8) c.line(r.left, r.bottom - 1, r.right - 1, r.top, draw::rgb(255, 120, 120), 1);
            }
        }
    if (flag >= 0) {
        // Which one is on, where the eye is.
        const std::wstring label = format(pfe::tr(L"Showing: %ls"), terrainFlagName(flag));
        const int tw = c.measure(label) + kit::px(12), th = c.metrics().height + kit::px(6);
        const Rect box{kit::px(8), height() - th - kit::px(8), kit::px(8) + tw, height() - kit::px(8)};
        c.roundBox(box, kBlack, draw::rgb(60, 230, 120), float(kit::px(4)));
        c.text(box, label, kWhite, draw::kCenter | draw::kMiddle);
    }
}

bool MapView::variationWheel(const draw::MouseEvent& m) {
    Editor* e = ed();
    if (!(m.mods & draw::kAlt) || e->mode() != Mode::kTerrain) return false;
    // A tool with no brush: Select, the selection tools and the measure. A brush in hand keeps Alt+wheel for its size.
    const Tool t = e->tool();
    if (t != Tool::kRect && t != Tool::kLasso && t != Tool::kWand && t != Tool::kMeasure && t != Tool::kSelect) return false;
    int tx = 0, ty = 0;
    if (!tileAt(m.pt, tx, ty)) return true;
    if (e->StepVariation(tx, ty, m.wheel > 0 ? 1 : -1)) {
        app().status(format(pfe::tr(L"Tile 0x%04X"), unsigned(pf_map_tile_at(map(), tx, ty))));
        app().mapEdited();
    } else if (!e->last_refusal.empty()) {
        app().status(widen(e->last_refusal), 1);
    }
    return true;
}

}  // namespace pfapp
