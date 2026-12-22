#include "main_window.h"
#include "mods/project_tab.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <functional>

#include "app_commands.h"
#include "canvas_imgui.h"
#include "diagnostics.h"
#include "display_card.h"
#include "key_hints.h"
#include "native_shell.h"
#include "overview_card.h"
#include "sdl_host.h"
#include "selection_bar.h"
#include "text.h"
#include "theme.h"
#include "tips.h"
#include "ui_text.h"
#include "ui_icons.h"
#include "updates.h"
#include "workspace_view.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {
constexpr int kMenuH = 28, kToolH = 34, kTabsH = 28, kStatusH = 24, kHeaderH = 32, kSplit = 6, kDragSlop = 6;
constexpr int kRailW = 64;  // StarDraft's SHL-2
// A floating panel's title strip (StarDraft's PanelStripView), and the panels a user can make copies of.
constexpr int kStripH = 26;
const std::vector<std::string> kCopyable = {"terrain", "units", "movement", "customTerrain"};
}

// A view that lies on the window's backdrop: its square corners cut round, and a quiet line about it.
void paintIsland(draw::Canvas& c, const draw::View& v) {
    const Rect r{0, 0, v.width(), v.height()};
    kit::paintRoundMask(c, r, kit::px(kit::kPanelRadius), kit::theme().backdrop);
    c.smoothRoundOutline(r, float(kit::px(kit::kPanelRadius)), kit::theme().border);
}

// ------------------------------------------------------------------ splitter

// A bar between two parts that a drag moves. `vertical`: it moves left and right (between columns).
class Splitter : public draw::View {
public:
    Splitter(bool vertical, std::function<void(int delta)> drag, std::function<void()> done)
        : vertical_(vertical), drag_(std::move(drag)), done_(std::move(done)) {}
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.backdrop);
        if (!hot_ && !active_) return;
        // A short bar in the gap, not the whole gap: it says where to take it.
        const int th = std::max(2, kit::px(3)), len = std::min(kit::px(64), (vertical_ ? height() : width()) / 2), cx = width() / 2, cy = height() / 2;
        const Rect bar = vertical_ ? Rect{cx - th / 2, cy - len / 2, cx - th / 2 + th, cy + len / 2} : Rect{cx - len / 2, cy - th / 2, cx + len / 2, cy - th / 2 + th};
        c.roundBox(bar, active_ ? t.accent : t.borderStrong, draw::kNone, float(th) / 2);
    }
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

// Only the panel with the focus shows the accent (StarDraft's SHL-102): a panel without it paints itself and its
// children with the theme's mutedAccent, from its paint to its paintOver (which kit::View pairs).
class MutedAccent {
public:
    void begin(const draw::View& panel) {
        kit::Theme& t = kit::theme();
        saved_ = t.accent;
        const draw::View* f = app().host ? app().host->focusedView(panel) : nullptr;
        if (!(f && (f == &panel || panel.isAncestorOf(*f)))) t.accent = t.mutedAccent;
    }
    void end() { kit::theme().accent = saved_; }

private:
    draw::Color saved_{};
};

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

    // The tabs as StarDraft's panel tabs (views_panel_tabs.inc): each its icon and its name, sharing the width (by
    // their names' lengths when equal shares do not hold every name). The tab
    // of the palette in use (its mode is the editor's) is the selected one: filled, with the accent's line under it; the
    // tab that shows in a group gets a quiet line. Too narrow for every name: the shown tab has its name, the others
    // their icons. A click on a palette's tab picks its mode, so the tabs are the modes' switch.
    struct TabPlace {
        Rect r;
        std::wstring title;
        int icon = -1;
        bool named = true;
        int textW = 0;
    };
    // Where the tabs are, from the text's widths: a click finds them also before the group's first paint.
    std::vector<TabPlace> placeTabs(const std::function<int(const std::wstring&)>& measure) {
        const pfe::DockGroup& g = group();
        const int hh = kit::px(kHeaderH);
        menuBox_ = {width() - kit::px(26), kit::px(3), width() - kit::px(4), hh - kit::px(3)};
        const int room = std::max(0, menuBox_.left - kit::px(2));
        const int n = int(g.panels.size());
        std::vector<TabPlace> out(static_cast<size_t>(n));
        const int is = kit::px(16), gap = kit::px(5);
        int widest = 0;
        for (int i = 0; i < n; ++i) {
            Panel* p = win_.panel(g.panels[size_t(i)]);
            TabPlace& t = out[size_t(i)];
            t.title = p ? p->name() : widen(g.panels[size_t(i)]);
            t.icon = p ? p->icon() : -1;
            t.textW = measure(t.title);
            widest = std::max(widest, (t.icon >= 0 ? is + gap : 0) + t.textW + kit::px(20));
        }
        const int tw = n > 0 ? room / n : room;
        // Equal shares, or else each as wide as its name asks with what is left shared: a mode's name says more than its
        // icon, so the icons alone are the last resort.
        const int tight = kit::px(12);
        int total = 0;
        for (const TabPlace& t : out) total += (t.icon >= 0 ? is + gap : 0) + t.textW + tight;
        const bool equal = widest <= tw, names = equal || (n > 0 && total <= room);
        const int spare = names && !equal ? (room - total) / n : 0;
        int named = !names && g.selected >= 0 && g.selected < n ? g.selected : -1;
        const auto namedWidth = [&](int i) {
            const TabPlace& t = out[size_t(i)];
            return std::min(room, (t.icon >= 0 ? is + gap : 0) + t.textW + kit::px(20));
        };
        const int namedW = named < 0 ? 0 : namedWidth(named);
        const int restW = named < 0 || n < 2 ? tw : (room - namedW) / (n - 1);
        if (named >= 0 && n > 1 && restW < is + kit::px(8)) named = -1;
        int left = 0;
        for (int i = 0; i < n; ++i) {
            TabPlace& t = out[size_t(i)];
            const int wk = names && !equal ? (t.icon >= 0 ? is + gap : 0) + t.textW + tight + spare : named < 0 ? tw : i == named ? namedW : restW;
            t.r = {left, 0, i + 1 == n ? room : left + wk, hh};
            t.named = names || i == named || t.icon < 0;
            left += wk;
        }
        tabs_.clear();
        for (const TabPlace& t : out) tabs_.push_back(t.r);
        placedW_ = width(), placedN_ = n;
        return out;
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        const int hh = kit::px(kHeaderH);
        c.fill({0, hh - 1, width(), hh}, t.rowLine);
        const pfe::DockGroup& g = group();
        const std::vector<TabPlace> places = placeTabs([&c](const std::wstring& s) { return c.measure(s); });
        const std::string inUse = app().doc() ? win_.activePalette() : std::string();
        const int is = kit::px(16), gap = kit::px(5);
        for (int i = 0; i < int(places.size()); ++i) {
            const TabPlace& tp = places[size_t(i)];
            const Rect& r = tp.r;
            const bool shown = i == g.selected, hot = i == hot_;
            const bool active = shown && !inUse.empty() && g.panels[size_t(i)] == inUse;
            const Rect pill{r.left + kit::px(3), r.top + kit::px(4), r.right - kit::px(2), r.bottom - kit::px(4)};
            if (active) c.roundBox(pill, t.sel, draw::kNone, float(kit::px(kit::kRadius)));
            else if ((shown && places.size() > 1) || hot) c.roundBox(pill, shown ? t.ctl : t.rowHot, draw::kNone, float(kit::px(kit::kRadius)));
            const draw::Color col = active ? t.accent : shown || hot ? t.text : t.dim;
            const int textW = tp.named ? tp.textW : 0;
            const int iconW = tp.icon >= 0 ? is + (tp.named ? gap : 0) : 0;
            const int x0 = std::max(r.left + kit::px(4), (r.left + r.right - (iconW + textW)) / 2);
            c.pushClip(r);
            if (tp.icon >= 0) c.icon({x0, r.top, x0 + is, r.bottom}, tp.icon, col, is);
            if (tp.named) c.text({x0 + iconW, r.top, r.right - kit::px(2), r.bottom}, tp.title, col, draw::kMiddle | draw::kEllipsis);
            c.popClip();
        }
        c.icon(menuBox_, int(UiIcon::Dropdown), hot_ == -2 ? t.text : t.dim, kit::px(16));
        // The panel's own paint mutes its accent while another panel has the keys; the tabs above keep theirs.
        muted_.begin(*this);
    }
    std::wstring tip(draw::Point p) override {
        const int i = tabAt(p);
        const pfe::DockGroup& g = group();
        if (i < 0 || i >= int(g.panels.size())) return {};
        Panel* panel = win_.panel(g.panels[size_t(i)]);
        return panel ? panel->name() : std::wstring();
    }
    void paintOver(draw::Canvas& c) override {
        muted_.end();
        paintIsland(c, *this);
    }

    int tabAt(draw::Point p) {
        if (placedW_ != width() || placedN_ != int(group().panels.size()))  // (not painted since the layout changed)
            placeTabs([](const std::wstring& t) {
                const draw::Point m = ui::kit_sdl::measureText(t, 0, 0);
                return m.x > 0 ? m.x : int(t.size()) * kit::px(7);
            });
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
                place();
                win_.tabSelected();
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
            if (Panel* p = win_.panel(id); p && pfe::paletteKindOf(id) != pfe::PaletteKind::None) win_.panelTouched(*p);
            pressing_ = true, pressTab_ = i, pressAt_ = e.pt;
            host()->capture(*this, true);
            // This view shows the tab itself: applyLayout would make the group views again, this one with them, and
            // the press (the drag it may start) went with it, so no tab and no minimap could be dragged.
            place();
            win_.tabSelected();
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
        win_.panelMenu(*this, at, id);
    }

