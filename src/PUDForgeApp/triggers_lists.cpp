// The painted parts of the Triggers tab (StarDraft's Classic triggers page: views_classic_triggers, views_list_pick).

#include "triggers_lists.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "button.h"
#include "canvas_imgui.h"
#include "commands.h"
#include "dialog_kit.h"
#include "label.h"
#include "map_window_pages.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
namespace trig = pfe::triggers;

namespace {

constexpr int kPickW = 380, kPickRow = 28, kPickRows = 14, kPickSearch = 46, kPickFoot = 48;
constexpr int kRowLeft = 22, kActionW = 24, kDragSlop = 4;

bool close(draw::Point a, draw::Point b) { return std::abs(a.x - b.x) < kit::px(kDragSlop) && std::abs(a.y - b.y) < kit::px(kDragSlop); }
bool inside(const Rect& r, draw::Point p) { return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom; }

void paintGrip(draw::Canvas& c, int x, int mid, bool on) {
    const draw::Color color = on ? kit::theme().accent : kit::theme().gripDot;
    const int d = kit::px(2), step = kit::px(5);
    for (int gx = 0; gx < 2; ++gx)
        for (int gy = -1; gy < 2; ++gy) {
            const int dx = x + gx * step, dy = mid + gy * step - d / 2;
            c.fill({dx, dy, dx + d, dy + d}, color);
        }
}
void paintDropLine(draw::Canvas& c, int x0, int x1, int y) { c.fill({x0, y - kit::px(1), x1, y + kit::px(1)}, kit::theme().accent); }

void paintAction(draw::Canvas& c, const Rect& r, UiIcon icon, bool hot) {
    const kit::Theme& t = kit::theme();
    if (hot) c.roundBox(r, t.hot, draw::kNone, float(kit::px(kit::kRadius)));
    c.icon(r, int(icon), hot ? t.text : t.dim, kit::px(14));
}
void paintAdd(draw::Canvas& c, const Rect& r, int left, const std::wstring& text, const std::wstring& key, bool hot, bool enabled) {
    const kit::Theme& t = kit::theme();
    if (hot && enabled) c.fill(r, t.rowHot);
    const draw::Color color = enabled ? t.accent : t.faint;
    const int is = kit::px(14);
    c.icon({left, r.top, left + is, r.bottom}, int(UiIcon::Add), color, is);
    c.text({left + is + kit::px(6), r.top, r.right - kit::px(24), r.bottom}, text, color, draw::kMiddle | draw::kEllipsis);
    c.text({r.left, r.top, r.right - kit::px(8), r.bottom}, key, t.faint, draw::kRight | draw::kMiddle);
}
void paintLevel(draw::Canvas& c, const Rect& r, int level) {
    const kit::Theme& t = kit::theme();
    if (level) c.icon(r, int(level > 1 ? UiIcon::Error : UiIcon::Warning), level > 1 ? t.bad : t.warn, kit::px(16));
}

// ------------------------------------------------------------------ the list picker

class PickField : public kit::TextField {
public:
    using kit::TextField::text;
    std::function<void(int)> move;
    std::function<void()> space;  // the multi-pick: Space checks the row while nothing is typed
    bool key(const draw::KeyEvent& e) override {
        if (e.down && !(e.mods & (draw::kCtrl | draw::kAlt))) {
            switch (e.key) {
            case draw::Key::Up: return move(-1), true;
            case draw::Key::Down: return move(1), true;
            case draw::Key::PageUp: return move(-10), true;
            case draw::Key::PageDown: return move(10), true;
            default: break;
            }
        }
        return kit::TextField::key(e);
    }
    bool text(const draw::TextEvent& e) override {
        if (e.utf8 == " " && model().text().empty() && space) return space(), true;
        return kit::TextField::text(e);
    }
};

class PickRows : public kit::ListView {
public:
    std::function<void(int)> pick;
    bool mouse(const draw::MouseEvent& e) override {
        const int row = rowAt(e.pt);
        if (e.button == 0 && (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick)) return pressed_ = row, true;
        if (e.kind == draw::MouseKind::Up) {
            const bool same = e.button == 0 && row >= 0 && row == pressed_;
            pressed_ = -1;
            if (same && pick) pick(row);
            return true;
        }
        return kit::ListView::mouse(e);
    }
    bool focusOnClick() const override { return false; }  // (typing stays in the search)

private:
    int pressed_ = -1;
};

class Picker : public draw::View {
public:
    int chosen = -1;
    bool set = false;
    std::vector<bool> checked;

