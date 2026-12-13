// The terrain ring (the old client's Radial.cpp, drawn the way StarDraft draws its pie palette): one wedge per terrain
// round the pointer, picked by direction. There are few of them and they never change, so they can all be on screen at
// once and found by where the hand goes rather than by reading. The palette stays beside it for browsing.
//
// Space held is the hand here (Space+drag pans), so it cannot also be the ring's spring-loaded hold the old client
// had: a Space that ends without a button going down is a tap and opens the ring, which then stays up to be clicked,
// arrowed or Entered. A view over the map rather than a window, so it cannot fall off the screen's edge or sit over
// another program.

#include "radial.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "main_window.h"
#include "map_view.h"
#include "terrain_panel.h"
#include "text.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

constexpr double kTurn = 6.283185307179586;
// At 100 %, the old ring's: the hole is wide enough for the longest terrain name, which is where the eye rests.
constexpr int kInner = 76, kOuter = 190, kDeadZone = 14, kLabel = 22, kTilePx = 32;

class RingView : public draw::View {
public:
    // Puts the ring up over the map at `at` (the map view's coordinates), kept whole inside it.
    void open(MapView& map, draw::Point at) {
        Editor* e = app().ed();
        if (!e || parent()) return;
        brushes_.clear();
        // One wedge per terrain: the light member of each pair and everything with one shade. Ten wedges for seven
        // terrains was three pairs of near-identical textures side by side; the Shade switch reaches the dark ones.
        for (int i = 0; i < pf_brush_count(); ++i)
            if (pf_brush_shade(i) >= 0) brushes_.push_back(i);
        if (brushes_.empty()) return;
        index_ = 0;
        for (size_t i = 0; i < brushes_.size(); ++i)
            if (brushes_[i] == e->brush_index) index_ = int(i);
        pressed_ = false, closing_ = false;

        const int outer = kit::px(kOuter), side = 2 * outer + kit::px(4);
        // A whole number of tiles of kTilePx on the screen, one bitmap across the ring, so neighbouring wedges' tiles
        // line up and the art keeps its pixels rather than being stretched across a wedge.
        const int tiles = (side + kit::px(kTilePx) - 1) / kit::px(kTilePx);
        const pf_map* m = app().doc() ? app().doc()->map : nullptr;
        const int tileset = m ? pf_map_tileset(m) : 0;
        tileset_ = tileset;
        pictures_.clear();
        for (int b : brushes_) pictures_.push_back(tiled(terrainPicture(app().art(), pf_brush_terrain(b), tileset), tiles));
        tiles_ = tiles;

        if (at.x < 0 || at.y < 0 || at.x >= map.width() || at.y >= map.height()) at = {map.width() / 2, map.height() / 2};
        const int x = std::clamp(at.x - side / 2, 0, std::max(0, map.width() - side));
        const int y = std::clamp(at.y - side / 2, 0, std::max(0, map.height() - side));
        map.add(*this, {x, y, x + side, y + side});
        map_ = &map;
        if (draw::Host* h = host()) {
            h->capture(*this, true);
            h->focus(*this);
        }
        invalidate();
    }

    bool focusable() const override { return true; }
    bool typesText() const override { return true; }  // (the window's one-letter shortcuts wait while the ring is up)

