#include "map_view.h"
#include "main_window.h"

#include "location_tool.h"
#include "triggers_ui.h"
#include "floating_card.h"
#include "immersive.h"
#include "radial.h"
#include "selection_bar.h"
#include "symmetry_window.h"
#include "display_card.h"
#include "unit_icons.h"
#include "mods/project_tab.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>

#include "text.h"
#include "tips.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

constexpr draw::Color kWhite = draw::rgb(255, 255, 255);
constexpr draw::Color kAllowed = draw::rgb(96, 220, 120);
constexpr draw::Color kRefused = draw::rgb(240, 80, 70);
constexpr draw::Color kAxis = draw::rgb(74, 209, 255);
constexpr int kWaterTickMs = 180;

uint64_t nowMs() { return SDL_GetTicks(); }

}  // namespace

MapView::MapView() : fun_(std::make_unique<EditEffects>()) {
    showSymmetryAxes = app().number("View/SymmetryAxes", 1) != 0;
}

MapView::~MapView() {
    if (draw::Host* h = host()) {
        if (sprayTimer_) h->cancelTimer(sprayTimer_);
        if (panTimer_) h->cancelTimer(panTimer_);
        if (waterTimer_) h->cancelTimer(waterTimer_);
        if (funTimer_) h->cancelTimer(funTimer_);
        if (glideTimer_) h->cancelTimer(glideTimer_);
    }
}

Editor* MapView::ed() const { return doc_ ? doc_->ed.get() : nullptr; }
pf_map* MapView::map() const { return doc_ ? doc_->map : nullptr; }

void MapView::setDocument(Document* d) {
    if (doc_ == d && d) return;
    if (doc_) storeCamera();
    doc_ = d;
    chunks_.clear();
    drag_ = Drag::None;
    stopGlide();
    midPan_ = {};
    highlightRoute = -1;
    // The cards show the map in front.
    app().later([] {
        symmetryDocumentChanged();
        refreshRushCard();
    });
    resize_.on = false;
    hoverX_ = hoverY_ = -1;
    lastRevision_ = -1;
    if (!d) return invalidate();
    mapW_ = pf_map_width(d->map), mapH_ = pf_map_height(d->map);
    cam_.setMap(mapW_, mapH_);
    cam_.clearExtraBox();
    syncViewport();
    if (!d->placed) {
        // A map opens whole (VIEW-25); a view with no size yet fits when it gets one (resized).
        if (width() > 0 && cam_.fit()) d->placed = true;
        storeCamera();
    } else {
        cam_.setZoom(d->zoom);
        cam_.setScroll(d->camX, d->camY);
    }
    lastRevision_ = d->ed->revision();
    invalidate();
}

void MapView::syncViewport() {
    const float s = host() ? host()->scale() : 1.0f;
    cam_.setViewport(std::max(1, width()), std::max(1, height()), double(s));
    syncMotion();
}

void MapView::syncMotion() {
    cam_.smoothZoom = smoothZoom() && host();
    cam_.smoothPan = smoothPan() && host();
}

void MapView::storeCamera() {
    if (!doc_) return;
    doc_->camX = cam_.x();
    doc_->camY = cam_.y();
    doc_->zoom = cam_.zoom();
}

void MapView::resized() {
    if (!doc_) return;
    const bool wasFitted = cam_.fitted();
    syncViewport();
    // A fit is a statement about the window: redone when the window changes, or the map floats in a corner.
    if (!doc_->placed || wasFitted) doc_->placed = cam_.fit();
    storeCamera();
    floatingCardsPlace();
}

void MapView::mapChanged() {
    Editor* e = ed();
    if (!e) return;
    if (e->revision() == lastRevision_ && e->touched().w == 0) return invalidate();
    lastRevision_ = e->revision();
    // A resize, or the undo of one: the grid the camera and the chunks were made for is gone.
    if (pf_map_width(map()) != mapW_ || pf_map_height(map()) != mapH_) {
        mapW_ = pf_map_width(map()), mapH_ = pf_map_height(map());
        cam_.setMap(mapW_, mapH_);
        storeCamera();
        chunks_.clear();
    }
    const pfwin::TileRect t = e->touched();
    // Painting knows which tiles it touched; anything else (undo, a unit, a dialog) redraws the lot. The units'
    // sprites stand over their tiles, so a few tiles round the edit are redrawn as well.
    if (t.w > 0 && t.h > 0) dirtyTiles(t.x - kMargin, t.y - kMargin, t.w + 2 * kMargin, t.h + 2 * kMargin);
    else
        for (auto& [k, ch] : chunks_) ch.dirty = true;
    e->ClearTouched();
    invalidate();
}

void MapView::redrawAll() {
    for (auto& [k, ch] : chunks_) ch.dirty = true;
    invalidate();
}

void MapView::dirtyTiles(int x, int y, int w, int h) {
    const int c0 = std::max(0, x) / kChunkTiles, r0 = std::max(0, y) / kChunkTiles;
    const int c1 = std::max(0, x + w - 1) / kChunkTiles, r1 = std::max(0, y + h - 1) / kChunkTiles;
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c)
            if (auto it = chunks_.find({c, r}); it != chunks_.end()) it->second.dirty = true;
}

// ------------------------------------------------------------------ camera (pfe::MapCamera: StarDraft's VIEW-20 to 29)

void MapView::fit() {
    if (!doc_) return;
    syncViewport();
    const double z = cam_.fitZoom();
    if (z <= 0) return;
    glideTo({z, mapW_ / 2.0, mapH_ / 2.0});
    fitAfterGlide_ = cam_.gliding();
    if (!fitAfterGlide_) cam_.fit(), cameraMoved();
}

void MapView::zoomStep(int dir) {
    if (!doc_) return;
    syncMotion();
    inGame_ = false;
    cam_.zoomGlide(dir > 0 ? pfe::MapCamera::kKeyIn : pfe::MapCamera::kKeyOut, width() / 2.0, height() / 2.0);
    cameraMoved();
}

void MapView::zoomTo(int percent) {
    if (!doc_) return;
    glideTo({percent / 100.0, cam_.centreX(), cam_.centreY()});
}

void MapView::centreOn(int tx, int ty, bool glide) {
    if (!doc_) return;
    if (!glide) {
        stopGlide();
        cam_.centreOn(tx + 0.5, ty + 0.5);
        cameraMoved();
        return;
    }
    glideTo({cam_.zoom(), tx + 0.5, ty + 0.5});
}

void MapView::fitRect(int x, int y, int w, int h) {
    if (!doc_) return;
    Cam to;
    if (cam_.fitRectView(x, y, w, h, to.zoom, to.cx, to.cy)) glideTo(to);
}

// ------------------------------------------------------------------ the glides

bool MapView::smoothZoom() const { return !app().settingsOff && app().number("View/SmoothZoom", 1) != 0; }
bool MapView::smoothPan() const { return !app().settingsOff && app().number("View/SmoothPan", 1) != 0; }

MapView::Cam MapView::camNow() const { return {cam_.zoom(), cam_.centreX(), cam_.centreY()}; }

void MapView::stopGlide() {
    cam_.stopGlides();
    fitAfterGlide_ = false;
}

void MapView::glideTo(Cam to) {
    if (!doc_) return;
    syncMotion();
    fitAfterGlide_ = false;
    if (std::fabs(to.zoom - cam_.zoom()) > 1e-9) inGame_ = false;  // (a zoom ends the in-game view; a jump does not)
    cam_.glideTo(to.zoom, to.cx, to.cy);
    cameraMoved();
}

void MapView::panBy(double dx, double dy) {
    if (!doc_) return;
    // A step while the last still glides goes on from where that one was going, so three presses go three steps.
    syncMotion();
    glideTo({cam_.zoom(), cam_.centreX() + dx, cam_.centreY() + dy});
}

void MapView::cameraMoved() {
    storeCamera();
    // The view moved under a pointer that did not: the hovered tile is another one.
    if (hoverX_ >= 0 || (pointer_.x >= 0 && pointer_.x < width() && pointer_.y >= 0 && pointer_.y < height())) {
        int tx = 0, ty = 0;
        const bool on = tileAt(pointer_, tx, ty);
        setHover(on ? tx : -1, on ? ty : -1);
    }
    app().viewChanged();
    invalidate();
    if (cam_.gliding() && host() && !glideTimer_) {
        glideLast_ = SDL_GetTicks();
        glideTimer_ = host()->timer(15, [this] { glideTick(); });
    }
}

