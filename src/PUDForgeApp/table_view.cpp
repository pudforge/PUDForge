// The table of subjects and the form of the chosen one (table_view.h), shared by the map's Units and Upgrades pages and
// a mod project's Units and Upgrades workspaces.

#include "table_view.h"

#include <algorithm>

#include "dropdown.h"
#include "map_window_pages.h"
#include "menu.h"
#include "text.h"
#include "theme.h"
#include "tips.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

void popupMenu(draw::View& from, draw::Point at, std::vector<kit::MenuItem> items) {
    if (items.empty()) return;
    contextMenu(from, at, std::move(items), feedbackNameAt(from, at, pfe::tr(L"the table")));
}

}  // namespace

// --------------------------------------------------------------- the form

struct TableForm::Row {
    TableField field;
    std::unique_ptr<draw::View> input;  // the field itself, when `view` only holds it
    std::unique_ptr<draw::View> view;   // what the form shows
};

TableForm::TableForm(TableModel& m) : m_(m) { add(form_, {}); }
TableForm::~TableForm() = default;

void TableForm::show(int subject) {
    subject_ = subject;
    form_.clear();
    rows_.clear();
    groups_.clear();
    for (const TableField& f : m_.fields(subject)) {
        auto r = std::make_unique<Row>();
        r->field = f;
        switch (f.kind) {
        case TableField::Number: {
            auto n = std::make_unique<mapwin::NumberField>(f.lo, f.hi);
            n->setValue(m_.read(subject, f));
            n->setReadOnly(f.readOnly);
            if (!f.tip.empty()) n->setTip(f.tip);
            n->onValue = [this, f](int64_t v) { edited(f, v); };
            r->view = std::make_unique<mapwin::Narrow>(*n, 140);
            r->input = std::move(n);
            break;
        }
        case TableField::Bool: {
            auto b = std::make_unique<kit::CheckBox>(L"", m_.read(subject, f) != 0);
            b->setEnabled(!f.readOnly);
            if (!f.tip.empty()) b->setTip(f.tip);
            b->onChange = [this, f](bool on) { edited(f, on ? 1 : 0); };
            r->view = std::move(b);
            break;
        }
        case TableField::Choice: {
            std::vector<kit::DropdownItem> items;
            for (const std::wstring& c : f.choices) items.push_back({c});
            auto d = std::make_unique<kit::Dropdown>(items, int(m_.read(subject, f)));
            d->setEnabled(!f.readOnly);
            if (!f.tip.empty()) d->setTip(f.tip);
            d->onChange = [this, f](int v) { edited(f, v); };
            r->view = std::make_unique<mapwin::Narrow>(*d, 240);
            r->input = std::move(d);
            break;
        }
        case TableField::Flag: {
            auto b = std::make_unique<kit::CheckBox>(f.uncertain ? f.label + L" (?)" : f.label, m_.read(subject, f) != 0);
            b->setPlainLabel(true);
            b->setEnabled(!f.readOnly);
            if (f.uncertain) b->setTip(pfe::tr(L"The name may be wrong: what this bit does in the game is not known for sure"));
            b->onChange = [this, f](bool on) { edited(f, on ? 1 : 0); };
            r->view = std::move(b);
            if (groups_.empty() || groups_.back().name != f.group) groups_.push_back({f.group});
            break;
        }
        }
        if (f.kind == TableField::Flag) add(*r->view, {});
        else form_.addRow(f.label, *r->view);
        rows_.push_back(std::move(r));
    }
    marks();
    resized();
}

void TableForm::resized() {
    const int W = width();
    form_.setFrame({0, 0, W, 0});
    form_.setSize(W, form_.contentHeight());
    int y = form_.contentHeight();
    const int cols = W >= kit::px(560) ? 3 : 2, cw = W / cols, rowH = kit::px(26);
    size_t g = 0;
    int col = 0;
    for (auto& r : rows_) {
        if (r->field.kind != TableField::Flag) continue;
        if (g == 0 || groups_[g - 1].name != r->field.group) {
            if (col) y += rowH, col = 0;
            y += kit::px(10);
            groups_[g].top = y;
            y += kit::px(kit::kFormRowH) + kit::px(kit::kFormSectionGap);
            ++g;
        }
        r->view->setFrame({col * cw, y, (col + 1) * cw - kit::px(8), y + rowH});
        if (++col == cols) col = 0, y += rowH;
    }
    if (col) y += rowH;
    y += kit::px(8);
    if (height() != y) setSize(W, y);
}