private:
    MutedAccent muted_;
    MainWindow& win_;
    pfe::DockSide side_;
    int index_;
    Panel* shown_ = nullptr;
    std::vector<Rect> tabs_;
    int placedW_ = -1, placedN_ = -1;  // the width and the tab count tabs_ was placed for
    Rect menuBox_;
    int hot_ = -1;
    bool pressing_ = false;
    int pressTab_ = -1;
    draw::Point pressAt_{};
};

// ------------------------------------------------------------------ a floating panel's window

// A floating panel's window: StarDraft's slim title strip (views_palette_float.inc, PanelStripView) in place of the
// system's title bar, then the panel. The strip has the close box at the right, the collapse box left of it (the window
// becomes the strip alone; a double click on the strip does it too) and the duplicate box at the left; a drag on the
// rest moves the window, and over a dock group, a column or the map's edge it shows where the panel would dock, as a
// dragged tab does, and docks it there when it is let go. The keys no view of the window takes are the main window's.
class FloatFrame : public draw::View {
public:
    FloatFrame(MainWindow& w, Panel& p) : win_(w), panel_(p) { add(p, {}); }
    ~FloatFrame() override {
        if (panel_.parent() == this) remove(panel_);
    }
    Panel& panel() { return panel_; }
    bool collapsed = false;
    // A snapshot's window has no SDL window and does not move: where it is in the main window.
    draw::Point shotAt;

    static int stripH() { return kit::px(kStripH) + 1; }
    void resized() override {
        panel_.setVisible(!collapsed);
        const int t = kit::px(1);
        panel_.setFrame({t, stripH(), std::max(t, width() - t), std::max(stripH(), height() - t)});
    }

    Rect closeBox() const {
        const int m = kit::px(4), sz = stripH() - 1 - 2 * m;
        return {width() - m - sz, m, width() - m, m + sz};
    }
    Rect collapseBox() const {
        const int m = kit::px(4), sz = stripH() - 1 - 2 * m, right = closeBox().left - kit::px(2);
        return {right - sz, m, right, m + sz};
    }
    Rect duplicateBox() const {
        const int m = kit::px(4), sz = stripH() - 1 - 2 * m;
        return {m, m, m + sz, m + sz};
    }
    bool copyable() const { return std::find(kCopyable.begin(), kCopyable.end(), panel_.id()) != kCopyable.end(); }
    // The part of the strip that moves the window (not its boxes).
    bool dragAt(draw::Point p) const {
        if (p.y < 0 || p.y >= stripH() || closeBox().contains(p) || collapseBox().contains(p)) return false;
        return !(copyable() && duplicateBox().contains(p));
    }

