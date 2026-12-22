#include "floating_card.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "main_window.h"
#include "selection_bar.h"
#include "theme.h"
#include "ui_icons.h"
#include "work_pill.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
namespace draw = ui::draw;

namespace {
std::vector<FloatingCard*>& cards() {
    static std::vector<FloatingCard*> c;
    return c;
}
std::vector<FloatingCard*>& shownOrder() {  // the cards that show, the last shown last
    static std::vector<FloatingCard*> c;
    return c;
}
draw::View* mapArea() { return app().main ? &app().main->mapView() : nullptr; }
}  // namespace

FloatingCard::FloatingCard(std::wstring title, draw::View& content, std::function<void()> closed)
    : title_(std::move(title)), content_(content), closed_(std::move(closed)) {
    add(content_, {0, 0, 0, 0});
    cards().push_back(this);
    setVisible(false);
    if (draw::View* m = mapArea()) m->add(*this, {0, 0, 0, 0});
}

FloatingCard::~FloatingCard() {
    auto& c = cards();
    c.erase(std::remove(c.begin(), c.end(), this), c.end());
    auto& s = shownOrder();
    s.erase(std::remove(s.begin(), s.end(), this), s.end());
}

int FloatingCard::headerH() { return kit::px(36); }
int FloatingCard::pad() { return kit::px(12); }

void FloatingCard::show(draw::Point size, bool focus) {
    size_ = size;
    const bool was = shown_;
    if (!was) {
        if (draw::View* p = parent()) p->toFront(*this);  // (a card that shows goes in front: its header is not under another)
        shownOrder().push_back(this);
    }
    shown_ = true;
    place();
    if (!was && focus)
        if (draw::Host* h = host()) h->focus(content_.focusable() ? content_ : *this);
}

void FloatingCard::resizeContent(draw::Point size) {
    if (size.x == size_.x && size.y == size_.y) return;
    size_ = size;
    place();
}

void FloatingCard::hide() {
    if (!shown_) return;
    shown_ = false;
    auto& s = shownOrder();
    s.erase(std::remove(s.begin(), s.end(), this), s.end());
    if (dragging_)
        if (draw::Host* h = host()) h->capture(*this, false);
    dragging_ = false;
    // The keys go back to the map, not to a view that is no longer shown.
    if (draw::Host* h = host())
        if (draw::View* m = mapArea()) h->focus(*m);
    place();
}

void FloatingCard::closeCard() {
    hide();
    if (closed_) closed_();
}

void FloatingCard::place() {
    draw::View* m = parent();
    const draw::Rect a = m ? draw::Rect{0, 0, m->width(), m->height()} : draw::Rect{};
    const bool on = shown_ && a.width() > 0 && a.height() > 0;
    if (on) {
        const int w = std::min(size_.x + 2, a.width()), h = std::min(size_.y + headerH() + kit::px(6), a.height());
        if (at_.x < 0) at_ = firstPlace();
        // Partly out of the map's area if the user puts it there; 96 px of its header stay in, so the mouse can take it.
        const int keep = std::min(w, kit::px(96));
        at_.x = std::clamp(at_.x, keep - w, std::max(keep - w, a.width() - keep));
        at_.y = std::clamp(at_.y, 0, std::max(0, a.height() - headerH()));
        setFrame({at_.x, at_.y, at_.x + w, at_.y + h});
        content_.setFrame({1, headerH(), w - 1, h - kit::px(6)});  // (its square corners end above the card's round ones)
    }
    if (visible() != on) setVisible(on);
    invalidate();
}

bool FloatingCard::key(const draw::KeyEvent& e) {
    if (!e.down || e.key != draw::Key::Escape) return false;
    closeCard();
    return true;
}

bool FloatingCard::mouse(const draw::MouseEvent& e) {
    if (dragging_) {
        if (e.kind == draw::MouseKind::Move) {
            const draw::Rect f = frame();
            at_ = {f.left + e.pt.x - grab_.x, f.top + e.pt.y - grab_.y};
            place();
        } else if (e.kind == draw::MouseKind::Up) {
            dragging_ = false;
            if (draw::Host* h = host()) h->capture(*this, false);
        }
        return true;
    }
    const bool overClose = closeRect().contains(e.pt);
    if (e.kind == draw::MouseKind::Leave || e.kind == draw::MouseKind::Move) {
        const bool hot = e.kind == draw::MouseKind::Move && overClose;
        if (hot != closeHot_) closeHot_ = hot, invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0) {
        if (overClose) {
            closeCard();
            return true;
        }
        if (e.pt.y < headerH()) {
            dragging_ = true, grab_ = e.pt;
            if (draw::Host* h = host()) h->capture(*this, true);
        }
        if (draw::View* p = parent()) p->toFront(*this);
        return true;
    }
    return true;  // (the map under the card gets none of its clicks, nor its wheel)
}

draw::Cursor FloatingCard::cursor(draw::Point pt) {
    if (closeRect().contains(pt)) return draw::Cursor::Hand;
    return pt.y < headerH() ? draw::Cursor::SizeAll : draw::Cursor::Arrow;
}

std::wstring FloatingCard::tip(draw::Point pt) { return closeRect().contains(pt) ? pfe::tr(L"Close (Esc)") : std::wstring(); }

void FloatingCard::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const int W = width(), H = height();
    c.roundBox({0, 0, W, H}, t.panel, t.borderStrong, float(kit::px(kit::kPanelRadius)));
    c.text({kit::px(12), 0, W - kit::px(44), headerH()}, title_, t.text, draw::kMiddle | draw::kEllipsis);
    const draw::Rect cr = closeRect();
    if (closeHot_) c.roundBox(cr, t.rowHot, t.rowHot, float(cr.height()) / 2);
    c.icon(cr, int(UiIcon::Close), closeHot_ ? t.text : t.dim, kit::px(16));
    c.fill({1, headerH() - 1, W - 1, headerH()}, t.border);
}

draw::Point FloatingCard::firstPlace() const {
    // The top left of the map's area, 16 px in; past each card already there, a header's height down and right.
    draw::Point p{kit::px(16), kit::px(16)};
    for (bool moved = true; moved;) {
        moved = false;
        for (const FloatingCard* c : cards())
            if (c != this && c->shown_ && std::abs(c->at_.x - p.x) < kit::px(8) && std::abs(c->at_.y - p.y) < kit::px(8))
                p.x += headerH(), p.y += headerH(), moved = true;
    }
    return p;
}

draw::Rect FloatingCard::closeRect() const {
    const int cs = kit::px(26), W = width();
    return {W - kit::px(6) - cs, (headerH() - cs) / 2, W - kit::px(6), (headerH() + cs) / 2};
}

void floatingCardsPlace() {
    for (FloatingCard* c : cards()) c->place();
    workPillsPlace();
    selectionBarPlace();
}

bool closeLastFloatingCard() {
    auto& s = shownOrder();
    if (s.empty()) return false;
    s.back()->closeCard();
    return true;
}

}  // namespace pfapp
