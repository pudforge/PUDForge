#pragma once
// The program's look (StarDraft's theme.inc and applyThemeSdl): the dark or the light theme, or Automatic (the
// system's, and again whenever the system's changes), and one of eight accent colors. A change applies at once to
// every window; the map, the minimap and the palettes are game pictures and stay as they are.

#include <string>

namespace pfapp {

enum class ThemeMode { Dark = 0, Light = 1, System = 2 };

// At the start, before the first window: the theme in the settings. `given` (--theme dark, light or system) and
// `givenAccent` (--accent 0 to 7; -1 none) are a snapshot's and are not saved; a snapshot without --theme is dark, so
// a picture does not depend on the computer it was made on.
void loadAppearance(const std::string& given, int givenAccent, bool snapshot);
// After the host exists: Automatic follows the system's changes.
void watchSystemTheme();

ThemeMode themeMode();
int accentIndex();
// Changes, saves and applies (every window paints again).
void setThemeMode(ThemeMode m);
void setAccent(int i);

}  // namespace pfapp
