// The Display card (StarDraft's OBJ-77, View > Display, the eye in the tool bar): every way the map can be drawn, as a
// row with an eye, in groups; the mouse over a row shows that overlay at once and a click keeps it. Each eye runs the
// overlay's own command, so the card, the View menu and the keys agree. Turn Off All leaves only the map. While an
// overlay is on, the eye in the tool bar has a dot (anyOverlayOn), so a map that looks wrong shows why.
//
// Also here: the pathing overlay's commands (the walkable ground in islands, the routes between start locations), the
// Rush Distance card, View > Go to Start and the map motion settings of Options > Map (the glides, what the wheel and the middle button do).

#include <algorithm>
#include <memory>

#include "app_commands.h"
#include "display_card.h"
#include "floating_card.h"
#include "main_window.h"
#include "terrain_panel.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

bool haveDoc() { return app().doc() != nullptr; }
Editor& E() { return *app().ed(); }
MapView& view() { return app().main->mapView(); }
void overlayChanged() {
    if (!app().main) return;
    view().redrawAll();
    app().editorChanged();
}

bool commandOn(const char* id) {
    const pfe::Command* c = app().commands.find(id);
    return c && c->isChecked();
}

// ------------------------------------------------------------------ the rows

struct Row {
    const wchar_t* label;
    std::function<void()> run;
    std::function<bool()> on;
    const char* command = nullptr;  // its tooltip's key
};
struct Group {
    const wchar_t* name;
    std::vector<Row> rows;
};

Row cmdRow(const wchar_t* label, const char* id) {
    return {label, [id] { app().run(id); }, [id] { return commandOn(id); }, id};
}
// A layer of the terrain (one at a time): the eye turns it on, or off to none.
Row layerRow(const wchar_t* label, int overlay, const char* id) {
    return {label, [overlay] {
                if (!haveDoc()) return;
                E().overlay = E().overlay == overlay ? PF_OVERLAY_NONE : overlay;
                overlayChanged();
            },
            [overlay] { return haveDoc() && E().overlay == overlay; }, id};
}

std::vector<Group> groups() {
    return {
        {L"", {cmdRow(pfe::tr(L"Grid"), "view.grid")}},
        // Each layer of what the map holds (VIEW-79): not overlays, so Turn Off All and the dot leave them.
        {L"Map content",
         {cmdRow(pfe::tr(L"Terrain"), "view.content.terrain"), cmdRow(pfe::tr(L"Ground units"), "view.content.ground"), cmdRow(pfe::tr(L"Flying units"), "view.content.air"),
          cmdRow(pfe::tr(L"Buildings"), "view.content.buildings"), cmdRow(pfe::tr(L"Start locations"), "view.content.starts"), cmdRow(pfe::tr(L"Animated water"), "view.water")}},
        {L"Markers",
         {cmdRow(pfe::tr(L"Resources and start locations"), "view.special"), cmdRow(pfe::tr(L"Too close to a gold mine"), "view.mineZones"),
          cmdRow(pfe::tr(L"Active and passive"), "view.activity"),
          cmdRow(pfe::tr(L"Sight and range of the selection"), "view.reach"), cmdRow(pfe::tr(L"Symmetry axes"), "view.symAxes"),
          cmdRow(pfe::tr(L"Locations"), "view.locations")}},
        {L"Ground",
         {layerRow(pfe::tr(L"Passability"), PF_OVERLAY_MOVEMENT, "view.passability"), layerRow(pfe::tr(L"Regions"), PF_OVERLAY_REGIONS, "view.layer.regions"),
          layerRow(pfe::tr(L"Tile numbers"), PF_OVERLAY_TILES, "view.layer.tiles"), cmdRow(pfe::tr(L"Walkable ground"), "view.pathing.islands"),
          cmdRow(pfe::tr(L"Rush routes"), "view.pathing.routes")}},
        // StarDraft's TER-83, one at a time (terrain_extras.cpp).
        {L"Terrain flags",
         {cmdRow(pfe::tr(L"Walkable"), "view.flag.walkable"), cmdRow(pfe::tr(L"Buildable"), "view.flag.buildable"), cmdRow(pfe::tr(L"Water"), "view.flag.water"),
          cmdRow(pfe::tr(L"Forest"), "view.flag.forest"), cmdRow(pfe::tr(L"Rock"), "view.flag.rock"), cmdRow(pfe::tr(L"Wall"), "view.flag.wall")}},
    };
}

