#include "main_window.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "app_commands.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {
constexpr int kMenuH = 28, kToolH = 38, kTabsH = 30, kStatusH = 26, kHeaderH = 30, kSplit = 5, kDragSlop = 6;
}

// ------------------------------------------------------------------ splitter

// A bar between two parts that a drag moves. `vertical`: it moves left and right (between columns).
class Splitter : public draw::View {
public:
    Splitter(bool vertical, std::function<void(int delta)> drag, std::function<void()> done)
        : vertical_(vertical), drag_(std::move(drag)), done_(std::move(done)) {}
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, hot_ || active_ ? kit::theme().accentLine : kit::theme().bg); }
    draw::Cursor cursor(draw::Point) override { return vertical_ ? draw::Cursor::SizeWE : draw::Cursor::SizeNS; }
    bool mouse(const draw::MouseEvent& e) override {
        const draw::Point o = origin();
        const int at = vertical_ ? e.pt.x + o.x : e.pt.y + o.y;
        switch (e.kind) {
        case draw::MouseKind::Down:
            active_ = true, last_ = at;
            host()->capture(*this, true);
            invalidate();
            return true;
        case draw::MouseKind::Move:
            if (!hot_) hot_ = true, invalidate();
            if (active_ && at != last_) {
                drag_(at - last_);
                last_ = at;
            }
            return true;
        case draw::MouseKind::Up:
            if (active_) {
                active_ = false;
                host()->capture(*this, false);
                if (done_) done_();
                invalidate();
            }
            return true;
        case draw::MouseKind::Leave:
            hot_ = false;
            invalidate();
            return true;
        default:
            return false;
        }
    }
    void captureLost() override { active_ = false; }

private:
    bool vertical_, hot_ = false, active_ = false;
    int last_ = 0;
    std::function<void(int)> drag_;
    std::function<void()> done_;
};

// ------------------------------------------------------------------ a group of tabbed panels

class DockGroupView : public draw::View {
public:
    DockGroupView(MainWindow& w, pfe::DockSide side, int index) : win_(w), side_(side), index_(index) {}
    ~DockGroupView() override {
        if (shown_ && shown_->parent() == this) remove(*shown_);
    }
    pfe::DockSide side() const { return side_; }
    int index() const { return index_; }
    const pfe::DockGroup& group() const { return win_.layoutModel().column(side_).groups[size_t(index_)]; }

    void place() {
        const pfe::DockGroup& g = group();
        Panel* p = g.panels.empty() ? nullptr : win_.panel(g.panels[size_t(std::clamp(g.selected, 0, int(g.panels.size()) - 1))]);
        if (shown_ != p) {
            if (shown_ && shown_->parent() == this) remove(*shown_);
            shown_ = p;
            if (p) add(*p, {});
        }
        if (shown_) shown_->setFrame({0, kit::px(kHeaderH), width(), height()});
        invalidate();
    }
    void resized() override { place(); }

