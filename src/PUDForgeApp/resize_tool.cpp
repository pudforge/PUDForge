// Map > Resize Map on the map itself: a frame with eight handles over the map. A side or a corner crops or extends
// the map (to Warcraft II's square sizes), a drag inside moves the frame, the arrow keys nudge it, Enter applies and
// Esc leaves. The offsets and the sizes are the Editor's (DragResizeFrame, ResizeMap); this is the drawing and the
// pointer.

#include <algorithm>
#include <cmath>

#include "app_commands.h"
#include "main_window.h"
#include "map_view.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;
using Handle = Editor::ResizeHandle;

namespace {
constexpr int kHandle = 10;  // a handle's side at 100 %
}

void MapView::beginResize() {
    Editor* e = ed();
    if (!e) return;
    e->CancelPaste();
    e->DisarmStamp();
    resize_ = {};
    resize_.on = true;
    resize_.frame = e->CurrentResizeFrame();
    resize_.revision = e->revision();
    resize_.doc = doc_;
    resize_.tool = e->tool();
    resize_.mode = e->mode();
    resize_.camX = pf_view_scroll_x(view_), resize_.camY = pf_view_scroll_y(view_), resize_.zoom = pf_view_zoom(view_);
    // Out far enough to see the largest frame on any side: a 128-tile frame off a smaller map's edge is the point.
    const int mw = pf_map_width(map()), mh = pf_map_height(map()), most = Editor::MapSizes().back();
    const int need = std::max(mw, mh) + 2 * std::max(0, most - std::min(mw, mh)) + 4;
    if (pf_view_tile_px(view_) * need > std::min(width(), height())) {
        // The ladder stops at 25 %, a fit does not: fit a square of that side, then give the view its map back.
        pf_view_set_map(view_, need, need);
        pf_view_fit(view_, 0);
        pf_view_set_map(view_, mw, mh);
        pf_view_clamp(view_);
    }
    storeCamera();
    app().viewChanged();
    focus();
    // War2mod keeps trigger bytecode in OILM, which is not a grid of tiles: a resize scrambles it.
    if (pf_map_oil_map_used(map()) > 0)
        app().status(pfe::tr(L"This map stores triggers in OILM, and resizing will break them. Esc leaves without a change."), 1);
    else
        app().status(pfe::tr(L"Drag a side or a corner to crop or extend, drag inside to move. Arrows nudge. Enter resizes, Esc leaves."));
    invalidate();
}

void MapView::endResize() {
    if (!resize_.on) return;
    resize_.on = false;
    // Left without a change: the camera goes back to where the tool found it.
    if (resize_.zoom > 0 && doc_ == resize_.doc) {
        pf_view_set_zoom(view_, resize_.zoom);
        pf_view_set_scroll(view_, resize_.camX, resize_.camY);
        pf_view_clamp(view_);
        storeCamera();
        app().viewChanged();
    }
    if (drag_ == Drag::Resize) {
        drag_ = Drag::None;
        if (host()) host()->capture(*this, false);
    }
    invalidate();
}

// The mode ends when the map changes in another way (an undo, another tab) or another tool is taken up.
bool MapView::resizeStillOn() {
    if (!resize_.on) return false;
    Editor* e = ed();
    if (!e || doc_ != resize_.doc || e->revision() != resize_.revision || e->tool() != resize_.tool || e->mode() != resize_.mode ||
        e->pasting() || e->stamping()) {
        resize_.on = false;
        if (drag_ == Drag::Resize) drag_ = Drag::None;
    }
    return resize_.on;
}