class DisplayPanel : public draw::View {
public:
    DisplayPanel() {
        groups_ = groups();
        for (Group& g : groups_)
            for (Row& r : g.rows) rows_.push_back(&r);
    }
    static int rowH() { return kit::px(28); }
    static int headH(const Group& g) { return *g.name ? kit::px(30) : kit::px(4); }
    static draw::Point preferredSize() {
        int h = kit::px(4);
        for (const Group& g : groups()) h += headH(g) + int(g.rows.size()) * rowH();
        return {kit::px(272), h + kit::px(12) + kit::px(kit::kButtonH) + FloatingCard::pad()};
    }
    void closing() {
        endPreview();
        hover_ = -1;
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int W = width();
        c.fill({0, 0, W, height()}, t.panel);
        rects_.clear();
        const int pad = FloatingCard::pad();
        int y = kit::px(4);
        for (const Group& g : groups_) {
            if (*g.name) {
                c.text({pad, y, W - pad, y + headH(g) - kit::px(4)}, g.name, t.dim, draw::kBottom | draw::kLeft);
                c.fill({pad, y + headH(g) - 1, W - pad, y + headH(g)}, t.border);
            }
            y += headH(g);
            for (const Row& r : g.rows) {
                const draw::Rect rr{pad / 2, y, W - pad / 2, y + rowH()};
                const int i = int(rects_.size());
                rects_.push_back(rr);
                if (i == hover_) c.roundBox(rr, t.rowHot, t.rowHot, float(kit::px(4)));
                const bool on = r.on();
                c.icon({rr.left + kit::px(4), rr.top, rr.left + kit::px(28), rr.bottom}, int(on ? UiIcon::Show : UiIcon::ShowOff),
                       on ? t.accent : i == hover_ ? t.text : t.faint, kit::px(16));
                c.text({rr.left + kit::px(34), rr.top, rr.right, rr.bottom}, r.label, on ? t.text : t.dim, draw::kMiddle | draw::kLeft | draw::kEllipsis);
                y += rowH();
            }
        }
        y += kit::px(12);
        off_ = {pad, y, W - pad, y + kit::px(kit::kButtonH)};
        const bool hot = hover_ == int(rows_.size());
        c.roundBox(off_, hot ? t.ctlHot : t.ctl, t.border, float(kit::px(kit::kRadius)));
        c.text(off_, L"Turn off all overlays", anyOverlayOn() ? t.text : t.faint, draw::kCenter | draw::kMiddle);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = rowAt(e.pt);
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (at != hover_) {
                hover_ = at;
                startPreview(at);
                invalidate();
            }
            return true;
        case draw::MouseKind::Leave:
            hover_ = -1;
            endPreview();
            invalidate();
            return true;
        case draw::MouseKind::Down:
            if (e.button != 0) return true;
            if (at == int(rows_.size())) {
                endPreview();
                turnOffAllOverlays();
            } else if (at >= 0) {
                // A click keeps what the preview shows; on a row that was on, it turns it off.
                if (previewing_) previewing_ = false;
                else rows_[size_t(at)]->run();
            }
            invalidate();
            return true;
        default:
            return true;
        }
    }
    draw::Cursor cursor(draw::Point pt) override { return rowAt(pt) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point pt) override {
        const int at = rowAt(pt);
        if (at < 0 || at >= int(rows_.size()) || !rows_[size_t(at)]->command) return {};
        const auto& keys = app().keymap.keys(rows_[size_t(at)]->command);
        return keys.empty() ? std::wstring() : widen(pfe::keysText(keys.front()));
    }

