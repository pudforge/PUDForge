// The small panels: the minimap and the log.

#include <algorithm>

#include "list_view.h"
#include "main_window.h"
#include "panel.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "tips.h"
#include "ui_text.h"
#include "ui_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// The whole map at a pixel a tile, the view's frame over it; a click or a drag moves the view there.
class MinimapPanel : public Panel {
public:
    std::string id() const override { return "minimap"; }
    std::wstring title() const override { return pfe::tr(L"Minimap"); }
    int icon() const override { return int(UiIcon::Map); }
    int preferredHeight() const override { return 240; }
    void documentChanged() override { dirty_ = true, invalidate(); }
    void mapChanged(bool) override { dirty_ = true, invalidate(); }
    void editorChanged() override {}
    void viewChanged() override { invalidate(); }

    Rect mapRect() const {
        Document* d = app().doc();
        if (!d) return {};
        const int mw = pf_map_width(d->map), mh = pf_map_height(d->map);
        const int pad = kit::px(8);
        const int side = std::max(1, std::min(width() - 2 * pad, height() - 2 * pad));
        const int w = side * mw / std::max(mw, mh), h = side * mh / std::max(mw, mh);
        const int x = (width() - w) / 2, y = (height() - h) / 2;
        return {x, y, x + w, y + h};
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        Document* d = app().doc();
        if (!d) {
            c.text({0, 0, width(), height()}, L"None", t.faint, draw::kCenter | draw::kMiddle);
            return;
        }
        const int mw = pf_map_width(d->map), mh = pf_map_height(d->map);
        if (dirty_ || bmp_.width() != mw || bmp_.height() != mh) {
            bmp_.resize(mw, mh);
            pf_map_compose_minimap(d->map, app().art(), bmp_.pixels(), size_t(mw) * size_t(mh));
            for (int i = 0; i < mw * mh; ++i) bmp_.pixels()[i] |= 0xFF000000u;
            bmp_.opaque = true;
            bmp_.changed();
            dirty_ = false;
        }
        const Rect r = mapRect();
        c.nearest(true);
        c.bitmap(bmp_, {0, 0, mw, mh}, r);
        c.nearest(false);
        c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, t.border);
        // The view's frame, clipped to the map.
        const MapView::Viewport v = app().main->mapView().viewport();
        auto sx = [&](double tx) { return r.left + int(tx * r.width() / mw); };
        auto sy = [&](double ty) { return r.top + int(ty * r.height() / mh); };
        Rect f{sx(std::max(0.0, v.x)), sy(std::max(0.0, v.y)), sx(std::min(double(mw), v.x + v.w)), sy(std::min(double(mh), v.y + v.h))};
        // A tinted box (VIEW-33): it reads as the place the view is, where a bare frame read as a mark on the map.
        c.fill(f, t.accent, 48);
        c.frame(f, draw::rgb(255, 255, 255), 1);
        if (hasFocus() && kit::keyboardFocus()) kit::paintFocusRing(c, {0, 0, width(), height()});
    }

    // One Tab stop (VIEW-35): the arrows move the view a quarter of its size.
    bool focusable() const override { return app().doc() != nullptr; }
    void focusChanged(bool) override { invalidate(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || !app().doc() || (e.mods & (draw::kCtrl | draw::kAlt))) return false;
        const MapView::Viewport v = app().main->mapView().viewport();
        double dx = 0, dy = 0;
        switch (e.key) {
        case draw::Key::Left: dx = -v.w / 4; break;
        case draw::Key::Right: dx = v.w / 4; break;
        case draw::Key::Up: dy = -v.h / 4; break;
        case draw::Key::Down: dy = v.h / 4; break;
        default: return false;
        }
        app().main->mapView().panTiles(dx, dy);
        app().viewChanged();
        return true;
    }

    bool mouse(const draw::MouseEvent& e) override {
        Document* d = app().doc();
        if (!d) return false;
        if (e.kind == draw::MouseKind::Down && e.button == 1) {
            // The dock's menu (VIEW-34): the minimap has no menu of its own.
            app().main->panelMenu(*this, e.pt, Panel::key());
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            dragging_ = true;
            host()->capture(*this, true);
        } else if (e.kind == draw::MouseKind::Up) {
            dragging_ = false;
            host()->capture(*this, false);
            return true;
        } else if (e.kind == draw::MouseKind::Wheel) {
            app().main->mapView().zoomStep(e.wheel > 0 ? 1 : -1);
            app().viewChanged();
            return true;
        }
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::Move) && dragging_) {
            const Rect r = mapRect();
            if (r.empty()) return true;
            const int tx = std::clamp((e.pt.x - r.left) * pf_map_width(d->map) / r.width(), 0, pf_map_width(d->map) - 1);
            const int ty = std::clamp((e.pt.y - r.top) * pf_map_height(d->map) / r.height(), 0, pf_map_height(d->map) - 1);
            // A click glides there; a drag follows the pointer at once (VIEW-34).
            app().main->mapView().centreOn(tx, ty, e.kind == draw::MouseKind::Down);
            app().viewChanged();
            return true;
        }
        return e.kind == draw::MouseKind::Down;
    }
    draw::Cursor cursor(draw::Point) override { return app().doc() ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    void captureLost() override { dragging_ = false; }

private:
    draw::Bitmap bmp_;
    bool dirty_ = true, dragging_ = false;
};