void MapView::glideTick() {
    glideTimer_ = 0;
    if (!doc_) return stopGlide();
    const uint64_t now = SDL_GetTicks();
    const double dt = (now - glideLast_) / 1000.0;
    glideLast_ = now;
    const bool moved = cam_.step(dt);
    // A fit that glided there is a fit again (a resize of the window fits again); one that was stopped is not.
    if (fitAfterGlide_ && !cam_.gliding()) {
        fitAfterGlide_ = false;
        if (moved && std::fabs(cam_.zoom() - cam_.fitZoom()) < 1e-9) cam_.fit();
    }
    if (moved) cameraMoved();
    else if (cam_.gliding() && host()) glideTimer_ = host()->timer(15, [this] { glideTick(); });
}

int MapView::zoomPercent() const { return doc_ ? cam_.zoomPercent() : 100; }

MapView::Viewport MapView::viewport() const {
    if (!doc_) return {};
    const double px = std::max(1, cam_.tilePx());
    return {cam_.x(), cam_.y(), width() / px, height() / px};
}

bool MapView::tileAt(draw::Point p, int& tx, int& ty) const { return doc_ && cam_.tileAt(p.x, p.y, tx, ty); }

bool MapView::cornerAt(draw::Point p, int& cx, int& cy) const { return doc_ && cam_.cornerAt(p.x, p.y, cx, cy); }

Rect MapView::tileRect(int tx, int ty, int w, int h) const {
    const int px = cam_.tilePx();
    int ox = 0, oy = 0;
    cam_.origin(ox, oy);
    return {ox + tx * px, oy + ty * px, ox + (tx + w) * px, oy + (ty + h) * px};
}

// ------------------------------------------------------------------ drawing

void MapView::compose(int cx, int cy, Chunk& ch) {
    const int mw = pf_map_width(map()), mh = pf_map_height(map());
    const int x0 = cx * kChunkTiles, y0 = cy * kChunkTiles;
    const int cols = std::min(kChunkTiles, mw - x0), rows = std::min(kChunkTiles, mh - y0);
    // The region with a margin: a unit's sprite is bigger than its footprint, and composing the chunk alone would cut
    // a keep in half where it crosses into the next one.
    const int mx0 = std::max(0, x0 - kMargin), my0 = std::max(0, y0 - kMargin);
    const int mx1 = std::min(mw, x0 + cols + kMargin), my1 = std::min(mh, y0 + rows + kMargin);
    Editor* e = ed();
    pf_render_options o{};
    o.x0 = mx0, o.y0 = my0, o.cols = mx1 - mx0, o.rows = my1 - my0;
    o.art = app().art();
    o.sprites = doc_->sprites;
    o.overlay = e->VisibleOverlay();
    o.unit_filter = e->unit_filter;
    o.grid = e->show_grid && e->grid_cell_w <= 1 && e->grid_cell_h <= 1;  // (bigger cells: drawExtras)
    o.hide = e->hidden_layers;
    o.mark_special = e->mark_special_units;
    o.mark_activity = e->show_activity;
    o.vary_facing = app().number("View/VaryFacing", 1);
    const int tp = composedTilePx_ > 0 ? composedTilePx_ : PF_TILE_PX;
    o.tile_px = tp;
    // The Remastered sprites go with the Remastered terrain: at the game's own size both are the game's own art.
    if (tp != PF_TILE_PX && doc_->hdSprites) o.sprites = doc_->hdSprites;
    o.placeholders = 1;
    const int need = pf_map_compose_region(map(), &o, nullptr, 0);
    std::vector<uint32_t> px(size_t(std::max(need, 0)));
    if (need <= 0 || pf_map_compose_region(map(), &o, px.data(), px.size()) < 0) return;
    const int fullW = o.cols * tp;
    if (ch.bmp.width() != cols * tp || ch.bmp.height() != rows * tp) ch.bmp.resize(cols * tp, rows * tp);
    uint32_t* out = ch.bmp.pixels();
    const int sx = (x0 - mx0) * tp, sy = (y0 - my0) * tp;
    for (int y = 0; y < rows * tp; ++y) {
        const uint32_t* src = px.data() + size_t(sy + y) * size_t(fullW) + size_t(sx);
        uint32_t* dst = out + size_t(y) * size_t(cols * tp);
        for (int x = 0; x < cols * tp; ++x) dst[x] = src[x] | 0xFF000000u;
    }
    ch.bmp.opaque = true;
    ch.bmp.changed();
    ch.dirty = false;
    ch.tilePx = tp;
}

// The Remastered artwork when it is in and the map is drawn bigger than the game draws it. Not below: there the game's
// pixel art holds its own against art reduced 6.75 times (docs/hd_art.md, the spike), and a chunk at 64 px a tile is
// four times the memory of one at 32 for nothing anyone sees.
int MapView::composeTilePx() const {
    if (!app().data.hdReady() || cam_.tilePx() <= PF_TILE_PX) return PF_TILE_PX;
    const int hd = pf_tileset_art_hd_size(app().art());
    return hd > 0 ? hd : PF_TILE_PX;
}

void MapView::ensureHdSprites() {
    const int gen = app().data.hdGeneration();
    // A mod project's own unit art with View > Mod Graphics on (mods/mod_graphics.cpp), else the game's.
    int modGen = 0;
    const pf_hd_cache* own = modGraphicsArt(*doc_, modGen);
    if (!doc_->hdSprites || doc_->hdGeneration != gen || doc_->hdModGeneration != modGen) {
        if (doc_->hdSprites) pf_sprite_set_free(doc_->hdSprites);
        doc_->hdSprites = pf_sprite_set_create();
        doc_->hdGeneration = gen;
        doc_->hdModGeneration = modGen;
    }
    // Units appear (a paste, a placement): every compose asks, and a unit already held costs a lookup.
    if (doc_->hdSprites) app().data.addMissingSprites(map(), doc_->hdSprites, true, own);
}

void MapView::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    c.fill({0, 0, width(), height()}, draw::rgb(18, 18, 20));
    if (!doc_) {
        c.text({0, 0, width(), height()}, L"Open a map, or make a new one (File menu).", t.dim, draw::kCenter | draw::kMiddle);
        return;
    }
    if (ed()->revision() != lastRevision_) mapChanged();
    fun_->look(doc_);
    const draw::Point shake = fun_->shake();
    c.pushView({shake.x, shake.y, width() + shake.x, height() + shake.y});
    const int px = cam_.tilePx();
    int x0 = 0, y0 = 0, cols = 0, rows = 0;
    cam_.region(x0, y0, cols, rows);
    const int c0 = x0 / kChunkTiles, r0 = y0 / kChunkTiles;
    const int c1 = (x0 + cols - 1) / kChunkTiles, r1 = (y0 + rows - 1) / kChunkTiles;
    // A zoom across 100 % with the Remastered artwork in changes the size every chunk is composed at.
    if (const int tp = composeTilePx(); tp != composedTilePx_) {
        composedTilePx_ = tp;
        for (auto& [k, ch] : chunks_) ch.dirty = true;
    }
    const bool hd = composedTilePx_ != PF_TILE_PX;
    bool spritesAsked = false;
    // Pixel art enlarged stays sharp; made smaller it is filtered, or a zoomed-out coast shimmers as it pans. The
    // Remastered artwork is painted rather than pixelled, so it is filtered whichever way it is scaled.
    const bool smooth = hd ? px != composedTilePx_ : px < PF_TILE_PX;
    c.nearest(!smooth);
    for (int r = r0; r <= r1; ++r)
        for (int cc = c0; cc <= c1; ++cc) {
            Chunk& ch = chunks_[{cc, r}];
            if (ch.dirty) {
                if (hd && !spritesAsked) ensureHdSprites(), spritesAsked = true;
                compose(cc, r, ch);
            }
            if (ch.bmp.width() == 0) continue;
            const int tw = ch.bmp.width() / ch.tilePx, th = ch.bmp.height() / ch.tilePx;
            const Rect dst = tileRect(cc * kChunkTiles, r * kChunkTiles, tw, th);
            c.bitmap(ch.bmp, {0, 0, ch.bmp.width(), ch.bmp.height()}, dst, smooth);
        }
    c.nearest(false);
    const Rect origin = tileRect(0, 0, 1, 1);
    fun_->draw(c, float(origin.left), float(origin.top), float(px) / float(PF_TILE_PX));
    c.popView();
    if (fun_->busy() && !funTimer_ && host()) funTimer_ = host()->timer(16, [this] { funTimer_ = 0, invalidate(); });
    // Chunks far off screen are let go: a 128x128 map at full size is 64 MB of pixels (256 MB in Remastered art).
    if (chunks_.size() > (hd ? 24u : 96u)) {
        for (auto it = chunks_.begin(); it != chunks_.end();) {
            const auto [cc, r] = it->first;
            if (cc < c0 - 2 || cc > c1 + 2 || r < r0 - 2 || r > r1 + 2) it = chunks_.erase(it);
            else ++it;
        }
    }
    drawOverlays(c);
}