    void paint(draw::Canvas& c) override {
        using PointF = draw::Canvas::PointF;
        const auto& t = kit::theme();
        const int n = int(brushes_.size());
        if (!n) return;
        const float R = float(kit::px(kOuter)), r0 = float(kit::px(kInner)), cx = width() / 2.0f, cy = height() / 2.0f;
        const double step = kTurn / n;
        auto at = [&](double a, float rad) { return PointF{cx + float(std::sin(a)) * rad, cy - float(std::cos(a)) * rad}; };
        c.smoothEllipse({cx - R, cy - R}, 2 * R, 2 * R, t.panel);
        // Each wedge in thin pieces along its arc, the terrain's tiles mapped from the ring's own square.
        const float span = float(kit::px(kTilePx) * tiles_), x0 = cx - span / 2, y0 = cy - span / 2;
        auto uv = [&](PointF q) { return PointF{(q.x - x0) / span, (q.y - y0) / span}; };
        const int parts = std::max(2, 96 / n);
        c.nearest(true);
        for (int k = 0; k < n; ++k) {
            draw::Bitmap* b = pictures_[size_t(k)].get();
            if (!b) continue;
            const double a0 = k * step - step / 2;
            for (int j = 0; j < parts; ++j) {
                const double a = a0 + step * j / parts, e = a0 + step * (j + 1) / parts + (j + 1 < parts ? 0.002 : 0);
                const PointF q[4] = {at(a, r0), at(a, R), at(e, R), at(e, r0)};
                const PointF tq[4] = {uv(q[0]), uv(q[1]), uv(q[2]), uv(q[3])};
                c.bitmapQuad(*b, q, tq);
            }
        }
        c.nearest(false);
        for (int k = 0; k < n; ++k) c.smoothLine(at(k * step - step / 2, r0), at(k * step - step / 2, R), t.borderStrong, 1.5f);
        c.smoothArc({cx - R, cy - R}, 2 * R, 2 * R, 0, 360, draw::rgb(0, 0, 0), float(kit::px(2)));
        c.smoothEllipse({cx - r0 + 1, cy - r0 + 1}, 2 * r0 - 2, 2 * r0 - 2, t.bg);
        c.smoothArc({cx - r0, cy - r0}, 2 * r0, 2 * r0, 0, 360, t.borderStrong, 1.5f);
        // The highlighted wedge is outlined, not tinted: a tint hides the terrain, the one thing the wedge shows.
        if (index_ >= 0 && index_ < n) {
            const double a0 = index_ * step - step / 2, a1 = a0 + step;
            const float w = float(kit::px(3)), deg0 = float(a0 * 360 / kTurn) - 90, sweep = float(step * 360 / kTurn);
            c.smoothLine(at(a0, r0), at(a0, R), t.accent, w);
            c.smoothLine(at(a1, r0), at(a1, R), t.accent, w);
            c.smoothArc({cx - R, cy - R}, 2 * R, 2 * R, deg0, sweep, t.accent, w);
            c.smoothArc({cx - r0, cy - r0}, 2 * r0, 2 * r0, deg0, sweep, t.accent, w);
        }
        // The name in the hole, large: the ring is aimed at, so the label is read from wherever the pointer flicked to.
        // Shrunk to fit rather than trusted to: the names are per tileset and a longer one must not be cut mid-word.
        const char* name = pf_terrain_name(pf_brush_terrain(brushes_[size_t(std::clamp(index_, 0, n - 1))]), tileset_);
        const std::wstring label = name ? widen(name) : std::wstring();
        const int room = int(2 * r0) - kit::px(16);
        draw::Font was{};
        for (int h = kit::px(kLabel); h >= kit::px(11); --h) {
            const draw::Font f = c.setFont(c.font({draw::Face::Ui, h, false, false, false, 600}));
            if (h == kit::px(kLabel)) was = f;
            if (c.measure(label) <= room) break;
        }
        c.text({int(cx - r0), int(cy - r0), int(cx + r0), int(cy + r0)}, label, t.text, draw::kCenter | draw::kMiddle);
        c.setFont(was);
    }

    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        switch (e.kind) {
        case MouseKind::Move:
            track(e.pt);
            return true;
        case MouseKind::Down:
        case MouseKind::DoubleClick:
            pressed_ = true;
            return true;
        // On the button's release, not its press: closing on the press would hand the release to the map, and a right
        // button's release there is the map's context menu.
        case MouseKind::Up:
            if (!pressed_) return true;
            if (e.button == 0 && inRing(e.pt)) {
                track(e.pt);
                choose();
            } else {
                close();
            }
            return true;
        default:
            // The wheel is swallowed: scrolling the map under a ring that does not move with it is worse than nothing.
            return true;
        }
    }

    bool key(const draw::KeyEvent& k) override {
        const int n = int(brushes_.size());
        if (!k.down) return true;
        switch (k.key) {
        case draw::Key::Escape: close(); break;
        case draw::Key::Enter: choose(); break;
        case draw::Key::Right:
        case draw::Key::Down: index_ = (index_ + 1) % n, invalidate(); break;
        case draw::Key::Left:
        case draw::Key::Up: index_ = (index_ + n - 1) % n, invalidate(); break;
        // A fresh press shuts it, as it opened; the repeat of the press that opened it must not.
        case draw::Key::Space:
            if (!k.repeat) close();
            break;
        default: break;
        }
        // Every key is the ring's while it is up: a tool letter switching modes behind it would be a surprise.
        return true;
    }
    bool text(const draw::TextEvent&) override { return true; }

    void captureLost() override {
        if (!closing_) close();
    }