    Rect tabRect(int i) const { return i >= 0 && i < int(tabs_.size()) ? tabs_[size_t(i)] : Rect{}; }
    int tabCount() const { return int(group().panels.size()); }
    Rect headerRect() const { return {0, 0, width(), kit::px(kHeaderH)}; }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        const int hh = kit::px(kHeaderH);
        c.fill({0, 0, width(), hh}, t.bg);
        c.fill({0, hh - 1, width(), hh}, t.border);
        const pfe::DockGroup& g = group();
        tabs_.clear();
        int x = kit::px(4);
        for (size_t i = 0; i < g.panels.size(); ++i) {
            Panel* p = win_.panel(g.panels[i]);
            const std::wstring title = p ? p->title() : widen(g.panels[i]);
            const int w = c.measure(title) + kit::px(20);
            const Rect r{x, kit::px(3), x + w, hh};
            tabs_.push_back(r);
            const bool sel = int(i) == g.selected;
            if (sel) {
                c.roundBox({r.left, r.top, r.right, r.bottom + kit::px(4)}, t.panel, t.border, float(kit::px(4)));
                c.fill({r.left + 1, hh - 1, r.right - 1, hh}, t.panel);
            } else if (int(i) == hot_) {
                c.roundBox({r.left, r.top, r.right, r.bottom - 1}, t.rowHot, draw::kNone, float(kit::px(4)));
            }
            c.text(r, title, sel ? t.text : t.dim, draw::kCenter | draw::kMiddle | draw::kEllipsis);
            x = r.right + kit::px(2);
        }
        // The group's menu: float, close.
        menuBox_ = {width() - kit::px(26), kit::px(3), width() - kit::px(4), hh - kit::px(3)};
        c.icon(menuBox_, int(UiIcon::Dropdown), hot_ == -2 ? t.text : t.dim, kit::px(16));
    }

    int tabAt(draw::Point p) const {
        for (size_t i = 0; i < tabs_.size(); ++i)
            if (tabs_[i].contains(p)) return int(i);
        return -1;
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.pt.y >= kit::px(kHeaderH) && !pressing_) return false;
        const pfe::DockGroup& g = group();
        switch (e.kind) {
        case draw::MouseKind::Move: {
            if (pressing_ && pressTab_ >= 0) {
                if (std::abs(e.pt.x - pressAt_.x) > kit::px(kDragSlop) || std::abs(e.pt.y - pressAt_.y) > kit::px(kDragSlop)) {
                    pressing_ = false;
                    const std::string id = g.panels[size_t(pressTab_)];
                    const draw::Point o = origin();
                    win_.beginPanelDrag(id, {e.pt.x + o.x, e.pt.y + o.y});
                }
                return true;
            }
            const int h = menuBox_.contains(e.pt) ? -2 : tabAt(e.pt);
            if (h != hot_) hot_ = h, invalidate();
            return true;
        }
        case draw::MouseKind::Leave:
            hot_ = -1;
            invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick: {
            if (menuBox_.contains(e.pt) && e.button == 0) {
                openMenu({menuBox_.left, menuBox_.bottom});
                return true;
            }
            const int i = tabAt(e.pt);
            if (i < 0) return true;
            const std::string id = g.panels[size_t(i)];
            if (e.button == 1) {
                win_.layoutModel().select(id);
                win_.applyLayout();
                return true;
            }
            if (e.kind == draw::MouseKind::DoubleClick) {
                // A double click on a tab floats it, as in the editors people know.
                const draw::Point o = origin();
                float sx = 0, sy = 0;
                SDL_GetGlobalMouseState(&sx, &sy);
                (void)o;
                app().later([this, id, sx, sy] { win_.floatPanel(id, {int(sx) - 40, int(sy) - 12}); });
                return true;
            }
            win_.layoutModel().select(id);
            pressing_ = true, pressTab_ = i, pressAt_ = e.pt;
            host()->capture(*this, true);
            win_.applyLayout();
            return true;
        }
        case draw::MouseKind::Up:
            if (pressing_) {
                pressing_ = false;
                host()->capture(*this, false);
                if (e.button == 1) openMenu(e.pt, pressTab_);
            } else if (e.button == 1) {
                openMenu(e.pt, tabAt(e.pt));
            }
            return true;
        default:
            return e.pt.y < kit::px(kHeaderH);
        }
    }
    void captureLost() override { pressing_ = false; }

    void openMenu(draw::Point at, int tab = -1) {
        const pfe::DockGroup& g = group();
        const std::string id = tab >= 0 && tab < int(g.panels.size()) ? g.panels[size_t(tab)] : g.panels[size_t(g.selected)];
        Panel* p = win_.panel(id);
        const std::wstring name = p ? p->title() : widen(id);
        std::vector<kit::MenuItem> items;
        kit::MenuItem f;
        f.label = L"Float " + name;
        f.run = [this, id] {
            float sx = 0, sy = 0;
            SDL_GetGlobalMouseState(&sx, &sy);
            win_.floatPanel(id, {int(sx) - 40, int(sy) - 12});
        };
        items.push_back(f);
        kit::MenuItem m;
        m.label = L"Move to the other side";
        m.run = [this, id] {
            pfe::DockTarget t;
            t.kind = pfe::DockTarget::Kind::Column;
            t.side = side_ == pfe::DockSide::Left ? pfe::DockSide::Right : pfe::DockSide::Left;
            win_.layoutModel().move(id, t);
            win_.applyLayout();
        };
        items.push_back(m);
        kit::MenuItem h;
        h.label = L"Close " + name;
        h.run = [this, id] { win_.togglePanel(id); };
        items.push_back(h);
        kit::Menu::popup(*this, at, items, kit::Menu::measure(items));
    }

private:
    MainWindow& win_;
    pfe::DockSide side_;
    int index_;
    Panel* shown_ = nullptr;
    std::vector<Rect> tabs_;
    Rect menuBox_;
    int hot_ = -1;
    bool pressing_ = false;
    int pressTab_ = -1;
    draw::Point pressAt_{};
};

// ------------------------------------------------------------------ a floating panel's window

class FloatFrame : public draw::View {
public:
    FloatFrame(MainWindow& w, Panel& p) : win_(w), panel_(p) { add(p, {}); }
    ~FloatFrame() override {
        if (panel_.parent() == this) remove(panel_);
    }
    void resized() override { panel_.setFrame({0, 0, width(), height()}); }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kit::theme().panel); }
    Panel& panel() { return panel_; }

