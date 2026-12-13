#include "tool_strip.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
namespace draw = ui::draw;
using draw::Rect;

namespace {

int cell() { return kit::px(30); }          // a tool's button (StarDraft's strip: 30)
int choiceW() { return kit::px(46); }       // a choice's box: its icon and the arrow
int gap() { return kit::px(4); }
int rowPad() { return kit::px(3); }

// The flat face of StarDraft's strip (iconButtonFace): a fill only when on, or under the mouse.
void toolFace(draw::Canvas& c, Rect r, int icon, bool on, bool over, bool enabled) {
    const kit::Theme& t = kit::theme();
    const int rad = kit::px(kit::kRadius);
    if (!enabled) return c.icon(r, icon, t.faint, kit::px(16));
    if (on) c.roundBox(r, over ? t.selHot : t.sel, t.accentLine, float(rad));
    else if (over) c.roundBox(r, t.ctlHot, draw::kNone, float(rad));
    c.icon(r, icon, on ? t.accentBright : over ? t.text : t.dim, kit::px(16));
}

}  // namespace

// ------------------------------------------------------------------ the row of siblings

class ToolStrip::Row final : public draw::View {
public:
    explicit Row(ToolStrip& owner) : owner_(owner) {}
    int item = -1;
    bool open = false;

    StripItem& it() { return owner_.items[size_t(item)]; }
    int count() { return item >= 0 && item < int(owner_.items.size()) ? int(it().members.size()) : 0; }
    Rect cellRect(int i) const { return {rowPad() + i * cell(), rowPad(), rowPad() + (i + 1) * cell(), rowPad() + cell()}; }
    int at(draw::Point p) {
        if (p.y < rowPad() || p.y >= rowPad() + cell() || p.x < rowPad()) return -1;
        const int i = (p.x - rowPad()) / cell();
        return i < count() ? i : -1;
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.roundBox({0, 0, width(), height()}, t.panel, t.borderHot, float(kit::px(kit::kRadius)));
        for (int i = 0; i < count(); ++i) {
            const StripTool& m = it().members[size_t(i)];
            const Rect r = cellRect(i);
            const bool on = m.on && m.on();
            toolFace(c, {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, m.icon, on, i == hot_, true);
            if (m.lineAfter) c.fill({r.right - 1 + kit::px(1), r.top + kit::px(5), r.right + kit::px(1), r.bottom - kit::px(5)}, t.border);
            if (i == focus_ && kit::keyboardFocus()) kit::paintFocusRing(c, {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1});
        }
    }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = at(p);
        if (i < 0) return {};
        const StripTool& m = it().members[size_t(i)];
        return m.tip ? m.tip() : std::wstring();
    }
    bool sameItem(draw::Point a, draw::Point b) const override {
        return const_cast<Row*>(this)->at(a) == const_cast<Row*>(this)->at(b);
    }
    draw::Cursor cursor(draw::Point p) override { return at(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool focusable() const override { return true; }
    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (const int i = at(e.pt); i != hot_) hot_ = i, invalidate();
            return true;
        case draw::MouseKind::Leave:
            if (hot_ >= 0) hot_ = -1, invalidate();
            return true;
        case draw::MouseKind::Down:
            if (e.button != 0) return true;
            if (const int i = at(e.pt); i >= 0) choose(i);
            return true;
        default:
            return false;
        }
    }
    bool key(const draw::KeyEvent& k) override {
        if (!k.down) return false;
        if (k.key == draw::Key::Escape) return close(), true;
        if (k.key == draw::Key::Left || k.key == draw::Key::Right) {
            focus_ = std::clamp(focus_ + (k.key == draw::Key::Left ? -1 : 1), 0, std::max(0, count() - 1));
            kit::keyboardFocus() = true;
            invalidate();
            return true;
        }
        if (k.key == draw::Key::Enter || k.key == draw::Key::Space) return choose(focus_), true;
        return false;
    }
    void start(int i) {
        item = i, hot_ = -1, focus_ = 0;
        for (int k = 0; k < count(); ++k)
            if (it().members[size_t(k)].on && it().members[size_t(k)].on()) focus_ = k;
    }
    void close() {
        if (!open) return;
        open = false, hot_ = -1;
        if (draw::Host* h = host()) h->closeWindow(*this);
    }

private:
    void choose(int i) {
        if (i < 0 || i >= count()) return;
        StripItem& g = it();
        const StripTool m = g.members[size_t(i)];
        g.last = i;
        // Toggles combine, so their row stays for the next; the first (none) ends it, as a tool or a choice does.
        const bool stay = g.kind == StripItem::Kind::Toggles && i > 0;
        if (!stay) close();
        if (m.pick) m.pick();
        owner_.invalidate();
        invalidate();
    }
    ToolStrip& owner_;
    int hot_ = -1, focus_ = 0;
};

// ------------------------------------------------------------------ the strip

ToolStrip::ToolStrip() : row_(std::make_unique<Row>(*this)) {}
ToolStrip::~ToolStrip() { closeRow(); }

void ToolStrip::closeRow() {
    if (row_) row_->close();
}

