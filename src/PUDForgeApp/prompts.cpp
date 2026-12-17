// The shared prompts (StarDraft's views_text_prompt.inc, views_number_prompt.inc and views_list_pick.inc): one text,
// one number or one pick from a searchable list, each a small dialog over the main window. A dialog that asks for one
// thing is one of these rather than a form put together where it is needed.

#include <algorithm>

#include "commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "form.h"
#include "label.h"
#include "list_view.h"
#include "text.h"
#include "text_field.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

bool promptText(const std::wstring& title, const std::wstring& label, std::wstring& text, const TextPromptOptions& o) {
    kit::TextField field;
    field.setText(text);
    field.model().selectAll();  // (typing replaces it)
    if (!o.placeholder.empty()) field.setPlaceholder(o.placeholder);
    if (o.maxLength) field.setMaxLength(o.maxLength);
    kit::Label why;
    why.setWrap(true);
    kit::Form form;
    form.setLabelWidth(70);
    form.addRow(label, field);
    form.addRow(L"", why);
    const int w = kit::px(420);
    form.setFrame({0, 0, w, 0});
    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{o.ok.empty() ? std::wstring(pfe::tr(L"OK")) : o.ok, 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    // An answer the caller turns down keeps OK gray, and says why under the field (the hint while it is empty).
    auto problem = [&] { return o.check ? o.check(field.text()) : std::wstring(); };
    auto refresh = [&] {
        const std::wstring p = problem();
        const bool good = p.empty() && (o.allowEmpty || !field.text().empty());
        d.setEnabledFor(1, good);
        const bool warn = !p.empty() && !field.text().empty();
        why.setText(warn ? p : o.hint), why.setTone(warn ? kit::LabelTone::Warn : kit::LabelTone::Dim);
    };
    field.onChange = refresh;
    field.onEnter = [&] {
        if (problem().empty() && (o.allowEmpty || !field.text().empty())) d.close(1);
    };
    refresh();
    d.setFirstFocus(&field);
    if (runDialog(d, title, w, form.contentHeight()) != 1) return false;
    text = field.text();
    return true;
}

bool promptNumber(const std::wstring& title, const std::wstring& label, int& value, int lo, int hi) {
    TextPromptOptions o;
    o.hint = format(pfe::tr(L"A whole number from %d to %d"), lo, hi);
    o.check = [&](const std::wstring& t) -> std::wstring {
        if (t.empty()) return {};
        size_t used = 0;
        long long v = 0;
        try {
            v = std::stoll(t, &used);
        } catch (...) {
            used = 0;
        }
        if (used != t.size()) return pfe::tr(L"Type digits only");
        if (v < lo || v > hi) return format(pfe::tr(L"Type a number from %d to %d"), lo, hi);
        return {};
    };
    std::wstring text = std::to_wstring(value);
    if (!promptText(title, label, text, o)) return false;
    value = std::stoi(text);
    return true;
}

int pickFromList(const std::wstring& title, const std::vector<std::wstring>& items, int current, const std::wstring& placeholder) {
    std::vector<int> rows;  // indices into items, after the search
    kit::TextField find;
    find.setPlaceholder(placeholder.empty() ? std::wstring(pfe::tr(L"Search")) : placeholder);
    kit::ListView list;
    kit::Label note;
    note.setTone(kit::LabelTone::Dim);
    kit::Dialog d;
    auto refresh = [&] {
        rows.clear();
        for (int i = 0; i < int(items.size()); ++i)
            if (pfe::matchesWords(items[size_t(i)], find.text())) rows.push_back(i);
        list.setCount(int(rows.size()));
        list.setScrollTop(0);
        // The current value stays picked while it matches, so Enter keeps it.
        int at = rows.empty() ? -1 : 0;
        for (size_t r = 0; r < rows.size(); ++r)
            if (rows[r] == current) at = int(r);
        if (at >= 0) list.selectOnly(at), list.ensureVisible(at);
        note.setText(rows.empty() ? std::wstring(pfe::tr(L"None")) : plural(int(rows.size()), L"item", L"items"));
        d.setEnabledFor(1, !rows.empty());
    };
    list.label = [&](int i) { return items[size_t(rows[size_t(i)])]; };
    list.onActivate = [&](int) { d.close(1); };
    list.onSelect = [&] { d.setEnabledFor(1, list.cursor() >= 0); };
    find.onChange = refresh;
    find.onEnter = [&] {
        if (!rows.empty()) d.close(1);
    };
    Pane pane;
    pane.add(find, {});
    pane.add(list, {});
    pane.add(note, {});
    pane.place = [&](Pane& p) {
        const int fh = kit::px(kit::kFieldH), g = kit::px(8), nh = kit::px(20);
        find.setFrame({0, 0, p.width(), fh});
        list.setFrame({0, fh + g, p.width(), p.height() - nh - g});
        note.setFrame({0, p.height() - nh, p.width(), p.height()});
    };
    d.setContent(pane);
    d.setButtons({{pfe::tr(L"OK"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    refresh();
    d.setFirstFocus(&find);
    if (runDialog(d, title, kit::px(380), kit::px(400)) != 1) return -1;
    const int row = list.cursor() >= 0 ? list.cursor() : 0;
    return row < int(rows.size()) ? rows[size_t(row)] : -1;
}

}  // namespace pfapp
