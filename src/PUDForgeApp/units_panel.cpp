// The Units panel: the player the next unit is for, and every unit the editor places, by race and kind, in the game's
// own portraits. Clicking a cell is what "place this" means, so there is no Place button to disagree with it.
// A search box filters the cells by name (StarDraft's palette search, VIEW-9); the map's last eight picks lead the grid
// as Recent; a size change keeps the picked cell where it was (SHL-140); in a floating palette Ctrl+wheel zooms the
// cells with the one under the pointer kept under it (SHL-141).

#include <algorithm>
#include <cwctype>

#include "map_window.h"
#include "app_commands.h"
#include "button.h"
#include "check_box.h"
#include "dropdown.h"
#include "icon_button.h"
#include "main_window.h"
#include "menu.h"
#include "panel.h"
#include "recent_files.h"
#include "res/ui_icons.h"
#include "scroll_view.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

constexpr int kCellPreferred = 48;  // at 100 %: five across in the panel's usual width, big enough to tell a Knight from a Paladin
constexpr int kCellScaled = 44;     // a 38-pixel portrait at its own size, inside the selected cell's band
constexpr int kFewest = 3, kMost = 6;
constexpr int kGap = 3;
constexpr int kHeadingH = 22;
constexpr int kZoomLeast = 100, kZoomMost = 400;  // a floating palette's Ctrl+wheel zoom, of kCellScaled

std::wstring lowered(std::wstring s) {
    for (wchar_t& ch : s) ch = wchar_t(std::towlower(ch));
    return s;
}

// The cells and their headings. Its own height is what the rows need; the scroll view shows a part of it.
class UnitGrid : public draw::View {
public:
    struct Entry {
        std::wstring heading;  // non-empty: a heading, not a cell
        int type = -1;
        Rect rect;
    };

    std::function<void(int)> onPick;
    std::function<void(int, draw::Point)> onMenu;  // type: -1 when not over a cell
    bool scaled = false;                            // paletteScaled: the cell holds, the width decides the count
    int zoom = 100;                                 // (scaled) the cell's size in percent of kCellScaled
    int owner = 15;                                 // whose colours the cells are in (the panel's player)
    std::function<bool(const draw::MouseEvent&)> onZoomWheel;  // Ctrl+wheel (true: taken)

    void setEntries(std::vector<Entry> e) {
        entries_ = std::move(e);
        hot_ = -1;
        place();
        invalidate();
    }
    void setSelected(int type) {
        if (type != selected_) selected_ = type, invalidate();
    }
    Rect cellOf(int type) const {
        for (const Entry& e : entries_)
            if (e.heading.empty() && e.type == type) return e.rect;
        return {};
    }

    // Places the cells at `w` and returns the height they need.
    int place() {
        const int w = width();
        const int gap = kit::px(kGap), pad = kit::px(4);
        const int inner = std::max(1, w - 2 * pad);
        const int scaledCell = kit::px(kCellScaled) * zoom / 100;
        const int per = scaled ? std::max(1, (inner + gap) / (scaledCell + gap))
                               : std::clamp((inner + gap) / (kit::px(kCellPreferred) + gap), kFewest, kMost);
        const int cell = scaled ? scaledCell : std::max(8, (inner - gap * (per - 1)) / per);
        int y = 0, col = 0;
        for (Entry& e : entries_) {
            if (!e.heading.empty()) {
                if (col) y += cell + gap, col = 0;
                e.rect = {pad, y, w - pad, y + kit::px(kHeadingH)};
                y += kit::px(kHeadingH);
                continue;
            }
            if (col == per) col = 0, y += cell + gap;
            const int x = pad + col * (cell + gap);
            e.rect = {x, y, x + cell, y + cell};
            ++col;
        }
        if (col) y += cell + gap;
        return y + pad;
    }

