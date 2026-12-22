#include "selection_bar.h"

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

#include "app.h"
#include "app_commands.h"
#include "canvas_imgui.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "tips.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// ------------------------------------------------------------------ the bar

struct Item {
    std::string command;  // empty: a line between two groups
    UiIcon icon = UiIcon::Count;
    bool player = false;  // the player chip: a menu of the players
    std::wstring text;    // a word in place of an icon that would not say it
};

constexpr int kBarH = 36, kButton = 30, kChip = 44, kLine = 9, kPad = 3;

class SelectionBar : public draw::View {
public:
    std::vector<Item> items;

    static int widthOf(const Item& i) {
        if (!i.text.empty()) return ui::kit_sdl::measureText(i.text, 0, 0).x + kit::px(16);
        return kit::px(i.player ? kChip : i.command.empty() ? kLine : kButton); }
    int wantedWidth() const {
        int w = 2 * kit::px(kPad);
        for (const Item& i : items) w += widthOf(i);
        return w;
    }
    int itemAt(draw::Point p) const {
        int x = kit::px(kPad);
        for (size_t i = 0; i < items.size(); ++i) {
            const int w = widthOf(items[i]);
            if (p.x >= x && p.x < x + w && p.y >= 0 && p.y < height()) return items[i].command.empty() && !items[i].player ? -1 : int(i);
            x += w;
        }
        return -1;
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.roundBox({0, 0, width(), height()}, t.panel, t.borderStrong, float(kit::px(kit::kPanelRadius)));
        int x = kit::px(kPad);
        for (size_t i = 0; i < items.size(); ++i) {
            const Item& it = items[i];
            const int w = widthOf(it);
            const Rect r{x, kit::px(kPad), x + w, height() - kit::px(kPad)};
            x += w;
            if (it.command.empty() && !it.player) {
                c.fill({(r.left + r.right) / 2, r.top + kit::px(5), (r.left + r.right) / 2 + 1, r.bottom - kit::px(5)}, t.border);
                continue;
            }
            const bool can = it.player || app().canRun(it.command), hot = can && hot_ == int(i);
            if (hot) c.roundBox(r, t.ctlHot, draw::kNone, float(kit::px(kit::kRadius)));
            if (it.player) {
                paintPlayer(c, r);
                continue;
            }
            if (!it.text.empty()) {
                c.text(r, it.text, !can ? t.faint : hot ? t.text : t.dim, draw::kCenter | draw::kMiddle);
                continue;
            }
            const bool danger = it.command == "edit.delete";
            c.icon(r, int(it.icon), !can ? t.faint : hot && danger ? t.bad : hot ? t.text : t.dim, kit::px(16));
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = e.kind == draw::MouseKind::Leave ? -1 : itemAt(e.pt);
        if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && at != hot_) hot_ = at, invalidate();
        // The wheel and the middle button stay the map's: the bar must not be a hole in it.
        if (e.kind == draw::MouseKind::Wheel || e.kind == draw::MouseKind::Pinch || e.kind == draw::MouseKind::SmartZoom || e.button == 2) return false;
        if (e.kind == draw::MouseKind::Up && e.button == 0 && at >= 0) {
            if (items[size_t(at)].player) playerMenu(at);
            else if (const std::string id = items[size_t(at)].command; app().canRun(id)) app().later([id] { app().run(id); });
            else app().refused(id);
        }
        return true;
    }
    draw::Cursor cursor(draw::Point p) override { return itemAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point p) override {
        const int at = itemAt(p);
        return at < 0 ? std::wstring() : items[size_t(at)].player ? std::wstring(pfe::tr(L"The player that owns the selected units (keys 1 to 8)")) : commandTip(items[size_t(at)].command);
    }

private:
    // The owner's color, or two colors when the selection has several.
    void paintPlayer(draw::Canvas& c, Rect r) {
        const kit::Theme& t = kit::theme();
        std::vector<int> owners;
        for (int i : app().ed()->selected()) {
            pf_unit u{};
            if (pf_map_unit(app().ed()->map(), i, &u) == PF_OK && std::find(owners.begin(), owners.end(), u.owner) == owners.end()) owners.push_back(u.owner);
            if (owners.size() > 1) break;
        }
        const int s = kit::px(16), x = r.left + kit::px(6), y = (r.top + r.bottom - s) / 2;
        auto color = [](int p) {
            const uint32_t v = pf_player_color(p);
            return draw::rgb(int(v >> 16 & 255), int(v >> 8 & 255), int(v & 255));
        };
        if (owners.size() > 1) c.roundBox({x + kit::px(4), y, x + kit::px(4) + s, y + s}, color(owners[1]), t.borderHot, float(kit::px(4)));
        if (!owners.empty()) c.roundBox({x, y, x + s, y + s}, color(owners[0]), t.borderHot, float(kit::px(4)));
        c.icon({r.right - kit::px(18), r.top, r.right - kit::px(2), r.bottom}, int(UiIcon::Dropdown), t.dim, kit::px(16));
    }
    void playerMenu(int at) {
        std::vector<kit::MenuItem> menu;
        for (int p : playerSlots()) menu.push_back(app().item("edit.assign." + std::to_string(p)));
        int x = kit::px(kPad);
        for (int i = 0; i < at; ++i) x += widthOf(items[size_t(i)]);
        contextMenu(*this, {x, height()}, std::move(menu), pfe::tr(L"the selection bar"));
    }
    int hot_ = -1;
};