private:
    [[maybe_unused]] MainWindow& win_;
    Panel& panel_;
};

// ------------------------------------------------------------------ the tool bar

class Toolbar : public draw::View {
public:
    struct Entry {
        const char* command;
        UiIcon icon;
    };
    Toolbar() {
        static const Entry kEntries[] = {
            {"file.new", UiIcon::New},        {"file.open", UiIcon::Open},          {"file.save", UiIcon::Save},      {nullptr, UiIcon::Count},
            {"edit.undo", UiIcon::Undo},      {"edit.redo", UiIcon::Redo},          {nullptr, UiIcon::Count},
            {"mode.terrain", UiIcon::Terrain}, {"mode.units", UiIcon::Units},        {"mode.movement", UiIcon::Layers}, {nullptr, UiIcon::Count},
            {"tool.paint", UiIcon::Brush},    {"tool.rect", UiIcon::Rect},          {"tool.select", UiIcon::Select},  {"tool.place", UiIcon::Add},
            {"tool.erase", UiIcon::Erase},    {nullptr, UiIcon::Count},
            {"sym.lr", UiIcon::MirrorLeftRight}, {"sym.tb", UiIcon::MirrorTopBottom}, {nullptr, UiIcon::Count},
            {"view.grid", UiIcon::Grid},      {"view.zoomOut", UiIcon::ZoomOut},    {"view.zoomIn", UiIcon::ZoomIn},  {"view.fit", UiIcon::Fit},
            {nullptr, UiIcon::Count},          {"map.properties", UiIcon::Settings}, {"tools.generate", UiIcon::Generate},
        };
        for (const Entry& e : kEntries) {
            entries_.push_back(e);
            if (!e.command) {
                buttons_.push_back(nullptr);
                continue;
            }
            const std::string id = e.command;
            auto b = std::make_unique<kit::IconButton>(kit::IconGlyph::ofIcon(int(e.icon)), kit::IconStyle::Bare, L"", [id] { app().run(id); });
            add(*b, {});
            buttons_.push_back(std::move(b));
        }
    }
    void refresh() {
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (!buttons_[i]) continue;
            const pfe::Command* c = app().commands.find(entries_[i].command);
            if (!c) continue;
            std::wstring label = widen(c->label);
            label.erase(std::remove(label.begin(), label.end(), L'&'), label.end());
            const auto& keys = app().keymap.keys(c->id);
            if (!keys.empty()) label += L" (" + widen(pfe::keysText(keys.front())) + L")";
            buttons_[i]->setTip(label);
            buttons_[i]->setEnabled(c->canRun());
            buttons_[i]->setOn(c->isChecked());
        }
    }
    void resized() override {
        const int s = kit::px(30), gap = kit::px(2), sep = kit::px(12);
        int x = kit::px(6);
        const int y = (height() - s) / 2;
        seps_.clear();
        for (auto& b : buttons_) {
            if (!b) {
                seps_.push_back(x + sep / 2 - gap);
                x += sep;
                continue;
            }
            b->setFrame({x, y, x + s, y + s});
            x += s + gap;
        }
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.bg);
        for (int x : seps_) c.fill({x, kit::px(9), x + 1, height() - kit::px(9)}, t.border);
        c.fill({0, height() - 1, width(), height()}, t.border);
    }

private:
    std::vector<Entry> entries_;
    std::vector<std::unique_ptr<kit::IconButton>> buttons_;
    std::vector<int> seps_;
};

// ------------------------------------------------------------------ the status bar

class StatusBar : public draw::View {
public:
    int hx = -1, hy = -1;
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.bg);
        c.fill({0, 0, width(), 1}, t.border);
        // The cells from the right, each as wide as it needs; the message takes what is left.
        std::vector<std::wstring> cells;
        Document* d = app().doc();
        if (d) {
            static const wchar_t* const kSets[] = {L"Forest", L"Winter", L"Wasteland", L"Swamp"};
            const int ts = pf_map_tileset(d->map);
            cells.push_back(plural(pf_map_unit_count(d->map), L"unit", L"units"));
            cells.push_back(ts >= 0 && ts < 4 ? kSets[ts] : L"?");
            cells.push_back(format(L"%d x %d", pf_map_width(d->map), pf_map_height(d->map)));
            cells.push_back(format(L"%d%%", app().main->mapView().zoomPercent()));
            if (hx >= 0) {
                std::wstring where = format(L"%d, %d", hx, hy);
                pf_unit u{};
                const int under = pf_map_unit_at(d->map, hx, hy);
                if (under >= 0 && pf_map_unit(d->map, under, &u) == PF_OK)
                    if (const char* n = pf_unit_name(u.type)) where += L"  " + widen(n) + format(L" (P%d)", u.owner + 1);
                cells.push_back(where);
            }
        }
        int right = width() - kit::px(8);
        for (const std::wstring& s : cells) {
            const int w = c.measure(s) + kit::px(16);
            const Rect r{right - w, 1, right, height()};
            c.text(r, s, t.dim, draw::kCenter | draw::kMiddle);
            c.fill({r.left - 1, kit::px(6), r.left, height() - kit::px(6)}, t.border);
            right = r.left - 1;
        }
        const draw::Color col = app().statusLevel() >= 2 ? t.bad : app().statusLevel() == 1 ? t.warn : t.text;
        c.text({kit::px(10), 1, right - kit::px(8), height()}, app().statusText(), col, draw::kLeft | draw::kMiddle | draw::kEllipsis);
    }
};