private:
    int rowAt(draw::Point pt) const {
        for (size_t i = 0; i < rects_.size(); ++i)
            if (rects_[i].contains(pt)) return int(i);
        return off_.contains(pt) ? int(rows_.size()) : -1;
    }
    std::vector<bool> states() const {
        std::vector<bool> v;
        for (const Row* r : rows_) v.push_back(r->on());
        return v;
    }
    void endPreview() {
        if (!previewing_) return;
        previewing_ = false;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i]->on() != before_[i]) rows_[i]->run();
    }
    // The mouse over a row that is off shows its overlay until it leaves (a click keeps it).
    void startPreview(int row) {
        endPreview();
        if (row < 0 || row >= int(rows_.size()) || rows_[size_t(row)]->on() || !haveDoc()) return;
        before_ = states();
        previewing_ = true;
        rows_[size_t(row)]->run();
    }

    std::vector<Group> groups_;
    std::vector<Row*> rows_;
    std::vector<draw::Rect> rects_;
    draw::Rect off_{};
    int hover_ = -1;
    bool previewing_ = false;
    std::vector<bool> before_;
};

DisplayPanel& displayPanel() {
    static DisplayPanel p;
    return p;
}
FloatingCard& displayCard() {
    static FloatingCard card(L"Display", displayPanel(), [] {
        displayPanel().closing();
        app().editorChanged();
    });
    return card;
}

// ------------------------------------------------------------------ Rush Distance

class RushPanel : public draw::View {
public:
    static int rowH() { return kit::px(30); }
    static draw::Point sizeFor(int routes) {
        return {kit::px(300), FloatingCard::pad() + std::max(1, routes) * rowH() + kit::px(26) + FloatingCard::pad()};
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const int W = width(), pad = FloatingCard::pad();
        c.fill({0, 0, W, height()}, t.panel);
        rects_.clear();
        if (!haveDoc()) return;
        const MapView::Pathing& p = view().pathing();
        if (int(p.routes.size()) != shownRoutes_) {
            shownRoutes_ = int(p.routes.size());
            app().later([] { refreshRushCard(); });
        }
        int y = pad;
        if (p.routes.empty())
            c.text({pad, y, W - pad, y + rowH()}, p.starts.size() < 2 ? L"Place two start locations or more." : L"", t.dim, draw::kMiddle | draw::kLeft);
        auto swatch = [&](int player, int x, int yy) {
            const uint32_t col = pf_player_color(player);
            const draw::Color cc = draw::rgb(int(col >> 16 & 255), int(col >> 8 & 255), int(col & 255));
            c.roundBox({x, yy + kit::px(9), x + kit::px(12), yy + kit::px(21)}, cc, t.border, float(kit::px(2)));
        };
        for (size_t i = 0; i < p.routes.size(); ++i) {
            const pfe::Route& r = p.routes[i];
            const draw::Rect rr{pad / 2, y, W - pad / 2, y + rowH()};
            rects_.push_back(rr);
            if (int(i) == view().highlightRoute) c.roundBox(rr, t.rowHot, t.rowHot, float(kit::px(4)));
            const pfe::StartPoint& a = p.starts[size_t(r.from)];
            const pfe::StartPoint& b = p.starts[size_t(r.to)];
            int x = rr.left + kit::px(6);
            swatch(a.player, x, y);
            c.text({x + kit::px(16), y, x + kit::px(36), y + rowH()}, format(L"%d", a.player + 1), t.text, draw::kMiddle | draw::kLeft);
            x += kit::px(36);
            swatch(b.player, x, y);
            c.text({x + kit::px(16), y, x + kit::px(36), y + rowH()}, format(L"%d", b.player + 1), t.text, draw::kMiddle | draw::kLeft);
            x += kit::px(40);
            const std::wstring what = r.reachable ? format(pfe::tr(L"%d tiles, about %.0f s"), r.steps, pfe::walkSeconds(r.steps)) : std::wstring(pfe::tr(L"No way on foot"));
            c.text({x, y, rr.right - kit::px(6), y + rowH()}, what, r.reachable ? t.text : t.warn, draw::kMiddle | draw::kLeft | draw::kEllipsis);
            y += rowH();
        }
        if (p.routes.empty()) y += rowH();
        c.text({pad, y, W - pad, y + kit::px(26)}, L"A footman at Normal speed, round buildings.", t.faint, draw::kMiddle | draw::kLeft | draw::kEllipsis);
    }
    bool mouse(const draw::MouseEvent& e) override {
        int at = -1;
        for (size_t i = 0; i < rects_.size(); ++i)
            if (rects_[i].contains(e.pt)) at = int(i);
        if (e.kind == draw::MouseKind::Leave) at = -1;
        if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && at != view().highlightRoute) {
            view().highlightRoute = at;
            view().invalidate();
            invalidate();
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && at >= 0) {
            // The route in view: its tiles' box, glided to.
            const pfe::Route& r = view().pathing().routes[size_t(at)];
            if (!r.path.empty()) {
                int x0 = r.path[0].first, y0 = r.path[0].second, x1 = x0, y1 = y0;
                for (auto [x, y] : r.path) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                view().fitRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
            }
        }
        return true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const draw::Rect& r : rects_)
            if (r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    int shownRoutes_ = -1;

private:
    std::vector<draw::Rect> rects_;
};