void MapView::paintOver(draw::Canvas& c) {
    if (app().main && !app().main->mapOnly()) paintIsland(c, *this);
}

void MapView::drawSelectionShape(draw::Canvas& c) {
    Editor* e = ed();
    const pfwin::TileRect& box = e->terrain_selection();
    if (box.empty()) return;
    if (e->TerrainSelectionIsRect()) return c.frame(tileRect(box.x, box.y, box.w, box.h), kWhite, 2, draw::LineStyle::Dash);
    // Round its real shape: shift and alt build regions that are not rectangles, and a box round an L lies about what
    // Fill will paint. The outline is the edges between a selected tile and an unselected one.
    const int px = cam_.tilePx();
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x) {
            if (!e->TerrainSelected(x, y)) continue;
            const Rect r = tileRect(x, y, 1, 1);
            if (!e->TerrainSelected(x, y - 1)) c.line(r.left, r.top, r.right, r.top, kWhite, 2);
            if (!e->TerrainSelected(x, y + 1)) c.line(r.left, r.bottom - 1, r.right, r.bottom - 1, kWhite, 2);
            if (!e->TerrainSelected(x - 1, y)) c.line(r.left, r.top, r.left, r.bottom, kWhite, 2);
            if (!e->TerrainSelected(x + 1, y)) c.line(r.right - 1, r.top, r.right - 1, r.bottom, kWhite, 2);
        }
    (void)px;
}

void MapView::drawBrush(draw::Canvas& c) {
    Editor* e = ed();
    const bool walkable = e->tool() == Tool::kWalkable;
    const int shape = e->brush_shape;
    const int size = shape == Editor::kShapeFill ? 1 : walkable ? e->MovementBrushSize() : e->brush_size;
    const bool corner = !walkable && size == PF_BRUSH_SIZE_CORNER && shape != Editor::kShapeFill;
    if (corner) {
        int cx = 0, cy = 0;
        if (!cornerAt(pointer_, cx, cy)) return;
        const Rect at = tileRect(cx, cy, 1, 1);
        const int arm = std::max(3, cam_.tilePx() / 4);
        return c.frame({at.left - arm, at.top - arm, at.left + arm, at.top + arm}, kWhite, 2);
    }
    if (!walkable && !e->BrushLinked() && shape != Editor::kShapeFill) return drawFootprint(c, e->BrushFootprint(hoverX_, hoverY_));
    if ((shape == PF_BRUSH_CIRCLE || shape == PF_BRUSH_SCATTER) && size > 1) {
        // A round brush gets a round outline: what is about to be painted should be what is drawn.
        std::vector<int> pts(size_t(size) * size_t(size) * 2);
        const int n = pf_brush_points(hoverX_, hoverY_, size, shape, 1.0f, nullptr, pts.data(), int(pts.size()));
        std::set<std::pair<int, int>> in;
        for (int i = 0; i < n; ++i) in.insert({pts[size_t(i) * 2], pts[size_t(i) * 2 + 1]});
        for (auto [x, y] : in) {
            const Rect r = tileRect(x, y, 1, 1);
            if (!in.count({x, y - 1})) c.line(r.left, r.top, r.right, r.top, kWhite, 2);
            if (!in.count({x, y + 1})) c.line(r.left, r.bottom - 1, r.right, r.bottom - 1, kWhite, 2);
            if (!in.count({x - 1, y})) c.line(r.left, r.top, r.left, r.bottom, kWhite, 2);
            if (!in.count({x + 1, y})) c.line(r.right - 1, r.top, r.right - 1, r.bottom, kWhite, 2);
        }
        return;
    }
    const int r = (size - 1) / 2;
    c.frame(tileRect(hoverX_ - r, hoverY_ - r, size, size), kWhite, 2, draw::LineStyle::Dash);
}

const MapView::Pathing& MapView::pathing() {
    if (!pathing_) pathing_ = std::make_unique<Pathing>();
    Pathing& p = *pathing_;
    if (doc_ && (p.doc != doc_ || p.revision != ed()->revision())) {
        p.doc = doc_, p.revision = ed()->revision();
        p.ground = pfe::groundMap(map());
        p.starts = pfe::startPoints(map());
        p.routes = pfe::rushRoutes(p.ground, p.starts);
    } else if (!doc_) {
        *pathing_ = Pathing{};
    }
    return p;
}

namespace {
// The islands' tints: the biggest is the first; they repeat past eight, which a map with that many is hardly helped by.
constexpr draw::Color kIslandTint[] = {draw::rgb(80, 210, 110), draw::rgb(80, 160, 255), draw::rgb(240, 180, 60), draw::rgb(220, 100, 220),
                                       draw::rgb(90, 220, 220), draw::rgb(250, 120, 90), draw::rgb(170, 140, 255), draw::rgb(200, 220, 90)};
}  // namespace

void MapView::drawPathing(draw::Canvas& c) {
    if (!showIslands && !showRoutes) return;
    const Pathing& p = pathing();
    const pfe::GroundMap& g = p.ground;
    if (g.width <= 0) return;
    if (showIslands) {
        // The islands by size, so the main ground keeps its colour however the map numbers it.
        std::vector<int> size(size_t(g.islands) + 1, 0), rank(size_t(g.islands) + 1, 0);
        for (int id : g.island) ++size[size_t(id)];
        std::vector<int> order;
        for (int i = 1; i <= g.islands; ++i) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return size[size_t(a)] > size[size_t(b)]; });
        for (size_t i = 0; i < order.size(); ++i) rank[size_t(order[i])] = int(i);
        int x0 = 0, y0 = 0, cols = 0, rows = 0;
        cam_.region(x0, y0, cols, rows);
        // A row at a time, a run of one island as one box.
        for (int y = y0; y < y0 + rows && y < g.height; ++y)
            for (int x = x0; x < x0 + cols && x < g.width;) {
                const int id = g.islandAt(x, y);
                int x1 = x + 1;
                while (x1 < x0 + cols && x1 < g.width && g.islandAt(x1, y) == id) ++x1;
                const Rect r = tileRect(x, y, x1 - x, 1);
                if (id > 0) c.fill(r, kIslandTint[size_t(rank[size_t(id)]) % std::size(kIslandTint)], 70);
                else c.fill(r, draw::rgb(0, 0, 0), 110);
                x = x1;
            }
    }
    if (!showRoutes) return;
    const int px = cam_.tilePx();
    for (size_t i = 0; i < p.routes.size(); ++i) {
        const pfe::Route& r = p.routes[i];
        if (!r.reachable || r.path.size() < 2) continue;
        // The tiles' middles, only where the walk turns.
        std::vector<draw::Point> pts;
        auto mid = [&](std::pair<int, int> t) {
            const Rect tr = tileRect(t.first, t.second, 1, 1);
            return draw::Point{(tr.left + tr.right) / 2, (tr.top + tr.bottom) / 2};
        };
        for (size_t k = 0; k < r.path.size(); ++k) {
            if (k > 0 && k + 1 < r.path.size()) {
                const auto a = r.path[k - 1], b = r.path[k], d = r.path[k + 1];
                if (b.first - a.first == d.first - b.first && b.second - a.second == d.second - b.second) continue;
            }
            pts.push_back(mid(r.path[k]));
        }
        const bool hot = int(i) == highlightRoute;
        const int w = std::max(2, px / 10) + (hot ? 2 : 0);
        c.polyline(pts.data(), int(pts.size()), draw::rgb(0, 0, 0), w + 2);
        c.polyline(pts.data(), int(pts.size()), hot ? kit::theme().accentBright : draw::rgb(255, 230, 120), w);
        // Its length at its middle, in tiles and the time a footman takes.
        const draw::Point at = mid(r.path[r.path.size() / 2]);
        const std::wstring label = format(pfe::tr(L"%d tiles, %.0f s"), r.steps, pfe::walkSeconds(r.steps));
        const int tw = c.measure(label) + kit::px(10), th = kit::px(20);
        const Rect box{at.x - tw / 2, at.y - th / 2, at.x - tw / 2 + tw, at.y - th / 2 + th};
        c.roundBox(box, draw::rgb(20, 20, 22), hot ? kit::theme().accentBright : draw::rgb(255, 230, 120), float(kit::px(4)));
        c.text(box, label, draw::rgb(240, 240, 240), draw::kCenter | draw::kMiddle);
    }
}