// ------------------------------------------------------------------ the window

MainWindow::MainWindow() : toolbar_(std::make_unique<Toolbar>()), status_(std::make_unique<StatusBar>()) {
    for (auto make : {makeMinimapPanel, makeTerrainPanel, makeUnitsPanel, makeMovementPanel, makeInspectorPanel, makeHistoryPanel, makeLogPanel,
                      makeCustomTerrainPanel})
        if (auto p = make()) panels_.push_back(std::move(p));
    add(menuBar_, {});
    add(*toolbar_, {});
    add(docTabs_, {});
    add(map_, {});
    add(*status_, {});
    docTabs_.onSelect = [](int i) { app().activate(i); };
    docTabs_.onClose = [](int i) { app().later([i] { app().closeDocument(i); }); };
    docTabs_.onMove = [](int from, int to) {
        auto& d = app().docs;
        if (from < 0 || to < 0 || from >= int(d.size()) || to >= int(d.size())) return;
        auto moved = std::move(d[size_t(from)]);
        d.erase(d.begin() + from);
        d.insert(d.begin() + to, std::move(moved));
        app().activate(to);
    };
    dock_ = pfe::DockLayout::fromText(app().text("Dock/Layout"));
    barsShown_ = app().number("View/Bars", 1) != 0;
    std::vector<std::string> known;
    for (auto& p : panels_) known.push_back(p->id());
    dock_.normalize(known);
}

MainWindow::~MainWindow() {
    for (auto& [id, f] : floats_)
        if (draw::Host* h = host()) h->closeWindow(*f);
    floats_.clear();
    groups_.clear();
}

Panel* MainWindow::panel(const std::string& id) const {
    for (auto& p : panels_)
        if (p->id() == id) return p.get();
    return nullptr;
}

void MainWindow::rebuildDocks() {
    for (auto& g : groups_) remove(*g);
    groups_.clear();
    for (auto& s : splitters_) remove(*s);
    splitters_.clear();
    for (pfe::DockSide side : {pfe::DockSide::Left, pfe::DockSide::Right}) {
        auto& col = dock_.column(side);
        for (size_t i = 0; i < col.groups.size(); ++i) {
            auto g = std::make_unique<DockGroupView>(*this, side, int(i));
            add(*g, {});
            groups_.push_back(std::move(g));
        }
    }
    // Floating panels: a window each (made once, kept while the panel floats).
    for (auto it = floats_.begin(); it != floats_.end();) {
        if (!dock_.isFloating(it->first)) {
            if (draw::Host* h = host()) h->closeWindow(*it->second);
            it = floats_.erase(it);
        } else ++it;
    }
    for (pfe::FloatingPanel& f : dock_.floating) {
        if (floats_.count(f.panel) || !host()) continue;
        Panel* p = panel(f.panel);
        if (!p) continue;
        if (p->parent()) p->parent()->remove(*p);
        auto frame = std::make_unique<FloatFrame>(*this, *p);
        draw::WindowSpec spec;
        spec.kind = draw::WindowKind::Tool;
        spec.title = p->title();
        // The spec's place is in this view's coordinates; the layout keeps screen points.
        int wx = 0, wy = 0;
        if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(host())->sdlWindow(*this)) SDL_GetWindowPosition(w, &wx, &wy);
        const float s = host()->scale();
        spec.at = {int((f.x - wx) * s), int((f.y - wy) * s), int((f.x - wx + f.w) * s), int((f.y - wy + f.h) * s)};
        const std::string id = f.panel;
        FloatFrame* raw = frame.get();
        floats_[id] = std::move(frame);
        host()->openWindow(*this, *raw, spec, [this, id] { app().later([this, id] { dockFloating(id); }); });
    }
}

void MainWindow::applyLayout() {
    rebuildDocks();
    layout();
    menusChanged();
    invalidate();
}

