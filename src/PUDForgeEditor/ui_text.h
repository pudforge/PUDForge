#pragma once

// The user-visible texts and their translation: StarDraft's tr() (apps/editor/ui_lang.h there). The key is the
// English text itself, written where it is used, so code reads as it shows and a text needs no id: tr(L"Save changes?")
// is the translation of that text in the language in use, or the text itself when there is none (English, a text no
// table has, a name). A language is a table of English and translated pairs; there are none yet, so tr() returns its
// argument, and the decision (docs/REWRITE.md, "Strings") is that new user-visible text goes through tr() while the
// rest stays where it is until a translation is planned.
//
// A format string is translated before it is filled: format(tr(L"%d units owned by %ls"), n, who), so the translator
// sees the whole sentence and can move its holes.

#include <string>
#include <string_view>
#include <unordered_map>

namespace pfe {

// One translated text: the English key and the language's text.
struct UiText {
    const wchar_t* en;
    const wchar_t* text;
};

namespace detail {
inline std::unordered_map<std::wstring_view, const wchar_t*>& uiTable() {
    static std::unordered_map<std::wstring_view, const wchar_t*> table;
    return table;
}
}  // namespace detail

// The language in use, as its pairs (static storage: they are kept as pointers); none: English.
inline void setUiLanguage(const UiText* rows, size_t count) {
    auto& t = detail::uiTable();
    t.clear();
    for (size_t i = 0; i < count; ++i)
        if (rows[i].en && rows[i].text) t.emplace(rows[i].en, rows[i].text);
}

// The translation of an English text (a pointer into the table, or the text itself: valid as long as it was).
inline const wchar_t* tr(const wchar_t* english) {
    const auto& t = detail::uiTable();
    if (!english || t.empty()) return english;
    const auto it = t.find(std::wstring_view(english));
    return it == t.end() ? english : it->second;
}

inline std::wstring tr(const std::wstring& english) {
    return detail::uiTable().empty() ? english : std::wstring(tr(english.c_str()));
}

}  // namespace pfe
