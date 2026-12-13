#include "map_camera.h"

#include <algorithm>
#include <cmath>

namespace pfe {
namespace {
constexpr double kTile = 32;  // the game's pixels a tile (PF_TILE_PX)
}  // namespace

void MapCamera::setMap(int w, int h) {
    mapW_ = std::max(0, w), mapH_ = std::max(0, h);
    clamp();
}

void MapCamera::setViewport(int w, int h, double dpr) {
    viewW_ = std::max(0, w), viewH_ = std::max(0, h);
    dpr_ = dpr > 0 ? dpr : 1;
    clamp();
}

void MapCamera::setExtraBox(double x0, double y0, double x1, double y1) {
    box_ = true, bx0_ = x0, by0_ = y0, bx1_ = x1, by1_ = y1;
}

int MapCamera::tilePxAt(double zoom) const { return std::max(1, int(std::lround(kTile * zoom * dpr_))); }

int MapCamera::zoomPercent() const { return int(std::lround(zoom_ * 100)); }

void MapCamera::mapPoint(double px, double py, double& fx, double& fy) const {
    const double t = tilePx();
    fx = x_ + px / t, fy = y_ + py / t;
}

bool MapCamera::tileAt(double px, double py, int& tx, int& ty) const {
    double fx = 0, fy = 0;
    mapPoint(px, py, fx, fy);
    tx = int(std::floor(fx)), ty = int(std::floor(fy));
    return tx >= 0 && ty >= 0 && tx < mapW_ && ty < mapH_;
}

bool MapCamera::cornerAt(double px, double py, int& cx, int& cy) const {
    // Rounded where tileAt floors: the corner meant is the nearest grid crossing.
    double fx = 0, fy = 0;
    mapPoint(px, py, fx, fy);
    cx = int(std::lround(fx)), cy = int(std::lround(fy));
    return cx >= 0 && cy >= 0 && cx <= mapW_ && cy <= mapH_;
}

void MapCamera::region(int& x0, int& y0, int& cols, int& rows) const {
    const double t = tilePx();
    x0 = std::clamp(int(std::floor(x_)), 0, mapW_);
    y0 = std::clamp(int(std::floor(y_)), 0, mapH_);
    const int x1 = std::clamp(int(std::ceil(x_ + viewW_ / t)), 0, mapW_);
    const int y1 = std::clamp(int(std::ceil(y_ + viewH_ / t)), 0, mapH_);
    cols = std::max(0, x1 - x0), rows = std::max(0, y1 - y0);
}

void MapCamera::origin(int& ox, int& oy) const {
    // Whole pixels: the scroll is fractional, and a map a fraction of a pixel off its own grid softens every edge.
    const double t = tilePx();
    ox = int(std::lround(-x_ * t)), oy = int(std::lround(-y_ * t));
}

double MapCamera::centreX() const { return x_ + viewW_ / 2.0 / tilePx(); }
double MapCamera::centreY() const { return y_ + viewH_ / 2.0 / tilePx(); }

void MapCamera::box(double& lx, double& ly, double& hx, double& hy) const {
    lx = 0, ly = 0, hx = mapW_, hy = mapH_;
    if (box_) lx = std::min(lx, bx0_), ly = std::min(ly, by0_), hx = std::max(hx, bx1_), hy = std::max(hy, by1_);
}

void MapCamera::clamp() {
    if (viewW_ <= 0 || viewH_ <= 0 || mapW_ <= 0 || mapH_ <= 0) return;
    const double t = tilePx(), vw = viewW_ / t, vh = viewH_ / t;
    double lx, ly, hx, hy;
    box(lx, ly, hx, hy);
    auto axis = [](double& cam, double view, double lo, double hi) {
        if (hi - lo < view) {  // all of it fits: its middle stays inside the view
            cam = std::clamp(cam, (lo + hi) / 2 - view, (lo + hi) / 2);
            return;
        }
        cam = std::clamp(cam, lo - view / 2, hi - view / 2);  // at most half a view past each edge
    };
    axis(x_, vw, lx, hx);
    axis(y_, vh, ly, hy);
}

void MapCamera::setZoom(double zoom) {
    stopGlides();
    zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
    fitted_ = false;
    clamp();
}

void MapCamera::setScroll(double x, double y) {
    stopGlides();
    x_ = x, y_ = y;
    fitted_ = false;
    clamp();
}

void MapCamera::setView(double zoom, double cx, double cy) {
    stopGlides();
    zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
    const double t = tilePx();
    x_ = cx - viewW_ / 2.0 / t, y_ = cy - viewH_ / 2.0 / t;
    fitted_ = false;
    clamp();
}

void MapCamera::zoomAt(double factor, double px, double py) {
    if (!(factor > 0)) return;
    stopGlides();
    double fx = 0, fy = 0;
    mapPoint(px, py, fx, fy);
    zoom_ = std::clamp(zoom_ * factor, kMinZoom, kMaxZoom);
    const double t = tilePx();
    x_ = fx - px / t, y_ = fy - py / t;
    fitted_ = false;
    clamp();
}

void MapCamera::panBy(double dx, double dy) {
    stopGlides();
    const double t = tilePx();
    x_ -= dx / t, y_ -= dy / t;
    fitted_ = false;
    clamp();
}

double MapCamera::fitZoom() const {
    if (viewW_ <= 0 || viewH_ <= 0 || mapW_ <= 0 || mapH_ <= 0) return 0;
    // The largest whole tile that fits, so the rounding cannot make the map a pixel larger than the view.
    const double tile = std::floor(std::min(double(viewW_) / mapW_, double(viewH_) / mapH_));
    const double z = tile >= 1 ? tile / (kTile * dpr_) : std::min(double(viewW_) / mapW_, double(viewH_) / mapH_) / (kTile * dpr_);
    return std::clamp(z, kMinZoom, kFitMost);
}

bool MapCamera::fit() {
    const double z = fitZoom();
    if (z <= 0) return false;
    setView(z, mapW_ / 2.0, mapH_ / 2.0);
    fitted_ = true;
    return true;
}

bool MapCamera::fitRectView(int x, int y, int w, int h, double& zoom, double& cx, double& cy) const {
    if (viewW_ <= 0 || viewH_ <= 0 || w <= 0 || h <= 0) return false;
    const double fx = viewW_ / ((w + 2) * kTile * dpr_), fy = viewH_ / ((h + 2) * kTile * dpr_);
    zoom = std::clamp(std::min(fx, fy), kMinZoom, kMaxZoom);
    cx = x + w / 2.0, cy = y + h / 2.0;
    return true;
}

bool MapCamera::fitRect(int x, int y, int w, int h) {
    double z, cx, cy;
    if (!fitRectView(x, y, w, h, z, cx, cy)) return false;
    setView(z, cx, cy);
    return true;
}

bool MapCamera::middlePan(double dx, double dy, double dt) {
    const double len = std::hypot(dx, dy), dead = kPanDead * dpr_;
    if (len <= dead) return false;
    const double speed = (len - dead) * kPanSpeed;  // screen pixels a second
    dt = std::clamp(dt, 0.0, 0.1);
    const double t = tilePx();
    stopGlides();
    x_ += dx / len * speed * dt / t, y_ += dy / len * speed * dt / t;
    fitted_ = false;
    clamp();
    return true;
}

void MapCamera::smartZoom(double px, double py) {
    if (smartBefore_ > 0 && zoom_ == smartAfter_) {
        zoomAt(smartBefore_ / zoom_, px, py);
        smartBefore_ = smartAfter_ = 0;
        return;
    }
    const double was = zoom_;
    zoomAt(2, px, py);
    if (zoom_ == was) zoomAt(0.5, px, py), smartBefore_ = smartAfter_ = 0;  // (at the largest zoom: out)
    else smartBefore_ = was, smartAfter_ = zoom_;
}

double MapCamera::zoomGoal() const {
    if (zoomGlide_.on) return zoomGlide_.goal;
    if (viewGlide_.on) return viewGlide_.zoom1;
    return zoom_;
}

void MapCamera::noteStep() { zoomWas_ = zoom_, xWas_ = x_, yWas_ = y_; }
bool MapCamera::movedSinceStep() const { return zoom_ != zoomWas_ || x_ != xWas_ || y_ != yWas_; }

void MapCamera::zoomGlide(double factor, double px, double py, double most) {
    if (!(factor > 0)) return;
    viewGlide_.on = false;  // (the wheel during a jump: the zoom goes on from where the view is)
    const double goal = std::clamp((zoomGlide_.on ? zoomGlide_.goal : zoom_) * factor, kMinZoom, std::max(kMinZoom, most));
    if (!smoothZoom) {
        zoomGlide_.on = false;
        zoomAt(goal / zoom_, px, py);
        return;
    }
    const bool fresh = !zoomGlide_.on || zoomGlide_.fresh;
    zoomGlide_ = {true, fresh, goal, px, py};
    fitted_ = false;
    noteStep();
}

void MapCamera::glideTo(double zoom, double cx, double cy) {
    zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    zoomGlide_.on = false;
    if (!smoothPan || viewW_ <= 0 || viewH_ <= 0) {
        setView(zoom, cx, cy);
        return;
    }
    clamp();  // (the start is where each frame keeps the view)
    viewGlide_ = {true, true, zoom_, centreX(), centreY(), zoom, cx, cy, 0};
    fitted_ = false;
    noteStep();
}

bool MapCamera::step(double dt) {
    if (!gliding()) return false;
    if (viewW_ <= 0 || viewH_ <= 0) return stopGlides(), false;
    if (zoomGlide_.on) {
        ZoomGlide& g = zoomGlide_;
        if (zoom_ != zoomWas_) return g.on = false;  // (another zoom: it stays there)
        if (x_ != xWas_ || y_ != yWas_) g.px = viewW_ / 2.0, g.py = viewH_ / 2.0;  // (another place: around the middle)
        const double part = 1 - std::exp(-std::clamp(dt, 0.0, g.fresh ? 1.0 / 60 : 0.1) / kZoomGlideTau);
        g.fresh = false;
        double z = zoom_ * std::pow(g.goal / zoom_, part);
        if (std::fabs(std::log(g.goal / z)) < 0.004) z = g.goal, g.on = false;
        double fx = 0, fy = 0;
        mapPoint(g.px, g.py, fx, fy);
        zoom_ = z;
        const double t = tilePx();
        x_ = fx - g.px / t, y_ = fy - g.py / t;
        clamp();
        noteStep();
        return true;
    }
    ViewGlide& g = viewGlide_;
    if (movedSinceStep()) return g.on = false;
    g.t = std::min(1.0, g.t + std::clamp(dt, 0.0, g.fresh ? 1.0 / 60 : 0.1) / kGlideSeconds);
    g.fresh = false;
    const double e = 1 - std::pow(1 - g.t, 3.0);
    zoom_ = g.t >= 1 ? g.zoom1 : g.zoom0 * std::pow(g.zoom1 / g.zoom0, e);
    // The middle: with one zoom, on a line; with two, as far toward the goal as the zoom is (a zoom about one point).
    double part = e;
    if (std::fabs(std::log(g.zoom1 / g.zoom0)) > 0.01) part = (1 / g.zoom0 - 1 / zoom_) / (1 / g.zoom0 - 1 / g.zoom1);
    const double cx = g.cx0 + (g.cx1 - g.cx0) * part, cy = g.cy0 + (g.cy1 - g.cy0) * part;
    const double t = tilePx();
    x_ = cx - viewW_ / 2.0 / t, y_ = cy - viewH_ / 2.0 / t;
    clamp();
    noteStep();
    if (g.t >= 1) g.on = false;
    return true;
}

}  // namespace pfe