void MainWindow::layout() {
    const int w = width(), h = height();
    if (w <= 0 || h <= 0) return;
    if (groups_.empty() && (!dock_.left.groups.empty() || !dock_.right.groups.empty())) rebuildDocks();
    int y = 0;
    menuBar_.setFrame({0, 0, w, kit::px(kMenuH)});
    y = kit::px(kMenuH);
    toolbar_->setVisible(barsShown_);
    if (barsShown_) {
        toolbar_->setFrame({0, y, w, y + kit::px(kToolH)});
        y += kit::px(kToolH);
    }
    const int bottom = barsShown_ ? h - kit::px(kStatusH) : h;
    status_->setVisible(barsShown_);
    status_->setFrame({0, bottom, w, h});
    const int sp = kit::px(kSplit);
    // The columns, each no wider than leaves the map a third of the window.
    auto colW = [&](const pfe::DockColumn& c) { return c.groups.empty() ? 0 : std::min(kit::px(c.width), w / 3); };
    const int lw = colW(dock_.left), rw = colW(dock_.right);
    leftCol_ = {0, y, lw, bottom};
    rightCol_ = {w - rw, y, w, bottom};
    center_ = {lw ? lw + sp : 0, y, rw ? w - rw - sp : w, bottom};
    for (auto& s : splitters_) remove(*s);
    splitters_.clear();
    auto addSplitter = [&](bool vertical, Rect r, std::function<void(int)> drag) {
        auto s = std::make_unique<Splitter>(vertical, std::move(drag), [this] { saveLayout(); });
        add(*s, r);
        splitters_.push_back(std::move(s));
    };
    if (lw) addSplitter(true, {lw, y, lw + sp, bottom}, [this](int d) {
            dock_.left.width = std::clamp(dock_.left.width + d * 96 / kit::theme().dpi, 160, 900);
            layout();
        });
    if (rw) addSplitter(true, {w - rw - sp, y, w - rw, bottom}, [this](int d) {
            dock_.right.width = std::clamp(dock_.right.width - d * 96 / kit::theme().dpi, 160, 900);
            layout();
        });
    // The groups of each column, top to bottom: each its height, the last the rest.
    for (pfe::DockSide side : {pfe::DockSide::Left, pfe::DockSide::Right}) {
        auto& col = dock_.column(side);
        const Rect area = side == pfe::DockSide::Left ? leftCol_ : rightCol_;
        const int n = int(col.groups.size());
        if (!n) continue;
        const int total = area.height() - sp * (n - 1);
        int gy = area.top;
        int auto_ = 0, fixed = 0;
        for (int i = 0; i < n; ++i) {
            if (col.groups[size_t(i)].height > 0 && i < n - 1) fixed += kit::px(col.groups[size_t(i)].height);
            else ++auto_;
        }
        const int share = auto_ ? std::max(kit::px(60), (total - fixed) / auto_) : 0;
        for (int i = 0; i < n; ++i) {
            DockGroupView* gv = nullptr;
            for (auto& g : groups_)
                if (g->side() == side && g->index() == i) gv = g.get();
            const pfe::DockGroup& grp = col.groups[size_t(i)];
            int gh = grp.height > 0 && i < n - 1 ? kit::px(grp.height) : share;
            if (i == n - 1) gh = area.bottom - gy;
            gh = std::max(gh, kit::px(kHeaderH + 20));
            if (gv) gv->setFrame({area.left, gy, area.right, std::min(area.bottom, gy + gh)}), gv->place();
            gy += gh;
            if (i < n - 1) {
                const int at = i;
                addSplitter(false, {area.left, gy, area.right, gy + sp}, [this, side, at](int d) {
                    auto& g = dock_.column(side).groups;
                    // Fix the height of the group above (it was a share: start from what it is now).
                    int cur = g[size_t(at)].height;
                    if (cur <= 0)
                        for (auto& v : groups_)
                            if (v->side() == side && v->index() == at) cur = v->height() * 96 / kit::theme().dpi;
                    g[size_t(at)].height = std::max(kHeaderH + 20, cur + d * 96 / kit::theme().dpi);
                    layout();
                });
                gy += sp;
            }
        }
    }
    // The open maps' tabs only when there is more than one: one map needs no tab to choose it.
    const bool tabs = app().docs.size() > 1;
    docTabs_.setVisible(tabs);
    if (tabs) {
        docTabs_.setFrame({center_.left, center_.top, center_.right, center_.top + kit::px(kTabsH)});
        map_.setFrame({center_.left, center_.top + kit::px(kTabsH), center_.right, center_.bottom});
    } else {
        map_.setFrame(center_);
    }
    invalidate();
}