private:
    static std::shared_ptr<draw::Bitmap> tiled(const std::shared_ptr<draw::Bitmap>& one, int tiles) {
        if (!one || one->width() <= 0 || one->height() <= 0) return nullptr;
        const int w = one->width(), h = one->height();
        auto b = std::make_shared<draw::Bitmap>(w * tiles, h * tiles);
        for (int y = 0; y < h * tiles; ++y) {
            const uint32_t* src = one->pixels() + size_t(y % h) * size_t(w);
            uint32_t* row = b->pixels() + size_t(y) * size_t(w * tiles);
            for (int x = 0; x < tiles; ++x) std::copy_n(src, w, row + size_t(x * w));
        }
        b->opaque = one->opaque;
        b->changed();
        return b;
    }

    bool inRing(draw::Point p) const {
        return std::hypot(p.x - width() / 2.0, p.y - height() / 2.0) <= kit::px(kOuter);
    }

    // Below the dead zone the angle is noise and the highlight would flicker between neighbours, so it stays put.
    void track(draw::Point p) {
        const double dx = p.x - width() / 2.0, dy = p.y - height() / 2.0;
        const int n = int(brushes_.size());
        if (!n || std::hypot(dx, dy) < kit::px(kDeadZone)) return;
        double a = std::atan2(dx, -dy);  // 0 at twelve o'clock, clockwise, where a dial starts
        if (a < 0) a += kTurn;
        const int hit = int(a / (kTurn / n) + 0.5) % n;
        if (hit != index_) index_ = hit, invalidate();
    }

    void choose() {
        const int brush = index_ >= 0 && index_ < int(brushes_.size()) ? brushes_[size_t(index_)] : -1;
        close();
        Editor* e = app().ed();
        if (!e || brush < 0) return;
        // Through SetBrush, so the Shade switch is honoured as the palette does; picking what to paint with means
        // painting, as picking a unit means placing one.
        e->SetBrush(brush);
        e->SetTool(Tool::kPaint);
        app().editorChanged();
        app().status(widen(e->BrushName()));
    }

    void close() {
        if (closing_ || !parent()) return;
        closing_ = true;
        if (draw::Host* h = host()) h->capture(*this, false);
        MapView* map = map_;
        parent()->remove(*this);
        if (map) map->focus();
        pictures_.clear();
    }

    std::vector<int> brushes_;
    std::vector<std::shared_ptr<draw::Bitmap>> pictures_;
    int index_ = 0, tiles_ = 1, tileset_ = 0;
    bool pressed_ = false, closing_ = false;
    MapView* map_ = nullptr;
};

RingView& ring() {
    static RingView r;
    return r;
}

}  // namespace

void openTerrainRing() {
    if (!app().main || !app().ed()) return;
    MapView& map = app().main->mapView();
    if (!map.shown() || map.width() <= 0) return;
    const draw::Point at = map.host() ? map.host()->mouse(map) : draw::Point{-1, -1};
    ring().open(map, at);
}

namespace {

// The ring's key, as the keymap has it now: the map's tap only stands for the command while Space is still its key.
bool spaceIsRingKey() {
    for (const pfe::KeySeq& k : app().keymap.keys("view.terrainRing"))
        if (pfe::keysText(k) == "Space") return true;
    return false;
}

bool spaceTap = false;

}  // namespace

void terrainRingSpace(const draw::KeyEvent& k) {
    if (k.down) {
        // Only a fresh, plain press starts a tap: Ctrl and Alt with Space are other keys.
        if (!k.repeat) spaceTap = !(k.mods & (draw::kCtrl | draw::kAlt));
        return;
    }
    if (std::exchange(spaceTap, false) && spaceIsRingKey()) app().later(openTerrainRing);
}

void terrainRingSpaceUsed() { spaceTap = false; }

}  // namespace pfapp