void TableForm::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const int rowH = kit::px(kit::kFormRowH);
    for (const Group& g : groups_) {
        c.text({0, g.top, width(), g.top + rowH}, g.name, t.text, draw::kMiddle);
        c.fill({0, g.top + rowH - 1, width(), g.top + rowH}, t.border);
    }
}

bool TableForm::mouse(const draw::MouseEvent& e) {
    if (e.kind != draw::MouseKind::Down || e.button != 1) return false;
    for (const auto& r : rows_) {
        const draw::Rect f = r->view->frame();
        const bool flag = r->field.kind == TableField::Flag;
        // A form row is its label as well as its field.
        const int top = flag ? f.top : f.top - (kit::px(kit::kFormRowH) - kit::px(kit::kFieldH)) / 2;
        const int bottom = flag ? f.bottom : top + kit::px(kit::kFormRowH);
        if (e.pt.y < top || e.pt.y >= bottom || (flag && (e.pt.x < f.left || e.pt.x >= f.right))) continue;
        if (r->field.readOnly || !m_.fieldChanged(subject_, r->field)) return true;
        const TableField field = r->field;
        kit::MenuItem reset;
        reset.label = format(pfe::tr(L"Reset %ls to default"), field.label.c_str());
        reset.run = [this, field] {
            m_.fieldReset(subject_, field);
            show(subject_);
            if (onEdited) onEdited();
        };
        popupMenu(*this, e.pt, {reset});
        return true;
    }
    return false;
}

void TableForm::edited(const TableField& f, int64_t v) {
    std::wstring why;
    if (!m_.write(subject_, f, v, why)) {
        if (onRefused) onRefused(why);
        return;
    }
    marks();
    if (onEdited) onEdited();
}

// The rows whose value is not the game's, green.
void TableForm::marks() {
    for (auto& r : rows_) {
        const bool ch = m_.fieldChanged(subject_, r->field);
        draw::View* in = r->input ? r->input.get() : r->view.get();
        if (r->field.kind != TableField::Flag) form_.setMark(*r->view, ch ? kit::RowMark::Changed : kit::RowMark::Normal);
        if (auto* t = dynamic_cast<kit::TextField*>(in)) t->setChanged(ch);
        else if (auto* d = dynamic_cast<kit::Dropdown*>(in)) d->setChanged(ch);
        else if (auto* b = dynamic_cast<kit::CheckBox*>(in)) b->setChanged(ch);
    }
}

// --------------------------------------------------------------- the list and the form

TableView::TableView(TableModel& m, std::function<draw::Bitmap*(int)> iconOf, bool searchable)
    : m_(m), iconOf_(std::move(iconOf)), searchable_(searchable), form_(m) {
    if (searchable_) {
        find_.setPlaceholder(pfe::tr(L"Search"));
        find_.onChange = [this] { filter(); };
        onlyChanged_.setLabel(pfe::tr(L"Changed"));
        onlyChanged_.setTip(pfe::tr(L"Show only what differs from the game"));
        onlyChanged_.onChange = [this](bool) { filter(); };
        add(find_, {});
        add(onlyChanged_, {});
    }
    list_.setRowHeight(34);
    list_.label = [this](int row) { return m_.name(subjectAt(row)); };
    list_.paintRow = [this](draw::Canvas& c, int row, draw::Rect r, kit::RowState s) { paintRow(c, row, r, s); };
    list_.onSelect = [this] {
        const int s = subjectAt(list_.cursor());
        if (s >= 0 && s != at_) select(s);
    };
    list_.onContext = [this](int row, draw::Point pt) {
        const int i = subjectAt(row);
        if (i < 0) return;
        if (i != at_) select(i);
        if (!m_.changed(i)) return;
        kit::MenuItem reset;
        reset.label = format(pfe::tr(L"Reset %ls to default"), m_.name(i).c_str());
        reset.run = [this, i] {
            if (m_.reset(i)) edited(), form_.show(at_);
        };
        popupMenu(list_, pt, {reset});
    };
    list_.setEmptyHint(pfe::tr(L"None"));
    add(list_, {});
    subject_.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
    add(subject_, {});
    scroll_.setContent(&form_);
    add(scroll_, {});
    form_.onEdited = [this] { edited(); };
    form_.onRefused = [this](const std::wstring& why) {
        if (onRefused) onRefused(why);
    };
    filter();
    select(0);
}

void TableView::setSearchCue(const std::wstring& cue) { find_.setPlaceholder(cue); }

