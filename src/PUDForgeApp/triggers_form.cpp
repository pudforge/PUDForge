// The form of the Triggers workspace: rows of data as the kit's controls.

#include <algorithm>

#include "button.h"
#include "canvas_imgui.h"
#include "check_box.h"
#include "dropdown.h"
#include "label.h"
#include "map_window_pages.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "triggers_ui.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using pfe::triggers::Field;
using pfe::triggers::Value;

// ------------------------------------------------------------------ rows

FormRow noteRow(std::wstring text, bool warn) {
    FormRow r;
    r.kind = FormRow::Kind::Note, r.text = std::move(text), r.warn = warn;
    return r;
}
FormRow headingRow(std::wstring text) {
    FormRow r;
    r.kind = FormRow::Kind::Heading, r.text = std::move(text);
    return r;
}
FormRow buttonRow(std::vector<std::pair<std::wstring, std::function<void()>>> buttons) {
    FormRow r;
    r.kind = FormRow::Kind::Buttons, r.buttons = std::move(buttons);
    return r;
}
FormRow textRow(const wchar_t* label, const std::string& value, size_t maxLength, std::function<void(const std::string&)> change, bool lines) {
    FormRow r;
    r.field.kind = Field::Kind::Text, r.field.label = pfe::tr(label), r.field.text = value, r.field.maxLength = maxLength, r.field.lines = lines;
    r.change = [change = std::move(change)](const Value& v) { change(v.text); };
    return r;
}
FormRow numberRow(const wchar_t* label, int64_t value, int64_t lo, int64_t hi, std::function<void(int64_t)> change) {
    FormRow r;
    r.field.kind = Field::Kind::Number, r.field.label = pfe::tr(label), r.field.number = value, r.field.lo = lo, r.field.hi = hi;
    r.change = [change = std::move(change)](const Value& v) { change(v.integer().value_or(0)); };
    return r;
}
FormRow checkRow(const wchar_t* label, bool on, std::function<void(bool)> change) {
    FormRow r;
    r.field.kind = Field::Kind::Check, r.field.label = pfe::tr(label), r.field.checked = on;
    r.change = [change = std::move(change)](const Value& v) { change(v.flag); };
    return r;
}
FormRow choiceRow(const wchar_t* label, std::vector<std::wstring> names, int chosen, std::function<void(int)> change) {
    FormRow r;
    r.field.kind = Field::Kind::Choice, r.field.label = pfe::tr(label), r.field.chosen = chosen;
    for (size_t i = 0; i < names.size(); ++i) r.field.options.push_back({std::move(names[i]), Value::number(int64_t(i)), -1});
    r.change = [change = std::move(change)](const Value& v) { change(int(v.integer().value_or(0))); };
    return r;
}

// ------------------------------------------------------------------ controls

struct FormView::Control {
    FormRow row;
    kit::Label label;
    std::unique_ptr<draw::View> control;       // the field's
    std::vector<std::unique_ptr<kit::Button>> buttons;
    std::wstring shown;                        // a text's, as the document has it
    // (a control that goes while its own event runs is kept until the event ended)
};

namespace {
constexpr int kLabelW = 124, kRowH = 30, kGap = 6, kIndent = 14, kLinesH = 130;

// What a number field holds now: typed text past the range is the range's end, no text its nearest to 0.
int64_t numberOf(const std::wstring& t, int64_t lo, int64_t hi) {
    const bool minus = !t.empty() && t[0] == L'-';
    int64_t v = 0;
    for (wchar_t ch : t)
        if (ch >= L'0' && ch <= L'9') v = std::min<int64_t>(v * 10 + (ch - L'0'), 99999999999LL);
    return std::clamp(minus ? -v : v, lo, hi);
}
}  // namespace

FormView::FormView() = default;
FormView::~FormView() = default;