void MainWindow::paint(draw::Canvas& c) { c.fill({0, 0, width(), height()}, kit::theme().bg); }

void MainWindow::paintOver(draw::Canvas& c) {
    if (dragging_.empty()) return;
    const kit::Theme& t = kit::theme();
    if (dropTarget_.kind == pfe::DockTarget::Kind::Float) {
        const Rect r{dragPt_.x - kit::px(40), dragPt_.y - kit::px(12), dragPt_.x + kit::px(200), dragPt_.y + kit::px(150)};
        c.fill(r, t.accent, 30);
        c.frame(r, t.accent, 2, draw::LineStyle::Dash);
    } else if (!dropMark_.empty()) {
        c.fill(dropMark_, t.accent, 60);
        c.frame(dropMark_, t.accentBright, 2);
    }
    Panel* p = panel(dragging_);
    const std::wstring name = p ? p->title() : widen(dragging_);
    const int w = c.measure(name) + kit::px(20);
    const Rect chip{dragPt_.x + kit::px(12), dragPt_.y + kit::px(8), dragPt_.x + kit::px(12) + w, dragPt_.y + kit::px(32)};
    c.roundBox(chip, t.ctlHot, t.accentLine, float(kit::px(4)));
    c.text(chip, name, t.text, draw::kCenter | draw::kMiddle);
}

pfe::DockTarget MainWindow::targetAt(draw::Point p, Rect& mark) const {
    pfe::DockTarget t;
    mark = {};
    for (auto& g : groups_) {
        const Rect f = g->frame();
        if (!f.contains(p)) continue;
        t.side = g->side();
        t.group = g->index();
        const int hh = kit::px(kHeaderH);
        if (p.y < f.top + hh) {
            // Among the tabs: before the tab whose middle is right of the pointer.
            t.kind = pfe::DockTarget::Kind::Tab;
            t.index = g->tabCount();
            for (int i = 0; i < g->tabCount(); ++i) {
                const Rect r = g->tabRect(i);
                if (p.x - f.left < (r.left + r.right) / 2) {
                    t.index = i;
                    break;
                }
            }
            mark = {f.left, f.top, f.right, f.top + hh};
        } else if (p.y < f.top + hh + (f.height() - hh) / 3) {
            t.kind = pfe::DockTarget::Kind::Above;
            mark = {f.left, f.top, f.right, f.top + f.height() / 3};
        } else if (p.y > f.bottom - (f.height() - hh) / 3) {
            t.kind = pfe::DockTarget::Kind::Below;
            mark = {f.left, f.bottom - f.height() / 3, f.right, f.bottom};
        } else {
            t.kind = pfe::DockTarget::Kind::Tab;
            t.index = -1;
            mark = f;
        }
        return t;
    }
    // The map's edges make a new column there (also when that column is empty).
    const int edge = kit::px(70);
    if (center_.contains(p) && p.x < center_.left + edge) {
        t.kind = pfe::DockTarget::Kind::Column, t.side = pfe::DockSide::Left;
        mark = {center_.left, center_.top, center_.left + edge, center_.bottom};
        return t;
    }
    if (center_.contains(p) && p.x > center_.right - edge) {
        t.kind = pfe::DockTarget::Kind::Column, t.side = pfe::DockSide::Right;
        mark = {center_.right - edge, center_.top, center_.right, center_.bottom};
        return t;
    }
    t.kind = pfe::DockTarget::Kind::Float;
    return t;
}

void MainWindow::beginPanelDrag(const std::string& id, draw::Point rootPt) {
    dragging_ = id;
    dragPt_ = rootPt;
    dropTarget_ = targetAt(rootPt, dropMark_);
    host()->capture(*this, true);
    invalidate();
}

bool MainWindow::mouse(const draw::MouseEvent& e) {
    if (dragging_.empty()) return false;
    if (e.kind == draw::MouseKind::Move) {
        dragPt_ = e.pt;
        dropTarget_ = targetAt(e.pt, dropMark_);
        invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Up) {
        const std::string id = std::exchange(dragging_, {});
        host()->capture(*this, false);
        if (dropTarget_.kind == pfe::DockTarget::Kind::Float) {
            float sx = 0, sy = 0;
            SDL_GetGlobalMouseState(&sx, &sy);
            floatPanel(id, {int(sx) - 40, int(sy) - 12});
        } else {
            dock_.move(id, dropTarget_);
            applyLayout();
            saveLayout();
        }
        invalidate();
        return true;
    }
    return true;
}