// ------------------------------------------------------------------ the notice

constexpr int kNoticeMs = 4500;

class Notice : public draw::View {
public:
    std::wstring text;
    int level = 0, timer = 0;
    bool pressed = false;
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const draw::Color tone = level >= 2 ? t.bad : t.warn;
        c.roundBox({0, 0, width(), height()}, t.panel, tone, float(kit::px(kit::kPanelRadius)));
        const int pad = kit::px(12), is = kit::px(16);
        c.icon({pad, 0, pad + is, height()}, int(level >= 2 ? UiIcon::Error : UiIcon::Warning), tone, is);
        const Rect box{pad + is + kit::px(8), kit::px(8), width() - pad, height() - kit::px(8)};
        c.text(box, text, t.text, draw::kWrap);
    }
    bool mouse(const draw::MouseEvent& e) override {
        // As the bar: moving and zooming the map go through. And only a click of its own closes it: a refused paste shows
        // it under a button that is still down.
        if (e.kind == draw::MouseKind::Wheel || e.kind == draw::MouseKind::Pinch || e.kind == draw::MouseKind::SmartZoom || e.button == 2) return false;
        if (e.kind == draw::MouseKind::Leave) pressed = false;
        if (e.kind == draw::MouseKind::Down && e.button == 0) pressed = true;
        if (e.kind == draw::MouseKind::Up && e.button == 0 && std::exchange(pressed, false)) app().later([] { showNotice({}, 0); });
        return true;
    }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return pfe::tr(L"Close"); }
};

struct Over {
    SelectionBar bar;
    Notice notice;
};
// The two views, in the map view while there is one (they go with it: the main window ends before the statics).
Over* over() {
    static Over o;
    if (!app().main) return nullptr;
    MapView& map = app().main->mapView();
    if (o.bar.parent() != &map) {
        map.add(o.bar, {}), map.add(o.notice, {});
        o.bar.setVisible(false), o.notice.setVisible(false);
    }
    return &o;
}