void MapView::drawOverlays(draw::Canvas& c) {
    Editor* e = ed();
    pf_map* m = map();
    drawPathing(c);
    drawExtras(c);  // map_view_extras.cpp
    drawTerrainExtras(c);  // terrain_overlays.cpp
    // The selected units.
    for (int index : e->selected()) {
        pf_unit u{};
        if (pf_map_unit(m, index, &u) != PF_OK) continue;
        int fw = 1, fh = 1;
        pf_map_unit_footprint(m, u.type, &fw, &fh);
        c.frame(tileRect(u.x, u.y, fw, fh), kWhite, 2);
    }
    drawSelectionShape(c);
    if (drag_ == Drag::Band && hoverX_ >= 0) {
        const int bx0 = std::min(anchorX_, hoverX_), by0 = std::min(anchorY_, hoverY_);
        const int bx1 = std::max(anchorX_, hoverX_), by1 = std::max(anchorY_, hoverY_);
        const Rect r = tileRect(bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1);
        c.fill(r, kit::theme().accent, 40);
        c.frame(r, kWhite, 1, draw::LineStyle::Dash);
    }
    // The unit itself, half seen, in the colours of the player it will belong to: a frame alone says where, not what,
    // and a misread palette cell or a fragment that held more than meant is only noticed after the click.
    auto ghost = [&](const Rect& r, int type, int owner) {
        // The art the map is drawn in: the Remastered sprite (the tileset's own) when the chunks are, scaled from the
        // tile size it was cut for and filtered, as the chunks are.
        int from = PF_TILE_PX;
        std::shared_ptr<draw::Bitmap> spr;
        if (composedTilePx_ != PF_TILE_PX) spr = unitSpriteHd(type, paletteOwner(type, owner), pf_map_tileset(map()), &from);
        if (!spr || spr->width() <= 0) spr = unitSprite(type, paletteOwner(type, owner)), from = PF_TILE_PX;
        if (!spr || spr->width() <= 0 || from <= 0) return;
        const int px = cam_.tilePx();
        const int w = spr->width() * px / from, h = spr->height() * px / from;
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        c.bitmap(*spr, {0, 0, spr->width(), spr->height()}, {cx - w / 2, cy - h / 2, cx - w / 2 + w, cy - h / 2 + h},
                 from != PF_TILE_PX || px < PF_TILE_PX, 150);
    };
    if (hoverX_ >= 0 && !midPan_.on) {
        if (e->pasting()) {
            const pfwin::TileRect frag = e->ClipboardBounds();
            const pf_clipboard* clip = e->clipboard();
            bool all = hoverX_ + frag.w <= pf_map_width(m) && hoverY_ + frag.h <= pf_map_height(m);
            for (int i = 0, n = pf_clipboard_unit_count(clip); i < n; ++i) {
                pf_unit u{};
                if (pf_clipboard_unit(clip, i, &u) != PF_OK) continue;
                int fw = 1, fh = 1;
                pf_map_unit_footprint(m, u.type, &fw, &fh);
                const bool ok = all && e->PasteWouldPlace(hoverX_ + u.x, hoverY_ + u.y, u.type);
                const Rect at = tileRect(hoverX_ + u.x, hoverY_ + u.y, fw, fh);
                ghost(at, u.type, u.owner);
                c.frame(at, ok ? kAllowed : kRefused, 1);
                all = all && ok;
            }
            const Rect r = tileRect(hoverX_, hoverY_, frag.w, frag.h);
            c.fill(r, all ? kAllowed : kRefused, 36);
            c.frame(r, all ? kAllowed : kRefused, 2);
        } else if (e->stamping()) {
            drawStamp(c);
        } else if (e->tool() == Tool::kPaint || e->tool() == Tool::kWalkable || (e->tool() == Tool::kShape && drag_ != Drag::Shape)) {
            drawBrush(c);
        } else if (e->tool() == Tool::kPlace) {
            int ox = 0, oy = 0, fw = 1, fh = 1;
            e->PlaceOrigin(hoverX_, hoverY_, e->placing_type, ox, oy);
            pf_map_unit_footprint(m, e->placing_type, &fw, &fh);
            const bool ok = e->PlacementRefusal(ox, oy, e->placing_type).empty();
            const Rect r = tileRect(ox, oy, fw, fh);
            ghost(r, e->placing_type, e->placing_owner);
            c.fill(r, ok ? kAllowed : kRefused, ok ? 24 : 60);
            c.frame(r, ok ? kAllowed : kRefused, 2);
        }
    }
    // A refused move: the units follow the pointer in red, and stay where the white frames are if the button comes up.
    if (drag_ == Drag::Move && (movePendingX_ || movePendingY_))
        for (int index : e->selected()) {
            pf_unit u{};
            if (pf_map_unit(m, index, &u) != PF_OK) continue;
            int fw = 1, fh = 1;
            pf_map_unit_footprint(m, u.type, &fw, &fh);
            const Rect at = tileRect(u.x + movePendingX_, u.y + movePendingY_, fw, fh);
            ghost(at, u.type, u.owner);
            c.frame(at, kRefused, 2);
        }
    drawShapeGhost(c);
    drawReach(c);
    drawLocations(c);
    if (resize_.on) drawResize(c);
    // The axes and the copies: with symmetry on, an edit also lands where the pointer is not.
    drawSymmetry(c);
    drawOverview(c);
    drawModMark(c);
}

// ------------------------------------------------------------------ input

void MapView::setHover(int tx, int ty) {
    if (tx == hoverX_ && ty == hoverY_) return;
    hoverX_ = tx, hoverY_ = ty;
    app().hoverChanged(tx, ty);
    invalidate();
}