    Picker(const std::wstring& prompt, std::vector<PickItem> items, int current, bool multi, bool firstIsAll)
        : items_(std::move(items)), current_(current), multi_(multi), firstIsAll_(firstIsAll) {
        field_.setPlaceholder(prompt);
        field_.setPlain(true);
        field_.onChange = [this] { refresh(); };
        field_.onEscape = [this] { finish(); };
        field_.onEnter = [this] {
            if (multi_) set = true, finish();
            else take(list_.cursor());
        };
        field_.move = [this](int by) { move(by); };
        if (multi_) field_.space = [this] { take(list_.cursor()); };
        add(field_, {});
        list_.setRowHeight(kPickRow);
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.label = [this](int i) { return rows_[size_t(i)] < 0 ? std::wstring() : items_[size_t(rows_[size_t(i)])].label; };
        list_.rowTip = [this](int i) { return rows_[size_t(i)] < 0 ? std::wstring() : items_[size_t(rows_[size_t(i)])].tip; };
        list_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.pick = [this](int i) { take(i); };
        add(list_, {});
        if (multi_) {
            ok_.setText(pfe::tr(L"Set")), ok_.setTone(kit::Tone::Primary);
            ok_.onClick = [this] { set = true, finish(); };
            cancel_.setText(pfe::tr(L"Cancel"));
            cancel_.onClick = [this] { finish(); };
            add(ok_, {}), add(cancel_, {});
        }
        refresh();
    }
    draw::Point wanted() const {
        const int rows = std::clamp(int(rows_.size()), 1, kPickRows);
        return {kit::px(kPickW), kit::px(kPickSearch) + rows * kit::px(kPickRow) + kit::px(6) + (multi_ ? kit::px(kPickFoot) : 0)};
    }

    void resized() override {
        const int p = kit::px(8), fh = kit::px(kit::kFieldH), top = kit::px(kPickSearch), in = kit::px(4), foot = multi_ ? kit::px(kPickFoot) : 0;
        const int y = (top - kit::px(6) - fh) / 2;
        field_.setFrame({p + kit::px(26), y, width() - p, y + fh});
        list_.setFrame({in, top, width() - in, std::max(top + 1, height() - kit::px(4) - foot)});
        showCursor();
        if (!multi_) return;
        const int bw = kit::px(96), bh = kit::px(kit::kButtonH), by = height() - foot + (foot - bh) / 2;
        cancel_.setFrame({width() - p - bw, by, width() - p, by + bh});
        ok_.setFrame({width() - 2 * p - 2 * bw, by, width() - 2 * p - bw, by + bh});
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, field_.focus();
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        c.frame({0, 0, width(), height()}, t.borderHot);
        const int p = kit::px(8), line = kit::px(kPickSearch - 6);
        c.icon({p, 0, p + kit::px(22), line}, int(UiIcon::Search), t.dim, kit::px(16));
        c.fill({p, line, width() - p, line + 1}, t.border);
    }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) return finish(), true;
        return false;
    }