void FormView::setRows(std::vector<FormRow> rows) {
    int focused = -1;
    for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i]->control && rows_[i]->control->hasFocus()) focused = int(i);
    // The old controls leave the window now and go after the event: the change can come from one of them.
    auto old = std::make_shared<std::vector<std::unique_ptr<Control>>>(std::move(rows_));
    rows_.clear();
    for (auto& c : *old) {
        c->row.change = nullptr;
        if (c->label.parent()) c->label.parent()->remove(c->label);
        if (c->control && c->control->parent()) c->control->parent()->remove(*c->control);
        for (auto& b : c->buttons)
            if (b->parent()) b->parent()->remove(*b);
    }
    app().later([old] {});

    for (FormRow& r : rows) {
        rows_.push_back(std::make_unique<Control>());
        Control* c = rows_.back().get();
        c->row = std::move(r);
        const FormRow& row = c->row;
        const Field& f = row.field;
        if (row.kind == FormRow::Kind::Note || row.kind == FormRow::Kind::Heading) {
            c->label.setText(row.text);
            c->label.setWrap(row.kind == FormRow::Kind::Note);
            c->label.setTone(row.kind == FormRow::Kind::Heading ? kit::LabelTone::Normal : row.warn ? kit::LabelTone::Warn : kit::LabelTone::Dim);
            if (row.kind == FormRow::Kind::Heading) c->label.setFont(draw::FontDesc{draw::Face::Ui, kit::px(15), true});
            add(c->label, {});
            continue;
        }
        if (row.kind == FormRow::Kind::Buttons) {
            for (const auto& [text, run] : row.buttons) {
                c->buttons.push_back(std::make_unique<kit::Button>(text, kit::Tone::Normal, [run = run] { app().later(run); }));
                add(*c->buttons.back(), {});
            }
            continue;
        }
        const auto changed = [c](const Value& v) {
            if (c->row.change) c->row.change(v);
        };
        if (f.kind == Field::Kind::Check) {
            auto box = std::make_unique<kit::CheckBox>(f.label, f.checked, [changed](bool on) { changed(Value::boolean(on)); });
            box->setPlainLabel(true);
            box->setTip(row.tip);
            c->control = std::move(box);
            add(*c->control, {});
            continue;
        }
        c->label.setText(f.label);
        c->label.setTone(kit::LabelTone::Dim);
        add(c->label, {});
        if (f.kind == Field::Kind::Choice) {
            std::vector<kit::DropdownItem> items;
            for (const pfe::triggers::Option& o : f.options) {
                kit::DropdownItem it{o.name};
                if (o.player >= 0) it.swatch = mapwin::playerColor(o.player);
                items.push_back(std::move(it));
            }
            auto list = std::make_unique<kit::Dropdown>(std::move(items), f.chosen);
            list->searchable = f.options.size() > 12;
            list->wheelSteps = false;  // (the wheel scrolls the form)
            list->setTip(row.tip);
            list->onChange = [c, changed](int i) {
                if (i >= 0 && i < int(c->row.field.options.size())) changed(Value(c->row.field.options[size_t(i)].value));
            };
            c->control = std::move(list);
        } else {
            auto field = std::make_unique<kit::TextField>();
            kit::TextField* t = field.get();
            t->setTip(row.tip);
            if (f.kind == Field::Kind::Number) {
                const int64_t lo = f.lo, hi = f.hi;
                t->setFilter([lo](wchar_t ch) { return (ch >= L'0' && ch <= L'9') || (ch == L'-' && lo < 0); });
                t->setMaxLength(11);
                t->setText(std::to_wstring(f.number));
                t->onChange = [t, lo, hi, changed] {
                    if (!t->text().empty() && t->text() != L"-") changed(Value::number(numberOf(t->text(), lo, hi)));
                };
                t->onFocusLost = [t, lo, hi, changed] {
                    const std::wstring want = std::to_wstring(numberOf(t->text(), lo, hi));
                    if (t->text() == want) return;
                    t->setText(want);
                    changed(Value::number(numberOf(want, lo, hi)));
                };
            } else {
                t->setMultiline(f.lines);
                t->setWrap(f.lines);
                t->setMaxLength(f.maxLength);
                c->shown = widen(f.text);
                t->setText(c->shown);
                const auto send = [c, t, changed] {
                    if (t->text() == c->shown) return;
                    c->shown = t->text();
                    std::string s = narrow(c->shown);
                    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
                    changed(Value::string(std::move(s)));
                };
                if (row.whenLeft) t->onFocusLost = send, t->onEnter = send;
                else t->onChange = send;
            }
            c->control = std::move(field);
        }
        add(*c->control, {});
    }
    place();
    if (focused >= 0 && focused < int(rows_.size()) && rows_[size_t(focused)]->control) rows_[size_t(focused)]->control->focus();
    invalidate();
}

void FormView::resized() { place(); }

void FormView::place() {
    if (placing_ || width() <= 0) return;
    placing_ = true;
    draw::Canvas& m = ui::kit_sdl::measuringCanvas();
    const int W = width() - kit::px(8), gap = kit::px(kGap), rowH = kit::px(kRowH), labelW = kit::px(kLabelW);
    int y = 0;
    for (auto& c : rows_) {
        const Field& f = c->row.field;
        switch (c->row.kind) {
        case FormRow::Kind::Note: {
            const int h = c->label.preferredHeight(m, W) + kit::px(2);  // (the tails of a g and a y)
            c->label.setFrame({0, y, W, y + h});
            y += h + gap;
            continue;
        }
        case FormRow::Kind::Heading:
            if (y) y += gap;
            c->label.setFrame({0, y, W, y + rowH});
            y += rowH + gap / 2;
            continue;
        case FormRow::Kind::Buttons: {
            int x = 0;
            for (auto& b : c->buttons) {
                const int w = std::min(W, b->preferredWidth(m));
                if (x && x + w > W) x = 0, y += rowH + gap;
                b->setFrame({x, y, x + w, y + rowH});
                x += w + gap;
            }
            y += rowH + gap;
            continue;
        }
        default: break;
        }
        const int left = kit::px(kIndent) * f.indent, h = f.lines ? kit::px(kLinesH) : rowH;
        if (f.kind == Field::Kind::Check) {
            c->control->setFrame({left, y, W, y + h});
        } else {
            c->label.setFrame({left, y, labelW, y + rowH});
            const int right = f.kind == Field::Kind::Number ? std::min(W, labelW + kit::px(120)) : W;
            c->control->setFrame({labelW, y, std::max(labelW + 1, right), y + h});
        }
        y += h + gap;
    }
    if (height() != y) setSize(width(), y);
    placing_ = false;
}

}  // namespace pfapp