void TableView::filter() {
    shown_.clear();
    const std::wstring words = searchable_ ? find_.text() : std::wstring();
    std::wstring low = words;
    for (wchar_t& ch : low) ch = wchar_t(towlower(ch));
    for (int i = 0; i < m_.count(); ++i) {
        if (searchable_ && onlyChanged_.on() && !m_.changed(i)) continue;
        if (!low.empty()) {
            std::wstring name = m_.name(i) + L" " + std::to_wstring(i);
            for (wchar_t& ch : name) ch = wchar_t(towlower(ch));
            if (name.find(low) == std::wstring::npos) continue;
        }
        shown_.push_back(i);
    }
    list_.setCount(int(shown_.size()));
    const auto it = std::find(shown_.begin(), shown_.end(), at_);
    if (it != shown_.end()) {
        const int row = int(it - shown_.begin());
        list_.selectOnly(row);
        list_.ensureVisible(row);
    } else {
        list_.clearSelection();
    }
    list_.invalidate();
}

void TableView::select(int subject) {
    if (subject < 0 || subject >= m_.count()) return;
    at_ = subject;
    subject_.setText(m_.name(subject));
    form_.show(subject);
    scroll_.setOffset(0, 0);
    const auto it = std::find(shown_.begin(), shown_.end(), subject);
    if (it != shown_.end()) {
        const int row = int(it - shown_.begin());
        if (list_.cursor() != row || !list_.isSelected(row)) list_.selectOnly(row);
        list_.ensureVisible(row);
    }
}

void TableView::reread() {
    filter();
    if (at_ >= m_.count()) at_ = 0;
    subject_.setText(m_.name(at_));
    form_.show(at_);
}

void TableView::focusList() { list_.focus(); }

void TableView::ensureShown() {
    const auto it = std::find(shown_.begin(), shown_.end(), at_);
    if (it != shown_.end()) list_.ensureVisible(int(it - shown_.begin()));
}

void TableView::edited() {
    list_.invalidate();
    if (searchable_ && onlyChanged_.on()) filter();
    if (onEdited) onEdited();
}

void TableView::resized() {
    const int W = width(), H = height(), fh = kit::px(kit::kFieldH);
    const int listW = std::min(kit::px(300), W / 3);
    int top = 0;
    if (searchable_) {
        const int cw = kit::px(96);
        find_.setFrame({0, 0, std::max(0, listW - cw - kit::px(8)), fh});
        onlyChanged_.setFrame({listW - cw, 0, listW, fh});
        top = fh + kit::px(8);
    }
    list_.setFrame({0, top, listW, H});
    const int dx = listW + kit::px(20);
    subject_.setFrame({dx, 0, W, kit::px(28)});
    scroll_.setFrame({dx, kit::px(36), W, H});
    form_.setSize(scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : W - dx, form_.height());
}

void TableView::paint(draw::Canvas& c) {
    // The list's frame, as a panel in a page.
    const kit::Theme& t = kit::theme();
    const draw::Rect r = list_.frame();
    c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, t.border);
}

void TableView::paintRow(draw::Canvas& c, int row, draw::Rect r, kit::RowState s) {
    const int i = subjectAt(row);
    if (i < 0) return;
    const kit::Theme& t = kit::theme();
    if (s.selected) {
        c.fill(r, t.sel);
        c.fill({r.left, r.top, r.left + kit::px(2), r.bottom}, t.accent);
    } else if (s.hot) {
        c.fill(r, t.rowHot);
    }
    int x = r.left + kit::px(8);
    const int ih = r.height() - kit::px(6), iw = ih * 46 / 38;
    if (draw::Bitmap* b = iconOf_ ? iconOf_(m_.icon(i)) : nullptr) {
        const int y = r.top + (r.height() - ih) / 2;
        c.bitmap(*b, {0, 0, b->width(), b->height()}, {x, y, x + iw, y + ih}, true);
    }
    x += iw + kit::px(8);
    const bool changed = m_.changed(i);
    const int dot = kit::px(8);
    c.text({x, r.top, r.right - dot - kit::px(16), r.bottom}, m_.name(i), changed ? t.good : s.selected ? t.accent : t.text,
           draw::kMiddle | draw::kEllipsis);
    if (changed) {
        const int dx = r.right - dot - kit::px(10), dy = r.top + (r.height() - dot) / 2;
        c.ellipse({dx, dy, dx + dot, dy + dot}, t.accent, t.accent);
    }
    if (s.focused) c.frame(r, t.accent);
}

}  // namespace pfapp