private:
    void refresh() {
        rows_.clear(), headings_.clear();
        std::wstring section;
        int at = -1;
        for (size_t i = 0; i < items_.size(); ++i) {
            const PickItem& it = items_[i];
            if (!pfe::matchesWords(it.label + L" " + it.section, field_.text())) continue;
            if (it.section != section) {
                section = it.section;
                if (!section.empty()) headings_.push_back(section), rows_.push_back(-int(headings_.size()));
            }
            if (at < 0 || (int(i) == current_ && field_.text().empty())) at = int(rows_.size());
            rows_.push_back(int(i));
        }
        list_.setCount(int(rows_.size()));
        if (at >= 0) list_.selectOnly(at);
        else list_.clearSelection();
        showCursor();
        invalidate();
    }
    void showCursor() {
        list_.setScrollTop(0);
        if (list_.cursor() > 1) list_.ensureVisible(list_.cursor());  // (the first one's heading shows too)
    }
    void move(int by) {
        const int n = int(rows_.size()), dir = by < 0 ? -1 : 1;
        int to = list_.cursor();
        for (int left = std::abs(by); left > 0; --left) {
            int next = to + dir;
            while (next >= 0 && next < n && rows_[size_t(next)] < 0) next += dir;
            if (next < 0 || next >= n) break;
            to = next;
        }
        if (to < 0 || to >= n) return;
        list_.selectOnly(to);
        list_.ensureVisible(to);
        list_.invalidate();
    }
    void paintRow(draw::Canvas& c, int i, Rect r, kit::RowState s) const {
        const kit::Theme& t = kit::theme();
        const int row = rows_[size_t(i)];
        if (row < 0) {
            const draw::Font was = c.setFont(c.font({draw::Face::Ui, kit::px(12)}));
            c.text({r.left + kit::px(10), r.top + kit::px(4), r.right, r.bottom}, headings_[size_t(-row - 1)], t.dim, draw::kMiddle | draw::kEllipsis);
            c.setFont(was);
            return;
        }
        const PickItem& it = items_[size_t(row)];
        if (s.selected || s.hot) {
            const draw::Color fill = s.selected ? t.sel : t.rowHot;
            c.roundBox({r.left + kit::px(2), r.top + 1, r.right - kit::px(2), r.bottom - 1}, fill, fill, float(kit::px(5)));
        }
        int x = r.left + kit::px(10);
        if (multi_) {
            const int b = kit::px(16), y = (r.top + r.bottom - b) / 2;
            const bool on = checked[size_t(row)];
            c.roundBox({x, y, x + b, y + b}, on ? t.accentFill : t.ctl, on ? t.accentLine : t.border, float(kit::px(3)));
            if (on) c.icon({x, y, x + b, y + b}, int(UiIcon::Check), t.onText, kit::px(12));
            x += b + kit::px(8);
        }
        if (it.player >= 0) {
            const int b = kit::px(12), y = (r.top + r.bottom - b) / 2;
            c.fill({x, y, x + b, y + b}, mapwin::playerColor(it.player));
            c.frame({x, y, x + b, y + b}, t.border);
            x += b + kit::px(8);
        }
        c.text({x, r.top, r.right - kit::px(28), r.bottom}, it.label, t.text, draw::kMiddle | draw::kEllipsis);
        if (!multi_ && row == current_) c.icon({r.right - kit::px(26), r.top, r.right - kit::px(6), r.bottom}, int(UiIcon::Check), t.accent, kit::px(14));
    }
    void take(int i) {
        if (i < 0 || i >= int(rows_.size()) || rows_[size_t(i)] < 0) return;
        const int item = rows_[size_t(i)];
        if (!multi_) return chosen = item, finish();
        const bool on = !checked[size_t(item)];
        if (on && firstIsAll_) {
            if (item == 0) checked.assign(checked.size(), false);
            else checked[0] = false;
        }
        checked[size_t(item)] = on;
        list_.selectOnly(i);
        list_.invalidate();
    }
    void finish() {
        if (draw::Host* h = host()) h->closeWindow(*this);
    }

    std::vector<PickItem> items_;
    std::vector<std::wstring> headings_;
    std::vector<int> rows_;  // an item, or -1 - n: the heading n
    int current_ = -1;
    bool multi_ = false, firstIsAll_ = false, focused_ = false;
    PickField field_;
    PickRows list_;
    kit::Button ok_, cancel_;
};

void runPicker(Picker& p, draw::View& from, const Rect& under) {
    const draw::View* root = &from;
    while (root->parent()) root = root->parent();
    // Under the value, or over it when there is more room there; the list scrolls when neither has enough.
    const draw::Point o = from.origin(), size = p.wanted();
    const int gap = kit::px(2), edge = kit::px(4);
    const int below = root->height() - edge - (o.y + under.bottom + gap), above = o.y + under.top - gap - edge;
    const bool up = below < size.y && above > below;
    const int h = std::max(kit::px(160), std::min(size.y, up ? above : below));
    const int x = std::clamp(o.x + under.left, edge, std::max(edge, root->width() - size.x - edge)) - o.x;
    const int y = up ? under.top - gap - h : under.bottom + gap;
    draw::WindowSpec spec;
    spec.kind = draw::WindowKind::Popup;
    spec.at = {x, y, x + size.x, y + h};
    p.setSize(size.x, h);
    app().host->runModal(from, p, spec);
}

}  // namespace