    void paint(draw::Canvas& c) override {
        muted_.begin(*this);
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        const int sh = stripH();
        c.fill({0, 0, width(), sh}, t.bg);
        // The line under the strip is the accent's while this is the palette the map's tools use.
        if (win_.isActivePalette(panel_.key())) c.fill({0, sh - std::max(1, kit::px(2)), width(), sh}, t.accent);
        else c.fill({0, sh - 1, width(), sh}, t.border);
        const Rect x = closeBox();
        if (hot_ == 1) c.fill(x, t.rowHot);
        {
            const float cx = (x.left + x.right) / 2.0f - 0.5f, cy = (x.top + x.bottom) / 2.0f - 0.5f, r = kit::px(7) / 2.0f;
            const float lw = std::max(1.0f, kit::px(10) / 10.0f);
            const draw::Color mark = hot_ == 1 ? t.text : t.dim;
            c.smoothLine({cx - r, cy - r}, {cx + r, cy + r}, mark, lw);
            c.smoothLine({cx + r, cy - r}, {cx - r, cy + r}, mark, lw);
        }
        auto frame = [&](Rect r, draw::Color col) {
            const int w = kit::px(1);
            c.fill({r.left, r.top, r.right, r.top + w}, col), c.fill({r.left, r.bottom - w, r.right, r.bottom}, col);
            c.fill({r.left, r.top, r.left + w, r.bottom}, col), c.fill({r.right - w, r.top, r.right, r.bottom}, col);
        };
        if (copyable()) {  // two squares, the front one over the back one
            const Rect d = duplicateBox();
            if (hot_ == 2) c.fill(d, t.rowHot);
            const draw::Color dm = hot_ == 2 ? t.text : t.dim;
            const int side = kit::px(9), off = kit::px(3), ox = d.left + (d.width() - side - off) / 2, oy = d.top + (d.height() - side - off) / 2;
            frame({ox + off, oy, ox + off + side, oy + side}, dm);
            const Rect front{ox, oy + off, ox + side, oy + off + side};
            c.fill(front, hot_ == 2 ? t.rowHot : t.bg);
            frame(front, dm);
        }
        {  // a bar (collapse), or a square (the window back) while collapsed
            const Rect k = collapseBox();
            if (hot_ == 3) c.fill(k, t.rowHot);
            const draw::Color km = hot_ == 3 ? t.text : t.dim;
            const int side = kit::px(10), ox = k.left + (k.width() - side) / 2, oy = k.top + (k.height() - side) / 2;
            if (collapsed) frame({ox, oy, ox + side, oy + side}, km);
            else c.fill({ox, oy + (side - kit::px(1)) / 2, ox + side, oy + (side - kit::px(1)) / 2 + kit::px(1)}, km);
        }
        const int inset = std::max(copyable() ? duplicateBox().right : 0, width() - collapseBox().left) + kit::px(6);
        c.text({inset, 0, std::max(inset, width() - inset), sh - 1}, panel_.name(), t.text, draw::kCenter | draw::kMiddle | draw::kEllipsis);
    }
    // A line round the window: it has no frame of the system's.
    void paintOver(draw::Canvas& c) override {
        muted_.end();
        c.frame({0, 0, width(), height()}, kit::theme().border);
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (dragging_) {
            if (e.kind == draw::MouseKind::Move) follow(e.pt);
            if (e.kind == draw::MouseKind::Up && e.button == 0) {
                dragging_ = false;
                host()->capture(*this, false);
                // A click on the strip moves nothing and docks nothing (its double click collapses).
                if (moved_) win_.floatDragEnd(panel_.key(), mainPoint(e.pt));
            }
            return true;
        }
        const int hot = closeBox().contains(e.pt) ? 1 : copyable() && duplicateBox().contains(e.pt) ? 2 : collapseBox().contains(e.pt) ? 3 : 0;
        if (e.kind == draw::MouseKind::Leave) {
            if (hot_) hot_ = 0, invalidate();
            return false;
        }
        if (e.pt.y >= stripH()) return false;
        if (hot != hot_ && e.kind != draw::MouseKind::Wheel) hot_ = hot, invalidate();
        const std::string id = panel_.key();
        if (e.kind == draw::MouseKind::DoubleClick && e.button == 0 && dragAt(e.pt)) {
            app().later([this, id] { win_.setFloatCollapsed(id, !collapsed); });
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            // The window may close: after this event.
            if (hot == 1) app().later([this, id] { win_.closePanel(id); });
            else if (hot == 2) app().later([this, id] { win_.duplicatePanel(id); });
            else if (hot == 3) app().later([this, id] { win_.setFloatCollapsed(id, !collapsed); });
            else if (dragAt(e.pt)) {
                dragging_ = true, moved_ = false, pressAt_ = e.pt;
                host()->capture(*this, true);
                float gx = 0, gy = 0;
                SDL_GetGlobalMouseState(&gx, &gy);
                int wx = 0, wy = 0;
                if (SDL_Window* w = sdl()) SDL_GetWindowPosition(w, &wx, &wy);
                grab_ = {int(gx) - wx, int(gy) - wy};
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 1) {
            win_.panelMenu(*this, e.pt, id);
            return true;
        }
        return true;
    }
    void captureLost() override {
        if (dragging_ && moved_) win_.floatDragEnd(panel_.key(), {}, true);
        dragging_ = false;
    }
    draw::Cursor cursor(draw::Point p) override { return dragAt(p) ? draw::Cursor::SizeAll : draw::Cursor::Arrow; }
    bool key(const draw::KeyEvent& e) override { return win_.shortcutFrom(*this, e); }

    SDL_Window* sdl() const { return host() ? static_cast<ui::kit_sdl::SdlHost*>(host())->sdlWindow(*this) : nullptr; }

private:
    // The window follows the pointer; the main window shows where the panel would dock.
    void follow(draw::Point local) {
        if (!moved_ && std::abs(local.x - pressAt_.x) <= kit::px(kDragSlop) && std::abs(local.y - pressAt_.y) <= kit::px(kDragSlop)) return;
        moved_ = true;
        if (SDL_Window* w = sdl()) {
            float gx = 0, gy = 0;
            SDL_GetGlobalMouseState(&gx, &gy);
            SDL_SetWindowPosition(w, int(gx) - grab_.x, int(gy) - grab_.y);
        }
        win_.floatDragMove(panel_.key(), mainPoint(local));
    }
    // The pointer in the main window's pixels.
    draw::Point mainPoint(draw::Point local) const {
        SDL_Window* w = sdl();
        if (!w) return {shotAt.x + local.x, shotAt.y + local.y};
        return win_.screenToLocal();
    }

    MutedAccent muted_;
    MainWindow& win_;
    Panel& panel_;
    int hot_ = 0;  // 1 close, 2 duplicate, 3 collapse
    bool dragging_ = false, moved_ = false;
    draw::Point pressAt_{};  // where the drag began, in the window (the window moves after it: the first slop only)
    draw::Point grab_{};  // the pointer from the window's corner, in screen points
};

// The floating window's hit test: its edges and corners change its size (it has no frame of the system's). The strip
// is the program's: its drag also shows where the panel would dock.
SDL_HitTestResult floatHitTest(SDL_Window* win, const SDL_Point* p, void* data) {
    const FloatFrame& v = *static_cast<const FloatFrame*>(data);
    const float d = SDL_GetWindowPixelDensity(win);
    const draw::Point at{int(float(p->x) * d), int(float(p->y) * d)};
    const int e = kit::px(5), w = v.width(), h = v.height();
    if (v.collapsed) return at.x < e ? SDL_HITTEST_RESIZE_LEFT : at.x >= w - e ? SDL_HITTEST_RESIZE_RIGHT : SDL_HITTEST_NORMAL;
    const bool l = at.x < e, r = at.x >= w - e, t = at.y < e, b = at.y >= h - e;
    if (t && l) return SDL_HITTEST_RESIZE_TOPLEFT;
    if (t && r) return SDL_HITTEST_RESIZE_TOPRIGHT;
    if (b && l) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    if (b && r) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    if (l) return SDL_HITTEST_RESIZE_LEFT;
    if (r) return SDL_HITTEST_RESIZE_RIGHT;
    if (b) return SDL_HITTEST_RESIZE_BOTTOM;
    if (t && !v.dragAt(at)) return SDL_HITTEST_RESIZE_TOP;
    return SDL_HITTEST_NORMAL;
}

// ------------------------------------------------------------------ the tool bar

// The way to every command, in sight: the tool bar's search box opens Find Command (Ctrl+P).
class CommandBox : public draw::View {
public:
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const Rect r{0, 0, width(), height()};
        c.roundBox(r, hot_ ? t.ctlHot : t.ctl, hot_ ? t.borderHot : t.border, float(height()) / 2);
        const int is = kit::px(16), pad = kit::px(12);
        c.icon({pad, 0, pad + is, height()}, int(UiIcon::Search), t.dim, is);
        const auto& keys = app().keymap.keys("view.findCommand");
        const std::wstring key = keys.empty() ? std::wstring() : widen(pfe::keysText(keys.front()));
        const int kw = key.empty() ? 0 : c.measure(key) + pad;
        c.text({pad + is + kit::px(8), 0, width() - pad - kw, height()}, pfe::tr(L"Search commands"), t.dim, draw::kMiddle | draw::kEllipsis);
        if (kw) c.text({width() - pad - kw, 0, width() - pad, height()}, key, t.faint, draw::kMiddle | draw::kRight);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move && !hot_) hot_ = true, invalidate();
        if (e.kind == draw::MouseKind::Leave) hot_ = false, invalidate();
        if (e.kind == draw::MouseKind::Up && e.button == 0) app().run("view.findCommand");
        return !(e.kind == draw::MouseKind::Up && e.button == 1);  // (the right button: the window's Report feedback)
    }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return commandTip("view.findCommand"); }

private:
    bool hot_ = false;
};

// The top bar has the program's general commands only (StarDraft's SHL-57: file, history, clipboard, delete, the view):
// the modes are the side bars' tabs and each mode's tools are in its own panel, so nothing here changes with the mode.
class Toolbar : public draw::View {
public:
    struct Entry {
        const char* command;
        UiIcon icon;
    };
    // The paste's turn buttons: shown only while something is on the cursor to place (SHL-58).
    static bool pasteButton(const char* id) {
        return id && (std::string(id) == "edit.rotateClip" || std::string(id) == "edit.flipClip" || std::string(id) == "edit.mirrorClip");
    }
    Toolbar() {
        static const Entry kEntries[] = {
            {"file.new", UiIcon::New},        {"file.generate", UiIcon::Generate}, {"file.open", UiIcon::Open},          {"file.save", UiIcon::Save},      {nullptr, UiIcon::Count},
            {"edit.undo", UiIcon::Undo},      {"edit.redo", UiIcon::Redo},          {nullptr, UiIcon::Count},
            {"edit.cut", UiIcon::Cut},        {"edit.copy", UiIcon::Copy},          {"edit.paste", UiIcon::Paste},    {nullptr, UiIcon::Count},
            {"edit.delete", UiIcon::Delete},  {nullptr, UiIcon::Count},
            {"edit.rotateClip", UiIcon::TurnRight}, {"edit.flipClip", UiIcon::MirrorLeftRight}, {"edit.mirrorClip", UiIcon::MirrorTopBottom},
            {nullptr, UiIcon::Count},
            {"view.grid", UiIcon::Grid},      {"view.display", UiIcon::Show},       {"view.zoomOut", UiIcon::ZoomOut}, {"view.zoomIn", UiIcon::ZoomIn},
            {"view.fit", UiIcon::Fit},        {nullptr, UiIcon::Count},          {"map.properties", UiIcon::Settings},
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
            if (pasteButton(e.command)) b->setVisible(false);
            buttons_.push_back(std::move(b));
        }
        add(find_, {});
        add(feedback_, {});
        add(update_, {});
        update_.setVisible(false);
    }
    void refresh() {
        feedback_.setTip(pfe::tr(L"Report feedback"));
        // A newer release is known (the quiet check at the start): its notes and Install (StarDraft's SHL-61, SVC-19).
        update_.setVisible(updateAvailable());
        if (updateAvailable()) update_.setTip(L"PUDForge " + updateVersion() + pfe::tr(L" is available: what is new, and install it"));
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (!buttons_[i]) continue;
            const pfe::Command* c = app().commands.find(entries_[i].command);
            if (!c) continue;
            buttons_[i]->setTip(commandTip(c->id));
            buttons_[i]->setEnabled(app().canRun(c->id));
            buttons_[i]->setOn(c->isChecked());
        }
        const bool pasting = app().ed() && app().ed()->pasting() && !(app().main && app().main->startShown());
        if (pasting != pasting_) pasting_ = pasting, resized();
    }
    void resized() override {
        const int s = kit::px(30), gap = kit::px(2), sep = kit::px(12);
        const int y = (height() - s) / 2;
        int x = kit::px(6);
        seps_.clear();
        for (size_t i = 0; i < entries_.size(); ++i) {
            const char* id = entries_[i].command;
            auto& b = buttons_[i];
            if (!b) {
                // The paste's group has no line of its own while it is hidden.
                if (!pasting_ && i > 0 && pasteButton(entries_[i - 1].command)) continue;
                seps_.push_back(x + sep / 2 - gap);
                x += sep;
                continue;
            }
            if (pasteButton(id)) {
                b->setVisible(pasting_);
                if (!pasting_) continue;
            }
            b->setFrame({x, y, x + s, y + s});
            x += s + gap;
        }
        // Report Feedback at the right end, apart from the editing (StarDraft's SHL-61).
        feedback_.setFrame({width() - kit::px(6) - s, y, width() - kit::px(6), y + s});
        update_.setFrame({width() - kit::px(6) - 2 * s - gap, y, width() - kit::px(6) - s - gap, y + s});
        // The search box in the window's middle, or in what the buttons leave of it; too narrow to read: none.
        const int from = x + kit::px(12), to = update_.frame().left - kit::px(12), fw = std::min(kit::px(340), to - from), fh = kit::px(26);
        const int fx = std::clamp((width() - fw) / 2, from, std::max(from, to - fw));
        find_.setVisible(fw >= kit::px(150));
        if (find_.visible()) find_.setFrame({fx, (height() - fh) / 2, fx + fw, (height() - fh) / 2 + fh});
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.backdrop);
        for (int x : seps_) c.fill({x, kit::px(9), x + 1, height() - kit::px(9)}, t.border);
    }
    // The Display eye has a dot while an overlay is on (StarDraft's OBJ-77), so a map that looks wrong shows why.
    void paintOver(draw::Canvas& c) override {
        if (!anyOverlayOn(false)) return;
        for (size_t i = 0; i < entries_.size(); ++i)
            if (buttons_[i] && std::string(entries_[i].command) == "view.display") {
                const Rect f = buttons_[i]->frame();
                const int d = kit::px(7);
                c.ellipse({f.right - d - kit::px(2), f.top + kit::px(2), f.right - kit::px(2), f.top + kit::px(2) + d}, kit::theme().accent,
                          kit::theme().backdrop);
            }
    }