RushPanel& rushPanel() {
    static RushPanel p;
    return p;
}
FloatingCard& rushCard() {
    static FloatingCard card(L"Rush distance", rushPanel(), [] {
        view().highlightRoute = -1;
        app().editorChanged();
    });
    return card;
}

// ------------------------------------------------------------------ the commands

void addCommands() {
    defineCommand("view.display", "&Display options", "View/&Display", {}, [] {
            if (displayCard().isShown()) displayCard().closeCard();
            else displayCard().show(DisplayPanel::preferredSize());
        },
        [] { return app().main != nullptr; }, [] { return app().main && displayCard().isShown(); });
    defineCommand("view.offAll", "&Turn off all overlays", "View/&Display", {}, [] { turnOffAllOverlays(); }, [] { return anyOverlayOn(); });
    defineCommand("view.passability", "&Passability", "View/&Display", {}, [] {
            E().overlay = E().overlay == PF_OVERLAY_MOVEMENT ? PF_OVERLAY_NONE : PF_OVERLAY_MOVEMENT;
            overlayChanged();
        },
        haveDoc, [] { return haveDoc() && E().overlay == PF_OVERLAY_MOVEMENT; });
    defineCommand("view.pathing.islands", "&Walkable ground", "View/&Display", {}, [] {
            view().showIslands = !view().showIslands;
            overlayChanged();
        },
        haveDoc, [] { return app().main && view().showIslands; });
    defineCommand("view.pathing.routes", "&Rush routes", "View/&Display", {}, [] {
            view().showRoutes = !view().showRoutes;
            overlayChanged();
        },
        haveDoc, [] { return app().main && view().showRoutes; });
    defineCommand("view.symAxes", "S&ymmetry axes", "View/&Display", {}, [] {
            view().showSymmetryAxes = !view().showSymmetryAxes;
            app().setNumber("View/SymmetryAxes", view().showSymmetryAxes);
            overlayChanged();
        },
        [] { return app().main != nullptr; }, [] { return app().main && view().showSymmetryAxes; });
    // View > Map Content: each layer shown or left out (pf_hide_layer); a hidden layer stays on the map.
    struct Layer {
        const char* id;
        const char* label;
        int bit;
    };
    static const Layer kLayers[] = {{"terrain", "&Terrain", PF_HIDE_TERRAIN},
                                    {"ground", "&Ground units", PF_HIDE_GROUND_UNITS},
                                    {"air", "&Flying units", PF_HIDE_AIR_UNITS},
                                    {"buildings", "&Buildings", PF_HIDE_BUILDINGS},
                                    {"starts", "&Start locations", PF_HIDE_START_LOCATIONS}};
    for (const Layer& l : kLayers) {
        const int bit = l.bit;
        defineCommand(std::string("view.content.") + l.id, l.label, "View/Map &content", {}, [bit] {
                E().hidden_layers ^= bit;
                overlayChanged();
            },
            haveDoc, [bit] { return haveDoc() && !(E().hidden_layers & bit); });
    }
    // The zone where a town hall may not stand, round each gold mine (OBJ-81).
    defineCommand("view.mineZones", "Too close to Gold &Mine", "View/&Display", {}, [] {
            view().showMineZones = !view().showMineZones;
            overlayChanged();
        },
        haveDoc, [] { return app().main && view().showMineZones; });
    menuGapBefore("view.offAll");
    menuGapBefore("view.passability");

    defineCommand("tools.rush", "&Rush distance", "Map", {}, [] {
            if (rushCard().isShown()) return rushCard().closeCard();
            view().showRoutes = true;
            overlayChanged();
            rushPanel().shownRoutes_ = int(view().pathing().routes.size());
            rushCard().show(RushPanel::sizeFor(rushPanel().shownRoutes_));
        },
        haveDoc, [] { return app().main && rushCard().isShown(); });

    // View > Go to Start: one item a player, greyed where the map has no start location for that player.
    for (int p = 0; p < 8; ++p) {
        auto start = [p](int& x, int& y) {
            if (!haveDoc()) return false;
            for (const pfe::StartPoint& s : pfe::startPoints(app().doc()->map))
                if (s.player == p) return x = s.x, y = s.y, true;
            return false;
        };
        defineCommand("view.gotoStart." + std::to_string(p), "Player " + std::to_string(p + 1), "View/&Go to start", {}, [start] {
                int x = 0, y = 0;
                if (start(x, y)) view().centreOn(x, y);
            },
            [start] {
                int x = 0, y = 0;
                return start(x, y);
            });
    }

    // Options > Map (not a menu: settings are set once and left, StarDraft's SHL-92): the glides, and what the wheel and the middle button do. Settings; defaults as before.
    auto tick = [](const char* setting, int fallback) {
        return [setting, fallback] { app().setNumber(setting, app().number(setting, fallback) ? 0 : 1), app().editorChanged(); };
    };
    auto ticked = [](const char* setting, int fallback) { return [setting, fallback] { return app().number(setting, fallback) != 0; }; };
    defineCommand("view.smoothZoom", "Smooth &zoom", "Options", {}, tick("View/SmoothZoom", 1), [] { return true; },
                  ticked("View/SmoothZoom", 1));
    defineCommand("view.smoothPan", "Smooth &pan", "Options", {}, tick("View/SmoothPan", 1), [] { return true; }, ticked("View/SmoothPan", 1));
    // (view.wheelZooms and View/WheelZooms are retired: the wheel always zooms at the mouse, VIEW-21.)
    defineCommand("view.middleScrolls", "&Middle button pans map", "Options", {}, tick("View/MiddleScrolls", 0),
                  [] { return true; }, ticked("View/MiddleScrolls", 0));
    menuGapBefore("view.middleScrolls");
    menuGapBefore("View/&Display");
}

MoreCommands reg(addCommands);

}  // namespace

bool anyOverlayOn(bool markers) {
    if (!app().main || !haveDoc()) return false;
    const Editor& e = E();
    const MapView& v = view();
    return (markers && e.mark_special_units) || e.show_activity || e.overlay != PF_OVERLAY_NONE || v.showReach || v.showIslands || v.showRoutes ||
           v.showMineZones || terrainFlagView() >= 0;
}

void turnOffAllOverlays() {
    if (!app().main || !haveDoc()) return;
    Editor& e = E();
    e.mark_special_units = false;
    e.show_activity = false;
    e.overlay = PF_OVERLAY_NONE;
    MapView& v = view();
    if (v.showReach) app().setNumber("View/Reach", 0);
    v.showReach = v.showIslands = v.showRoutes = v.showMineZones = false;
    terrainFlagView() = -1;
    overlayChanged();
    app().status(pfe::tr(L"Turned every overlay off"));
}

void refreshRushCard() {
    if (!app().main || !rushCard().isShown()) return;
    if (!haveDoc()) return rushCard().closeCard();
    rushCard().resizeContent(RushPanel::sizeFor(int(view().pathing().routes.size())));
}

}  // namespace pfapp