int pickOne(draw::View& from, Rect under, const std::wstring& prompt, std::vector<PickItem> items, int current) {
    if (!app().host) return -1;
    Picker p(prompt, std::move(items), current, false, false);
    runPicker(p, from, under);
    return p.chosen;
}
bool pickMany(draw::View& from, Rect under, const std::wstring& prompt, std::vector<PickItem> items, std::vector<bool>& checked, bool firstIsAll) {
    if (!app().host) return false;
    checked.resize(items.size());
    Picker p(prompt, std::move(items), -1, true, firstIsAll);
    p.checked = checked;
    runPicker(p, from, under);
    if (p.set) checked = p.checked;
    return p.set;
}

ValueAnswer askValue(const trig::Field& f, const std::wstring& hint, bool variable, trig::Value& value) {
    const bool number = f.kind == trig::Field::Kind::Number;
    kit::TextField field;
    kit::Label note;
    note.setWrap(true);
    if (number) {
        field.setFilter([lo = f.lo](wchar_t ch) { return (ch >= L'0' && ch <= L'9') || (ch == L'-' && lo < 0); });
        field.setMaxLength(11);
        field.setText(std::to_wstring(f.number));
    } else {
        field.setMultiline(f.lines), field.setWrap(f.lines);
        field.setMaxLength(f.maxLength);
        field.setText(widen(f.text));
    }
    field.model().selectAll();
    kit::Dialog d;
    const std::wstring range = number ? format(pfe::tr(L"A whole number from %lld to %lld"), (long long)f.lo, (long long)f.hi) : hint;
    // The number, when it is one this value takes.
    const auto read = [&](int64_t& n) {
        const std::wstring& t = field.text();
        if (t.find_first_of(L"0123456789") == std::wstring::npos || t.find(L'-', 1) != std::wstring::npos) return false;
        n = std::stoll(t);
        return n >= f.lo && n <= f.hi;
    };
    const auto refresh = [&] {
        int64_t n = 0;
        const bool good = !number || read(n);
        d.setEnabledFor(1, good);
        note.setTone(good || field.text().empty() ? kit::LabelTone::Dim : kit::LabelTone::Warn);
    };
    field.onChange = refresh;
    field.onEnter = [&] {
        int64_t n = 0;
        if (!number || read(n)) d.close(1);
    };
    const int w = kit::px(number ? 340 : 480), fh = kit::px(f.lines ? 170 : kit::kFieldH), gap = kit::px(8);
    note.setText(range);
    const int noteH = range.empty() ? 0 : note.preferredHeight(ui::kit_sdl::measuringCanvas(), w) + gap;
    Pane pane;
    pane.add(field, {0, 0, w, fh});
    pane.add(note, {0, fh + gap, w, fh + std::max(gap, noteH)});
    d.setContent(pane);
    std::vector<kit::DialogButton> buttons;
    if (variable) buttons.push_back({pfe::tr(L"Use a variable\x2026"), 2, false, false, true});
    buttons.push_back({pfe::tr(L"OK"), 1, true});
    buttons.push_back({pfe::tr(L"Cancel"), 0, false, true});
    d.setButtons(std::move(buttons));
    refresh();
    d.setFirstFocus(&field);
    const int r = runDialog(d, f.label, w, fh + noteH);
    if (r == 2) return ValueAnswer::Variable;
    if (r != 1) return ValueAnswer::Cancel;
    if (number) {
        int64_t n = 0;
        if (!read(n)) return ValueAnswer::Cancel;
        value = trig::Value::number(n);
    } else {
        std::string s = narrow(field.text());
        s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
        value = trig::Value::string(std::move(s));
    }
    return ValueAnswer::Set;
}

void paintRowGround(draw::Canvas& c, const Rect& r, bool selected, bool hot) {
    const kit::Theme& t = kit::theme();
    if (selected) {
        c.fill(r, t.sel);
        c.fill({r.left, r.top, r.left + kit::px(2), r.bottom}, t.accent);
    } else if (hot) {
        c.fill(r, t.rowHot);
    }
}

// ------------------------------------------------------------------ the add row