    void resized() override { place(); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        for (size_t i = 0; i < entries_.size(); ++i) {
            const Entry& en = entries_[i];
            if (!en.heading.empty()) {
                c.text({en.rect.left, en.rect.top + kit::px(6), en.rect.right, en.rect.bottom}, en.heading, t.dim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                continue;
            }
            const bool sel = en.type == selected_, hot = int(i) == hot_;
            c.fill(en.rect, sel ? t.sel : hot ? t.ctlHot : t.ctl);
            // The selected cell's picture sits inside an accent band, so it still reads as itself.
            const int inset = sel ? kit::px(3) : 0;
            const Rect inner{en.rect.left + inset, en.rect.top + inset, en.rect.right - inset, en.rect.bottom - inset};
            c.pushClip(inner);
            drawUnitIcon(c, inner, en.type, paletteOwner(en.type, owner));
            c.popClip();
            if (sel) c.frame(en.rect, t.accent, kit::px(2));
            else if (hot) c.frame(en.rect, t.borderHot);
        }
    }

    bool empty() const { return entries_.empty(); }
    int hitType(draw::Point p) const {
        const int h = hit(p);
        return h < 0 ? -1 : entries_[size_t(h)].type;
    }
    int hit(draw::Point p) const {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (entries_[i].heading.empty() && entries_[i].rect.contains(p)) return int(i);
        return -1;
    }
    bool mouse(const draw::MouseEvent& m) override {
        if (m.kind == draw::MouseKind::Wheel && (m.mods & draw::kCtrl) && onZoomWheel) return onZoomWheel(m);
        if (m.kind == draw::MouseKind::Move) {
            const int h = hit(m.pt);
            if (h != hot_) hot_ = h, invalidate();
            return false;
        }
        if (m.kind == draw::MouseKind::Leave) {
            if (hot_ >= 0) hot_ = -1, invalidate();
            return false;
        }
        if (m.kind == draw::MouseKind::Down && m.button == 0) {
            const int h = hit(m.pt);
            if (h < 0) return false;
            if (onPick) onPick(entries_[size_t(h)].type);
            return true;
        }
        if (m.kind == draw::MouseKind::Down && m.button == 1) {
            const int h = hit(m.pt);
            if (!onMenu) return false;
            onMenu(h < 0 ? -1 : entries_[size_t(h)].type, m.pt);
            return true;
        }
        return false;
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return hit(a) == hit(b); }
    draw::Cursor cursor(draw::Point p) override { return hit(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int h = hit(p);
        if (h < 0) return {};
        const char* name = pf_unit_name(entries_[size_t(h)].type);
        return name ? widen(name) : std::wstring();
    }

private:
    std::vector<Entry> entries_;
    int selected_ = -1, hot_ = -1;
};

class UnitsPanel : public Panel {
public:
    UnitsPanel() {
        owner_.onChange = [](int row) {
            Editor* e = app().ed();
            const auto& slots = playerSlots();
            if (!e || row < 0 || row >= int(slots.size())) return;
            e->placing_owner = slots[size_t(row)];
            // With the race filter on, the armed unit becomes the new player's own before anything draws it.
            e->RetargetPlacingType();
            app().editorChanged();
        };
        owner_.setTip(pfe::tr(L"The player the next unit is for (1 to 8 on the map)"));
        // The two filters were check boxes over the palette; they are seldom changed, so they live in the menu of
        // the filter button and of the palette's right click, and the button is lit while either is on.
        filter_.setTip(pfe::tr(L"Which units the palette offers"));
        filter_.onClick = [this] {
            const Rect r = filter_.frame();
            paletteMenu(*this, {r.left, r.bottom}, id(), [this] { sizeGrid(); grid_.invalidate(); }, filterItems());
        };
        grid_.onPick = [](int type) {
            Editor* e = app().ed();
            if (!e) return;
            if (Document* d = app().doc()) d->recentUnits = pfe::recentPicked(d->recentUnits, type);
            e->placing_type = type;
            e->SetTool(Tool::kPlace);
            if (const char* n = pf_unit_name(type)) app().status(widen(n));
            app().editorChanged();
        };
        grid_.onMenu = [this](int type, draw::Point at) {
            // The unit is named in the item: the pointer is the only thing that says which cell this is about, and it
            // is about to be over a menu instead.
            std::vector<kit::MenuItem> items;
            if (type >= 0) {
                const char* name = pf_unit_name(type);
                items.resize(1);
                items[0].label = format(pfe::tr(L"%ls unit properties"), name ? widen(name).c_str() : L"");
                items[0].enabled = app().commands.find("map.units") != nullptr;
                items[0].run = [type] { app().later([type] { showMapWindow(kPageUnits, type); }); };
            }
            if (!items.empty()) items.push_back({}), items.back().separator = true;
            for (kit::MenuItem& it : filterItems()) items.push_back(std::move(it));
            paletteMenu(grid_, at, id(), [this] { sizeGrid(); grid_.invalidate(); }, std::move(items));
        };
        players_.setTip(pfe::tr(L"Player properties"));
        // On the sheet where the rest of the chosen player lives.
        players_.onClick = [this] {
            const int slot = owner_.value() >= 0 && owner_.value() < int(playerSlots().size()) ? playerSlots()[size_t(owner_.value())] : -1;
            app().later([slot] { showMapWindow(kPagePlayers, slot); });
        };
        grid_.onZoomWheel = [this](const draw::MouseEvent& m) { return zoomWheel(m); };
        search_.setPlaceholder(pfe::tr(L"Search units"));
        search_.onChange = [this] {
            if (Editor* e = app().ed()) rebuild(*e);
        };
        search_.onEscape = [this] {
            if (search_.text().empty()) return;
            search_.setText(L"");
            if (Editor* e = app().ed()) rebuild(*e);
        };
        scroll_.setContent(&grid_);
        // The mode's tools, as StarDraft's tool row over its palette (VIEW-3): they were the top bar's.
        for (int i = 0; i < kToolCount; ++i) {
            const std::string id = kTools[i].command;
            tools_[i].setGlyph(kit::IconGlyph::ofIcon(int(kTools[i].icon)));
            tools_[i].setStyle(kit::IconStyle::Boxed);
            tools_[i].onClick = [id] { app().run(id); };
            add(tools_[i], {});
        }
        add(owner_, {});
        add(players_, {});
        add(search_, {});
        add(filter_, {});
        add(scroll_, {});
    }

    std::string id() const override { return "units"; }
    std::wstring title() const override { return pfe::tr(L"Units"); }
    int icon() const override { return int(UiIcon::Units); }

    void resized() override { layout(); }
    // The sizing menu from the margin round the palette too, as from the palette's own background.
    bool mouse(const draw::MouseEvent& m) override {
        if (m.kind != draw::MouseKind::Down || m.button != 1 || !app().doc()) return false;
        paletteMenu(*this, m.pt, id(), [this] { sizeGrid(); grid_.invalidate(); }, filterItems());
        return true;
    }
    // Show units from all races, and offer unused and special units: the editor's, so each map keeps its own.
    static std::vector<kit::MenuItem> filterItems() {
        Editor* e = app().ed();
        std::vector<kit::MenuItem> items(2);
        items[0].label = pfe::tr(L"Units from all races");
        items[0].tip = pfe::tr(L"Off: the selected player's race, plus neutral units and heroes");
        items[0].checked = e && e->show_all_races;
        items[0].enabled = e != nullptr;
        items[0].run = [] { if (Editor* e = app().ed()) e->show_all_races = !e->show_all_races, app().editorChanged(); };
        items[1].label = pfe::tr(L"Unused and special units");
        items[1].tip = pfe::tr(L"Units the game does not use. Some crash the game.");
        items[1].checked = e && e->offer_unused_units;
        items[1].enabled = e != nullptr;
        items[1].run = [] { if (Editor* e = app().ed()) e->offer_unused_units = !e->offer_unused_units, app().editorChanged(); };
        return items;
    }
    void layout() {
        const int pad = kit::px(8), row = kit::px(kit::kFieldH), w = std::max(0, width() - 2 * pad);
        int y = pad;
        const int ts = kit::px(30);
        for (int i = 0; i < kToolCount; ++i) tools_[i].setFrame({pad + i * (ts + kit::px(2)), y, pad + i * (ts + kit::px(2)) + ts, y + ts});
        y += ts + kit::px(6);
        // Square, so the ellipsis reads as "there is more of this here" rather than as a control with a name.
        const bool props = app().commands.find("map.players") != nullptr;
        players_.setVisible(props && app().doc());
        owner_.setFrame({pad, y, pad + w - (props ? row + kit::px(4) : 0), y + row});
        players_.setFrame({pad + w - row, y, pad + w, y + row});
        y += row + kit::px(6);
        search_.setFrame({pad, y, pad + w - row - kit::px(4), y + row});
        filter_.setFrame({pad + w - row, y, pad + w, y + row});
        y += row + kit::px(6);
        scroll_.setFrame({0, y, width(), std::max(y, height())});
        sizeGrid();
    }
    // Lays the cells out again. The picked cell stays where it was in the view when it was in view (SHL-140): its row
    // moves when the count across changes, and the view follows it.
    void sizeGrid() {
        const int picked = app().ed() && app().ed()->tool() == Tool::kPlace ? app().ed()->placing_type : -1;
        const Rect before = picked >= 0 ? grid_.cellOf(picked) : Rect{};
        const int vh = scroll_.viewportHeight();
        const bool inView = !before.empty() && before.bottom > scroll_.offsetY() && before.top < scroll_.offsetY() + vh;
        const int placeInView = before.top - scroll_.offsetY();
        grid_.scaled = paletteScaled(id()) || zoomed();
        grid_.zoom = zoomed() ? zoom() : 100;
        const int w = scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : scroll_.width();
        grid_.setSize(w, grid_.height());
        grid_.setSize(w, grid_.place());
        scroll_.refresh();
        if (inView) {
            const Rect after = grid_.cellOf(picked);
            if (!after.empty()) scroll_.setOffset(scroll_.offsetX(), after.top - placeInView);
        }
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kit::theme().panel);
        if (!app().doc()) c.text({0, 0, width(), height()}, L"None", kit::theme().faint, draw::kCenter | draw::kMiddle);
        else if (grid_.empty() && !search_.text().empty())
            c.text({0, scroll_.frame().top + kit::px(12), width(), scroll_.frame().top + kit::px(36)}, pfe::tr(L"No unit has that name"), kit::theme().dim,
                   draw::kCenter | draw::kMiddle);
    }

    void refresh() override {
        Editor* e = app().ed();
        const bool on = e != nullptr;
        owner_.setVisible(on), players_.setVisible(on), filter_.setVisible(on), scroll_.setVisible(on);
        search_.setVisible(on);
        for (int i = 0; i < kToolCount; ++i) {
            tools_[i].setVisible(on);
            const pfe::Command* c = app().commands.find(kTools[i].command);
            tools_[i].setOn(c && c->isChecked());
            tools_[i].setTip(commandTip(kTools[i].command));
        }
        if (!e) return invalidate();
        const pf_map* map = e->map();
        // A player's race can change on the player sheet while the list shows the old one, so the labels are made
        // again whenever one has moved; only then, because new items close an open list.
        std::vector<int> races;
        for (int s : playerSlots()) races.push_back(map ? pf_map_race(map, s) : PF_RACE_NEUTRAL);
        if (races != shownRaces_ || owner_.value() < 0) {
            shownRaces_ = races;
            std::vector<kit::DropdownItem> items;
            for (int s : playerSlots()) {
                kit::DropdownItem it;
                it.label = playerLabel(s, map);
                const uint32_t rgb = pf_player_color(s);
                it.swatch = draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255));
                items.push_back(std::move(it));
            }
            owner_.setItems(std::move(items));
        }
        const auto& slots = playerSlots();
        const auto at = std::find(slots.begin(), slots.end(), e->placing_owner);
        owner_.setValue(at == slots.end() ? 0 : int(at - slots.begin()));
        filter_.setOn(e->show_all_races || e->offer_unused_units);

