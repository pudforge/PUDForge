#pragma once
// What the File, Tools and Help dialogs share: a view placed by a function, a dialog run at its content's size, the
// four tilesets' names and a page opened in the system's browser.

#include <SDL3/SDL.h>

#include <functional>
#include <string>

#include "app.h"
#include "dialog.h"
#include "main_window.h"
#include "theme.h"

namespace pfapp {

// A view that places its children with `place` when it is resized and paints with `draw`: the dialogs' content,
// where a Form alone cannot hold a preview or a list beside its rows.
class Pane : public ui::draw::View {
public:
    std::function<void(Pane&)> place;
    std::function<void(ui::draw::Canvas&)> draw;
    void resized() override {
        if (place) place(*this);
    }
    void paint(ui::draw::Canvas& c) override {
        if (draw) draw(c);
    }
};

// Runs `d` over the main window with its content `w` x `h` pixels, and returns the button that closed it.
inline int runDialog(ui::kit::Dialog& d, const std::wstring& title, int w, int h) {
    namespace kit = ui::kit;
    if (!app().main) return kit::kDialogClosed;
    const kit::DialogInsets in;
    return d.run(*app().main, title, {w + kit::px(in.left + in.right), h + kit::px(in.top + in.gap + kit::kButtonH + in.bottom)});
}

inline const wchar_t* tilesetName(int tileset) {
    static const wchar_t* const kNames[] = {L"Forest", L"Winter", L"Wasteland", L"Swamp"};
    return tileset >= 0 && tileset < 4 ? kNames[tileset] : L"?";
}

// Before a save (tools_dialogs.cpp): asks to place the start locations a map with units lacks.
void offerStartLocations(Document& d);

// A page or a local file (file:///...) in the system's browser.
inline bool openUrl(const std::string& url) { return SDL_OpenURL(url.c_str()); }

}  // namespace pfapp