void AddRow::paint(draw::Canvas& c) { paintAdd(c, {0, 0, width(), height()}, kit::px(4), text_, key_, hot_, true); }
bool AddRow::mouse(const draw::MouseEvent& e) {
    const bool in = inside({0, 0, width(), height()}, e.pt);
    switch (e.kind) {
    case draw::MouseKind::Move:
        if (hot_ != in) hot_ = in, invalidate();
        return true;
    case draw::MouseKind::Leave: return hot_ = false, invalidate(), true;
    case draw::MouseKind::Down:
    case draw::MouseKind::DoubleClick: return e.button == 0;
    case draw::MouseKind::Up:
        if (e.button != 0) return false;
        if (in && onClick) onClick();
        return true;
    default: return false;
    }
}

// ------------------------------------------------------------------ the triggers

TriggerList::TriggerList() {
    setRowHeight(46);
    setMode(kit::SelectMode::Multiple);
    label = [this](int i) { return name(i); };
    paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) {
        const kit::Theme& t = kit::theme();
        paintRowGround(c, r, s.selected, s.hot);
        if (s.hot) paintGrip(c, r.left + kit::px(8), (r.top + r.bottom) / 2, press_ == i && dropAt_ >= 0);
        int right = r.right - kit::px(8);
        if (s.hot && dropAt_ < 0) {
            right = button(i, 0).left - kit::px(4);
            paintAction(c, button(i, 0), UiIcon::Duplicate, hotButton_ == 0);
            paintAction(c, button(i, 1), UiIcon::Delete, hotButton_ == 1);
        }
        if (const int l = level ? level(i) : 0) right -= kit::px(20), paintLevel(c, {right, r.top, right + kit::px(20), r.bottom}, l);
        const int left = r.left + kit::px(kRowLeft), mid = (r.top + r.bottom) / 2;
        c.text({left, r.top + kit::px(4), right, mid + kit::px(1)}, name(i), s.selected ? t.accent : t.text, draw::kMiddle | draw::kEllipsis);
        c.text({left, mid, right, r.bottom - kit::px(4)}, under(i), t.dim, draw::kMiddle | draw::kEllipsis);
    };
}
Rect TriggerList::button(int row, int k) const {
    const Rect r = rowRect(row);
    const int w = kit::px(kActionW), x = r.right - kit::px(4) - w * (2 - k), y = (r.top + r.bottom - w) / 2;
    return {x, y, x + w, y + w};
}
int TriggerList::buttonAt(draw::Point p, int& row) const {
    row = rowAt(p);
    for (int k = 0; row >= 0 && k < 2; ++k)
        if (inside(button(row, k), p)) return k;
    return -1;
}
void TriggerList::paint(draw::Canvas& c) {
    kit::ListView::paint(c);
    if (press_ < 0 || dropAt_ < 0 || !count()) return;
    const Rect r = rowRect(std::min(dropAt_, count() - 1));
    paintDropLine(c, r.left, r.right, std::clamp(dropAt_ < count() ? r.top : r.bottom, kit::px(1), height() - kit::px(1)));
}
bool TriggerList::mouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    int row = -1;
    const int b = buttonAt(e.pt, row);
    switch (e.kind) {
    case MouseKind::Move:
        if (press_ >= 0) {
            if (dropAt_ < 0 && std::abs(e.pt.y - pressY_) < kit::px(kDragSlop)) return true;
            // (past an edge, the list comes along)
            if (e.pt.y < 0) scrollBy(-rowHeight() / 2);
            else if (e.pt.y > height()) scrollBy(rowHeight() / 2);
            dropAt_ = count();
            for (int i = count() - 1; i >= 0; --i)
                if (const Rect r = rowRect(i); e.pt.y < (r.top + r.bottom) / 2) dropAt_ = i;
            invalidate();
            return true;
        }
        if (b != hotButton_) hotButton_ = b, invalidate();
        return kit::ListView::mouse(e);
    case MouseKind::Leave: hotButton_ = -1; return kit::ListView::mouse(e);
    case MouseKind::Down:
    case MouseKind::DoubleClick:
        if (e.button != 0) return kit::ListView::mouse(e);
        if (b >= 0) return downButton_ = b, downRow_ = row, true;
        if (row >= 0 && !(e.mods & (draw::kCtrl | draw::kShift))) {
            press_ = row, pressY_ = e.pt.y, dropAt_ = -1;
            if (host()) host()->capture(*this, true);
        }
        return kit::ListView::mouse(e);
    case MouseKind::Up: {
        if (e.button != 0) return kit::ListView::mouse(e);
        if (downButton_ >= 0) {
            const int k = std::exchange(downButton_, -1);
            const auto run = k ? onDelete : onDuplicate;
            if (b == k && row == downRow_ && run) run(row);
            return true;
        }
        if (press_ < 0) return kit::ListView::mouse(e);
        const int from = std::exchange(press_, -1), to = std::exchange(dropAt_, -1);
        if (host()) host()->capture(*this, false);
        invalidate();
        if (to >= 0 && to != from && to != from + 1 && onDrop) onDrop(from, to);
        return true;
    }
    default: return kit::ListView::mouse(e);
    }
}
bool TriggerList::key(const draw::KeyEvent& e) {
    if (e.down && (e.mods == draw::kAlt || e.mods == draw::kCtrl) && (e.key == draw::Key::Up || e.key == draw::Key::Down))
        return onMove(e.key == draw::Key::Up ? -1 : 1), true;
    return kit::ListView::key(e);
}
draw::Cursor TriggerList::cursor(draw::Point p) {
    int row = -1;
    return press_ < 0 && buttonAt(p, row) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
}
std::wstring TriggerList::tip(draw::Point p) {
    int row = -1;
    switch (buttonAt(p, row)) {
    case 0: return pfe::tr(L"Duplicate (Ctrl+D)");
    case 1: return pfe::tr(L"Delete (Del)");
    default: return kit::ListView::tip(p);
    }
}

