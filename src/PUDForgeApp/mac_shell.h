#pragma once
// The Cocoa half of the macOS shell (mac_shell.mm; native_shell.cpp makes the items). Plain C++ types only, so the C++
// side needs no Objective-C. The texts are UTF-8; every function runs on the UI thread. Only built on macOS.
//
// The keys: the menu bar shows each command's key, but the keys of the program's menus go to the window, where the
// view with the focus gets them first (a text field keeps Cmd+C) and then the keymap. Only the application menu's keys
// (Cmd+Q, Cmd+H, Option+Cmd+H, Cmd+,) and the Window menu's (Cmd+M) are the menus' own.

#include <string>
#include <vector>

struct SDL_Window;

namespace pfmac {

struct MenuItem {
    std::string title;
    std::string key;    // the key equivalent (one character, UTF-8: "s", a function key's character); empty: none
    unsigned mods = 0;  // kCmd, kShift, kOption, kControl
    int tag = 0;        // what pick() gets
    bool checked = false, enabled = true, separator = false;
    std::vector<MenuItem> sub;  // a submenu's items
};
constexpr unsigned kCmd = 1, kShift = 2, kOption = 4, kControl = 8;

// The application menu's and the Window menu's texts.
struct MenuTexts {
    std::string app, about, settings, services, hide, hideOthers, showAll, quit;
    std::string window, minimize, zoom, bringAll;
};

// The menu bar: the application menu (About and Settings pick `aboutTag` and `settingsTag`), one menu for each title
// in `menus`, then the Window menu. Each menu asks refresh(i) for its items as it opens (i: its place in `menus`; -1:
// the Window menu's own items, the open maps, between Zoom and Bring All to Front). A pick runs pick(tag) after the
// menu closed. Not while a menu is open (menuOpen): false, and the caller tries again later.
bool setMenuBar(const MenuTexts& texts, int aboutTag, int settingsTag, const std::vector<std::string>& menus,
                std::vector<MenuItem> (*refresh)(int menu), void (*pick)(int tag));
// A menu of the menu bar or a context menu is open.
bool menuOpen();
// A system dialog is open: a modal window, or a sheet on a window of the program.
bool dialogOpen();
// `items` as a context menu at the pointer; waits until it closes. The tag of the item picked, or -1: none.
int popupMenu(const std::vector<MenuItem>& items);

// The main window: full screen with the green button, no system tab bar (the program has its own map tabs).
void setupWindow(SDL_Window* window);
// The title bar's file (the proxy icon: Cmd+click shows its folders) and the edited dot.
void setWindowDocument(SDL_Window* window, const std::string& path, bool edited);

}  // namespace pfmac