void MainWindow::floatPanel(const std::string& id, draw::Point screenPt) {
    pfe::DockTarget t;
    t.kind = pfe::DockTarget::Kind::Float;
    Panel* p = panel(id);
    dock_.move(id, t, screenPt.x, screenPt.y);
    for (auto& f : dock_.floating)
        if (f.panel == id && p && p->preferredHeight() > 0) f.h = std::max(f.h, p->preferredHeight() + 40);
    applyLayout();
    saveLayout();
}

void MainWindow::dockFloating(const std::string& id) {
    // Its window closed: back to the column it came from.
    pfe::DockSide home = pfe::DockSide::Right;
    for (auto& f : dock_.floating)
        if (f.panel == id) home = f.home;
    if (auto it = floats_.find(id); it != floats_.end()) {
        floats_.erase(it);
    }
    if (!dock_.isFloating(id)) return;
    pfe::DockTarget t;
    t.kind = pfe::DockTarget::Kind::Column;
    t.side = home;
    dock_.move(id, t);
    applyLayout();
    saveLayout();
}

void MainWindow::showPanel(const std::string& id) {
    dock_.show(id);
    applyLayout();
    saveLayout();
}

void MainWindow::togglePanel(const std::string& id) {
    if (dock_.isHidden(id) || (!dock_.isDocked(id) && !dock_.isFloating(id))) dock_.show(id);
    else dock_.hide(id);
    applyLayout();
    saveLayout();
}

void MainWindow::resetLayout() {
    for (auto& [id, f] : floats_)
        if (draw::Host* h = host()) h->closeWindow(*f);
    floats_.clear();
    dock_ = pfe::DockLayout::defaults();
    std::vector<std::string> known;
    for (auto& p : panels_) known.push_back(p->id());
    dock_.normalize(known);
    applyLayout();
    saveLayout();
}

void MainWindow::setBarsShown(bool on) {
    barsShown_ = on;
    app().setNumber("View/Bars", on);
    layout();
    menusChanged();
}

void MainWindow::saveLayout() {
    // The floating windows' places, as the user left them.
    for (auto& f : dock_.floating)
        if (auto it = floats_.find(f.panel); it != floats_.end() && host())
            if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(host())->sdlWindow(*it->second)) {
                SDL_GetWindowPosition(w, &f.x, &f.y);
                SDL_GetWindowSize(w, &f.w, &f.h);
            }
    app().setText("Dock/Layout", dock_.toText());
}

bool MainWindow::closeRequested() {
    app().later([] { app().requestQuit(); });
    return false;
}

// ------------------------------------------------------------------ what the app tells it

void MainWindow::documentsChanged() {
    std::vector<kit::Tab> tabs;
    for (auto& d : app().docs) {
        kit::Tab t;
        t.text = widen(d->name);
        t.closable = true;
        t.changed = d->ed->Dirty();
        t.tip = widen(d->path.empty() ? d->name : d->path);
        tabs.push_back(t);
    }
    docTabs_.setTabs(tabs);
    if (app().active >= 0) docTabs_.select(app().active);
    map_.setDocument(app().doc());
    for (auto& p : panels_) p->documentChanged();
    layout();
    toolbar_->refresh();
    menusChanged();
    status_->invalidate();
}

void MainWindow::forgetDocument(Document* d) {
    if (app().doc() == d) map_.setDocument(nullptr);
}

void MainWindow::mapChanged(bool full) {
    map_.mapChanged();
    for (auto& p : panels_) p->mapChanged(full);
    if (full) {
        toolbar_->refresh();
        menusChanged();
        if (app().active >= 0 && app().active < docTabs_.count()) docTabs_.setChanged(app().active, app().doc()->ed->Dirty());
        app().updateTitle();
    }
    status_->invalidate();
}

void MainWindow::editorChanged() {
    // The panel of the mode in hand comes to the front when the mode changes (by key, menu or tool bar), the way the
    // Win32 client's one panel changed its palette with the mode. Only on a change: a user who looks at another tab
    // in the same mode keeps it.
    if (Editor* e = app().ed(); e && e->mode() != lastMode_) {
        lastMode_ = e->mode();
        const char* id = lastMode_ == Mode::kUnit ? "units" : lastMode_ == Mode::kMovement ? "movement" : "terrain";
        pfe::DockSide side;
        int g = 0, t = 0;
        if (dock_.find(id, side, g, t) && dock_.column(side).groups[size_t(g)].selected != t) {
            dock_.select(id);
            app().later([this] { applyLayout(); });
        }
    }
    map_.redrawAll();
    for (auto& p : panels_) p->editorChanged();
    toolbar_->refresh();
    menusChanged();
    status_->invalidate();
}

void MainWindow::viewChanged() {
    for (auto& p : panels_) p->viewChanged();
    status_->invalidate();
}