// ------------------------------------------------------------------ the conditions and actions

namespace {
float& zoomed() {
    static float zoom = 1;  // (for every map until the program closes)
    return zoom;
}
}  // namespace

int EntriesView::z(int n) const { return int(std::lround(float(kit::px(n)) * zoomed())); }
draw::FontDesc EntriesView::font() const { return {draw::Face::Ui, z(15)}; }

void EntriesView::setRows(bool action, std::vector<EntryRow> rows, int most) {
    List& l = lists_[action];
    l.rows.clear(), l.most = most;
    for (EntryRow& r : rows) l.rows.push_back({std::move(r), 0, 0, {}});
    hot_ = {};
    layout();
    invalidate();
}
void EntriesView::select(bool action, int i, std::set<int> marked) {
    selAction_ = action, sel_ = i, marked_ = std::move(marked);
    invalidate();
}
Rect EntriesView::rowRect(bool action, int i) const {
    const auto& rows = lists_[action].rows;
    return i >= 0 && i < int(rows.size()) ? Rect{0, rows[size_t(i)].top, width(), rows[size_t(i)].bottom} : Rect{};
}

void EntriesView::layout() {
    if (placing_ || width() <= 0) return;
    placing_ = true;
    draw::Canvas& m = ui::kit_sdl::measuringCanvas();
    const draw::Font was = m.setFont(m.font(font()));
    const int W = width() - kit::px(8), lineH = z(26), left = z(kRowLeft), right = W - 3 * kit::px(kActionW), pad = z(5);
    int y = 0;
    for (List& l : lists_) {
        l.title = {0, y, W, y + lineH};
        y += lineH;
        for (Row& row : l.rows) {
            row.top = y, row.words.clear();
            int x = left, line = y + z(1);
            const auto& parts = row.entry.parts;
            // (a chip stays whole, cut at the width of the line; words break where the sentence does)
            const auto put = [&](const std::wstring& text, int part) {
                const int w = std::min(m.measure(text) + (part >= 0 ? 2 * pad : 0), right - left);
                if (x > left && x + w > right) x = left, line += lineH;
                if (part < 0 && !row.words.empty() && row.words.back().part < 0 && row.words.back().r.top == line) {
                    row.words.back().text += text, row.words.back().r.right = x + w;
                } else {
                    row.words.push_back({{x, line, x + w, line + lineH}, text, part});
                }
                x += w;
            };
            for (size_t k = 0; k < parts.size(); ++k) {
                const std::wstring& t = parts[k].text;
                if (parts[k].value) {
                    put(t, int(k));
                    continue;
                }
                for (size_t i = 0; i < t.size();) {
                    size_t end = t.find(L' ', i + 1);
                    end = end == std::wstring::npos ? t.size() : end;
                    put(t.substr(i, end - i), -1);
                    i = end;
                }
            }
            row.bottom = y = line + lineH + z(1);
        }
        l.add = {0, y, W, y + lineH};
        y += lineH + z(16);
    }
    m.setFont(was);
    if (height() != y) setSize(width(), y);
    placing_ = false;
}