private:
    std::vector<Entry> entries_;
    std::vector<std::unique_ptr<kit::IconButton>> buttons_;
    std::vector<int> seps_;
    bool pasting_ = false;
    CommandBox find_;
    kit::IconButton feedback_{kit::IconGlyph::ofIcon(int(UiIcon::Feedback)), kit::IconStyle::Bare, L"Report feedback",
                              [] { app().later([] { reportFeedback({}); }); }};
    kit::IconButton update_{kit::IconGlyph::ofIcon(int(UiIcon::Update)), kit::IconStyle::Bare, L"", [] { app().later(showReleaseNotes); },
                            kit::Tone::Primary};
};

// ------------------------------------------------------------------ the status bar

class StatusBar : public draw::View {
public:
    int hx = -1, hy = -1;
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.backdrop);
        // The cells from the right, each as wide as it needs; the message takes what is left.
        std::vector<std::wstring> cells;
        spots_.clear();
        int right = width() - kit::px(16);  // (16 px in the corner for the window's size grip: SHL-116)
        Document* d = app().doc();
        const bool mapWs = mapAreaShown() && !app().main->startShown();
        // Last at the right: whether the map can be played, from the overview. A click shows why.
        if (d) {
            const Verdict v = overviewVerdict(currentOverview());
            const int is = kit::px(16), w = c.measure(v.text) + is + kit::px(22);
            const Rect r{right - w, kit::px(2), right, height() - kit::px(2)};
            const draw::Color tone = v.setup ? t.dim : v.level == 2 ? t.bad : v.level == 1 ? t.warn : t.good;
            if (hot_ == 0) c.roundBox(r, t.rowHot, draw::kNone, float(kit::px(kit::kRadius)));
            c.icon({r.left + kit::px(8), r.top, r.left + kit::px(8) + is, r.bottom}, int(v.setup ? UiIcon::CheckMap : v.level == 2 ? UiIcon::Error : v.level == 1 ? UiIcon::Warning : UiIcon::Check), tone, is);
            c.text({r.left + kit::px(12) + is, r.top, r.right, r.bottom}, v.text, tone, draw::kMiddle);
            spots_.push_back({r, [] {
                                  if (app().main->startShown()) app().main->showStart(false);
                                  if (!mapAreaShown()) showWorkspace(pfe::Workspace::Map);
                                  if (Editor* e = app().ed()) e->ClearSelection();
                                  app().main->showPanel("inspector");
                                  app().editorChanged();
                              },
                              pfe::tr(L"Show what the map needs, in the Inspector")});
            right = r.left - kit::px(4);
        }
        if (d) {
            static const wchar_t* const kSets[] = {L"Forest", L"Winter", L"Wasteland", L"Swamp"};
            const int ts = pf_map_tileset(d->map);
            cells.push_back(plural(pf_map_unit_count(d->map), L"unit", L"units"));
            cells.push_back(ts >= 0 && ts < 4 ? kSets[ts] : L"?");
            cells.push_back(format(L"%d x %d", pf_map_width(d->map), pf_map_height(d->map)));
            // The zoom, the pointer, the selection and the tool are the Map workspace's.
            if (mapWs) cells.push_back(format(L"%d%%", app().main->mapView().zoomPercent()));
            if (mapWs && hx >= 0) {
                std::wstring where = format(L"%d, %d", hx, hy);
                pf_unit u{};
                const int under = pf_map_unit_at(d->map, hx, hy);
                if (under >= 0 && pf_map_unit(d->map, under, &u) == PF_OK)
                    if (const char* n = pf_unit_name(u.type)) where += L"  " + widen(n) + format(L" (P%d)", u.owner + 1);
                cells.push_back(where);
            }
            if (std::wstring sel = selectionText(); mapWs && !sel.empty()) cells.push_back(sel);
            if (mapWs) cells.push_back(modeToolText());
        }
        if (std::wstring diag = diagnosticsCell(); !diag.empty()) cells.insert(cells.begin(), diag);  // (Options > Appearance)
        for (const std::wstring& s : cells) {
            const int w = c.measure(s) + kit::px(16);
            const Rect r{right - w, 1, right, height()};
            c.text(r, s, t.dim, draw::kCenter | draw::kMiddle);
            c.fill({r.left - 1, kit::px(6), r.left, height() - kit::px(6)}, t.border);
            right = r.left - 1;
        }
        const draw::Color col = app().statusLevel() >= 2 ? t.bad : app().statusLevel() == 1 ? t.warn : t.text;
        // The message first; the key hints in the room it leaves.
        const int msgRight = std::min(right - kit::px(8), kit::px(10) + c.measure(app().statusText()));
        c.text({kit::px(10), 1, msgRight, height()}, app().statusText(), col, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        if (d && mapWs && app().main->keyHintsShown())
            paintKeyHints(c, {msgRight + kit::px(16), 1, right - kit::px(8), height()}, host() ? host()->modifiers() : 0);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = e.kind == draw::MouseKind::Leave ? -1 : spotAt(e.pt);
        if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && at != hot_) hot_ = at, invalidate();
        if (e.kind == draw::MouseKind::Up && e.button == 0 && at >= 0) app().later(spots_[size_t(at)].run);
        return e.kind == draw::MouseKind::Move || (at >= 0 && e.button == 0);
    }
    draw::Cursor cursor(draw::Point p) override { return spotAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point p) override { return spotAt(p) >= 0 ? spots_[size_t(spotAt(p))].tip : std::wstring(); }

private:
    struct Spot {
        Rect r;
        std::function<void()> run;
        std::wstring tip;
    };
    int spotAt(draw::Point p) const {
        for (size_t i = 0; i < spots_.size(); ++i)
            if (spots_[i].r.contains(p)) return int(i);
        return -1;
    }
    std::vector<Spot> spots_;
    int hot_ = -1;
};