bool MapView::mouse(const draw::MouseEvent& e) {
    if (!doc_) return false;
    using draw::MouseKind;
    // (after the event: a press takes the selection bar away, its end brings it back where the selection is then)
    if (e.kind == MouseKind::Down || e.kind == MouseKind::Up) app().later(selectionBarPlace);
    if (locateMouse(e)) return true;
    if (resizeStillOn() && resizeMouse(e)) return true;
    switch (e.kind) {
    case MouseKind::Wheel:
        return wheel(e);
    case MouseKind::Pinch:  // the zoom around the point between the fingers; Alt: the brush's size (VIEW-23)
        if (!(e.pinch > 0) || e.pinch == 1) return true;
        if ((e.mods & draw::kAlt) && brushPinch(e.pinch)) return true;
        inGame_ = false;
        cam_.zoomAt(e.pinch, e.pt.x, e.pt.y);
        cameraMoved();
        return true;
    case MouseKind::SmartZoom:  // macOS's double tap with two fingers: two times in, the next one back
        inGame_ = false;
        cam_.smartZoom(e.pt.x, e.pt.y);
        cameraMoved();
        return true;
    case MouseKind::Leave:
        if (drag_ == Drag::None) setHover(-1, -1);
        return true;
    case MouseKind::Down:
    case MouseKind::DoubleClick: {
        pointer_ = e.pt;
        rightConsumed_ = false;
        if (e.kind == MouseKind::DoubleClick && e.button == 0 && ed()->mode() == Mode::kUnit) {
            int tx = 0, ty = 0;
            if (tileAt(e.pt, tx, ty) && pf_map_unit_at(map(), tx, ty) >= 0) {
                app().run("unit.properties");
                return true;
            }
        }
        if (e.kind == MouseKind::DoubleClick && e.button == 0 && locationMode() && !(e.mods & (draw::kShift | draw::kCtrl | draw::kAlt))) {
            const auto doc = mapTriggers(*doc_);
            int tx = 0, ty = 0;
            if (const int id = doc && tileAt(e.pt, tx, ty) ? pfe::triggers::locationAt(*doc, tx, ty) : 0) {
                selectLocations(*doc_, {id});
                app().run("unit.properties");  // (Enter's command: the name)
                return true;
            }
        }
        // Only the middle button moves the map (StarDraft's tradeoff: the right button is for the menu).
        if (e.button == 2) {
            if (midPan_.on) return true;  // (a press goes on)
            stopGlide();
            midPan_ = {};
            midPan_.on = true;
            midPan_.drags = middleDragTest >= 0 ? middleDragTest == 1 : app().number("View/MiddleScrolls", 0) == 0;  // Drag map (the default), else Pan map
            midPan_.anchor = e.pt;
            midPan_.camX = cam_.x(), midPan_.camY = cam_.y();
            midPan_.last = SDL_GetTicks();
            host()->capture(*this, true);
            if (!midPan_.drags && !panTimer_) panTimer_ = host()->timer(15, [this] { panTick(); });
            return true;
        }
        if (midPan_.on) return true;  // another button while the middle one moves the map: nothing
        int tx = 0, ty = 0;
        if (!tileAt(e.pt, tx, ty)) return true;
        host()->capture(*this, true);
        press(e, tx, ty);
        return true;
    }
    case MouseKind::Move: {
        pointer_ = e.pt;
        if (midPan_.on) {
            // Drag map: the map point under the mouse stays under it. Pan map moves in panTick.
            if (midPan_.drags) {
                const double px = std::max(1, cam_.tilePx());
                cam_.setScroll(midPan_.camX - (e.pt.x - midPan_.anchor.x) / px, midPan_.camY - (e.pt.y - midPan_.anchor.y) / px);
                cameraMoved();
            }
            return true;
        }
        int tx = 0, ty = 0;
        const bool on = tileAt(e.pt, tx, ty);
        const bool moved = (on ? tx : -1) != hoverX_ || (on ? ty : -1) != hoverY_;
        setHover(on ? tx : -1, on ? ty : -1);
        Editor* ed_ = ed();
        switch (drag_) {
        case Drag::Stamp:
            if (on) stampMove(tx, ty);
            break;
        case Drag::Paint:
        case Drag::Spray:
        case Drag::Place:
            if (on) {
                // Shift straightens a stroke onto the anchor's row or column, whichever the pointer went further along.
                if (drag_ == Drag::Paint && (e.mods & draw::kShift) &&
                    (ed_->brush_shape == PF_BRUSH_SQUARE || ed_->brush_shape == PF_BRUSH_CIRCLE)) {
                    if (std::abs(tx - anchorX_) >= std::abs(ty - anchorY_)) ty = anchorY_;
                    else tx = anchorX_;
                }
                strokeAt(tx, ty);
            }
            break;
        case Drag::Shape:
            // Off the map too: a rectangle dragged past the edge is clipped, not stopped short.
        {
            double fx = 0, fy = 0;
            mapPoint(e.pt, fx, fy);
            const int nx = int(std::floor(fx)), ny = int(std::floor(fy));
            if (nx != shapeX_ || ny != shapeY_) shapeX_ = nx, shapeY_ = ny, invalidate();
            break;
        }
        case Drag::Location: locationMove(e.pt); break;
        case Drag::MoveTiles:
        case Drag::Measure:
            if (on) measureMove(tx, ty);  // terrain_overlays.cpp
            break;
        case Drag::Contour:
        case Drag::Lasso: {
            // A point each few pixels: enough for the shape, few enough to test every tile against.
            double fx = 0, fy = 0;
            mapPoint(e.pt, fx, fy);
            const double px = std::max(1, cam_.tilePx());
            if (lasso_.size() < 2 || std::hypot(fx - lasso_[lasso_.size() - 2], fy - lasso_.back()) * px >= 3) {
                lasso_.push_back(fx), lasso_.push_back(fy);
                invalidate();
            }
            break;
        }
        case Drag::Rect:
            if (on) {
                // From what was selected when the drag began, then this rectangle once.
                ed_->SetTerrainMask(rectBefore_);
                ed_->SelectTerrain(std::min(anchorX_, tx), std::min(anchorY_, ty), std::abs(tx - anchorX_) + 1, std::abs(ty - anchorY_) + 1,
                                   rectPick_);
                invalidate();
            }
            break;
        case Drag::Move:
            if (on && (tx != lastX_ || ty != lastY_)) {
                const int dx = tx - lastX_, dy = ty - lastY_;
                if (ed_->MoveSelectionBy(dx, dy, !moveTookCheckpoint_)) {
                    moveTookCheckpoint_ = true;
                    lastX_ = tx, lastY_ = ty;
                    movePendingX_ = movePendingY_ = 0;
                    moveRefusalSaid_.clear();
                    app().mapEdited();
                } else {
                    movePendingX_ = dx, movePendingY_ = dy;
                    if (!ed_->last_refusal.empty() && ed_->last_refusal != moveRefusalSaid_) {
                        moveRefusalSaid_ = ed_->last_refusal;
                        app().status(widen(ed_->last_refusal), 1);
                    }
                }
                invalidate();
            }
            break;
        default:
            if (moved) invalidate();
        }
        return true;
    }
    case MouseKind::Up:
        if (midPan_.on) {
            if (e.button != 2) {
                // The left button let go during the pan: its drag ends there, the pan goes on.
                if (e.button == 0 && drag_ != Drag::None) endDrag();
                return true;
            }
            midPan_.on = false;
            if (panTimer_) host()->cancelTimer(panTimer_), panTimer_ = 0;
            // A left drag from before the pan (a stroke, a move) goes on while its button is held.
            if (drag_ == Drag::None) host()->capture(*this, false);
            return true;
        }
        if (e.button == 1 && drag_ == Drag::None) {
            if (!rightConsumed_) showContextMenu(e.pt);
            rightConsumed_ = false;
            return true;
        }
        endDrag();
        return true;
    default:
        return false;
    }
}

