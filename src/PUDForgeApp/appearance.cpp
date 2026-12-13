// The theme and the accent: kit::setThemeColors (the kit's port of StarDraft's setThemeColors) with the user's choice,
// saved as View/Theme (0 dark, 1 light, 2 Automatic) and View/Accent (an index of kit::kAccents), or View/AccentAuto
// (the system's accent color: system_look.h).

#include "appearance.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <functional>

#include "app.h"
#include "app_commands.h"
#include "main_window.h"
#include "sdl_host.h"
#include "system_look.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

ThemeMode gMode = ThemeMode::Dark;
int gAccent = 0;
bool gAccentAuto = false;
bool gSnapshot = false;  // a snapshot's look does not depend on the computer

// The desktop portal's scheme first (Linux: SDL does not read every desktop's), else SDL's.
bool systemIsLight() {
    if (const int scheme = portalColorScheme()) return scheme == 2;
    return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT;
}

// The tokens for the theme and the accent: Automatic gives the nearest of the eight when the system's hue is near one,
// else the system's own hue (SHL-100: at the blue's lightness and chroma).
void setColors() {
    const bool light = gMode == ThemeMode::Light || (gMode == ThemeMode::System && systemIsLight());
    double hue = -1;
    const int accent = gAccentAuto && !gSnapshot ? systemAccent(hue) : gAccent;
    kit::setThemeColors(light, accent, hue);
}

void apply() {
    setColors();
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
    gAccentAuto = !snapshot && givenAccent < 0 && app().number("View/AccentAuto", 0) != 0;
    gSnapshot = snapshot;
    setColors();
}

void watchSystemTheme() {
    if (!app().host) return;
    app().host->setSystemThemeHook([] {
        if (gMode == ThemeMode::System || gAccentAuto) apply();
    });
    // The portal's changes (Linux): SDL hears only its own; the accent color has no SDL event anywhere.
    watchSystemLook();
    static std::function<void()> poll;
    poll = [] {
        if (systemLookChanged() && (gMode == ThemeMode::System || gAccentAuto)) apply();
        if (app().host) app().host->timer(2000, poll);
    };
    if (!gSnapshot) app().host->timer(2000, poll);
}

int systemAccent(double& hue) {
    hue = -1;
    uint8_t r = 0, g = 0, b = 0;
    if (!systemAccentColor(r, g, b)) return 0;
    const int found = kit::nearestAccent(draw::rgb(r, g, b), 15, hue);
    if (found >= 0) {
        hue = -1;
        return found;
    }
    return 0;
}

bool accentAutomatic() { return gAccentAuto; }

void setAccentAutomatic(bool on) {
    gAccentAuto = on;
    app().setNumber("View/AccentAuto", on ? 1 : 0);
    apply();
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
    gAccentAuto = false;
    app().setNumber("View/AccentAuto", 0);
    app().setNumber("View/Accent", gAccent);
    apply();
}

}  // namespace pfapp
