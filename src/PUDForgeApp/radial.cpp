// The terrain ring (the old client's Radial.cpp, drawn the way StarDraft draws its pie palette): one wedge per terrain
// round the pointer, picked by direction. There are few of them and they never change, so they can all be on screen at
// once and found by where the hand goes rather than by reading. The palette stays beside it for browsing.
//
// Space held on the map is StarDraft's pie palette (VIEW-10): the ring comes up at the mouse, the mouse aims, and
// letting go of Space picks the wedge aimed at (in the middle: nothing). In Units mode the pie has the palette's
// groups, and the group aimed at opens its units outside it. View > Terrain Ring opens the ring to stay up instead,
// to be clicked, arrowed or Entered. A view over the map rather than a window, so it cannot fall off the screen's edge
// or sit over another program.

#include "radial.h"

#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "main_window.h"
#include "recent_files.h"
#include "ui_text.h"
#include "unit_icons.h"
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
    void open(MapView& map, draw::Point at, bool held = false) {
        Editor* e = app().ed();
        if (!e || parent()) return;
        held_ = held, aimed_ = false;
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
        // Held: letting go of Space picks the wedge aimed at; in the middle, nothing.
        if (held_ && k.key == draw::Key::Space && !k.down) {
            if (aimed_) choose();
            else close();
            return true;
        }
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
            if (!k.repeat && !held_) close();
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
        const double d = std::hypot(dx, dy);
        aimed_ = d >= kit::px(kInner) / 2 && d <= kit::px(kOuter) * 1.5;
        if (!n || d < kit::px(kDeadZone)) return;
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
    bool held_ = false;   // opened by Space held: its release picks
    bool aimed_ = false;  // the mouse is on a wedge, not in the middle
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

// ------------------------------------------------------------------ the Units pie (StarDraft's views_pick_pie.inc)

namespace {

constexpr int kPieHole = 44, kPieGroups = 150, kPieCell = 44, kPieGap = 6;
// A group's units as the palette's grid, at most this many across: in reading order whichever side of the ring they
// open on. On arcs round the ring their order ran clockwise, so left of it a row read upward and seemed shuffled.
constexpr int kPieColumns = 5;

struct PieGroup {
    std::wstring label;
    std::vector<int> types;
};

// The palette's groups as the Units panel shows them, with its filters and its search: Recent (there also with no
// picks, so each group keeps its direction; not while searching, as the palette), then each heading's units.
std::vector<PieGroup> unitGroups(const Editor& e) {
    std::vector<PieGroup> groups;
    const std::wstring& q = unitPaletteSearch();
    if (q.empty()) {
        groups.push_back({pfe::tr(L"Recent"), {}});
        if (const Document* d = app().doc())
            for (int id : d->recentUnits)
                if (e.OffersUnit(id)) groups[0].types.push_back(id);
    }
    char lead = 0;
    if (!e.show_all_races && e.map()) lead = pf_map_race(e.map(), e.placing_owner) == PF_RACE_ORC ? 'o' : 'h';
    for (int id : unitsInPaletteOrder(lead, e.offer_unused_units)) {
        if (!e.OffersUnit(id) || !unitMatchesSearch(id, q)) continue;
        const std::wstring heading = unitGroupHeading(id);
        if (groups.empty() || groups.back().label != heading || (q.empty() && groups.size() == 1)) groups.push_back({heading, {}});
        groups.back().types.push_back(id);
    }
    return groups;
}

class UnitPie : public draw::View {
public:
    // Over the whole map view, the rings round `at` (kept so the groups' ring is whole).
    void open(MapView& map, draw::Point at) {
        Editor* e = app().ed();
        if (!e || parent()) return;
        groups_ = unitGroups(*e);
        hotGroup_ = hotItem_ = -1;
        closing_ = pressed_ = false;
        const int R = kit::px(kPieGroups);
        if (at.x < 0 || at.y < 0 || at.x >= map.width() || at.y >= map.height()) at = {map.width() / 2, map.height() / 2};
        centre_ = {std::clamp(at.x, std::min(R, map.width() / 2), std::max(map.width() - R, map.width() / 2)),
                   std::clamp(at.y, std::min(R, map.height() / 2), std::max(map.height() - R, map.height() / 2))};
        map.add(*this, {0, 0, map.width(), map.height()});
        map_ = &map;
        if (draw::Host* h = host()) {
            h->capture(*this, true);
            h->focus(*this);
        }
        track(at);
        invalidate();
    }

    bool focusable() const override { return true; }
    bool typesText() const override { return true; }

    void paint(draw::Canvas& c) override {
        using PointF = draw::Canvas::PointF;
        const auto& t = kit::theme();
        const int n = int(groups_.size());
        if (!n) return;
        const float r0 = float(kit::px(kPieHole)), R = float(kit::px(kPieGroups)), cx = float(centre_.x), cy = float(centre_.y);
        const double step = kTurn / n;
        auto at = [&](double a, float rad) { return PointF{cx + float(std::sin(a)) * rad, cy - float(std::cos(a)) * rad}; };
        c.smoothEllipse({cx - R, cy - R}, 2 * R, 2 * R, t.panel);
        // The hot group's wedge, filled in thin convex pieces.
        if (hotGroup_ >= 0) {
            const double a0 = hotGroup_ * step - step / 2;
            for (int j = 0; j < 16; ++j) {
                const double a = a0 + step * j / 16, b = a0 + step * (j + 1) / 16 + (j < 15 ? 0.004 : 0);
                const PointF q[4] = {at(a, r0), at(a, R), at(b, R), at(b, r0)};
                c.smoothPolygon(q, 4, t.accent);
            }
        }
        for (int k = 0; k < n; ++k) c.smoothLine(at(k * step - step / 2, r0), at(k * step - step / 2, R), t.borderStrong, 1.5f);
        c.smoothArc({cx - R, cy - R}, 2 * R, 2 * R, 0, 360, draw::rgb(0, 0, 0), float(kit::px(2)));
        c.smoothEllipse({cx - r0 + 1, cy - r0 + 1}, 2 * r0 - 2, 2 * r0 - 2, t.bg);
        c.smoothArc({cx - r0, cy - r0}, 2 * r0, 2 * r0, 0, 360, t.borderStrong, 1.5f);
        // The groups' names across their wedges, shrunk to fit the wedge's width there.
        const float mid = (r0 + R) / 2;
        const int room = std::max(kit::px(30), int(std::min<double>(R - r0, 2 * mid * std::sin(std::min(step, kTurn / 4) / 2))) - kit::px(6));
        // One size for every name (the largest that fits them all), so no group looks more important.
        draw::Font was{};
        for (int h = kit::px(13); h >= kit::px(9); --h) {
            const draw::Font f = c.setFont(c.font({draw::Face::Ui, h, false, false, false, 600}));
            if (h == kit::px(13)) was = f;
            bool fits = true;  // (each word on a line of its own at most: the names wrap)
            for (const PieGroup& g : groups_) {
                const std::wstring label = shortLabel(g.label);
                for (size_t i = 0; i < label.size();) {
                    const size_t sp = std::min(label.find(L' ', i), label.size());
                    fits = fits && c.measure(std::wstring_view(label).substr(i, sp - i)) <= room;
                    i = sp + 1;
                }
            }
            if (fits) break;
        }
        for (int k = 0; k < n; ++k) {
            const PointF p = at(k * step, mid);
            const draw::Color ink = k == hotGroup_ ? draw::rgb(255, 255, 255) : t.text;
            const std::wstring label = shortLabel(groups_[size_t(k)].label);
            const draw::Point size = c.measureBox(label, room, draw::kCenter | draw::kWrap);
            c.text({int(p.x) - room / 2, int(p.y) - size.y / 2, int(p.x) + room / 2, int(p.y) + size.y / 2 + 1}, label, ink,
                   draw::kCenter | draw::kWrap);
        }
        c.setFont(was);
        // The hot group's units outside it.
        const int cell = kit::px(kPieCell);
        Editor* e = app().ed();
        for (size_t i = 0; i < cells_.size(); ++i) {
            const draw::Point q = cells_[i];
            const Rect box{q.x - cell / 2, q.y - cell / 2, q.x + cell / 2, q.y + cell / 2};
            c.roundBox({box.left - 2, box.top - 2, box.right + 2, box.bottom + 2}, t.panel, int(i) == hotItem_ ? t.accent : t.borderStrong,
                       float(kit::px(4)), int(i) == hotItem_ ? 3 : 1);
            const int type = groups_[size_t(hotGroup_)].types[i];
            drawUnitIcon(c, box, type, e ? paletteOwner(type, e->placing_owner) : 0);
        }
        // The name of what the release picks, on the grid's far side from the ring, where it covers neither.
        std::wstring name;
        if (hotItem_ >= 0) {
            if (const char* u = pf_unit_name(groups_[size_t(hotGroup_)].types[size_t(hotItem_)])) name = widen(u);
        }
        if (!name.empty()) {
            const int w = c.measure(name) + kit::px(16), h = kit::px(24), half = cell / 2 + kit::px(2), gap = kit::px(6);
            int gl = cells_[0].x, gr = gl, gt = cells_[0].y, gb = gt;
            for (const draw::Point& q : cells_) gl = std::min(gl, q.x), gr = std::max(gr, q.x), gt = std::min(gt, q.y), gb = std::max(gb, q.y);
            gl -= half, gr += half, gt -= half, gb += half;
            const bool below = (gt + gb) / 2 >= centre_.y;
            int y = below ? gb + gap : gt - gap - h;
            if (y < 0 || y + h > height()) y = below ? gt - gap - h : gb + gap;
            const int x = std::clamp((gl + gr) / 2 - w / 2, 0, std::max(0, width() - w));
            const Rect pill{x, y, x + w, y + h};
            c.roundBox(pill, t.panel, t.borderStrong, float(h) / 2, 1);
            c.text(pill, name, t.text, draw::kCenter | draw::kMiddle);
        }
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
        case MouseKind::Up:
            if (!pressed_) return true;
            track(e.pt);
            if (e.button == 0 && hotItem_ >= 0) choose();
            else if (e.button != 0 || std::hypot(e.pt.x - centre_.x, e.pt.y - centre_.y) > kit::px(kPieGroups)) close();
            pressed_ = false;
            return true;
        default:
            return true;  // (the wheel: the rings do not move with the map)
        }
    }

    bool key(const draw::KeyEvent& k) override {
        if (k.key == draw::Key::Space && !k.down) {  // letting go: the unit aimed at; on a group or in the middle, nothing
            if (hotItem_ >= 0) choose();
            else close();
        } else if (k.key == draw::Key::Escape && k.down) {
            close();
        }
        return true;  // every key is the pie's while it is up
    }
    bool text(const draw::TextEvent&) override { return true; }
    void captureLost() override {
        if (!closing_) close();
    }

private:
    // "HUMAN LAND UNITS" in a wedge: "Human land units".
    static std::wstring shortLabel(const std::wstring& heading) {
        std::wstring s = heading;
        for (size_t i = 1; i < s.size(); ++i)
            if (s[i] >= L'A' && s[i] <= L'Z') s[i] = wchar_t(s[i] - L'A' + L'a');
        return s;
    }

    // The hot group follows the mouse in the groups' ring; outside it the open group stays, so the way to a unit in
    // its grid may cross other groups' directions. Only a flick from the hole straight past the ring opens by direction.
    void track(draw::Point p) {
        const double dx = p.x - centre_.x, dy = p.y - centre_.y, d = std::hypot(dx, dy);
        const int n = int(groups_.size());
        int group = hotGroup_;
        if (n && d < kit::px(kPieHole)) group = -1;
        else if (n && (d <= kit::px(kPieGroups) || hotGroup_ < 0)) {
            double a = std::atan2(dx, -dy);
            if (a < 0) a += kTurn;
            group = int(a / (kTurn / n) + 0.5) % n;
        }
        if (group != hotGroup_) hotGroup_ = group, layout();
        hotItem_ = itemAt(p);
        invalidate();
    }

    int itemAt(draw::Point p) const {
        const int reach = kit::px(kPieCell) / 2 + kit::px(kPieGap) / 2;
        for (size_t i = 0; i < cells_.size(); ++i)
            if (std::abs(p.x - cells_[i].x) <= reach && std::abs(p.y - cells_[i].y) <= reach) return int(i);
        return -1;
    }

    // The hot group's cells: the palette's grid, in its order, just outside the ring in the group's direction (its
    // near edge touching the ring's edge there), kept inside the map view.
    void layout() {
        cells_.clear();
        hotItem_ = -1;
        if (hotGroup_ < 0) return;
        const int count = int(groups_[size_t(hotGroup_)].types.size());
        if (!count) return;
        const int cols = std::min(count, kPieColumns), rows = (count + cols - 1) / cols;
        const int pitch = kit::px(kPieCell) + kit::px(kPieGap);
        const double w = cols * pitch, h = rows * pitch;
        const double dir = hotGroup_ * kTurn / int(groups_.size()), ux = std::sin(dir), uy = -std::cos(dir);
        // As near as the grid can come along that direction with its nearest point still a gap outside the ring.
        const double clear = kit::px(kPieGroups) + kit::px(kPieGap);
        auto nearest = [&](double t) {
            const double gx = ux * t, gy = uy * t;
            const double nx = std::clamp(0.0, gx - w / 2, gx + w / 2), ny = std::clamp(0.0, gy - h / 2, gy + h / 2);
            return std::hypot(nx, ny);
        };
        double lo = 0, hi = clear + w + h;
        for (int i = 0; i < 30; ++i) {
            const double t = (lo + hi) / 2;
            (nearest(t) >= clear ? hi : lo) = t;
        }
        double left = centre_.x + ux * hi - w / 2, top = centre_.y + uy * hi - h / 2;
        left = std::clamp(left, 0.0, std::max(0.0, width() - w));
        top = std::clamp(top, 0.0, std::max(0.0, height() - h));
        for (int i = 0; i < count; ++i)
            cells_.push_back({int(std::lround(left + (i % cols + 0.5) * pitch)), int(std::lround(top + (i / cols + 0.5) * pitch))});
    }

    void choose() {
        const int type = hotGroup_ >= 0 && hotItem_ >= 0 ? groups_[size_t(hotGroup_)].types[size_t(hotItem_)] : -1;
        close();
        Editor* e = app().ed();
        if (!e || type < 0) return;
        // As a click in the Units palette: the unit to place next.
        if (Document* d = app().doc()) d->recentUnits = pfe::recentPicked(d->recentUnits, type);
        e->placing_type = type;
        e->SetTool(Tool::kPlace);
        if (const char* n = pf_unit_name(type)) app().status(widen(n));
        app().editorChanged();
    }

    void close() {
        if (closing_ || !parent()) return;
        closing_ = true;
        if (draw::Host* h = host()) h->capture(*this, false);
        MapView* map = map_;
        parent()->remove(*this);
        if (map) map->focus();
    }

    std::vector<PieGroup> groups_;
    std::vector<draw::Point> cells_;
    draw::Point centre_{};
    int hotGroup_ = -1, hotItem_ = -1;
    bool closing_ = false, pressed_ = false;
    MapView* map_ = nullptr;
};

UnitPie& unitPie() {
    static UnitPie p;
    return p;
}

// The ring's key, as the keymap has it now: Space held is the palette only while Space is still the ring's key.
bool spaceIsRingKey() {
    for (const pfe::KeySeq& k : app().keymap.keys("view.terrainRing"))
        if (pfe::keysText(k) == "Space") return true;
    return false;
}

}  // namespace

void terrainRingCommand() {
    if (app().main && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_SPACE]) {
        MapView& map = app().main->mapView();
        if (map.shown() && map.width() > 0) {
            map.focus();  // (the release goes to the pie, which takes the keyboard from the map)
            if (openHeldPalette(map)) return;
        }
    }
    app().later(openTerrainRing);
}

bool openHeldPalette(MapView& map) {
    Editor* e = app().ed();
    if (!e || !map.shown() || map.width() <= 0 || !spaceIsRingKey()) return false;
    const draw::Point at = map.host() ? map.host()->mouse(map) : draw::Point{-1, -1};
    if (e->mode() == Mode::kTerrain) {
        ring().open(map, at, true);
        return true;
    }
    if (e->mode() == Mode::kUnit) {
        unitPie().open(map, at);
        return true;
    }
    return false;
}

}  // namespace pfapp
