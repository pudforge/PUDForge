#include "map_view.h"
#include "floating_card.h"
#include "immersive.h"
#include "radial.h"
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

MapView::MapView() : view_(pf_view_create()), fun_(std::make_unique<EditEffects>()) {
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
    pf_view_free(view_);
}

Editor* MapView::ed() const { return doc_ ? doc_->ed.get() : nullptr; }
pf_map* MapView::map() const { return doc_ ? doc_->map : nullptr; }

void MapView::setDocument(Document* d) {
    if (doc_ == d && d) return;
    if (doc_) storeCamera();
    doc_ = d;
    chunks_.clear();
    drag_ = Drag::None;
    glide_.on = zoomGlide_.on = false;
    autoscroll_ = false;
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
    pf_view_set_map(view_, mapW_, mapH_);
    syncViewport();
    if (!d->placed) {
        // A map opens whole: the first thing anyone wants to know is what is on it.
        if (width() > 0 && pf_view_fit(view_, 1)) d->placed = true;
        storeCamera();
    } else {
        pf_view_set_zoom(view_, d->zoom);
        pf_view_set_scroll(view_, d->camX, d->camY);
        pf_view_clamp(view_);
    }
    lastRevision_ = d->ed->revision();
    invalidate();
}

void MapView::syncViewport() {
    const float s = host() ? host()->scale() : 1.0f;
    pf_view_set_viewport(view_, std::max(1, width()), std::max(1, height()), double(s));
}

void MapView::storeCamera() {
    if (!doc_) return;
    doc_->camX = pf_view_scroll_x(view_);
    doc_->camY = pf_view_scroll_y(view_);
    doc_->zoom = pf_view_zoom(view_);
}

