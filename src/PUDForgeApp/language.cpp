#include "language.h"

#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_stdinc.h>

#include <cstdlib>
#include <cstring>

#include "app.h"
#include "canvas_imgui.h"

namespace pfapp {
namespace {

const UiLanguage* gInUse = nullptr;

const UiLanguage* byCode(const std::string& code) {
    size_t n = 0;
    const UiLanguage* all = uiLanguages(n);
    for (size_t i = 0; i < n; ++i)
        if (code == all[i].code) return &all[i];
    return nullptr;
}

// The system's first preferred language that has a table (only the first: a second choice is a guess), else English.
const UiLanguage* systemLanguage() {
    const UiLanguage* found = nullptr;
    int n = 0;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&n)) {
        if (n > 0 && locales[0] && locales[0]->language) found = byCode(locales[0]->language);
        SDL_free(locales);
    }
    return found ? found : byCode("en");
}

// The canvas's translator (kit_sdl::setTextTranslator): a text drawn as it is written, not yet through tr(), is
// translated where it is drawn too, as StarDraft's sdlTranslate does.
bool translate(std::wstring_view text, std::wstring& out) {
    const std::wstring en(text);
    const wchar_t* t = pfe::tr(en.c_str());
    if (t == en.c_str() || en == t) return false;
    out = t;
    return true;
}

}  // namespace

void chooseUiLanguage(const std::string& given) {
    std::string code = given;
    if (code.empty())
        if (const char* e = std::getenv("PUDFORGE_LANG"); e && *e) code = e;
    if (code.empty()) code = uiLanguageSetting();
    const UiLanguage* lang = code == "auto" ? systemLanguage() : byCode(code);
    if (!lang) lang = byCode("en");
    gInUse = lang;
    pfe::setUiLanguage(lang ? lang->rows : nullptr, lang ? lang->count : 0);
    ui::kit_sdl::setTextTranslator(lang && lang->count ? translate : nullptr);
}

std::string uiLanguageSetting() { return appIfAny() ? app().text("View/Language", "auto") : std::string("auto"); }
void setUiLanguageSetting(const std::string& code) { app().setText("View/Language", code); }
std::string uiLanguageInUse() { return gInUse ? gInUse->code : "en"; }

}  // namespace pfapp