// What the program did, newest last, each line with its time: what a report would want to know (StarDraft's SHL-118:
// a repeated message counts on its line, an error is always a line, and the tab counts the errors).
class LogPanel : public Panel {
public:
    LogPanel() {
        add(list_, {});
        list_.label = [](int i) { return App::logText(app().logLines()[size_t(i)]); };
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.setTip(pfe::tr(L"The messages of this session. Right-click to copy them all or to clear them."));
        // The Win32 client's Log window had both as buttons. Copy All is the whole log, not the selection: somebody
        // copying it is pasting it into a bug report, and a partial log is worse than none.
        list_.onContext = [this](int, draw::Point at) {
            std::vector<kit::MenuItem> items(2);
            items[0].label = pfe::tr(L"&Copy all");
            items[0].enabled = !app().logLines().empty();
            items[0].run = [] {
                std::wstring text;
                for (const LogLine& l : app().logLines()) text += App::logText(l) + L"\n";
                if (app().host) app().host->setClipboardText(narrow(text));
            };
            items[1].label = pfe::tr(L"C&lear");
            items[1].enabled = !app().logLines().empty();
            items[1].run = [this] {
                app().clearLog();
                refresh();
            };
            contextMenu(list_, at, std::move(items), pfe::tr(L"the log"));
        };
    }
    std::string id() const override { return "log"; }
    std::wstring title() const override {
        const int n = app().logErrors();
        return n ? format(pfe::tr(n == 1 ? L"Log (%d error)" : L"Log (%d errors)"), n) : std::wstring(pfe::tr(L"Log"));
    }
    int icon() const override { return int(UiIcon::Log); }
    void resized() override { list_.setFrame({0, 0, width(), height()}); }
    void refresh() override {
        const int n = int(app().logLines().size());
        if (n != list_.count()) {
            list_.setCount(n);
            if (n) list_.ensureVisible(n - 1);
        }
        // The tab (the group's header) shows the error count.
        if (errors_ != app().logErrors() && parent()) errors_ = app().logErrors(), parent()->invalidate();
        list_.invalidate();
        invalidate();
    }
    void mapChanged(bool) override { refresh(); }
    void paint(draw::Canvas&) override {
        if (int(app().logLines().size()) != list_.count()) refresh();
    }

private:
    kit::ListView list_;
    int errors_ = 0;
};

}  // namespace

std::unique_ptr<Panel> makeMinimapPanel() { return std::make_unique<MinimapPanel>(); }

int minimapHeightFor(int width) {
    // As high as the map's shape asks at this width (SHL-7): a wide map leaves the column to the panels under it.
    Document* d = app().doc();
    const int pad = kit::px(8);
    if (!d) return width;
    const int mw = std::max(1, pf_map_width(d->map)), mh = std::max(1, pf_map_height(d->map));
    return std::max(1, width - 2 * pad) * mh / mw + 2 * pad;
}
std::unique_ptr<Panel> makeLogPanel() { return std::make_unique<LogPanel>(); }

}  // namespace pfapp