// ------------------------------------------------------------------ the window

MainWindow::MainWindow()
    : toolbar_(std::make_unique<Toolbar>()), rail_(std::make_unique<RailView>()), work_(std::make_unique<WorkspaceView>()),
      status_(std::make_unique<StatusBar>()) {
    for (auto make : {makeMinimapPanel, makeTerrainPanel, makeUnitsPanel, makeMovementPanel, makeLocationsPanel, makeInspectorPanel, makeUnitsListPanel, makeHistoryPanel, makeLogPanel,
                      makeCustomTerrainPanel})
        if (auto p = make()) panels_.push_back(std::move(p));
    add(menuBar_, {});
    add(*toolbar_, {});
    add(docTabs_, {});
    add(*rail_, {});
    add(map_, {});
    add(start_, {});
    add(*work_, {});
    add(*status_, {});
    docTabs_.baseline = false;
    docTabs_.scrolls = true;  // (many maps: the tabs scroll and the active one comes into view, SHL-44)
    docTabs_.onSelect = [](int i) { app().activate(i); };
    docTabs_.onAdd = [this] { app().later([this] { showStart(true); }); };
    docTabs_.addTip = pfe::tr(L"Start Page: a new map, an open or a recent one");
    docTabs_.addIcon = int(UiIcon::Add);
    docTabs_.onClose = [](int i) { app().later([i] { app().closeDocument(i); }); };
    docTabs_.onMove = [](int from, int to) {
        auto& d = app().docs;
        if (from < 0 || to < 0 || from >= int(d.size()) || to >= int(d.size())) return;
        auto moved = std::move(d[size_t(from)]);
        d.erase(d.begin() + from);
        d.insert(d.begin() + to, std::move(moved));
        app().activate(to);
    };
    // A snapshot reads no settings; PUDFORGE_DOCK_LAYOUT gives it a layout of its own (the headless checks of copies
    // and floating windows).
    const char* shotLayout = app().settingsOff ? std::getenv("PUDFORGE_DOCK_LAYOUT") : nullptr;
    dock_ = pfe::DockLayout::fromText(shotLayout ? std::string(shotLayout) : app().text("Dock/Layout"));
    barsShown_ = app().number("View/Bars", 1) != 0;
    railShown_ = app().number("View/Rail", 1) != 0;
    keyHints_ = app().number("View/KeyHints", 1) != 0;
    std::vector<std::string> known;
    for (auto& p : panels_) known.push_back(p->id());
    dock_.normalize(known, pfe::DockSide::Right, kCopyable);
    // The copies the layout keeps, each a panel of its own again.
    for (const std::string& id : dock_.copies()) makeCopy(id);
    // A press on a palette panel makes it the active one, before the press does anything in it.
    draw::pressHook() = [this](draw::View& v) {
        for (draw::View* t = &v; t; t = t->parent())
            if (Panel* p = dynamic_cast<Panel*>(t)) return panelTouched(*p);
    };
}

MainWindow::~MainWindow() {
    draw::pressHook() = nullptr;
    for (auto& [id, f] : floats_) closeFloat(*f);
    floats_.clear();
    groups_.clear();
}

Panel* MainWindow::panel(const std::string& id) const {
    for (auto& p : panels_)
        if (p->key() == id) return p.get();
    return nullptr;
}

Panel* MainWindow::makeCopy(const std::string& id) {
    const std::string base = pfe::DockLayout::baseOf(id);
    std::unique_ptr<Panel> p;
    if (base == "terrain") p = makeTerrainPanel();
    else if (base == "units") p = makeUnitsPanel();
    else if (base == "movement") p = makeMovementPanel();
    else if (base == "customTerrain") p = makeCustomTerrainPanel();
    if (!p) return nullptr;
    p->setCopyNumber(pfe::DockLayout::copyNumber(id));
    panels_.push_back(std::move(p));
    return panels_.back().get();
}

void MainWindow::closeFloat(FloatFrame& f) {
    if (SDL_Window* w = f.sdl()) SDL_SetWindowHitTest(w, nullptr, nullptr);
    if (draw::Host* h = host()) h->closeWindow(f);
}

// ------------------------------------------------------------------ each palette's own state

template <class F>
void MainWindow::asItself(Panel& p, F&& f) {
    pfe::PaletteStates::Scope scope(palettes_, p.key(), app().doc(), app().ed());
    f();
}

void MainWindow::panelTouched(Panel& p) {
    Editor* e = app().ed();
    if (!e || pfe::paletteKindOf(p.key()) == pfe::PaletteKind::None) return;
    if (!palettes_.activate(p.key(), app().doc(), *e)) return;
    lastMode_ = e->mode();
    // The press goes on to the panel with its state in the editor; every view shows the change after it.
    app().later([] { app().editorChanged(); });
    invalidateTree();
}

bool MainWindow::isActivePalette(const std::string& id) const {
    if (pfe::paletteKindOf(id) == pfe::PaletteKind::None || palettes_.active(app().doc()) != id) return false;
    // Marked only while there is another panel of its kind to tell it from.
    const std::string base = pfe::DockLayout::baseOf(id);
    for (const std::string& c : dock_.copies())
        if (pfe::DockLayout::baseOf(c) == base) return true;
    return false;
}

std::string MainWindow::activePalette() const {
    std::string id = palettes_.active(app().doc());
    if (!id.empty()) return id;
    Editor* e = app().ed();
    const Mode m = e ? e->mode() : Mode::kTerrain;
    return m == Mode::kUnit ? "units" : m == Mode::kMovement ? "movement" : m == Mode::kLocation ? "locations" : "terrain";
}

void MainWindow::invalidateTree() {
    for (auto& g : groups_) g->invalidate();
    for (auto& [id, f] : floats_) f->invalidate();
}

void MainWindow::refreshPanels(const std::string& base) {
    for (auto& p : panels_)
        if (p->id() == base) asItself(*p, [&] { p->refresh(); });
}

// ------------------------------------------------------------------ copies, the panel menu

void MainWindow::duplicatePanel(const std::string& id) {
    if (std::find(kCopyable.begin(), kCopyable.end(), pfe::DockLayout::baseOf(id)) == kCopyable.end()) return;
    if (!dock_.isDocked(id) && !dock_.isFloating(id)) dock_.show(id);
    const std::string copy = dock_.duplicate(id);
    Panel* p = copy.empty() ? nullptr : makeCopy(copy);
    if (!p) return;
    if (Editor* e = app().ed()) palettes_.copy(id, copy, app().doc(), *e);
    applyLayout();
    asItself(*p, [&] { p->documentChanged(); });
    saveLayout();
    app().status(pfe::tr(L"Made ") + p->name() + pfe::tr(L", a copy of ") + p->title() + pfe::tr(L" with a selection of its own"));
}

void MainWindow::closePanel(const std::string& id) {
    dock_.close(id);
    applyLayout();
    saveLayout();
    if (!pfe::DockLayout::isCopy(id)) return;
    // The copy goes for good, after the views that showed it are gone.
    palettes_.forgetPanel(id);
    panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [&](const std::unique_ptr<Panel>& p) { return p->key() == id; }), panels_.end());
    invalidateTree();
}

void MainWindow::dropCopies() {
    for (auto it = panels_.begin(); it != panels_.end();) {
        if (pfe::DockLayout::isCopy((*it)->key()) && !dock_.holds((*it)->key())) {
            palettes_.forgetPanel((*it)->key());
            it = panels_.erase(it);
        } else ++it;
    }
}

void MainWindow::dockPanel(const std::string& id, pfe::DockSide side) {
    pfe::DockTarget t;
    t.kind = pfe::DockTarget::Kind::Column;
    t.side = side;
    // On that side already: the end of its last group, as a tab, rather than a group of its own.
    auto& gs = dock_.column(side).groups;
    if (!gs.empty()) t.kind = pfe::DockTarget::Kind::Tab, t.group = int(gs.size()) - 1, t.index = -1;
    dock_.move(id, t);
    applyLayout();
    saveLayout();
}