Handle MapView::resizeHandleAt(draw::Point p) const {
    const Editor::ResizeFrame& f = resize_.frame;
    const Rect r = tileRect(f.x, f.y, f.size, f.size);
    const int tol = kit::px(kHandle);
    const int mx = (r.left + r.right) / 2, my = (r.top + r.bottom) / 2;
    auto near = [&](int x, int y) { return std::abs(p.x - x) <= tol && std::abs(p.y - y) <= tol; };
    if (near(r.left, r.top)) return Handle::kTopLeft;
    if (near(r.right, r.top)) return Handle::kTopRight;
    if (near(r.left, r.bottom)) return Handle::kBottomLeft;
    if (near(r.right, r.bottom)) return Handle::kBottomRight;
    if (near(mx, r.top)) return Handle::kTop;
    if (near(mx, r.bottom)) return Handle::kBottom;
    if (near(r.left, my)) return Handle::kLeft;
    if (near(r.right, my)) return Handle::kRight;
    // An edge away from its handle still takes the edge: the handles are small at a far zoom.
    const bool inY = p.y >= r.top && p.y <= r.bottom, inX = p.x >= r.left && p.x <= r.right;
    if (inY && std::abs(p.x - r.left) <= tol / 2) return Handle::kLeft;
    if (inY && std::abs(p.x - r.right) <= tol / 2) return Handle::kRight;
    if (inX && std::abs(p.y - r.top) <= tol / 2) return Handle::kTop;
    if (inX && std::abs(p.y - r.bottom) <= tol / 2) return Handle::kBottom;
    if (inX && inY) return Handle::kMove;
    return Handle::kNone;
}

bool MapView::resizeMouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    switch (e.kind) {
    case MouseKind::Down:
    case MouseKind::DoubleClick: {
        // The hand still pans, so a frame bigger than the window can be reached.
        if (e.button == 2 || (e.button == 0 && spaceDown_)) return false;
        if (e.button != 0) return true;
        const Handle h = resizeHandleAt(e.pt);
        if (h == Handle::kNone) return true;
        resize_.handle = h;
        resize_.start = resize_.frame;
        resize_.pressAt = e.pt;
        drag_ = Drag::Resize;
        host()->capture(*this, true);
        return true;
    }
    case MouseKind::Move: {
        if (drag_ != Drag::Resize) return false;
        pointer_ = e.pt;
        const double px = std::max(1, pf_view_tile_px(view_));
        const int dx = int(std::lround((e.pt.x - resize_.pressAt.x) / px)), dy = int(std::lround((e.pt.y - resize_.pressAt.y) / px));
        const Editor::ResizeFrame f =
            Editor::DragResizeFrame(resize_.start, resize_.handle, dx, dy, pf_map_width(map()), pf_map_height(map()));
        if (f != resize_.frame) resize_.frame = f, invalidate();
        return true;
    }
    case MouseKind::Up:
        if (drag_ == Drag::Resize) {
            drag_ = Drag::None;
            host()->capture(*this, false);
            return true;
        }
        return e.button == 1 || e.button == 0;  // (no context menu, no tool, while the frame is up)
    default:
        return false;
    }
}

bool MapView::resizeKey(const draw::KeyEvent& k) {
    if (k.mods & (draw::kCtrl | draw::kAlt)) return false;
    int dx = 0, dy = 0;
    switch (k.key) {
    case draw::Key::Enter: applyResize(); return true;
    case draw::Key::Escape: leaveActiveTool(); return true;
    case draw::Key::Left: dx = -1; break;
    case draw::Key::Right: dx = 1; break;
    case draw::Key::Up: dy = -1; break;
    case draw::Key::Down: dy = 1; break;
    default: return false;
    }
    const int step = (k.mods & draw::kShift) ? 8 : 1;
    resize_.frame = Editor::DragResizeFrame(resize_.frame, Handle::kMove, dx * step, dy * step, pf_map_width(map()), pf_map_height(map()));
    invalidate();
    return true;
}