void MapView::press(const draw::MouseEvent& e, int tx, int ty) {
    Editor* ed_ = ed();
    if (e.button == 0 && pickSymmetryCentre(e.pt)) {
        host()->capture(*this, false);
        return;
    }
    // An armed paste owns the next click, whatever tool is current. Right button cancels.
    if (ed_->pasting()) {
        host()->capture(*this, false);
        if (e.button == 1) {
            ed_->CancelPaste();
            rightConsumed_ = true;
            app().status(pfe::tr(L"Canceled the paste"));
        } else {
            const int carried = pf_clipboard_unit_count(ed_->clipboard());
            const int placed = ed_->PasteAt(tx, ty);
            if (placed < 0) app().status(widen(ed_->last_refusal), 1);
            else {
                // Units only land where they can stand; a silent paste of "3 units" that placed one is how a map
                // loses a base without anyone noticing.
                if (placed < carried) app().status(format(pfe::tr(L"Pasted %d of %d units, %d could not stand there"), placed, carried, carried - placed), 1);
                else if (carried > 0) app().status(format(pfe::tr(L"Pasted %ls"), plural(placed, L"unit", L"units").c_str()));
                else app().status(pfe::tr(L"Pasted the terrain"));
                app().mapEdited();
            }
        }
        invalidate();
        return;
    }
    if (ed_->stamping()) {
        if (e.button == 1) {
            host()->capture(*this, false);
            if (leaveActiveTool()) rightConsumed_ = true;
            return;
        }
        if (!(e.mods & draw::kCtrl)) return stampPress(tx, ty);
    }
    // The right button opens the context menu on button-up, so a right press that puts a tool down opens none.
    if (e.button == 1) {
        host()->capture(*this, false);
        if (leaveActiveTool()) rightConsumed_ = true;
        return;
    }
    if (ed_->mode() == Mode::kLocation) return locationPress(e, tx, ty);
    applyShade((e.mods & draw::kAlt) != 0);
    // Ctrl and the left button: the eyedropper.
    if (e.mods & draw::kCtrl) {
        host()->capture(*this, false);
        if (ed_->mode() == Mode::kTerrain) {
            if (ed_->PickBrush(tx, ty)) app().status(widen(ed_->BrushName()));
        } else if (ed_->mode() == Mode::kMovement) {
            ed_->PickMovement(tx, ty);
        } else if (ed_->PickUnitType(tx, ty) >= 0) {
            if (const char* n = pf_unit_name(ed_->placing_type)) app().status(widen(n));
        }
        app().editorChanged();
        invalidate();
        return;
    }
    anchorX_ = lastX_ = tx, anchorY_ = lastY_ = ty;
    setHover(tx, ty);
    // terrain_overlays.cpp: the polygon's corners, a drag of the selected tiles, the measure.
    if (polygonPress(e) || tileMovePress(e, tx, ty) || measurePress(e, tx, ty)) return;
    switch (ed_->tool()) {
    case Tool::kWalkable:
        drag_ = Drag::Paint;
        ed_->BeginStroke();
        if (ed_->PaintMovementAt(tx, ty)) app().mapStroke();
        break;
    case Tool::kPaint:
        // Shift over the bucket fills every tile of that terrain: a bulk edit with its own checkpoint.
        if (ed_->brush_shape == Editor::kShapeFill && (e.mods & draw::kShift) && !ed_->BrushIsCustom()) {
            host()->capture(*this, false);
            const int changed = ed_->FillTerrainEverywhere(tx, ty);
            app().status(changed > 0 ? format(pfe::tr(L"Filled %d tiles"), changed) : std::wstring(pfe::tr(L"Nothing changed")), changed == 0);
            if (changed > 0) app().mapEdited();
            return;
        }
        ed_->BeginStroke();
        if (ed_->brush_shape == PF_BRUSH_SCATTER) {
            drag_ = Drag::Spray;
            sprayStart_ = nowMs();
            ed_->SprayAt(tx, ty, 0);
            sprayTimer_ = host()->timer(pf_spray_tick_ms(), [this] { sprayTick(); });
        } else {
            drag_ = Drag::Paint;
            paintPointer(tx, ty);
        }
        app().mapStroke();
        break;
    case Tool::kShape:
    case Tool::kLasso:
    case Tool::kWand:
        shapePress(e, tx, ty);
        return;
    case Tool::kMeasure:
    case Tool::kLocation:
        return;
    case Tool::kRect:
        drag_ = Drag::Rect;
        rectPick_ = (e.mods & draw::kShift) ? Editor::Pick::kAdd : (e.mods & draw::kAlt) ? Editor::Pick::kSubtract : Editor::Pick::kReplace;
        rectBefore_ = ed_->TerrainMask();
        ed_->SelectTerrain(tx, ty, 1, 1, rectPick_);
        break;
    case Tool::kSelect: {
        const int under = stackPress(e, tx, ty);  // map_view_extras.cpp: the stack's top, or its next unit
        if (under == -2) return;
        const bool additive = (e.mods & draw::kShift) != 0;
        if (under >= 0) {
            pf_unit u{};
            if (pf_map_unit(map(), under, &u) == PF_OK) app().unitSound(u.type, PF_SOUND_SELECTED);
            // Dragging a selected unit moves the selection; the checkpoint waits for the first real move.
            if (additive) ed_->SelectAt(tx, ty, true);
            else if (!ed_->selected().count(under)) ed_->SelectOnly(under);
            drag_ = Drag::Move;
            moveTookCheckpoint_ = false;
            movePendingX_ = movePendingY_ = 0;
            moveRefusalSaid_.clear();
        } else {
            ed_->SelectAt(tx, ty, additive);
            drag_ = Drag::Band;
        }
        app().editorChanged();
        break;
    }
    case Tool::kPlace: {
        drag_ = Drag::Place;
        ed_->BeginPlacementRun();
        int ox = 0, oy = 0;
        ed_->PlaceOrigin(tx, ty, ed_->placing_type, ox, oy);
        if (ed_->PlaceUnit(ox, oy) >= 0) app().unitSound(ed_->placing_type, PF_SOUND_READY);
        app().mapEdited();
        break;
    }
    case Tool::kErase:
        drag_ = Drag::Paint;
        if (ed_->EraseAt(tx, ty)) app().mapEdited();
        break;
    }
    invalidate();
}

bool MapView::paintPointer(int tx, int ty) {
    Editor* e = ed();
    if (!e->BrushIsCorner()) return e->PaintAt(tx, ty);
    int cx = 0, cy = 0;
    return cornerAt(pointer_, cx, cy) && e->PaintCornerAt(cx, cy);
}

void MapView::strokeAt(int tx, int ty) {
    if (tx == lastX_ && ty == lastY_) return;
    lastX_ = tx, lastY_ = ty;
    Editor* e = ed();
    switch (e->tool()) {
    case Tool::kWalkable:
        if (e->PaintMovementAt(tx, ty)) app().mapStroke();
        break;
    case Tool::kPaint:
        if (drag_ != Drag::Spray) {  // (the spray's timer lays the puffs; moving re-aims it)
            paintPointer(tx, ty);
            app().mapStroke();
        }
        break;
    case Tool::kPlace: {
        // Silently, unlike the click that began the run: each sound cut off the one before it.
        int ox = 0, oy = 0;
        e->PlaceOrigin(tx, ty, e->placing_type, ox, oy);
        if (e->PlaceUnit(ox, oy) >= 0) app().mapEdited();
        break;
    }
    case Tool::kErase:
        if (e->EraseAt(tx, ty)) app().mapEdited();
        break;
    default:
        break;
    }
    invalidate();
}

void MapView::endDrag() {
    Editor* e = ed();
    if (sprayTimer_) host()->cancelTimer(sprayTimer_), sprayTimer_ = 0;
    const Drag d = std::exchange(drag_, Drag::None);
    if (host()) host()->capture(*this, false);
    if (!e) return;
    if (d == Drag::Place) {
        const int placed = e->EndPlacementRun(), refused = e->run_refused();
        // A click that was refused says why; a drag says how it went: forty reasons would be noise.
        if (placed == 0 && refused > 0)
            app().status(refused == 1 && !e->last_refusal.empty() ? widen(e->last_refusal)
                                                                    : format(pfe::tr(L"Placed no units: %d could not stand there"), refused),
                         1);
        else if (placed > 0 && refused > 0) app().status(format(pfe::tr(L"Placed %d units, %d could not stand there"), placed, refused), 1);
        else if (placed > 1) app().status(format(pfe::tr(L"Placed %d units"), placed));
        app().mapEdited();
    } else if (d == Drag::Stamp) {
        stampEnd();
    } else if (d == Drag::Paint || d == Drag::Spray) {
        if (e->tool() == Tool::kPaint || e->tool() == Tool::kWalkable) {
            const int stranded = e->EndStroke();
            if (stranded > 0) app().status(format(pfe::tr(L"Removed %ls: the new terrain could not hold them"), plural(stranded, L"unit", L"units").c_str()), 1);
            app().mapEdited();
        }
    } else if (d == Drag::Band) {
        const int bx0 = std::min(anchorX_, std::max(hoverX_, 0)), by0 = std::min(anchorY_, std::max(hoverY_, 0));
        const int bx1 = std::max(anchorX_, hoverX_), by1 = std::max(anchorY_, hoverY_);
        if (bx1 > bx0 || by1 > by0)
            e->SelectInRect({bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1}, host() && (host()->modifiers() & draw::kShift));
        app().editorChanged();
    } else if (d == Drag::Rect || d == Drag::Move) {
        if (d == Drag::Move) stackRelease(moveTookCheckpoint_);
        app().editorChanged();
    } else if (d == Drag::Shape || d == Drag::Lasso || d == Drag::Contour) {
        shapeRelease(d);
    } else if (d == Drag::MoveTiles) {
        tileMoveRelease();
    } else if (d == Drag::Measure) {
        measureRelease();
    } else if (d == Drag::Location) {
        locationRelease();
    }
    movePendingX_ = movePendingY_ = 0;
    invalidate();
}

void MapView::captureLost() {
    if (midPan_.on) {
        midPan_.on = false;
        if (panTimer_ && host()) host()->cancelTimer(panTimer_), panTimer_ = 0;
    }
    if (drag_ != Drag::None) endDrag();
}

void MapView::sprayTick() {
    sprayTimer_ = 0;
    if (drag_ != Drag::Spray || !ed()) return;
    if (hoverX_ >= 0) {
        if (ed()->BrushIsCorner()) paintPointer(hoverX_, hoverY_);
        else ed()->SprayAt(hoverX_, hoverY_, int(nowMs() - sprayStart_));
        app().mapStroke();
        invalidate();
    }
    sprayTimer_ = host()->timer(pf_spray_tick_ms(), [this] { sprayTick(); });
}

void MapView::panTick() {
    panTimer_ = 0;
    if (!midPan_.on || midPan_.drags || !doc_) return;
    const uint64_t now = SDL_GetTicks();
    double dt = (now - midPan_.last) / 1000.0;
    midPan_.last = now;
    // The first step after the map stood still is one frame's time at most, or the map jumps as the pan begins.
    if (!midPan_.moved) dt = std::min(dt, 1.0 / 60);
    midPan_.moved = cam_.middlePan(pointer_.x - midPan_.anchor.x, pointer_.y - midPan_.anchor.y, dt);
    if (midPan_.moved) cameraMoved();
    panTimer_ = host()->timer(15, [this] { panTick(); });
}