void MainWindow::hoverChanged(int tx, int ty) {
    status_->hx = tx, status_->hy = ty;
    for (auto& p : panels_) p->hoverChanged(tx, ty);
    status_->invalidate();
}

void MainWindow::statusChanged() { status_->invalidate(); }

void MainWindow::menusChanged() { menuBar_.setMenus(buildMenus()); }

// ------------------------------------------------------------------ keys

std::optional<pfe::KeyChord> chordOf(const draw::KeyEvent& e) {
    pfe::KeyChord k;
    k.ctrl = (e.mods & draw::kCtrl) != 0;
    k.shift = (e.mods & draw::kShift) != 0;
    k.alt = (e.mods & draw::kAlt) != 0;
    const int key = int(e.key);
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) k.key = std::string(1, char(key));
    else if (e.key >= draw::Key::F1 && e.key <= draw::Key::F12) k.key = "F" + std::to_string(key - int(draw::Key::F1) + 1);
    else {
        switch (e.key) {
        case draw::Key::Delete: k.key = "Del"; break;
        case draw::Key::Tab: k.key = "Tab"; break;
        case draw::Key::Enter: k.key = "Enter"; break;
        case draw::Key::Escape: k.key = "Esc"; break;
        case draw::Key::Home: k.key = "Home"; break;
        case draw::Key::End: k.key = "End"; break;
        case draw::Key::PageUp: k.key = "PgUp"; break;
        case draw::Key::PageDown: k.key = "PgDn"; break;
        case draw::Key::Insert: k.key = "Ins"; break;
        case draw::Key::Space: k.key = "Space"; break;
        case draw::Key::Backspace: k.key = "Backspace"; break;
        case draw::Key::Plus: k.key = "+"; break;
        case draw::Key::Equals: k.key = "="; break;
        case draw::Key::Minus: k.key = "-"; break;
        case draw::Key::Comma: k.key = ","; break;
        case draw::Key::Period: k.key = "."; break;
        case draw::Key::Slash: k.key = "/"; break;
        case draw::Key::LeftBracket: k.key = "["; break;
        case draw::Key::RightBracket: k.key = "]"; break;
        default: return std::nullopt;
        }
    }
    // The number row by its place, for any keyboard layout: the 1 to 8 keys pick players on an AZERTY board too.
    if (e.numberRow >= 1 && e.numberRow <= 10) k.key = std::string(1, char('0' + e.numberRow % 10));
    return k;
}

bool MainWindow::runShortcut(const draw::KeyEvent& e) {
    if (!e.down || e.rightAlt) return false;
    const auto chord = chordOf(e);
    if (!chord) return false;
    // A key a text field types (a letter, a digit, Space, Delete) is its own while it has the focus: a panel's search
    // box must not switch tools on every T it is given. Keys with Ctrl or Alt are the window's still.
    if (!chord->ctrl && !chord->alt && app().host)
        if (const draw::View* f = app().host->focusedView(*this); f && f->typesText() && !chord->key.empty() &&
                                                                  (chord->key.size() == 1 || chord->key == "Space" || chord->key == "Del" ||
                                                                   chord->key == "Backspace" || chord->key == "Home" || chord->key == "End"))
            return false;
    if (pendingChord_) {
        const pfe::KeyChord first = *std::exchange(pendingChord_, std::nullopt);
        for (const pfe::KeyCommand* c : app().keymap.second(first, *chord)) {
            app().run(c->id);
            return true;
        }
        return true;
    }
    if (app().keymap.isPrefix(*chord)) {
        pendingChord_ = chord;
        app().status(widen(pfe::chordText(*chord)) + L" was pressed. Waiting for the second key.");
        return true;
    }
    for (const pfe::KeyCommand* c : app().keymap.single(*chord)) {
        const pfe::Command* cmd = app().commands.find(c->id);
        if (cmd && cmd->canRun()) {
            app().run(c->id);
            return true;
        }
    }
    // A command's own shortcut text when the keymap does not know it (the Zoom submenu's).
    for (const pfe::Command& cmd : app().commands.all()) {
        if (cmd.shortcut.empty() || app().keymap.command(cmd.id)) continue;
        if (auto k = pfe::parseShortcut(cmd.shortcut); k && *k == *chord && cmd.canRun()) {
            app().run(cmd.id);
            return true;
        }
    }
    return false;
}

bool MainWindow::key(const draw::KeyEvent& e) {
    if (!e.down) return false;
    if (e.key == draw::Key::Escape && !dragging_.empty()) {
        dragging_.clear();
        host()->capture(*this, false);
        invalidate();
        return true;
    }
    if (e.key == draw::Key::F10 && !e.mods) {
        menuBar_.openMenu(0, true);
        return true;
    }
    return runShortcut(e);
}

}  // namespace pfapp