int ToolStrip::shown(const StripItem& it) const {
    if (it.kind == StripItem::Kind::Toggles) {
        for (size_t i = 0; i < it.members.size(); ++i)
            if (!it.members[i].noLight && it.members[i].on && it.members[i].on()) return int(i);
        return 0;
    }
    for (size_t i = 0; i < it.members.size(); ++i)
        if (it.members[i].on && it.members[i].on()) return int(i);
    return std::clamp(it.last, 0, std::max(0, int(it.members.size()) - 1));
}

bool ToolStrip::lit(const StripItem& it) const {
    if (it.kind == StripItem::Kind::Choice) return false;  // always one answer: lit would be lit for good
    for (const StripTool& m : it.members)
        if (!m.noLight && m.on && m.on()) return true;
    return false;
}

void ToolStrip::sync() {
    for (StripItem& it : items) {
        if (it.kind == StripItem::Kind::Toggles) continue;
        for (size_t i = 0; i < it.members.size(); ++i)
            if (it.members[i].on && it.members[i].on()) it.last = int(i);
    }
    invalidate();
}

std::vector<Rect> ToolStrip::arrange(int w) const {
    std::vector<Rect> out(items.size());
    const int h = cell();
    int x = 0, y = 0;
    // The left ones in order, wrapping; the right ones packed against the right edge of the last row.
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].right) continue;
        const int iw = items[i].kind == StripItem::Kind::Tool ? cell() : choiceW();
        if (x > 0 && x + iw > w) x = 0, y += h + gap();
        out[i] = {x, y, x + iw, y + h};
        x += iw + gap();
    }
    int rw = 0;
    for (const StripItem& it : items)
        if (it.right) rw += (it.kind == StripItem::Kind::Tool ? cell() : choiceW()) + gap();
    if (rw > 0) {
        if (x > 0 && x + kit::px(8) + rw - gap() > w) x = 0, y += h + gap();
        int rx = std::max(x, w - (rw - gap()));
        for (size_t i = 0; i < items.size(); ++i) {
            if (!items[i].right) continue;
            const int iw = items[i].kind == StripItem::Kind::Tool ? cell() : choiceW();
            out[i] = {rx, y, rx + iw, y + h};
            rx += iw + gap();
        }
    }
    return out;
}

int ToolStrip::heightFor(int w) const {
    int bottom = 0;
    for (const Rect& r : arrange(w)) bottom = std::max(bottom, r.bottom);
    return bottom;
}

Rect ToolStrip::itemRect(int i) const {
    const auto rs = arrange(width());
    return i >= 0 && i < int(rs.size()) ? rs[size_t(i)] : Rect{};
}

int ToolStrip::itemAt(draw::Point p) const {
    const auto rs = arrange(width());
    for (size_t i = 0; i < rs.size(); ++i)
        if (rs[i].contains(p)) return int(i);
    return -1;
}

bool ToolStrip::inCorner(int i, draw::Point p) const {
    if (i < 0 || items[size_t(i)].kind != StripItem::Kind::Tool || items[size_t(i)].members.size() < 2) return false;
    const Rect r = itemRect(i);
    return p.x >= r.right - kit::px(11) && p.y >= r.bottom - kit::px(11);
}

void ToolStrip::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const auto rs = arrange(width());
    const int rad = kit::px(kit::kRadius);
    for (size_t i = 0; i < items.size(); ++i) {
        const StripItem& it = items[i];
        if (it.members.empty()) continue;
        const Rect r = rs[i];
        const StripTool& m = it.members[size_t(shown(it))];
        const bool over = int(i) == hot_ && it.enabled, on = lit(it), open = row_->open && rowOf_ == int(i);
        if (it.kind == StripItem::Kind::Tool) {
            toolFace(c, r, m.icon, on, over || open, it.enabled);
            if (it.members.size() > 1) {  // StarDraft's corner: a small triangle, its right angle at the corner
                const float s = float(kit::px(5)), x1 = float(r.right - kit::px(3)), y1 = float(r.bottom - kit::px(3));
                const draw::Canvas::PointF tri[3] = {{x1, y1 - s}, {x1, y1}, {x1 - s, y1}};
                c.smoothPolygon(tri, 3, !it.enabled ? t.faint : on ? t.accentBright : over ? t.text : t.dim);
            }
        } else {
            // A choice: the box of a field, the answer's icon and the arrow of a list.
            draw::Color fill = on ? t.sel : t.ctl, line = on ? t.accentLine : t.border;
            if (over || open) fill = on ? t.selHot : t.ctlHot, line = on ? t.accent : t.borderHot;
            c.roundBox(r, fill, line, float(rad));
            const Rect ir{r.left + kit::px(2), r.top, r.left + kit::px(2) + cell() - kit::px(6), r.bottom};
            c.icon(ir, m.icon, !it.enabled ? t.faint : on ? t.accentBright : t.text, kit::px(16));
            c.icon({r.right - kit::px(16), r.top, r.right - kit::px(2), r.bottom}, int(UiIcon::ChevronDown), !it.enabled ? t.faint : on ? t.accentBright : t.dim, kit::px(12));
        }
        if (hasFocus() && int(i) == focus_) {
            if (kit::keyboardFocus()) kit::paintFocusRing(c, r, rad);
        }
    }
}