void MapView::setWaterAnimated(bool on) {
    waterOn_ = on;
    if (waterTimer_ && host()) host()->cancelTimer(waterTimer_), waterTimer_ = 0;
    if (on && host()) waterTimer_ = host()->timer(kWaterTickMs, [this] { waterTick(); });
    if (!on) {
        // The palette back where the artwork had it, or every later capture is a different sea.
        lastWaterPhase_ = 0;
        if (pf_tileset_art* a = app().art()) pf_tileset_art_set_water_phase(a, 0);
        redrawAll();
    }
}

void MapView::waterTick() {
    waterTimer_ = 0;
    if (!waterOn_) return;
    // (The Remastered water is a picture, not a palette cycle: nothing to compose again.)
    if (pf_tileset_art* a = app().art(); a && doc_ && composedTilePx_ == PF_TILE_PX) {
        const int cycle = pf_tileset_art_water_cycle();
        lastWaterPhase_ = cycle > 0 ? (lastWaterPhase_ + 1) % cycle : 0;
        pf_tileset_art_set_water_phase(a, lastWaterPhase_);
        // The map did not change, but its picture did. Only what is on screen is composed again.
        redrawAll();
    }
    if (host()) waterTimer_ = host()->timer(kWaterTickMs, [this] { waterTick(); });
}

namespace {
// The index of a UDTA field by name: the table describes the format, so it is the same answer forever.
int udtaField(const char* want) {
    for (int i = 0; i < pf_udta_field_count(); ++i)
        if (const char* n = pf_udta_field_name(i); n && std::string(n) == want) return i;
    return -1;
}
}  // namespace

void MapView::drawReach(draw::Canvas& c) {
    Editor* e = ed();
    if (!showReach || !e || e->selected().empty()) return;
    static const int kSight = udtaField("sight"), kRange = udtaField("attackRange");
    if (kSight < 0 || kRange < 0) return;
    // The map's own table where it carries one: a map that gives its towers more range should draw the range it gives.
    const bool fromMap = pf_map_has_unit_data(map()) != 0;
    auto field = [&](int which, int type) {
        return int(fromMap ? pf_map_unit_field(map(), which, type, 0) : pf_udta_default_field(which, type, 0));
    };
    const int px = cam_.tilePx();
    for (int index : e->selected()) {
        pf_unit u{};
        if (pf_map_unit(map(), index, &u) != PF_OK) continue;
        int fw = 1, fh = 1;
        pf_map_unit_footprint(map(), u.type, &fw, &fh);
        const Rect foot = tileRect(u.x, u.y, fw, fh);
        const float cx = (foot.left + foot.right) / 2.0f, cy = (foot.top + foot.bottom) / 2.0f;
        // The footprint counts: a 4x4 keep shoots further than its centre suggests.
        const float edge = std::max(fw, fh) * px / 2.0f;
        if (const int sight = field(kSight, u.type); sight > 0) {
            const float r = sight * px + edge;
            c.smoothArc({cx - r, cy - r}, 2 * r, 2 * r, 0, 360, draw::rgb(200, 200, 200), 1.0f);
        }
        if (const int range = field(kRange, u.type); range > 1) {
            const float r = range * px + edge;
            c.smoothArc({cx - r, cy - r}, 2 * r, 2 * r, 0, 360, kWhite, std::max(1.0f, px / 16.0f));
        }
    }
}

// The wheel and a trackpad's scroll on the map (StarDraft's mapWheel, VIEW-19, VIEW-21, VIEW-23):
//  - Alt: the brush one size up or down where there is one; on a tile with no brush its next or previous drawing.
//    Else nothing: Alt+wheel never zooms (Ctrl+Alt zooms, as Ctrl does).
//  - Ctrl, or a mouse wheel: the zoom at the mouse, 1.2 times a notch. A wheel's whole notches glide (Smooth zoom); a
//    smooth wheel's fractions and a trackpad's small steps are smooth already. Windows sends a touchpad's pinch as
//    Ctrl and fractions of a notch: 1.2 times each 4 of them, as gentle as a trackpad's.
//  - A trackpad's two-finger scroll (precise: only macOS tells it apart): the map moves with the fingers.
// A tilt wheel's sideways steps do nothing.
bool MapView::wheel(const draw::MouseEvent& e) {
    const bool ctrl = (e.mods & draw::kCtrl) != 0, alt = (e.mods & draw::kAlt) != 0;
    const bool precise = e.precise || e.exact;
    if (alt && !e.horizontal && e.wheel != 0) {
        const bool whole = !precise && e.wheel == std::trunc(e.wheel);
        altSteps_ = whole ? e.wheel : altSteps_ + e.wheel;
        bool took = false;
        while (std::fabs(altSteps_) >= 1) {
            const int dir = altSteps_ > 0 ? 1 : -1;
            altSteps_ -= float(dir);
            draw::MouseEvent step = e;
            step.wheel = float(dir);
            if (!ctrl && variationWheel(step)) took = true;  // terrain_overlays.cpp: no brush, a tile's drawing
            else if (brushStep(dir)) took = true;
        }
        if (took || !ctrl) return true;  // (the fractions before a whole step are the brush's too: the map stays)
    }
    if (alt && !ctrl) return true;
    if (ctrl || !precise) {
        if (e.horizontal || e.wheel == 0) return false;
        inGame_ = false;
        const bool fraction = e.wheel != std::trunc(e.wheel);
        syncMotion();
        if (precise || fraction)
            cam_.zoomAt(std::pow(pfe::MapCamera::kNotch, precise || (ctrl && fraction) ? e.wheel / 4 : e.wheel), e.pt.x, e.pt.y);
        else cam_.zoomGlide(std::pow(pfe::MapCamera::kNotch, e.wheel), e.pt.x, e.pt.y);
        cameraMoved();
        return true;
    }
    if (e.panX == 0 && e.panY == 0) return false;
    cam_.panBy(e.panX, e.panY);
    cameraMoved();
    return true;
}

// Alt+wheel and Alt+pinch: the brush one size up or down, in the modes that have one. False: there is none here.
bool MapView::brushStep(int dir) {
    Editor* e = ed();
    if (!e || (e->mode() != Mode::kTerrain && e->mode() != Mode::kMovement)) return false;
    const int size = e->StepBrushSize(dir);
    if (size < 0) return false;
    app().editorChanged();
    app().status(size == PF_BRUSH_SIZE_CORNER ? std::wstring(pfe::tr(L"Brush: one corner")) : format(pfe::tr(L"Brush: %d x %d"), size, size));
    return true;
}

// Alt+pinch: a step of the brush each time the fingers moved apart (or together) by 1.15 times. False: no brush, the
// pinch zooms.
bool MapView::brushPinch(float scale) {
    constexpr float kStep = 1.15f;
    Editor* e = ed();
    if (!e || (e->mode() != Mode::kTerrain && e->mode() != Mode::kMovement)) return false;
    brushPinch_ = std::clamp(brushPinch_ * scale, 1 / (kStep * kStep), kStep * kStep);
    for (; brushPinch_ >= kStep; brushPinch_ /= kStep) brushStep(1);
    for (; brushPinch_ <= 1 / kStep; brushPinch_ *= kStep) brushStep(-1);
    return true;
}

bool MapView::applyShade(bool altDown) {
    Editor* e = ed();
    if (!e || e->mode() != Mode::kTerrain || e->tool() != Tool::kPaint || e->shade_flipped == altDown) return false;
    e->shade_flipped = altDown;
    app().editorChanged();
    return true;
}

bool MapView::leaveActiveTool() {
    Editor* e = ed();
    if (!e) return false;
    if (leaveLocation() || cancelLocationDrag()) return true;
    if (resize_.on) {
        endResize();
        app().status(pfe::tr(L"Resize Map left. The map was not changed."));
        return true;
    }
    if (cancelShape()) return true;
    if (e->picking_symmetry_centre) {
        e->picking_symmetry_centre = false;
        app().status(pfe::tr(L"The symmetry center stays where it was"));
        invalidate();
        return true;
    }
    if (e->stamping()) {
        e->DisarmStamp();
        app().editorChanged();
        app().status(pfe::tr(L"Put the custom terrain down"));
        invalidate();
        return true;
    }
    if (e->LeavePlacement()) {
        app().editorChanged();
        app().status(pfe::tr(L"Stopped placing units"));
        invalidate();
        return true;
    }
    const Tool back = e->ToolAfterCancel();
    if (back == e->tool()) return false;
    e->SetTool(back);
    app().editorChanged();
    app().status(pfe::tr(L"Put the brush down"));
    invalidate();
    return true;
}