Rect EntriesView::button(const Row& r, int k) const {
    const int w = kit::px(kActionW), x = width() - kit::px(12) - w * (2 - k), y = r.top + (z(28) - w) / 2;
    return {x, y, x + w, y + w};
}
EntriesView::Spot EntriesView::at(draw::Point p) const {
    for (int a = 0; a < 2; ++a) {
        const List& l = lists_[a];
        if (inside(l.add, p)) return {On::Add, a == 1, -1, -1};
        for (size_t i = 0; i < l.rows.size(); ++i) {
            const Row& r = l.rows[i];
            if (p.y < r.top || p.y >= r.bottom || p.x < 0 || p.x >= width()) continue;
            Spot s{On::Row, a == 1, int(i), -1};
            for (int k = 0; k < 2; ++k)
                if (inside(button(r, k), p)) return s.on = k ? On::Delete : On::Duplicate, s;
            for (size_t w = 0; w < r.words.size(); ++w)
                if (r.words[w].part >= 0 && inside(r.words[w].r, p)) return s.on = On::Chip, s.word = int(w), s;
            return s;
        }
    }
    return {};
}

void EntriesView::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const draw::Font was = c.setFont(c.font(font()));
    for (int a = 0; a < 2; ++a) {
        const List& l = lists_[a];
        const std::wstring title = a ? pfe::tr(L"Actions") : pfe::tr(L"Conditions");
        c.text(l.title, title, t.dim, draw::kMiddle);
        const int line = (l.title.top + l.title.bottom) / 2;
        c.fill({c.measure(title) + kit::px(8), line, l.title.right, line + 1}, t.border);
        for (size_t i = 0; i < l.rows.size(); ++i) {
            const Row& r = l.rows[i];
            const bool selected = selAction_ == (a == 1) && (int(i) == sel_ || marked_.count(int(i)));
            const bool hot = hot_.on != On::Nothing && hot_.on != On::Add && hot_.action == (a == 1) && hot_.row == int(i);
            const bool dragged = dropAt_ >= 0 && press_.action == (a == 1) && press_.row == int(i);
            paintRowGround(c, {0, r.top, l.title.right, r.bottom}, selected, hot);
            if (hot || dragged) paintGrip(c, kit::px(8), r.top + z(14), dragged);
            for (size_t w = 0; w < r.words.size(); ++w) {
                const Word& word = r.words[w];
                if (word.part < 0) {
                    c.text({word.r.left, word.r.top, word.r.right + kit::px(4), word.r.bottom}, word.text, selected ? t.accent : t.text, draw::kMiddle);
                    continue;
                }
                const bool over = hot && hot_.word == int(w) && dropAt_ < 0;
                const int in = z(3), pad = z(5);
                c.roundBox({word.r.left, word.r.top + in, word.r.right, word.r.bottom - in}, over ? t.selHot : t.chip, over ? t.accentLine : t.chipLine,
                           float(kit::px(kit::kRadius)));
                c.text({word.r.left + pad, word.r.top, word.r.right - pad + 2, word.r.bottom}, word.text, t.text, draw::kMiddle | draw::kEllipsis);
            }
            const Rect b = button(r, 0);
            paintLevel(c, {b.left - kit::px(22), b.top, b.left - kit::px(2), b.bottom}, r.entry.level);
            if (hot && dropAt_ < 0) {
                paintAction(c, b, UiIcon::Duplicate, hot_.on == On::Duplicate);
                paintAction(c, button(r, 1), UiIcon::Delete, hot_.on == On::Delete);
            }
        }
        paintAdd(c, l.add, kit::px(4), a ? pfe::tr(L"Add action\x2026") : pfe::tr(L"Add condition\x2026"), a ? L"A" : L"C",
                 hot_.on == On::Add && hot_.action == (a == 1), !full(l));
        if (dropAt_ >= 0 && press_.action == (a == 1) && !l.rows.empty())
            paintDropLine(c, 0, l.title.right, dropAt_ < int(l.rows.size()) ? l.rows[size_t(dropAt_)].top : l.rows.back().bottom);
    }
    c.setFont(was);
}

