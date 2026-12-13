#include "dialogs.h"

#include <SDL3/SDL.h>

#include "app.h"
#include "label.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;

const std::vector<FileFilter> kPudFilters = {{"Warcraft II maps (*.pud)", "pud;PUD"}, {"All files", "*"}};

namespace {

// A text that wraps, sized for the dialog before there is a canvas to measure with.
draw::Point textSize(const std::wstring& t, int width) {
    int lines = 1, run = 0;
    const int perLine = std::max(20, width / kit::px(7));
    for (wchar_t ch : t) {
        if (ch == L'\n') ++lines, run = 0;
        else if (++run > perLine) ++lines, run = 0;
    }
    return {width, lines * kit::px(20)};
}

struct Pick {
    bool done = false;
    std::string path;
};

void SDLCALL picked(void* user, const char* const* list, int) {
    auto* p = static_cast<Pick*>(user);
    if (list && list[0]) p->path = list[0];
    p->done = true;
}

std::vector<SDL_DialogFileFilter> sdlFilters(const std::vector<FileFilter>& f) {
    std::vector<SDL_DialogFileFilter> out;
    for (const FileFilter& x : f) out.push_back({x.name, x.pattern});
    return out;
}

std::string waitFor(Pick& p) {
    if (app().host) app().host->waitUntil([&] { return p.done; });
    return p.path;
}

SDL_Window* parent() { return app().host ? app().host->mainWindow() : nullptr; }

}  // namespace

int ask(const std::wstring& title, const std::wstring& text, std::vector<kit::DialogButton> buttons) {
    if (!app().main || !app().host) return buttons.empty() ? kit::kDialogClosed : buttons.front().result;
    kit::Label label(text);
    label.setWrap(true);
    const int w = kit::px(420);
    const draw::Point ts = textSize(text, w);
    label.setSize(ts.x, ts.y);
    kit::Dialog d;
    d.setContent(label);
    d.setButtons(std::move(buttons));
    const int h = ts.y + kit::px(16 + 24 + 28 + 16);
    return d.run(*app().main, title, {w + kit::px(32), h});
}

void message(const std::wstring& title, const std::wstring& text, bool error) {
    (void)error;
    ask(title, text, {{L"OK", 1, true, true}});
}

std::string openFileDialog(const std::vector<FileFilter>& filters, const std::string& folder) {
    Pick p;
    const auto f = sdlFilters(filters);
    SDL_ShowOpenFileDialog(picked, &p, parent(), f.data(), int(f.size()), folder.empty() ? nullptr : folder.c_str(), false);
    return waitFor(p);
}

std::string saveFileDialog(const std::string& defaultName, const std::vector<FileFilter>& filters) {
    Pick p;
    const auto f = sdlFilters(filters.empty() ? kPudFilters : filters);
    SDL_ShowSaveFileDialog(picked, &p, parent(), f.data(), int(f.size()), defaultName.empty() ? nullptr : defaultName.c_str());
    std::string path = waitFor(p);
    // The system's dialog adds no extension on every system; a map without one is not found by the game.
    if (!path.empty() && path.find('.', path.find_last_of("\\/") + 1) == std::string::npos && filters.empty()) path += ".pud";
    return path;
}

std::string pickFolder(const std::string& folder) {
    Pick p;
    SDL_ShowOpenFolderDialog(picked, &p, parent(), folder.empty() ? nullptr : folder.c_str(), false);
    return waitFor(p);
}

}  // namespace pfapp