void MapView::drawResize(draw::Canvas& c) {
    if (!resizeStillOn()) return;
    const kit::Theme& t = kit::theme();
    const Editor::ResizeFrame& f = resize_.frame;
    const int mw = pf_map_width(map()), mh = pf_map_height(map());
    const Rect r = tileRect(f.x, f.y, f.size, f.size), m = tileRect(0, 0, mw, mh);
    const int W = width(), H = height();
    // What goes is dim: everything outside the frame.
    const draw::Color shade = draw::rgb(0, 0, 0);
    c.fill({0, 0, W, std::max(0, r.top)}, shade, 150);
    c.fill({0, std::min(H, r.bottom), W, H}, shade, 150);
    c.fill({0, std::max(0, r.top), std::max(0, r.left), std::min(H, r.bottom)}, shade, 150);
    c.fill({std::min(W, r.right), std::max(0, r.top), W, std::min(H, r.bottom)}, shade, 150);
    // New ground is tinted: the frame's part off the old map.
    const draw::Color fresh = draw::rgb(96, 220, 120);
    auto tint = [&](Rect a) {
        if (a.right > a.left && a.bottom > a.top) c.fill(a, fresh, 50);
    };
    const int it = std::max(r.top, m.top), ib = std::min(r.bottom, m.bottom);
    tint({r.left, r.top, r.right, std::min(r.bottom, m.top)});
    tint({r.left, std::max(r.top, m.bottom), r.right, r.bottom});
    if (ib > it) {
        tint({r.left, it, std::min(r.right, m.left), ib});
        tint({std::max(r.left, m.right), it, r.right, ib});
    }
    c.frame(m, draw::rgb(255, 255, 255), 1, draw::LineStyle::Dash);
    c.frame(r, t.accent, 2);
    const int hs = kit::px(kHandle) / 2 + 1;
    const int mx = (r.left + r.right) / 2, my = (r.top + r.bottom) / 2;
    for (const draw::Point p : {draw::Point{r.left, r.top}, draw::Point{mx, r.top}, draw::Point{r.right, r.top}, draw::Point{r.left, my},
                                draw::Point{r.right, my}, draw::Point{r.left, r.bottom}, draw::Point{mx, r.bottom},
                                draw::Point{r.right, r.bottom}}) {
        const Rect hr{p.x - hs, p.y - hs, p.x + hs, p.y + hs};
        c.fill(hr, draw::rgb(255, 255, 255));
        c.frame(hr, t.accentLine, 1);
    }
    // The readout follows the frame: what each side gains or loses, and what that costs.
    std::wstring line = widen(Editor::ResizeReadout(f, mw, mh));
    if (const int lost = ed()->UnitsLostByResize(f); lost > 0) line += format(pfe::tr(L"; %ls go"), plural(lost, L"unit", L"units").c_str());
    line += pfe::tr(L"   Enter resizes, Esc leaves");
    const int tw = c.measure(line) + kit::px(16), th = kit::px(24);
    int lx = std::clamp(r.left, 0, std::max(0, W - tw)), ly = r.top - th - kit::px(6);
    if (ly < 0) ly = std::clamp(r.top + kit::px(6), 0, std::max(0, H - th));
    c.roundBox({lx, ly, lx + tw, ly + th}, t.panel, t.accentLine, float(kit::px(4)));
    c.text({lx + kit::px(8), ly, lx + tw - kit::px(8), ly + th}, line, t.text, draw::kLeft | draw::kMiddle);
}

void MapView::applyResize() {
    Editor* e = ed();
    if (!e) return;
    const Editor::ResizeFrame f = resize_.frame;
    // The camera from before the tool zoomed out, so the view keeps its place on the map.
    const double sx = resize_.camX, sy = resize_.camY;
    const int zoom = resize_.zoom;
    const std::wstring readout = widen(Editor::ResizeReadout(f, pf_map_width(map()), pf_map_height(map())));
    const int dropped = e->ResizeMap(f);
    if (dropped < 0) {
        endResize();
        app().status(pfe::tr(L"Resize Map left: ") + widen(e->last_refusal) + L".", 1);
        return;
    }
    resize_.zoom = 0;  // (set below, shifted with the content)
    endResize();
    // The view keeps its place: the tile that was under the middle is still there.
    mapW_ = pf_map_width(map()), mapH_ = pf_map_height(map());
    pf_view_set_map(view_, mapW_, mapH_);
    if (zoom > 0) pf_view_set_zoom(view_, zoom);
    pf_view_set_scroll(view_, sx - f.x, sy - f.y);
    pf_view_clamp(view_);
    storeCamera();
    chunks_.clear();
    app().status(dropped > 0 ? format(pfe::tr(L"Resized the map to %ls. Removed %ls: they were outside the new map."), readout.c_str(),
                                      plural(dropped, L"unit", L"units").c_str())
                             : format(pfe::tr(L"Resized the map to %ls"), readout.c_str()),
                 dropped > 0 ? 1 : 0);
    app().mapEdited();
    app().editorChanged();
}

namespace {

void addResizeCommands() {
    defineCommand("map.resize", "&Resize Map", "Map", {"Ctrl+Shift+R"}, [] {
            MapView& v = app().main->mapView();
            if (v.resizing()) v.endResize();
            else v.beginResize();
        },
        haveDocument, [] { return app().main && app().main->mapView().resizing(); });
}

MoreCommands reg(addResizeCommands);

}  // namespace

}  // namespace pfapp
