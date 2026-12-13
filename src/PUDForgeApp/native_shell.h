#pragma once
// The system's own shell where it has one (SHL-34, RND-69; StarDraft's sdl_native_menus.inc and mac_menus.mm). On
// macOS: the menu bar at the top of the screen in place of the window's (the same menus, buildMenus), the
// application menu (About, Settings, Hide, Quit) and the Window menu (the open maps), context menus as NSMenu, the
// title bar's document (the proxy icon and the edited dot), and the Mac key symbols in menus, tooltips and key hints
// ("Ctrl+Shift+S" shows as "⇧⌘S": the host gives Command as the kit's Ctrl). On Windows and Linux every function here
// does nothing and every text stays as it is: the window keeps its own menu bar.

#include <string>

struct SDL_Window;

namespace pfapp {

// From here on the system's menus (main.cpp: a run with a window; never a snapshot, which has no Cocoa window). False
// where the system has none.
void useNativeShell();
// The menu bar is the system's: the window's own is hidden (MainWindow::layout).
bool nativeMenuBar();
// The menus changed (MainWindow::menusChanged): the system's menu bar is made again. A menu reads its items again each
// time it opens, so its checks and gray items are those of the moment.
void nativeMenusChanged();
// The title bar's document (App::updateTitle): the map's file (empty: none) and whether it has changes.
void nativeDocumentChanged(SDL_Window* window, const std::string& path, bool edited);

// The keys in a text as this system shows them. macOS: "Ctrl+Shift+S" is "⇧⌘S", "Alt+drag" "⌥-drag", "Del" "⌦" (with
// `whole`, the text is one shortcut, so a key with no modifier changes too). Elsewhere: the text as it is.
std::wstring keysText(const std::wstring& text, bool whole = false);

}  // namespace pfapp