void MainWindow::panelMenu(draw::View& from, draw::Point at, const std::string& id) {
    Panel* p = panel(id);
    const std::wstring name = p ? p->name() : widen(id);
    std::vector<kit::MenuItem> items;
    auto add = [&](std::wstring label, std::function<void()> run, bool enabled = true) {
        kit::MenuItem m;
        m.label = std::move(label);
        m.run = std::move(run);
        m.enabled = enabled;
        items.push_back(std::move(m));
    };
    if (std::find(kCopyable.begin(), kCopyable.end(), pfe::DockLayout::baseOf(id)) != kCopyable.end())
        add(pfe::tr(L"Duplicate ") + name, [this, id] { duplicatePanel(id); });
    const bool floating = dock_.isFloating(id);
    pfe::DockSide side = pfe::DockSide::Right;
    int g = 0, t = 0;
    const bool docked = dock_.find(id, side, g, t);
    add(pfe::tr(L"Float ") + name, [this, id] {
            float sx = 0, sy = 0;
            SDL_GetGlobalMouseState(&sx, &sy);
            floatPanel(id, {int(sx) - 40, int(sy) - 12});
        }, !floating);
    add(pfe::tr(L"Dock left"), [this, id] { dockPanel(id, pfe::DockSide::Left); }, !(docked && side == pfe::DockSide::Left));
    add(pfe::tr(L"Dock right"), [this, id] { dockPanel(id, pfe::DockSide::Right); }, !(docked && side == pfe::DockSide::Right));
    items.push_back({}), items.back().separator = true;
    add(pfe::tr(L"Close ") + name, [this, id] { closePanel(id); });
    contextMenu(from, at, std::move(items), L"the " + name + L" panel");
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
            closeFloat(*it->second);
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
        spec.title = p->name();
        // The spec's place is in this view's coordinates; the layout keeps screen points.
        int wx = 0, wy = 0;
        if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(host())->sdlWindow(*this)) SDL_GetWindowPosition(w, &wx, &wy);
        const float s = host()->scale();
        spec.at = {int((f.x - wx) * s), int((f.y - wy) * s), int((f.x - wx + f.w) * s), int((f.y - wy + f.h) * s)};
        if (f.collapsed) spec.at.bottom = spec.at.top + FloatFrame::stripH();
        const std::string id = f.panel;
        FloatFrame* raw = frame.get();
        raw->collapsed = f.collapsed;
        raw->shotAt = {spec.at.left, spec.at.top};
        floats_[id] = std::move(frame);
        host()->openWindow(*this, *raw, spec, [this, id] { app().later([this, id] { dockFloating(id); }); });
        // The strip is the title bar: no frame of the system's; the edges still change the size.
        if (SDL_Window* sw = raw->sdl()) {
            SDL_SetWindowBordered(sw, false);
            SDL_SetWindowHitTest(sw, floatHitTest, raw);
            SDL_SetWindowMinimumSize(sw, 160, int(FloatFrame::stripH() / s) + 1);
        }
        raw->resized();
    }
}