bool EntriesView::mouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    const Spot s = at(e.pt);
    switch (e.kind) {
    case MouseKind::Move:
        if (press_.on == On::Row && (dropAt_ >= 0 || !close(e.pt, pressAt_))) {
            const auto& rows = lists_[press_.action].rows;
            dropAt_ = int(rows.size());
            for (int i = int(rows.size()) - 1; i >= 0; --i)
                if (e.pt.y < (rows[size_t(i)].top + rows[size_t(i)].bottom) / 2) dropAt_ = i;
            invalidate();
            return true;
        }
        if (!(s == hot_)) hot_ = s, wheel_ = 0, invalidate();
        return true;
    case MouseKind::Leave:
        if (press_.on == On::Nothing) hot_ = {}, invalidate();
        return true;
    case MouseKind::Down:
    case MouseKind::DoubleClick: {
        kit::keyboardFocus() = false;
        if (e.button > 1) return false;
        const bool row = s.on == On::Row || s.on == On::Chip;
        if (e.button == 1) {
            if (row && !(s.action == selAction_ && marked_.count(s.row)) && onSelect) onSelect(s.action, s.row, 0);
            return true;
        }
        press_ = s, pressAt_ = e.pt, dropAt_ = -1;
        if (host()) host()->capture(*this, true);
        if (row && onSelect) onSelect(s.action, s.row, e.mods);
        return true;
    }
    case MouseKind::Up: {
        if (e.button == 1) {
            if (s.row >= 0 && onContext) onContext(s.action, s.row, e.pt);
            return true;
        }
        if (e.button != 0) return false;
        const Spot was = std::exchange(press_, {});
        const int to = std::exchange(dropAt_, -1);
        if (host()) host()->capture(*this, false);
        invalidate();
        if (to >= 0) {
            if (to != was.row && to != was.row + 1 && onDrop) onDrop(was.action, was.row, to);
            return true;
        }
        if (!(s == was) || (e.mods & (draw::kCtrl | draw::kShift))) return true;
        if (s.on == On::Duplicate) {
            if (onDuplicate) onDuplicate(s.action, s.row);
        } else if (s.on == On::Delete) {
            if (onDelete) onDelete(s.action, s.row);
        } else if (s.on == On::Add) {
            if (onAdd) onAdd(s.action, lists_[s.action].add);
        } else if (s.on == On::Chip) {
            const Row& r = lists_[s.action].rows[size_t(s.row)];
            const Word w = r.words[size_t(s.word)];
            const std::string path = r.entry.parts[size_t(w.part)].path;
            if (onChip) onChip(s.action, s.row, path, w.r);
        }
        return true;
    }
    case MouseKind::Wheel: {
        if (e.horizontal) return false;
        if (e.mods & draw::kCtrl) {
            zoomed() = std::clamp(zoomed() * std::pow(1.1f, e.wheel), 0.7f, 2.0f);
            layout();
            invalidate();
            return true;
        }
        if (s.on != On::Chip || !draw::wheelStep(e)) return wheel_ = 0, false;
        wheel_ += e.wheel;
        const int by = int(wheel_);  // (a part of a notch waits)
        wheel_ -= float(by);
        const Row& r = lists_[s.action].rows[size_t(s.row)];
        const std::string path = r.entry.parts[size_t(r.words[size_t(s.word)].part)].path;
        if (by && onStep) onStep(s.action, s.row, path, -by);
        return true;
    }
    default: return false;
    }
}
void EntriesView::captureLost() { press_ = {}, dropAt_ = -1, invalidate(); }
draw::Cursor EntriesView::cursor(draw::Point p) {
    const Spot s = at(p);
    if (dropAt_ >= 0 || s.on == On::Nothing || s.on == On::Row || (s.on == On::Add && full(lists_[s.action]))) return draw::Cursor::Arrow;
    return draw::Cursor::Hand;
}
std::wstring EntriesView::tip(draw::Point p) {
    const Spot s = at(p);
    switch (s.on) {
    case On::Duplicate: return pfe::tr(L"Duplicate (Ctrl+D)");
    case On::Delete: return pfe::tr(L"Delete (Del)");
    case On::Add:
        if (!full(lists_[s.action])) return {};
        return format(s.action ? pfe::tr(L"A trigger has at most %d actions") : pfe::tr(L"A trigger has at most %d conditions"), lists_[s.action].most);
    case On::Chip:
    case On::Row: return lists_[s.action].rows[size_t(s.row)].entry.tip;
    default: return {};
    }
}

}  // namespace pfapp
