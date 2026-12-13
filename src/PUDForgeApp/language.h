#pragma once
// The program's languages (StarDraft's SHL-104 to SHL-108): English, and a table per language that
// scripts/ui_lang_gen.py makes from res/lang/<code>.tsv into res/lang/languages.cpp. pfe::tr() (ui_text.h) gives a
// text in the language in use. The language is chosen once, at the start, from the setting View/Language ("auto": the
// system's first preferred language when there is a table for it, else English); a change in Options asks to restart.

#include <cstddef>
#include <string>

#include "ui_text.h"

namespace pfapp {

struct UiLanguage {
    const char* code;      // "en", "de", ...
    const wchar_t* name;   // in its own language
    const pfe::UiText* rows;
    size_t count;
};

// Every language the program has, English first (res/lang/languages.cpp, generated).
const UiLanguage* uiLanguages(size_t& count);

// At the start, before the first window: the language of the setting, or `given` (--lang, or PUDFORGE_LANG; not saved).
void chooseUiLanguage(const std::string& given);
// The setting ("auto" or a code) and the language in use (a code).
std::string uiLanguageSetting();
void setUiLanguageSetting(const std::string& code);
std::string uiLanguageInUse();

}  // namespace pfapp