void MainWindow::tabSelected() {
    layout();
    menusChanged();
    invalidate();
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
    // Map only: the map is the window; the rest waits, hidden, as it was.
    menuBar_.setVisible(!mapOnly_ && !nativeMenuBar());  // (macOS: the system's menu bar has the menus)
    // The docked panels are the Map workspace's (StarDraft's layout.inc: mapWs); another workspace fills the area.
    const bool mapWs = mapAreaShown();
    // The start page has the area to itself: the panels are a map's, and with none they would show "None".
    const bool docked = mapWs && !app().docs.empty() && !startShown_;
    for (auto& g : groups_) g->setVisible(!mapOnly_ && docked);
    rail_->setVisible(!mapOnly_ && railShown_);
    work_->setVisible(!mapOnly_ && !mapWs);
    if (mapOnly_) {
        for (auto& s : splitters_) remove(*s);
        splitters_.clear();
        toolbar_->setVisible(false);
        status_->setVisible(false);
        docTabs_.setVisible(false);
        center_ = {0, 0, w, h};
        map_.setFrame(center_);
        start_.setVisible(false);
        map_.setVisible(true);
        invalidate();
        return;
    }
    int y = 0;
    menuBar_.setFrame({0, 0, w, kit::px(kMenuH)});
    y = nativeMenuBar() ? 0 : kit::px(kMenuH);
    toolbar_->setVisible(barsShown_);
    if (barsShown_) {
        toolbar_->setFrame({0, y, w, y + kit::px(kToolH)});
        y += kit::px(kToolH);
    }
    const int bottom = barsShown_ ? h - kit::px(kStatusH) : h;
    status_->setVisible(barsShown_);
    status_->setFrame({0, bottom, w, h});
    // The open maps' tabs over the whole width whenever a map is open: the + after them shows the start page (SHL-45);
    // under them the rail at the left edge and the workspace (SHL-1).
    const bool tabs = !app().docs.empty();
    docTabs_.setVisible(tabs);
    if (tabs) {
        docTabs_.setFrame({0, y, w, y + kit::px(kTabsH)});
        y += kit::px(kTabsH);
    }
    const int railW = railShown_ ? kit::px(kRailW) : 0;
    rail_->setFrame({0, y, railW, bottom});
    for (auto& s : splitters_) remove(*s);
    splitters_.clear();
    if (!mapWs) {
        center_ = {railW ? railW : kit::px(kSplit), y, w - kit::px(kSplit), bottom};
        leftCol_ = rightCol_ = {};
        work_->setFrame(center_);
        work_->sync(false);
        if (projectBar_) projectBar_->setVisible(false);
        map_.setVisible(false);
        start_.setVisible(false);
        invalidate();
        return;
    }
    const int sp = kit::px(kSplit);
    // The columns, each no wider than leaves the map a third of the window.
    // Everything lies on the backdrop with the splitters' gap round it (the rail and the bars are backdrop themselves).
    const int x0 = railW ? railW : sp, x1 = w - sp;
    const int areaW = x1 - x0;
    auto colW = [&](const pfe::DockColumn& c) { return c.groups.empty() || !docked ? 0 : std::min(kit::px(c.width), areaW / 3); };
    const int lw = colW(dock_.left), rw = colW(dock_.right);
    leftCol_ = {x0, y, x0 + lw, bottom};
    rightCol_ = {x1 - rw, y, x1, bottom};
    center_ = {lw ? x0 + lw + sp : x0, y, rw ? x1 - rw - sp : x1, bottom};
    auto addSplitter = [&](bool vertical, Rect r, std::function<void(int)> drag) {
        auto s = std::make_unique<Splitter>(vertical, std::move(drag), [this] { saveLayout(); });
        add(*s, r);
        splitters_.push_back(std::move(s));
    };
    if (lw) addSplitter(true, {x0 + lw, y, x0 + lw + sp, bottom}, [this](int d) {
            dock_.left.width = std::clamp(dock_.left.width + d * 96 / kit::theme().dpi, 160, 900);
            layout();
        });
    if (rw) addSplitter(true, {x1 - rw - sp, y, x1 - rw, bottom}, [this](int d) {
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
        // The minimap alone in a group that was not dragged: as high as the map's shape asks, at most half the column
        // (SHL-7).
        auto shaped = [&](int i) {
            const pfe::DockGroup& g = col.groups[size_t(i)];
            if (i >= n - 1 || g.height > 0 || g.panels.size() != 1 || g.panels.front() != "minimap") return 0;
            return std::clamp(kit::px(kHeaderH) + minimapHeightFor(area.width()), kit::px(kHeaderH + 40), std::max(kit::px(kHeaderH + 40), total / 2));
        };
        // A group whose panel knows its content's height, not dragged and not the last: that height, at most two thirds.
        auto fitted = [&](int i) {
            const pfe::DockGroup& g = col.groups[size_t(i)];
            if (i >= n - 1 || g.height > 0 || g.panels.empty()) return 0;
            const Panel* p = panel(g.panels[size_t(std::clamp(g.selected, 0, int(g.panels.size()) - 1))]);
            const int fit = p ? p->fitHeight(area.width()) : 0;
            return fit > 0 ? std::min(kit::px(kHeaderH) + fit, total * 2 / 3) : 0;
        };
        auto natural = [&](int i) { const int s = shaped(i); return s ? s : fitted(i); };
        for (int i = 0; i < n; ++i) {
            if (col.groups[size_t(i)].height > 0 && i < n - 1) fixed += kit::px(col.groups[size_t(i)].height);
            else if (const int sh = natural(i)) fixed += sh;
            else ++auto_;
        }
        const int share = auto_ ? std::max(kit::px(60), (total - fixed) / auto_) : 0;
        for (int i = 0; i < n; ++i) {
            DockGroupView* gv = nullptr;
            for (auto& g : groups_)
                if (g->side() == side && g->index() == i) gv = g.get();
            const pfe::DockGroup& grp = col.groups[size_t(i)];
            int gh = grp.height > 0 && i < n - 1 ? kit::px(grp.height) : natural(i) ? natural(i) : share;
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
    Rect work = center_;
    // A mod project's map: the strip that picks it over the map (mods/project_map.cpp).
    if (!projectBar_) add(*(projectBar_ = makeProjectMapBar()), {});
    const bool bar = projectMapBarShown() && !mapOnly_ && !startShown_;
    projectBar_->setVisible(bar);
    if (bar) {
        projectBar_->setFrame({work.left, work.top, work.right, work.top + kit::px(40)});
        work.top += kit::px(40);
    }
    map_.setFrame(work);
    // The start page in the map's place: no map open, or asked for over one.
    const bool start = app().docs.empty() || startShown_;
    start_.setFrame(work);
    start_.setVisible(start);
    map_.setVisible(!start);
    invalidate();
}

void MainWindow::paint(draw::Canvas& c) { c.fill({0, 0, width(), height()}, kit::theme().backdrop); }

void MainWindow::paintOver(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    if (!floatDrag_.empty()) {
        // A floating window dragged by its strip: only where it would dock (the window itself is the chip).
        if (dropTarget_.kind != pfe::DockTarget::Kind::Float && !dropMark_.empty()) {
            c.fill(dropMark_, t.accent, 60);
            c.frame(dropMark_, t.accentBright, 2);
        }
        return;
    }
    if (dragging_.empty()) return;
    if (dropTarget_.kind == pfe::DockTarget::Kind::Float) {
        const Rect r{dragPt_.x - kit::px(40), dragPt_.y - kit::px(12), dragPt_.x + kit::px(200), dragPt_.y + kit::px(150)};
        c.fill(r, t.accent, 30);
        c.frame(r, t.accent, 2, draw::LineStyle::Dash);
    } else if (!dropMark_.empty()) {
        c.fill(dropMark_, t.accent, 60);
        c.frame(dropMark_, t.accentBright, 2);
    }
    Panel* p = panel(dragging_);
    const std::wstring name = p ? p->name() : widen(dragging_);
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
    if (dragging_.empty()) {
        // A right click that no view took: at least Report Feedback on what is under it (SHL-39).
        if (e.kind == draw::MouseKind::Up && e.button == 1) {
            windowRightClick(*this, e.pt, L"PUDForge");
            return true;
        }
        return false;
    }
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

draw::Point MainWindow::screenToLocal() const {
    float gx = 0, gy = 0;
    SDL_GetGlobalMouseState(&gx, &gy);
    int wx = 0, wy = 0;
    if (host())
        if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(host())->sdlWindow(*this)) SDL_GetWindowPosition(w, &wx, &wy);
    const float s = host() ? host()->scale() : 1.0f;
    return {int((gx - float(wx)) * s), int((gy - float(wy)) * s)};
}

void MainWindow::floatDragMove(const std::string& id, draw::Point local) {
    floatDrag_ = id;
    // Outside the main window it stays a window: no mark.
    if (local.x < 0 || local.y < 0 || local.x >= width() || local.y >= height()) dropTarget_ = {}, dropTarget_.kind = pfe::DockTarget::Kind::Float, dropMark_ = {};
    else dropTarget_ = targetAt(local, dropMark_);
    invalidate();
}

void MainWindow::floatDragEnd(const std::string& id, draw::Point local, bool cancel) {
    floatDragMove(id, local);
    const pfe::DockTarget t = dropTarget_;
    floatDrag_.clear();
    dropMark_ = {};
    invalidate();
    if (cancel || t.kind == pfe::DockTarget::Kind::Float || t.kind == pfe::DockTarget::Kind::None) {
        saveLayout();  // where the window was left
        return;
    }
    // Docked: its window closes, so not from inside its own event.
    app().later([this, id, t] {
        if (!dock_.isFloating(id)) return;
        dock_.move(id, t);
        applyLayout();
        saveLayout();
    });
}

void MainWindow::reopenFloats() {
    for (auto& [id, f] : floats_) closeFloat(*f);
    floats_.clear();
    applyLayout();
}

void MainWindow::setFloatCollapsed(const std::string& id, bool on) {
    auto it = floats_.find(id);
    pfe::FloatingPanel* f = nullptr;
    for (auto& fp : dock_.floating)
        if (fp.panel == id) f = &fp;
    if (it == floats_.end() || !f) return;
    FloatFrame& frame = *it->second;
    if (SDL_Window* w = frame.sdl()) {
        int ww = 0, wh = 0;
        SDL_GetWindowSize(w, &ww, &wh);
        const float s = host()->scale();
        if (on) {
            f->h = wh;  // the height it comes back to
            SDL_SetWindowSize(w, ww, int(FloatFrame::stripH() / s) + 1);
        } else {
            SDL_SetWindowSize(w, ww, std::max(f->h, 120));
        }
    }
    f->collapsed = on;
    frame.collapsed = on;
    frame.resized();
    frame.invalidate();
    saveLayout();
}

void MainWindow::showPanel(const std::string& id) {
    dock_.show(id);
    applyLayout();
    saveLayout();
}

void MainWindow::togglePanel(const std::string& id) {
    if (dock_.isHidden(id) || (!dock_.isDocked(id) && !dock_.isFloating(id))) {
        dock_.show(id);
        applyLayout();
        saveLayout();
    } else {
        closePanel(id);
    }
}

void MainWindow::resetLayout() {
    for (auto& [id, f] : floats_) closeFloat(*f);
    floats_.clear();
    dock_ = pfe::DockLayout::defaults();
    std::vector<std::string> known;
    for (auto& p : panels_)
        if (!pfe::DockLayout::isCopy(p->key())) known.push_back(p->id());
    dock_.normalize(known);
    applyLayout();
    dropCopies();
    saveLayout();
}

void MainWindow::setBarsShown(bool on) {
    barsShown_ = on;
    app().setNumber("View/Bars", on);
    layout();
    menusChanged();
}

void MainWindow::setMapOnly(bool on) {
    if (mapOnly_ == on) return;
    // (the map only: from another workspace, the Map's)
    if (on && shownWorkspace() != pfe::Workspace::Map) showWorkspace(pfe::Workspace::Map);
    mapOnly_ = on;
    layout();
    menusChanged();
    if (on) app().status(pfe::tr(L"Map only. Press F11 or Esc to show the menus and panels again."));
}

void MainWindow::workspaceChanged() {
    mapOnly_ = false;  // (another workspace ends Map only, SHL-10)
    const bool mapWs = mapAreaShown();
    // The keys go where the user went: a page's, or the map's (a hidden view keeps no keys).
    const draw::View* f = app().host ? app().host->focusedView(*this) : nullptr;
    layout();
    work_->sync(true);
    rail_->invalidate();
    if (mapWs) {
        if (!f || work_->isAncestorOf(*f)) map_.focus();
    } else if (!f || f == &map_ || !work_->isAncestorOf(*f)) {
        work_->focusPage();
    }
    toolbar_->refresh();
    menusChanged();
    status_->invalidate();
}

void MainWindow::setRailShown(bool on) {
    railShown_ = on;
    app().setNumber("View/Rail", on);
    layout();
    menusChanged();
}

void MainWindow::setKeyHintsShown(bool on) {
    keyHints_ = on;
    app().setNumber("View/KeyHints", on);
    status_->invalidate();
    menusChanged();
}

void MainWindow::modifiersChanged() {
    if (keyHints_) status_->invalidate();
    map_.invalidate();  // (the mark at the pointer: what the key does there)
}

void MainWindow::saveLayout() {
    // The floating windows' places, as the user left them.
    for (auto& f : dock_.floating)
        if (auto it = floats_.find(f.panel); it != floats_.end() && host())
            if (SDL_Window* w = it->second->sdl()) {
                SDL_GetWindowPosition(w, &f.x, &f.y);
                // A collapsed window keeps the height it comes back to.
                SDL_GetWindowSize(w, &f.w, f.collapsed ? nullptr : &f.h);
            }
    app().setText("Dock/Layout", dock_.toText());
}

bool MainWindow::closeRequested() {
    app().later([] { app().requestQuit(); });
    return false;
}

// ------------------------------------------------------------------ what the app tells it

void MainWindow::documentsChanged() {
    startShown_ = false;  // (a tab chosen, a map opened or made: the map shows again)
    std::vector<kit::Tab> tabs;
    for (auto& d : app().docs) {
        kit::Tab t;
        t.text = widen(d->name);
        t.closable = true;
        t.changed = d->project ? projectDirty(*d) : d->ed && d->ed->Dirty();
        t.tip = widen(d->path.empty() ? d->name : d->path);
        tabs.push_back(t);
    }
    docTabs_.setTabs(tabs);
    if (app().active >= 0) docTabs_.select(app().active);
    map_.setDocument(app().doc());
    for (auto& p : panels_) asItself(*p, [&] { p->documentChanged(); });
    layout();
    selectionBarPlace();  // (the view's size is the same, so no layout of its own puts the other map's bar away)
    toolbar_->refresh();
    menusChanged();
    status_->invalidate();
}

void MainWindow::forgetDocument(Document* d) {
    work_->forget(d);
    overviewForget(d);
    if (app().doc() == d) map_.setDocument(nullptr);
    palettes_.forgetDoc(d);
}

void MainWindow::mapChanged(bool full) {
    map_.mapChanged();
    work_->mapChanged();
    rail_->invalidate();
    for (auto& p : panels_) asItself(*p, [&] { p->mapChanged(full); });
    if (full) {
        overviewStale();
        toolbar_->refresh();
        menusChanged();
        if (app().doc() && app().active < docTabs_.count()) docTabs_.setChanged(app().active, app().doc()->ed->Dirty());
        app().updateTitle();
        selectionBarPlace();
    }
    status_->invalidate();
}

void MainWindow::editorChanged() {
    // The panel of the mode in hand comes to the front when the mode changes (by key, menu or tool bar), the way the
    // Win32 client's one panel changed its palette with the mode. Only on a change: a user who looks at another tab
    // in the same mode keeps it.
    //
    // The active palette keeps what the editor has; a mode changed some other way makes the panel of that mode used last
    // the active one, and that is the one to show.
    if (Editor* e = app().ed()) {
        palettes_.sync(app().doc(), *e);
        if (e->mode() != lastMode_) {
            lastMode_ = e->mode();
            palettes_.modeChanged(app().doc(), *e);
            std::string id = palettes_.active(app().doc());
            if (id.empty()) id = lastMode_ == Mode::kUnit ? "units" : lastMode_ == Mode::kMovement ? "movement" : lastMode_ == Mode::kLocation ? "locations" : "terrain";
            pfe::DockSide side;
            int g = 0, t = 0;
            if (dock_.find(id, side, g, t) && dock_.column(side).groups[size_t(g)].selected != t) {
                dock_.select(id);
                app().later([this] { applyLayout(); });
            }
        }
    }
    map_.redrawAll();
    for (auto& p : panels_) asItself(*p, [&] { p->editorChanged(); });
    invalidateTree();
    toolbar_->refresh();
    menusChanged();
    status_->invalidate();
    selectionBarPlace();
}

void MainWindow::viewChanged() {
    selectionBarPlace();
    for (auto& p : panels_) p->viewChanged();
    status_->invalidate();
}

void MainWindow::hoverChanged(int tx, int ty) {
    status_->hx = tx, status_->hy = ty;
    for (auto& p : panels_) p->hoverChanged(tx, ty);
    status_->invalidate();
}

void MainWindow::statusChanged() { status_->invalidate(); }

void MainWindow::overviewChanged() {
    status_->invalidate();
    if (Panel* p = panel("inspector")) p->invalidate();
}

void MainWindow::menusChanged() {
    menuBar_.setMenus(buildMenus());
    nativeMenusChanged();
    start_.refresh();  // (the recent list is a menu and a list of the page)
}

void MainWindow::showStart(bool on) {
    if (on == startShown_ && (on || !app().docs.empty())) return;
    startShown_ = on && !app().docs.empty();
    if (startShown_ || app().docs.empty()) start_.reset();
    // No tab is the chosen one while the page is over the maps.
    if (startShown_) docTabs_.select(-1);
    else if (app().active >= 0) docTabs_.select(app().active);
    layout();
    if (startShown_) start_.focus();
    toolbar_->refresh();
    menusChanged();
}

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

bool MainWindow::shortcutFrom(const draw::View& window, const draw::KeyEvent& e) {
    if (!e.down) return false;
    if (e.key == draw::Key::F10 && !e.mods && !nativeMenuBar()) {
        menuBar_.openMenu(0, true);
        return true;
    }
    return runShortcut(e, &window);
}

bool MainWindow::runShortcut(const draw::KeyEvent& e, const draw::View* window) {
    if (!e.down || e.rightAlt) return false;
    const auto chord = chordOf(e);
    if (!chord) return false;
    // A key a text field types (a letter, a digit, Space, Delete) is its own while it has the focus: a panel's search
    // box must not switch tools on every T it is given. Keys with Ctrl or Alt are the window's still.
    if (!chord->ctrl && !chord->alt && app().host)
        if (const draw::View* f = app().host->focusedView(window ? *window : *this); f && f->typesText() && !chord->key.empty() &&
                                                                  (chord->key.size() == 1 || chord->key == "Space" || chord->key == "Del" ||
                                                                   chord->key == "Backspace" || chord->key == "Home" || chord->key == "End"))
            return false;
    if (pendingChord_) {
        const pfe::KeyChord first = *std::exchange(pendingChord_, std::nullopt);
        for (const pfe::KeyCommand* c : app().keymap.second(first, *chord)) {
            const pfe::Command* cmd = app().commands.find(c->id);
            if (cmd && !app().canRun(c->id)) app().refused(c->id);
            else app().run(c->id);
            return true;
        }
        if (chord->key != "Esc")
            app().status(format(pfe::tr(L"No command has %ls, %ls"), widen(pfe::chordText(first)).c_str(), widen(pfe::chordText(*chord)).c_str()), 1);
        else app().status(L"");
        return true;
    }
    if (app().keymap.isPrefix(*chord)) {
        pendingChord_ = chord;
        app().status(widen(pfe::chordText(*chord)) + pfe::tr(L" was pressed. Waiting for the second key."));
        return true;
    }
    std::string gray;  // the first command of the key that cannot run now (SHL-22: the key says why)
    const bool mapWs = mapAreaShown();
    for (const pfe::KeyCommand* c : app().keymap.single(*chord)) {
        if (c->scope == pfe::KeyScope::Map && !mapWs) continue;  // (the Map workspace's keys: not on a page, SHL-130)
        const pfe::Command* cmd = app().commands.find(c->id);
        if (cmd && app().canRun(c->id)) {
            app().run(c->id);
            return true;
        }
        if (cmd && gray.empty()) gray = c->id;
    }
    // A command's own shortcut text when the keymap does not know it (the Zoom submenu's).
    for (const pfe::Command& cmd : app().commands.all()) {
        if (cmd.shortcut.empty() || app().keymap.command(cmd.id)) continue;
        if (auto k = pfe::parseShortcut(cmd.shortcut); k && *k == *chord && app().canRun(cmd.id)) {
            app().run(cmd.id);
            return true;
        }
    }
    // A key with Ctrl or Alt, or a function key, is taken here with the reason; a plain key (Esc, Del, a letter) goes
    // on to the view, which may have a use for it.
    if (!gray.empty() && (chord->ctrl || chord->alt || (chord->key.size() > 1 && chord->key[0] == 'F'))) {
        app().refused(gray);
        return true;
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
    if (e.key == draw::Key::F10 && !e.mods && !nativeMenuBar()) {
        menuBar_.openMenu(0, true);
        return true;
    }
    // Esc puts the start page away when it is over a map.
    if (startShown() && e.key == draw::Key::Escape && !e.mods) {
        showStart(false);
        return true;
    }
    // Esc ends Map only when it has nothing else to do: no paste, stamp or selection to drop.
    if (mapOnly_ && e.key == draw::Key::Escape && !e.mods) {
        Editor* ed = app().ed();
        if (!ed || (!ed->pasting() && !ed->stamping() && !ed->HasSelection() && ed->terrain_selection().empty())) {
            setMapOnly(false);
            return true;
        }
    }
    return runShortcut(e);
}

}  // namespace pfapp