// What the bar offers now, and beside what (`tiles`: empty for the bottom of the view).
std::vector<Item> itemsNow(pfwin::TileRect& tiles) {
    Editor* e = app().ed();
    MapView& map = app().main->mapView();
    if (!e || !selectionBarOn() || map.stroking() || map.resizing()) return {};
    if (e->pasting())
        return {{"edit.rotateClip", UiIcon::TurnRight}, {"edit.flipClip", UiIcon::MirrorLeftRight}, {"edit.mirrorClip", UiIcon::MirrorTopBottom}, {}, {"edit.selectNone", UiIcon::Close}};
    if (e->mode() == Mode::kUnit && e->tool() == Tool::kSelect && e->HasSelection()) {
        tiles = e->SelectionBounds();
        return {{"", UiIcon::Count, true}, {}, {"unit.properties", UiIcon::Settings}, {"edit.duplicate", UiIcon::Duplicate}, {"edit.copy", UiIcon::Copy},
                {"edit.sameType", UiIcon::Count, false, pfe::tr(L"Same type")}, {}, {"edit.delete", UiIcon::Delete}};
    }
    if (e->mode() == Mode::kTerrain && Editor::IsTerrainSelectTool(e->tool()) && !e->terrain_selection().empty()) {
        tiles = e->terrain_selection();
        return {{"edit.fill", UiIcon::Fill}, {"edit.copyTerrain", UiIcon::Copy}, {"customTerrain.save", UiIcon::StampSave}, {"map.randomShades", UiIcon::Shuffle}, {},
                {"select.grow", UiIcon::Count, false, pfe::tr(L"Grow")}, {"select.shrink", UiIcon::Count, false, pfe::tr(L"Shrink")}, {"edit.selectNone", UiIcon::Close}};
    }
    return {};
}

void placeNotice(Notice& n, const MapView& map) {
    if (n.text.empty() || map.width() < kit::px(160)) return n.setVisible(false);
    const int pad = kit::px(12), side = pad + kit::px(16) + kit::px(8) + pad;
    const int most = std::min(map.width() - 2 * kit::px(16), kit::px(560)) - side;
    draw::Point s = ui::kit_sdl::measureText(n.text, 0, 0);
    if (s.x > most) s = ui::kit_sdl::measureText(n.text, most, draw::kWrap), s.x = most;
    const int w = s.x + side + kit::px(2), h = s.y + kit::px(16), x = (map.width() - w) / 2, y = map.height() - h - kit::px(16);
    n.setFrame({x, y, x + w, y + h});
    n.setVisible(true);
}

}  // namespace

bool selectionBarOn() { return app().number("View/SelectionBar", 1) != 0; }

void selectionBarPlace() {
    Over* o = over();
    if (!o) return;
    const MapView& map = app().main->mapView();
    placeNotice(o->notice, map);
    pfwin::TileRect tiles;
    o->bar.items = itemsNow(tiles);
    const int w = o->bar.wantedWidth(), h = kit::px(kBarH), edge = kit::px(10);
    if (o->bar.items.empty() || w + 2 * edge > map.width() || h + 2 * edge > map.height()) return o->bar.setVisible(false);
    int x = (map.width() - w) / 2, y = map.height() - h - kit::px(16);
    if (tiles.empty()) {
        if (o->notice.visible()) y = o->notice.frame().top - h - kit::px(8);
    } else {
        const Rect r = map.tilesOnScreen(tiles.x, tiles.y, tiles.w, tiles.h);
        if (r.right < 0 || r.bottom < 0 || r.left > map.width() || r.top > map.height()) return o->bar.setVisible(false);
        // Over the selection; under it when there is no room; at the bottom of the view when it fills that.
        const int gap = kit::px(10);
        x = std::clamp((r.left + r.right - w) / 2, edge, map.width() - w - edge);
        y = r.top - gap - h >= edge ? r.top - gap - h : r.bottom + gap + h <= map.height() - edge ? r.bottom + gap : y;
    }
    o->bar.setFrame({x, y, x + w, y + h});
    o->bar.setVisible(true);
    o->bar.invalidate();
}

void showNotice(const std::wstring& text, int level) {
    Over* o = over();
    if (!o) return;
    Notice& n = o->notice;
    if (n.timer && app().host) app().host->cancelTimer(n.timer), n.timer = 0;
    n.text = text, n.level = level, n.pressed = false;
    if (!text.empty() && app().host)
        n.timer = app().host->timer(kNoticeMs, [] {
            if (Over* v = over()) v->notice.timer = 0;
            showNotice({}, 0);
        });
    selectionBarPlace();
    n.invalidate();
}

namespace {
void addCommands() {
    defineCommand("view.selectionBar", "Selection &bar on map", "View", {}, [] {
            app().setNumber("View/SelectionBar", selectionBarOn() ? 0 : 1);
            selectionBarPlace();
            app().main->menusChanged();
        },
        [] { return true; }, [] { return selectionBarOn(); });
}
MoreCommands reg(addCommands);
}  // namespace

}  // namespace pfapp