void MapView::resized() {
    if (!doc_) return;
    const bool wasFitted = pf_view_fitted(view_) != 0;
    syncViewport();
    // A fit is a statement about the window: redone when the window changes, or the map floats in a corner.
    if (!doc_->placed || wasFitted) doc_->placed = pf_view_fit(view_, 1) != 0;
    pf_view_clamp(view_);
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
        pf_view_set_map(view_, mapW_, mapH_);
        pf_view_clamp(view_);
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

// ------------------------------------------------------------------ camera

void MapView::fit() {
    if (!doc_) return;
    syncViewport();
    glideOp([](pf_view* v) { pf_view_fit(v, 0); });
}

void MapView::zoomStep(int dir) {
    if (!doc_) return;
    zoomAt(dir, width() / 2, height() / 2);
}

void MapView::zoomTo(int percent) {
    if (!doc_) return;
    const int w = width(), h = height();
    glideOp([percent, w, h](pf_view* v) { pf_view_zoom_about(v, percent, w / 2, h / 2); });
}

void MapView::centreOn(int tx, int ty, bool glide) {
    if (!doc_) return;
    if (!glide) {
        stopGlide();
        pf_view_centre_on(view_, tx, ty);
        storeCamera();
        invalidate();
        return;
    }
    glideOp([tx, ty](pf_view* v) { pf_view_centre_on(v, tx, ty); });
}

void MapView::fitRect(int x, int y, int w, int h) {
    if (!doc_) return;
    glideOp([x, y, w, h](pf_view* v) { pf_view_fit_rect(v, x, y, w, h); });
}

// ------------------------------------------------------------------ the glides

bool MapView::smoothZoom() const { return !app().settingsOff && app().number("View/SmoothZoom", 1) != 0; }
bool MapView::smoothPan() const { return !app().settingsOff && app().number("View/SmoothPan", 1) != 0; }

namespace {
// The camera of a view: its zoom and the map point in its middle.
void camOf(const pf_view* v, int w, int h, double& zoom, double& cx, double& cy) {
    const double px = std::max(1, pf_view_tile_px(v));
    zoom = pf_view_zoom(v);
    cx = pf_view_scroll_x(v) + w / 2.0 / px;
    cy = pf_view_scroll_y(v) + h / 2.0 / px;
}
}  // namespace

MapView::Cam MapView::camNow() const {
    Cam c;
    camOf(view_, width(), height(), c.zoom, c.cx, c.cy);
    return c;
}

void MapView::camSet(double zoom, double cx, double cy) {
    pf_view_set_glide_zoom(view_, int(std::lround(zoom)));
    const double px = std::max(1, pf_view_tile_px(view_));
    pf_view_set_scroll(view_, cx - width() / 2.0 / px, cy - height() / 2.0 / px);
    pf_view_clamp(view_);
}

void MapView::stopGlide() {
    glide_.on = zoomGlide_.on = false;
    glide_.land = nullptr;
}

void MapView::glideOp(const std::function<void(pf_view*)>& op) {
    if (!doc_) return;
    zoomGlide_.on = false;
    // Where the op lands, found on a scratch view of the same map and window, from where the view is now (or is going).
    pf_view* s = pf_view_create();
    if (!s) return;
    const float scale = host() ? host()->scale() : 1.0f;
    pf_view_set_map(s, mapW_, mapH_);
    pf_view_set_viewport(s, std::max(1, width()), std::max(1, height()), double(scale));
    pf_view_set_glide_zoom(s, pf_view_zoom(view_));
    pf_view_set_scroll(s, pf_view_scroll_x(view_), pf_view_scroll_y(view_));
    op(s);
    Cam to;
    camOf(s, width(), height(), to.zoom, to.cx, to.cy);
    pf_view_free(s);
    glideTo(to, [this, op] { op(view_); });
}

void MapView::glideTo(Cam to, std::function<void()> land, double seconds) {
    if (!doc_) return;
    zoomGlide_.on = false;
    if (!smoothPan() || !host()) {
        glide_.on = false;
        if (land) land();
        else camSet(to.zoom, to.cx, to.cy);
        storeCamera();
        app().viewChanged();
        invalidate();
        return;
    }
    glide_.on = true;
    glide_.from = camNow();
    glide_.to = to;
    glide_.t = 0;
    glide_.seconds = seconds;
    glide_.last = SDL_GetTicks();
    glide_.land = std::move(land);
    glide_.zoomWas = pf_view_zoom(view_), glide_.sxWas = pf_view_scroll_x(view_), glide_.syWas = pf_view_scroll_y(view_);
    if (!glideTimer_) glideTimer_ = host()->timer(15, [this] { glideTick(); });
}

void MapView::panBy(double dx, double dy) {
    if (!doc_) return;
    zoomGlide_.on = false;
    if (!smoothPan() || !host()) {
        glide_.on = false;
        pf_view_set_scroll(view_, pf_view_scroll_x(view_) + dx, pf_view_scroll_y(view_) + dy);
        pf_view_clamp(view_);
        storeCamera();
        app().viewChanged();
        invalidate();
        return;
    }
    // A step while the last still glides goes on from its goal, so three presses go three steps.
    Cam to = glide_.on ? glide_.to : camNow();
    to.cx += dx, to.cy += dy;
    // The goal kept inside the map, or the glide would spend its time going nowhere at the edge.
    const double px = std::max(1.0, double(PF_TILE_PX) * to.zoom / 100.0 * (host() ? host()->scale() : 1.0));
    const double hw = width() / 2.0 / px, hh = height() / 2.0 / px;
    to.cx = mapW_ <= 2 * hw ? to.cx : std::clamp(to.cx, hw, mapW_ - hw);
    to.cy = mapH_ <= 2 * hh ? to.cy : std::clamp(to.cy, hh, mapH_ - hh);
    glideTo(to, nullptr, 0.14);
}

void MapView::zoomAt(int dir, int px, int py) {
    if (!doc_) return;
    if (!smoothZoom() || !host()) {
        stopGlide();
        pf_view_zoom_step(view_, dir, px, py);
        storeCamera();
        app().viewChanged();
        invalidate();
        return;
    }
    glide_.on = false;  // (the wheel during a jump: the zoom goes on from where the view is)
    const double tpx = std::max(1, pf_view_tile_px(view_));
    if (!zoomGlide_.on) zoomGlide_.zoom = pf_view_zoom(view_), zoomGlide_.goal = pf_view_zoom(view_);
    zoomGlide_.goal = pf_zoom_step(zoomGlide_.goal, dir);
    zoomGlide_.ax = px, zoomGlide_.ay = py;
    zoomGlide_.mx = pf_view_scroll_x(view_) + px / tpx;
    zoomGlide_.my = pf_view_scroll_y(view_) + py / tpx;
    if (!zoomGlide_.on) zoomGlide_.last = SDL_GetTicks();
    zoomGlide_.on = true;
    zoomGlide_.zoomWas = pf_view_zoom(view_), zoomGlide_.sxWas = pf_view_scroll_x(view_), zoomGlide_.syWas = pf_view_scroll_y(view_);
    if (!glideTimer_) glideTimer_ = host()->timer(15, [this] { glideTick(); });
}

void MapView::glideTick() {
    glideTimer_ = 0;
    if (!doc_) return stopGlide();
    const uint64_t now = SDL_GetTicks();
    auto moved = [this](int zoom, double sx, double sy) {
        return pf_view_zoom(view_) != zoom || pf_view_scroll_x(view_) != sx || pf_view_scroll_y(view_) != sy;
    };
    if (zoomGlide_.on) {
        ZoomGlide& g = zoomGlide_;
        if (moved(g.zoomWas, g.sxWas, g.syWas)) g.on = false;  // (something else moved the view: it stays there)
        else {
            const double dt = std::clamp((now - g.last) / 1000.0, 0.0, 0.1);
            g.last = now;
            const double gap = std::log(g.goal / g.zoom);
            g.zoom *= std::exp(gap * (1 - std::exp(-dt / 0.035)));
            const bool there = std::fabs(std::log(g.goal / g.zoom)) < 0.015;
            if (there) pf_view_set_zoom(view_, g.goal);
            else pf_view_set_glide_zoom(view_, int(std::lround(g.zoom)));
            const double px = std::max(1, pf_view_tile_px(view_));
            pf_view_set_scroll(view_, g.mx - g.ax / px, g.my - g.ay / px);
            pf_view_clamp(view_);
            g.on = !there;
            g.zoomWas = pf_view_zoom(view_), g.sxWas = pf_view_scroll_x(view_), g.syWas = pf_view_scroll_y(view_);
        }
    }
    if (glide_.on) {
        Glide& g = glide_;
        if (moved(g.zoomWas, g.sxWas, g.syWas)) g.on = false;
        else {
            const double dt = std::clamp((now - g.last) / 1000.0, 0.0, 0.1);
            g.last = now;
            g.t = std::min(1.0, g.t + dt / g.seconds);
            if (g.t >= 1) {
                g.on = false;
                if (g.land) g.land();
                else camSet(g.to.zoom, g.to.cx, g.to.cy);
                g.land = nullptr;
            } else {
                const double e = 1 - std::pow(1 - g.t, 3.0);
                const double z = g.from.zoom * std::pow(g.to.zoom / g.from.zoom, e);
                // With two zooms, the middle moves as far as the zoom has gone (a zoom about one point); else on a line.
                double part = e;
                if (std::fabs(std::log(g.to.zoom / g.from.zoom)) > 0.01) part = (1 / g.from.zoom - 1 / z) / (1 / g.from.zoom - 1 / g.to.zoom);
                camSet(z, g.from.cx + (g.to.cx - g.from.cx) * part, g.from.cy + (g.to.cy - g.from.cy) * part);
            }
            g.zoomWas = pf_view_zoom(view_), g.sxWas = pf_view_scroll_x(view_), g.syWas = pf_view_scroll_y(view_);
        }
    }
    storeCamera();
    if (hoverX_ >= 0) {
        int tx = 0, ty = 0;
        const bool on = tileAt(pointer_, tx, ty);
        setHover(on ? tx : -1, on ? ty : -1);
    }
    app().viewChanged();
    invalidate();
    if ((glide_.on || zoomGlide_.on) && host()) glideTimer_ = host()->timer(15, [this] { glideTick(); });
}

int MapView::zoomPercent() const { return doc_ ? pf_view_zoom(view_) : 100; }

MapView::Viewport MapView::viewport() const {
    if (!doc_) return {};
    const double px = std::max(1, pf_view_tile_px(view_));
    return {pf_view_scroll_x(view_), pf_view_scroll_y(view_), width() / px, height() / px};
}

bool MapView::tileAt(draw::Point p, int& tx, int& ty) const {
    const draw::Point o = centring();
    return doc_ && pf_view_tile_at(view_, p.x - o.x, p.y - o.y, &tx, &ty) != 0;
}

bool MapView::cornerAt(draw::Point p, int& cx, int& cy) const {
    if (!doc_) return false;
    const double px = std::max(1, pf_view_tile_px(view_));
    // Rounded from the pointer's pixels: which of a tile's four corners was meant is the whole question.
    const draw::Point o = centring();
    cx = int(std::lround(pf_view_scroll_x(view_) + (p.x - o.x) / px));
    cy = int(std::lround(pf_view_scroll_y(view_) + (p.y - o.y) / px));
    return cx >= 0 && cy >= 0 && cx <= pf_map_width(map()) && cy <= pf_map_height(map());
}

draw::Point MapView::centring() const {
    // The core keeps a map smaller than the window at its top left corner; here it sits in the middle, where the eye
    // looks for it.
    if (!doc_) return {};
    const int px = pf_view_tile_px(view_);
    return {std::max(0, (width() - pf_map_width(map()) * px) / 2), std::max(0, (height() - pf_map_height(map()) * px) / 2)};
}

Rect MapView::tileRect(int tx, int ty, int w, int h) const {
    const int px = pf_view_tile_px(view_);
    int ox = 0, oy = 0;
    pf_view_origin(view_, 0, 0, &ox, &oy);
    const draw::Point c = centring();
    ox += c.x, oy += c.y;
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
    if (!app().data.hdReady() || pf_view_tile_px(view_) <= PF_TILE_PX) return PF_TILE_PX;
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
    const int px = pf_view_tile_px(view_);
    int x0 = 0, y0 = 0, cols = 0, rows = 0;
    pf_view_region(view_, &x0, &y0, &cols, &rows);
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

void MapView::drawSelectionShape(draw::Canvas& c) {
    Editor* e = ed();
    const pfwin::TileRect& box = e->terrain_selection();
    if (box.empty()) return;
    if (e->TerrainSelectionIsRect()) return c.frame(tileRect(box.x, box.y, box.w, box.h), kWhite, 2, draw::LineStyle::Dash);
    // Round its real shape: shift and alt build regions that are not rectangles, and a box round an L lies about what
    // Fill will paint. The outline is the edges between a selected tile and an unselected one.
    const int px = pf_view_tile_px(view_);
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
        const int arm = std::max(3, pf_view_tile_px(view_) / 4);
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
        pf_view_region(view_, &x0, &y0, &cols, &rows);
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
    const int px = pf_view_tile_px(view_);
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
        const int px = pf_view_tile_px(view_);
        const int w = spr->width() * px / from, h = spr->height() * px / from;
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        c.bitmap(*spr, {0, 0, spr->width(), spr->height()}, {cx - w / 2, cy - h / 2, cx - w / 2 + w, cy - h / 2 + h},
                 from != PF_TILE_PX || px < PF_TILE_PX, 150);
    };
    if (hoverX_ >= 0 && drag_ != Drag::Pan) {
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
    if (resizeStillOn() && resizeMouse(e)) return true;
    switch (e.kind) {
    case MouseKind::Wheel:
        wheel(e);
        return true;
    case MouseKind::Pinch: {
        pinchCarry_ *= e.pinch;
        if (pinchCarry_ > 1.12f || pinchCarry_ < 0.89f) {
            stopGlide();
            pf_view_zoom_step(view_, pinchCarry_ > 1 ? 1 : -1, e.pt.x, e.pt.y);
            pinchCarry_ = 1;
            storeCamera();
            app().viewChanged();
            invalidate();
        }
        return true;
    }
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
        if (spaceDown_) terrainRingSpaceUsed();  // radial.cpp: that Space was the hand, not a tap
        // The middle button pans, and so does the left with Space held (the drawing programs' hand).
        if (e.button == 2 || (e.button == 0 && spaceDown_)) {
            stopGlide();
            // View > Map Motion > Middle Button Scrolls: the map moves toward the pointer while the button is held,
            // faster the further it goes from where it was pressed (the Win32 client's pan).
            if (e.button == 2 && app().number("View/MiddleScrolls", 0)) {
                autoscroll_ = true;
                pressAt_ = e.pt;
                autoscrollLast_ = SDL_GetTicks();
                host()->capture(*this, true);
                if (!panTimer_) panTimer_ = host()->timer(15, [this] { panTick(); });
                return true;
            }
            drag_ = Drag::Pan;
            pressAt_ = e.pt;
            panCamX_ = pf_view_scroll_x(view_), panCamY_ = pf_view_scroll_y(view_);
            host()->capture(*this, true);
            return true;
        }
        int tx = 0, ty = 0;
        if (!tileAt(e.pt, tx, ty)) return true;
        host()->capture(*this, true);
        press(e, tx, ty);
        return true;
    }
    case MouseKind::Move: {
        pointer_ = e.pt;
        if (drag_ == Drag::Pan) {
            // Grab and drag: the tile under the pointer stays under it.
            const double px = std::max(1, pf_view_tile_px(view_));
            pf_view_set_scroll(view_, panCamX_ - (e.pt.x - pressAt_.x) / px, panCamY_ - (e.pt.y - pressAt_.y) / px);
            pf_view_clamp(view_);
            storeCamera();
            app().viewChanged();
            invalidate();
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
        case Drag::MoveTiles:
        case Drag::Measure:
            if (on) measureMove(tx, ty);  // terrain_overlays.cpp
            break;
        case Drag::Contour:
        case Drag::Lasso: {
            // A point each few pixels: enough for the shape, few enough to test every tile against.
            double fx = 0, fy = 0;
            mapPoint(e.pt, fx, fy);
            const double px = std::max(1, pf_view_tile_px(view_));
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
        if (autoscroll_ && e.button == 2) {
            autoscroll_ = false;
            if (panTimer_) host()->cancelTimer(panTimer_), panTimer_ = 0;
            host()->capture(*this, false);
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
            app().status(pfe::tr(L"Cancelled the paste"));
        } else {
            const int carried = pf_clipboard_unit_count(ed_->clipboard());
            const int placed = ed_->PasteAt(tx, ty);
            if (placed < 0) app().status(widen(ed_->last_refusal), 1);
            else {
                // Units only land where they can stand; a silent paste of "3 units" that placed one is how a map
                // loses a base without anyone noticing.
                if (placed < carried) app().status(format(pfe::tr(L"Pasted %d of %d units; %d could not stand there"), placed, carried, carried - placed), 1);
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
        else if (placed > 0 && refused > 0) app().status(format(pfe::tr(L"Placed %d units; %d could not stand there"), placed, refused), 1);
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
    }
    movePendingX_ = movePendingY_ = 0;
    invalidate();
}

void MapView::captureLost() {
    if (autoscroll_) {
        autoscroll_ = false;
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
    if (!autoscroll_ || !doc_) return;
    const uint64_t now = SDL_GetTicks();
    const double dt = std::clamp((now - autoscrollLast_) / 1000.0, 0.0, 0.1);
    autoscrollLast_ = now;
    // A dead zone round the press, then four screen pixels a second for each pixel further out.
    const double dx = pointer_.x - pressAt_.x, dy = pointer_.y - pressAt_.y;
    const double d = std::hypot(dx, dy), dead = kit::px(8);
    if (d > dead) {
        const double px = std::max(1, pf_view_tile_px(view_));
        const double speed = (d - dead) * 4 * dt / px / d;
        pf_view_set_scroll(view_, pf_view_scroll_x(view_) + dx * speed, pf_view_scroll_y(view_) + dy * speed);
        pf_view_clamp(view_);
        storeCamera();
        app().viewChanged();
        invalidate();
    }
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
    const int px = pf_view_tile_px(view_);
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

void MapView::wheel(const draw::MouseEvent& e) {
    Editor* ed_ = ed();
    if (variationWheel(e)) return;  // terrain_overlays.cpp: Alt on a tile with no brush steps its drawing
    // Alt sizes the brush, wherever there is one.
    if ((e.mods & draw::kAlt) && (ed_->mode() == Mode::kTerrain || ed_->mode() == Mode::kMovement)) {
        const int size = ed_->StepBrushSize(e.wheel > 0 ? 1 : -1);
        if (size >= 0) {
            app().editorChanged();
            app().status(size == PF_BRUSH_SIZE_CORNER ? std::wstring(pfe::tr(L"Brush: one corner")) : format(pfe::tr(L"Brush: %d x %d"), size, size));
        }
        return;
    }
    // View > Map Motion > Wheel Zooms: the plain wheel zooms (StarDraft's), Shift+wheel still scrolls. A trackpad's
    // two-finger scroll moves the map whichever way it is set.
    const bool notch = !(e.precise || e.exact);
    const bool wheelZooms = notch && !e.horizontal && !(e.mods & draw::kShift) && app().number("View/WheelZooms", 0) != 0;
    if ((e.mods & draw::kCtrl) || wheelZooms) {
        zoomAt(e.wheel > 0 ? 1 : -1, e.pt.x, e.pt.y);
    } else {
        const double px = std::max(1, pf_view_tile_px(view_));
        double dx = 0, dy = 0;
        if (!notch) dx = -e.panX / px, dy = -e.panY / px;
        else if (e.horizontal || (e.mods & draw::kShift)) dx = -e.wheel * 3 * 32 / px;
        else dy = -e.wheel * 3 * 32 / px;
        if (notch) {
            panBy(dx, dy);
            return;
        }
        stopGlide();
        pf_view_set_scroll(view_, pf_view_scroll_x(view_) + dx, pf_view_scroll_y(view_) + dy);
        pf_view_clamp(view_);
    }
    storeCamera();
    // The wheel moved the map under a pointer that did not move: the hovered tile is a different one.
    int tx = 0, ty = 0;
    const bool on = tileAt(e.pt, tx, ty);
    setHover(on ? tx : -1, on ? ty : -1);
    app().viewChanged();
    invalidate();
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
    if (resize_.on) {
        endResize();
        app().status(pfe::tr(L"Resize Map left. The map was not changed."));
        return true;
    }
    if (cancelShape()) return true;
    if (e->picking_symmetry_centre) {
        e->picking_symmetry_centre = false;
        app().status(pfe::tr(L"The symmetry centre stays where it was"));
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
    if (overviewKey(k)) return true;         // map_view_extras.cpp: Ctrl+Space held
    if (k.key == draw::Key::Space) {
        if (k.down != spaceDown_) spaceDown_ = k.down;
        terrainRingSpace(k);  // radial.cpp: a tap opens the terrain ring, a hold is the hand
        return !k.down || !(k.mods & (draw::kCtrl | draw::kAlt));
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
            app().status(pfe::tr(L"Cancelled the paste"));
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
    if (unitArrowKey(k)) return true;
    double dx = 0, dy = 0;
    switch (k.key) {
    case draw::Key::Left: dx = -1; break;
    case draw::Key::Right: dx = 1; break;
    case draw::Key::Up: dy = -1; break;
    case draw::Key::Down: dy = 1; break;
    default: return false;
    }
    const double step = (k.mods & draw::kShift) ? 8 : 1;
    panBy(dx * step, dy * step);
    return true;
}

draw::Cursor MapView::cursor(draw::Point pt) {
    if (drag_ == Drag::Pan || spaceDown_ || autoscroll_) return draw::Cursor::SizeAll;
    if (draw::Cursor rc; resizeCursor(pt, rc)) return rc;
    Editor* e = ed();
    if (!e) return draw::Cursor::Arrow;
    // What a click does: Ctrl picks (an eyedropper), a tool aims at a tile (a cross), a selected unit moves.
    int tx = 0, ty = 0;
    const bool onMap = tileAt(pt, tx, ty);
    if (onMap && host() && (host()->modifiers() & draw::kCtrl) && !e->pasting() && drag_ == Drag::None) return draw::Cursor::Pick;
    if (e->tool() == Tool::kPaint && e->brush_shape == Editor::kShapeFill) return draw::Cursor::Fill;
    if (!onMap) return draw::Cursor::Arrow;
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
    case Tool::kErase: return draw::Cursor::Cross;
    }
    return draw::Cursor::Arrow;
}

void MapView::showContextMenu(draw::Point at) {
    Editor* e = ed();
    if (!e) return;
    if (!tileAt(at, menuX_, menuY_)) menuX_ = menuY_ = -1;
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
                same.label = pfe::tr(L"Select Every ") + widen(n);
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