bool MapView::key(const draw::KeyEvent& k) {
    if (!doc_) return false;
    if (drag_ == Drag::Shape) invalidate();  // Shift's lock on a shape shows as the key goes down or up
    if (k.key == draw::Key::Space) {
        // Space held: the mode's pie palette (radial.cpp, VIEW-10); where there is none, and with Ctrl, the overview.
        if (k.down && !k.repeat && !(k.mods & (draw::kCtrl | draw::kAlt)) && drag_ == Drag::None && !midPan_.on && !overview_.on &&
            openHeldPalette(*this))
            return true;
        if (overviewKey(k)) return true;  // map_view_extras.cpp
        return !(k.mods & draw::kAlt);
    }
    if (!k.down) {
        if (!(k.mods & draw::kAlt)) applyShade(false);
        return false;
    }
    if (k.mods & draw::kAlt) applyShade(true);
    if (resizeStillOn() && resizeKey(k)) return true;
    if (polygonKey(k)) return true;  // terrain_overlays.cpp
    Editor* e = ed();
    if (e->pasting() && !(k.mods & (draw::kCtrl | draw::kAlt))) {
        bool turned = false;
        if (k.key == draw::Key('R')) turned = e->RotateClipboard(1);
        else if (k.key == draw::Key('F')) turned = e->FlipClipboard();
        else if (k.key == draw::Key('M')) turned = e->MirrorClipboard();
        else if (k.key == draw::Key::Escape) {
            e->CancelPaste();
            app().status(pfe::tr(L"Canceled the paste"));
            invalidate();
            return true;
        } else if (k.numberRow >= 1 && k.numberRow <= 8) {
            // The owner keys retarget what is about to be pasted, as they pick the player when placing.
            if (e->RetargetClipboard(k.numberRow - 1) >= 0) app().status(format(pfe::tr(L"Pasting for player %d"), k.numberRow));
            invalidate();
            return true;
        }
        if (turned) {
            const pfwin::TileRect f = e->ClipboardBounds();
            app().status(format(pfe::tr(L"Fragment: %d x %d"), f.w, f.h));
            invalidate();
            return true;
        }
    }
    if (k.key == draw::Key::Escape && escapeStroke()) return true;
    if (k.key == draw::Key::Escape) return leaveActiveTool();
    // The right-click menu from the keyboard, at the hovered tile (else the middle of the view).
    if (k.key == draw::Key::Menu || (k.key == draw::Key::F10 && (k.mods & draw::kShift) && !(k.mods & (draw::kCtrl | draw::kAlt)))) {
        draw::Point at{width() / 2, height() / 2};
        if (hoverX_ >= 0) {
            const Rect r = tileRect(hoverX_, hoverY_, 1, 1);
            at = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        }
        showContextMenu(at);
        return true;
    }
    if (k.mods & (draw::kCtrl | draw::kAlt)) return false;
    if (unitArrowKey(k) || locationArrowKey(k)) return true;
    double dx = 0, dy = 0;
    switch (k.key) {
    case draw::Key::Left: dx = -1; break;
    case draw::Key::Right: dx = 1; break;
    case draw::Key::Up: dy = -1; break;
    case draw::Key::Down: dy = 1; break;
    default: return false;
    }
    // 64 screen pixels a press, at once (VIEW-28).
    const double step = pfe::MapCamera::kArrowPx * (host() ? host()->scale() : 1.0);
    cam_.panBy(-dx * step, -dy * step);
    cameraMoved();
    return true;
}

draw::Cursor MapView::cursor(draw::Point pt) {
    if (midPan_.on) return draw::Cursor::SizeAll;
    if (draw::Cursor rc; resizeCursor(pt, rc)) return rc;
    Editor* e = ed();
    if (!e) return draw::Cursor::Arrow;
    if (e->mode() == Mode::kLocation && !locating_.on && !e->pasting()) return locationCursor(pt);
    // What a click does: Ctrl picks (an eyedropper), a tool aims at a tile (a cross), a selected unit moves.
    int tx = 0, ty = 0;
    const bool onMap = tileAt(pt, tx, ty);
    if (onMap && host() && (host()->modifiers() & draw::kCtrl) && !e->pasting() && drag_ == Drag::None) return draw::Cursor::Pick;
    if (e->tool() == Tool::kPaint && e->brush_shape == Editor::kShapeFill) return draw::Cursor::Fill;
    if (!onMap) return draw::Cursor::Arrow;
    if (locating_.on) return draw::Cursor::Cross;
    if (e->pasting() || e->stamping()) return draw::Cursor::Cross;
    switch (e->tool()) {
    case Tool::kSelect: {
        const int under = pf_map_unit_at(map(), tx, ty);
        return under >= 0 && e->selected().count(under) ? draw::Cursor::SizeAll : draw::Cursor::Arrow;
    }
    case Tool::kPaint:
    case Tool::kWalkable:
    case Tool::kRect:
    case Tool::kShape:
    case Tool::kLasso:
    case Tool::kWand:
    case Tool::kPlace:
    case Tool::kMeasure:
    case Tool::kLocation:
    case Tool::kErase: return draw::Cursor::Cross;
    }
    return draw::Cursor::Arrow;
}

void MapView::showContextMenu(draw::Point at) {
    Editor* e = ed();
    if (!e) return;
    if (!tileAt(at, menuX_, menuY_)) menuX_ = menuY_ = -1;
    if (e->mode() == Mode::kLocation) {
        // (on one that is not selected: that one first, as StarDraft's VIEW-12)
        const auto doc = mapTriggers(*doc_);
        const int id = doc && menuX_ >= 0 ? pfe::triggers::locationAt(*doc, menuX_, menuY_) : 0;
        if (!id) selectLocations(*doc_, {});
        else if (!selectedLocations(*doc_).count(id)) selectLocations(*doc_, {id});
        return contextMenu(*this, at, locationMenu(*doc_), pfe::tr(L"the map"));
    }
    std::vector<kit::MenuItem> items;
    auto add = [&](const char* id) { items.push_back(app().item(id)); };
    auto sep = [&] {
        kit::MenuItem s;
        s.separator = true;
        items.push_back(s);
    };
    if (e->mode() == Mode::kUnit && e->HasSelection()) {
        add("unit.properties");
        // Assign to Player as its submenu (the commands are edit.assign.<slot>, for the slots the game supports).
        kit::MenuItem assign;
        assign.label = pfe::tr(L"Assign to Player");
        for (int p = 0; p < PF_PLAYER_COUNT; ++p)
            if (app().commands.find("edit.assign." + std::to_string(p))) assign.sub.push_back(app().item("edit.assign." + std::to_string(p)));
        if (!assign.sub.empty()) items.push_back(std::move(assign));
        add("edit.activate");
        add("edit.deactivate");
        // Select Same Type, named after the unit it selects.
        pf_unit u{};
        if (pf_map_unit(map(), *e->selected().begin(), &u) == PF_OK)
            if (const char* n = pf_unit_name(u.type)) {
                kit::MenuItem same = app().item("edit.sameType");
                same.label = pfe::tr(L"Select every ") + widen(n);
                items.push_back(std::move(same));
            }
        sep();
    }
    if (!e->terrain_selection().empty()) {
        add("edit.fill");
        add("customTerrain.save");
        add("terrain.protect");
        add("terrain.unprotect");
        add("customTerrain.copyText");
        sep();
    }
    add("edit.cut");
    add("edit.copy");
    add("edit.paste");
    add("edit.duplicate");
    add("edit.delete");
    add("map.copyPosition");
    sep();
    add("edit.selectAll");
    add("edit.selectNone");
    sep();
    add("view.grid");
    add("view.display");
    add("view.fit");
    add("map.statistics");
    contextMenu(*this, at, std::move(items), e->HasSelection() ? pfe::tr(L"the selected units") : !e->terrain_selection().empty() ? pfe::tr(L"the selected terrain") : pfe::tr(L"the map"));
}

}  // namespace pfapp