std::wstring ToolStrip::tip(draw::Point p) {
    const int i = itemAt(p);
    if (i < 0) return {};
    const StripItem& it = items[size_t(i)];
    if (it.members.empty()) return {};
    if (inCorner(i, p)) return pfe::tr(L"More tools");
    std::wstring s = it.tip ? it.tip() : std::wstring();
    if (s.empty()) {
        const StripTool& m = it.members[size_t(shown(it))];
        s = m.tip ? m.tip() : std::wstring();
    }
    if (it.members.size() > 1 && it.kind == StripItem::Kind::Tool) s += L"\n" + std::wstring(pfe::tr(L"A click also shows the tools of this button"));
    return s;
}

bool ToolStrip::sameItem(draw::Point a, draw::Point b) const {
    const int i = itemAt(a);
    return i == itemAt(b) && inCorner(i, a) == inCorner(i, b);
}

draw::Cursor ToolStrip::cursor(draw::Point p) {
    const int i = itemAt(p);
    return i >= 0 && items[size_t(i)].enabled ? draw::Cursor::Hand : draw::Cursor::Arrow;
}

void ToolStrip::captureLost() {
    down_ = -1;
    invalidate();
}

bool ToolStrip::mouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    switch (e.kind) {
    case MouseKind::Move:
        if (const int h = itemAt(e.pt); h != hot_) hot_ = h, invalidate();
        return true;
    case MouseKind::Leave:
        if (hot_ >= 0 && down_ < 0) hot_ = -1, invalidate();
        return true;
    case MouseKind::Down:
    case MouseKind::DoubleClick: {
        const int i = itemAt(e.pt);
        if (i < 0 || !items[size_t(i)].enabled) return true;
        if (e.button == 1) {  // a right click: the row alone
            if (items[size_t(i)].members.size() > 1) openRow(i);
            return true;
        }
        if (e.button != 0) return false;
        down_ = i;
        host()->capture(*this, true);
        invalidate();
        return true;
    }
    case MouseKind::Up: {
        if (e.button != 0 || down_ < 0) return false;
        const int was = down_;
        down_ = -1;
        host()->capture(*this, false);
        hot_ = itemAt(e.pt);
        invalidate();
        if (hot_ == was) {
            focus_ = was;
            click(was, inCorner(was, e.pt));
        }
        return true;
    }
    default:
        return false;
    }
}

void ToolStrip::click(int i, bool rowOnly) {
    StripItem& it = items[size_t(i)];
    if (it.members.empty()) return;
    // The press that closed this button's own row was a click to close it, not to open it again.
    const bool justClosed = rowOf_ == i && !row_->open && SDL_GetTicks() - rowClosedAt_ < 400;
    if (it.kind != StripItem::Kind::Tool) {
        if (!justClosed) openRow(i);
        return;
    }
    if (!rowOnly) {
        const StripTool& m = it.members[size_t(shown(it))];
        if (m.pick) m.pick();
    }
    if (it.members.size() > 1 && !justClosed) openRow(i);
    invalidate();
}

void ToolStrip::openRow(int i) {
    draw::Host* h = host();
    if (!h || i < 0 || i >= int(items.size()) || items[size_t(i)].members.size() < 2) return;
    row_->close();
    row_->start(i);
    rowOf_ = i;
    const Rect b = itemRect(i);
    const int w = int(items[size_t(i)].members.size()) * cell() + 2 * rowPad(), hh = cell() + 2 * rowPad();
    // Under the button, inside the window: a row wider than a panel docked at the right goes left instead.
    const View* root = this;
    while (root->parent()) root = root->parent();
    const int ox = origin().x;
    int left = b.left - rowPad();
    if (ox + left + w > root->width() - kit::px(4)) left = root->width() - kit::px(4) - w - ox;
    if (ox + left < kit::px(4)) left = kit::px(4) - ox;
    const Rect at{left, b.bottom + kit::px(2), left + w, b.bottom + kit::px(2) + hh};
    row_->open = true;
    h->openWindow(*this, *row_, draw::WindowSpec{draw::WindowKind::Popup, at, L""}, [this] {
        row_->open = false;
        rowClosedAt_ = SDL_GetTicks();
        invalidate();
    });
    h->focus(*row_);
    invalidate();
}

bool ToolStrip::key(const draw::KeyEvent& k) {
    if (!k.down || items.empty()) return false;
    using draw::Key;
    if (k.key == Key::Left || k.key == Key::Right) {
        focus_ = std::clamp(focus_ + (k.key == Key::Left ? -1 : 1), 0, int(items.size()) - 1);
        invalidate();
        return true;
    }
    focus_ = std::clamp(focus_, 0, int(items.size()) - 1);
    if (k.key == Key::Down && items[size_t(focus_)].members.size() > 1) return openRow(focus_), true;
    if (k.key == Key::Enter || k.key == Key::Space) {
        if (items[size_t(focus_)].enabled) click(focus_, false);
        return true;
    }
    return false;
}

}  // namespace pfapp
