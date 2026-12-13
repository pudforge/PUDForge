// The theme and the accent: kit::setThemeColors (the kit's port of StarDraft's setThemeColors) with the user's choice,
// saved as View/Theme (0 dark, 1 light, 2 Automatic) and View/Accent (an index of kit::kAccents).

#include "appearance.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "app.h"
#include "app_commands.h"
#include "main_window.h"
#include "sdl_host.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

ThemeMode gMode = ThemeMode::Dark;
int gAccent = 0;

bool systemIsLight() { return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT; }

void apply() {
    const bool light = gMode == ThemeMode::Light || (gMode == ThemeMode::System && systemIsLight());
    kit::setThemeColors(light, gAccent);
    if (app().host) app().host->themeChanged();
    if (app().main) {
        app().main->invalidate();
        app().main->menusChanged();
    }
}

void addThemeCommands() {
    auto always = [] { return true; };
    defineCommand("view.themeDark", "&Dark", "View/Theme", {}, [] { setThemeMode(ThemeMode::Dark); }, always,
                  [] { return gMode == ThemeMode::Dark; }, true);
    defineCommand("view.themeLight", "&Light", "View/Theme", {}, [] { setThemeMode(ThemeMode::Light); }, always,
                  [] { return gMode == ThemeMode::Light; }, true);
    defineCommand("view.themeSystem", "&Automatic (as the system)", "View/Theme", {}, [] { setThemeMode(ThemeMode::System); }, always,
                  [] { return gMode == ThemeMode::System; }, true);
}
MoreCommands registerTheme(addThemeCommands);

}  // namespace

void loadAppearance(const std::string& given, int givenAccent, bool snapshot) {
    int mode = snapshot ? 0 : app().number("View/Theme", 0), accent = snapshot ? 0 : app().number("View/Accent", 0);
    if (given == "dark") mode = 0;
    else if (given == "light") mode = 1;
    else if (given == "system") mode = 2;
    if (givenAccent >= 0) accent = givenAccent;
    gMode = ThemeMode(std::clamp(mode, 0, 2));
    gAccent = std::clamp(accent, 0, kit::kAccentCount - 1);
    kit::setThemeColors(gMode == ThemeMode::Light || (gMode == ThemeMode::System && systemIsLight()), gAccent);
}

void watchSystemTheme() {
    if (app().host)
        app().host->setSystemThemeHook([] {
            if (gMode == ThemeMode::System) apply();
        });
}

ThemeMode themeMode() { return gMode; }
int accentIndex() { return gAccent; }

void setThemeMode(ThemeMode m) {
    gMode = m;
    app().setNumber("View/Theme", int(m));
    apply();
}

void setAccent(int i) {
    gAccent = std::clamp(i, 0, kit::kAccentCount - 1);
    app().setNumber("View/Accent", gAccent);
    apply();
}

}  // namespace pfapp
