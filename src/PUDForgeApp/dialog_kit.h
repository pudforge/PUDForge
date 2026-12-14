#pragma once
// What the File, Tools and Help dialogs share: a view placed by a function, a dialog run at its content's size, the
// four tilesets' names and a page opened in the system's browser.

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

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
// F1 in a dialog: the user guide's part about it, by its (English) title (help_dialogs.cpp).
void openHelpForDialog(const std::wstring& title);

inline int runDialog(ui::kit::Dialog& d, const std::wstring& title, int w, int h) {
    namespace kit = ui::kit;
    if (!app().main) return kit::kDialogClosed;
    if (!d.onHelp) d.onHelp = [title] { openHelpForDialog(title); };
    const kit::DialogInsets in;
    return d.run(*app().main, title, {w + kit::px(in.left + in.right), h + kit::px(in.top + in.gap + kit::kButtonH + in.bottom)});
}

inline const wchar_t* tilesetName(int tileset) {
    static const wchar_t* const kNames[] = {L"Forest", L"Winter", L"Wasteland", L"Swamp"};
    return tileset >= 0 && tileset < 4 ? kNames[tileset] : L"?";
}

// Before a save (tools_dialogs.cpp): asks to place the start locations a map with units lacks: Place Them, Save Anyway
// or Cancel, with "Do not ask again" (StarDraft's VIEW-61). false: Cancel (no save).
bool offerStartLocations(Document& d);

// The shared prompts (prompts.cpp; StarDraft's text, number and list prompts): a dialog that asks for one thing.
struct TextPromptOptions {
    std::wstring ok;           // the OK button's text (empty: "OK")
    std::wstring placeholder;  // the field's cue while it is empty
    std::wstring hint;         // the line under the field while nothing is wrong
    size_t maxLength = 0;      // 0: no limit
    bool allowEmpty = false;
    // Empty: the text is fine; else why not (shown under the field, OK gray).
    std::function<std::wstring(const std::wstring&)> check;
};
// false: cancelled (`text` unchanged).
bool promptText(const std::wstring& title, const std::wstring& label, std::wstring& text, const TextPromptOptions& o = {});
bool promptNumber(const std::wstring& title, const std::wstring& label, int& value, int lo, int hi);
// The index of the item picked from a list with a search box (every typed word matches), starting on `current`; -1:
// cancelled.
int pickFromList(const std::wstring& title, const std::vector<std::wstring>& items, int current = -1, const std::wstring& placeholder = {});

// A page or a local file (file:///...) in the system's browser.
inline bool openUrl(const std::string& url) { return SDL_OpenURL(url.c_str()); }
// The PUDForge server on Discord (the start page's link and Help > Discord).
constexpr char kDiscordUrl[] = "https://discord.gg/eAfbGcznb";

}  // namespace pfapp