        // Which cells there are depends on the chosen player's race and the two options; rebuilding only when one of
        // them moved, since this runs after every edit.
        const int race = map ? pf_map_race(map, e->placing_owner) : PF_RACE_NEUTRAL;
        const std::vector<int> recent = app().doc() ? app().doc()->recentUnits : std::vector<int>{};
        if (race != race_ || e->show_all_races != allRacesShown_ || e->offer_unused_units != unusedShown_ || !built_ || recent != recentShown_) {
            race_ = race, allRacesShown_ = e->show_all_races, unusedShown_ = e->offer_unused_units, built_ = true;
            // Before the rebuild: the armed unit may no longer have a cell here, and the cell to light is what it became.
            e->RetargetPlacingType();
            rebuild(*e);
        }
        grid_.setSelected(e->tool() == Tool::kPlace ? e->placing_type : -1);
        // The cells are in the chosen player's colours.
        grid_.owner = e->placing_owner;
        grid_.invalidate();
        invalidate();
    }

    void documentChanged() override {
        built_ = false;
        shownRaces_.clear();
        refresh();
    }

private:
    void rebuild(Editor& e) {
        // The chosen player's own race leads, so the other side's heroes (all the filter keeps of it) come last, beside
        // the neutral units they behave like. Only while filtering: with every race shown, reshuffling the headings on
        // each change of player is worse.
        char lead = 0;
        if (!e.show_all_races && e.map()) lead = pf_map_race(e.map(), e.placing_owner) == PF_RACE_ORC ? 'o' : 'h';
        std::vector<UnitGrid::Entry> entries;
        const std::wstring q = lowered(search_.text());
        auto matches = [&](int id) {
            if (q.empty()) return true;
            const char* n = pf_unit_name(id);
            return n && lowered(widen(n)).find(q) != std::wstring::npos;
        };
        // The map's last picks first, while nothing is searched for (StarDraft's palette Recent row).
        recentShown_ = app().doc() ? app().doc()->recentUnits : std::vector<int>{};
        if (q.empty()) {
            bool any = false;
            for (int id : recentShown_) {
                if (!e.OffersUnit(id)) continue;
                if (!any) {
                    UnitGrid::Entry h;
                    h.heading = pfe::tr(L"Recent");
                    entries.push_back(std::move(h));
                    any = true;
                }
                UnitGrid::Entry cell;
                cell.type = id;
                entries.push_back(std::move(cell));
            }
        }
        std::wstring open;
        for (int id : unitsInPaletteOrder(lead, e.offer_unused_units)) {
            // Whole sections go rather than being greyed: headings naming nothing are scrolling for nothing.
            if (!e.OffersUnit(id) || !matches(id)) continue;
            const std::wstring heading = unitGroupHeading(id);
            if (heading != open) {
                open = heading;
                UnitGrid::Entry h;
                h.heading = heading;
                entries.push_back(std::move(h));
            }
            UnitGrid::Entry cell;
            cell.type = id;
            entries.push_back(std::move(cell));
        }
        grid_.setEntries(std::move(entries));
        sizeGrid();
        invalidate();
    }

    // A floating palette's zoom (SHL-141): kept per panel; a docked one has none, as its width is the column's.
    bool zoomed() const { return app().main && app().main->layoutModel().isFloating(key()) && zoom() != 100; }
    int zoom() const { return std::clamp(app().number("Palette/" + key() + "/Zoom", 100), kZoomLeast, kZoomMost); }
    bool zoomWheel(const draw::MouseEvent& m) {
        if (!app().main || !app().main->layoutModel().isFloating(key())) return false;
        const int was = zoom();
        const int now = std::clamp(int(was * (m.wheel > 0 ? 1.25 : 0.8) + 0.5), kZoomLeast, kZoomMost);
        if (now == was) return true;
        // The cell under the pointer stays under it: where it was in the view, and how far into it the pointer was.
        const int under = grid_.hitType(m.pt);
        const Rect before = under >= 0 ? grid_.cellOf(under) : Rect{};
        const int inView = m.pt.y - scroll_.offsetY();
        const double into = before.empty() ? 0.0 : double(m.pt.y - before.top) / std::max(1, before.height());
        app().setNumber("Palette/" + key() + "/Zoom", now);
        sizeGrid();
        if (under >= 0) {
            const Rect after = grid_.cellOf(under);
            scroll_.setOffset(scroll_.offsetX(), after.top + int(into * after.height()) - inView);
        }
        grid_.invalidate();
        return true;
    }

    struct ToolSpec {
        const char* command;
        UiIcon icon;
    };
    static constexpr int kToolCount = 3;
    static constexpr ToolSpec kTools[kToolCount] = {{"tool.select", UiIcon::Select}, {"tool.place", UiIcon::PlaceUnit}, {"tool.erase", UiIcon::Erase}};
    kit::IconButton tools_[kToolCount];
    kit::Dropdown owner_;
    kit::IconButton players_{kit::IconGlyph::ofIcon(int(UiIcon::Players)), kit::IconStyle::Face, L"", nullptr};
    kit::IconButton filter_{kit::IconGlyph::ofIcon(int(UiIcon::Filter)), kit::IconStyle::Face, L"", nullptr};
    kit::TextField search_;
    std::vector<int> recentShown_;
    // The grid before the scroll view that shows it, so the view goes first and never holds a dead content.
    UnitGrid grid_;
    kit::ScrollView scroll_;
    std::vector<int> shownRaces_;
    int race_ = -1;
    bool allRacesShown_ = false, unusedShown_ = false, built_ = false;
};

}  // namespace

std::unique_ptr<Panel> makeUnitsPanel() { return std::make_unique<UnitsPanel>(); }

}  // namespace pfapp
