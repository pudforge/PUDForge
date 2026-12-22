#include "dialogs.h"

#include <deque>
#include <SDL3/SDL.h>

#include "app.h"
#include "canvas_imgui.h"
#include "check_box.h"
#include "label.h"
#include "res/ui_icons.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

const std::vector<FileFilter> kPudFilters = {{"Warcraft II maps (*.pud)", "pud;PUD"}, {"All files", "*"}};

namespace {

// A text that wraps, sized for the dialog before its window paints: measured in the UI font, as its label draws it (a
// guess of 7 px a character and 20 a line left a long text a third of its window empty), else guessed.
draw::Point textSize(const std::wstring& t, int width) {
    if (const draw::Point m = ui::kit_sdl::measureText(t, width, draw::kWrap); m.y > 0) return {width, m.y};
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

namespace {

// The message box's content: the kind's icon at the left (32 px, in its color), the text wrapped beside it.
class MessageContent : public draw::View {
public:
    MessageContent(const std::wstring& text, MsgIcon icon) : label_(text), icon_(icon) {
        label_.setWrap(true);
        add(label_, {});
    }
    static constexpr int kIconW = 32, kIconGap = 12;
    bool hasIcon() const { return icon_ != MsgIcon::None; }
    int textH = 0;  // the text's height: one or two lines are centered on the icon
    void resized() override {
        const int x = hasIcon() ? kit::px(kIconW + kIconGap) : 0, y = textH > 0 && textH < height() ? (height() - textH) / 2 : 0;
        label_.setFrame({x, y, std::max(x, width()), std::max(y, height() - y)});
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& th = kit::theme();
        UiIcon ico = UiIcon::Info;
        draw::Color col = th.accent;
        switch (icon_) {
        case MsgIcon::Error: ico = UiIcon::Error, col = th.bad; break;
        case MsgIcon::Warning: ico = UiIcon::Warning, col = th.warn; break;
        case MsgIcon::Question: ico = UiIcon::Help; break;
        case MsgIcon::Info: break;
        default: return;
        }
        const int s = kit::px(kIconW);
        c.icon({0, 0, s, s}, int(ico), col, s);
    }

private:
    kit::Label label_;
    MsgIcon icon_;
};

}  // namespace

int ask(const std::wstring& title, const std::wstring& text, std::vector<kit::DialogButton> buttons, MsgIcon icon) {
    if (!app().main || !app().host) return buttons.empty() ? kit::kDialogClosed : buttons.front().result;
    if (icon == MsgIcon::Automatic) icon = buttons.size() > 1 ? MsgIcon::Question : MsgIcon::Info;
    MessageContent content(text, icon);
    const int w = kit::px(420), iconW = content.hasIcon() ? kit::px(MessageContent::kIconW + MessageContent::kIconGap) : 0;
    const draw::Point ts = textSize(text, w);
    const int h = std::max(ts.y, content.hasIcon() ? kit::px(MessageContent::kIconW) : 0);
    content.textH = ts.y;
    content.setSize(iconW + ts.x, h);
    kit::Dialog d;
    d.setContent(content);
    d.setButtons(std::move(buttons));
    return d.run(*app().main, title, {iconW + w + kit::px(32), h + kit::px(16 + 24 + 28 + 16)});
}

int askWithCheck(const std::wstring& title, const std::wstring& text, std::vector<kit::DialogButton> buttons, const std::wstring& check,
                 bool& checked, MsgIcon icon) {
    if (!app().main || !app().host) return buttons.empty() ? kit::kDialogClosed : buttons.front().result;
    if (icon == MsgIcon::Automatic) icon = buttons.size() > 1 ? MsgIcon::Question : MsgIcon::Info;
    MessageContent content(text, icon);
    kit::CheckBox box(check, checked);
    const int w = kit::px(420), iconW = content.hasIcon() ? kit::px(MessageContent::kIconW + MessageContent::kIconGap) : 0;
    const draw::Point ts = textSize(text, w);
    const int h = std::max(ts.y, content.hasIcon() ? kit::px(MessageContent::kIconW) : 0);
    content.textH = ts.y;
    const int boxH = kit::px(28);
    // The check under the text, in line with it (past the icon).
    draw::View pane;
    pane.add(content, {0, 0, iconW + ts.x, h});
    pane.add(box, {iconW, h + kit::px(12), iconW + ts.x, h + kit::px(12) + boxH});
    pane.setSize(iconW + ts.x, h + kit::px(12) + boxH);
    kit::Dialog d;
    d.setContent(pane);
    d.setButtons(std::move(buttons));
    const int r = d.run(*app().main, title, {iconW + w + kit::px(32), h + kit::px(12) + boxH + kit::px(16 + 24 + 28 + 16)});
    checked = box.on();
    return r;
}

void message(const std::wstring& title, const std::wstring& text, bool error) {
    ask(title, text, {{pfe::tr(L"OK"), 1, true, true}}, error ? MsgIcon::Error : MsgIcon::Info);
}

namespace {
std::deque<std::string> gPicks;  // --pick (main.cpp): the next dialogs' answers, in order

bool takePick(std::string& path) {
    if (gPicks.empty()) return false;
    path = gPicks.front();
    gPicks.pop_front();
    return true;
}
}  // namespace

void queuePick(const std::string& path) { gPicks.push_back(path); }

std::string openFileDialog(const std::vector<FileFilter>& filters, const std::string& folder) {
    if (std::string path; takePick(path)) return path;
    Pick p;
    const auto f = sdlFilters(filters);
    SDL_ShowOpenFileDialog(picked, &p, parent(), f.data(), int(f.size()), folder.empty() ? nullptr : folder.c_str(), false);
    return waitFor(p);
}

std::string saveFileDialog(const std::string& defaultName, const std::vector<FileFilter>& filters) {
    if (std::string path; takePick(path)) return path;
    Pick p;
    const auto f = sdlFilters(filters.empty() ? kPudFilters : filters);
    SDL_ShowSaveFileDialog(picked, &p, parent(), f.data(), int(f.size()), defaultName.empty() ? nullptr : defaultName.c_str());
    std::string path = waitFor(p);
    // The system's dialog adds no extension on every system; a map without one is not found by the game.
    if (!path.empty() && path.find('.', path.find_last_of("\\/") + 1) == std::string::npos && filters.empty()) path += ".pud";
    return path;
}

std::string pickFolder(const std::string& folder) {
    if (std::string path; takePick(path)) return path;
    Pick p;
    SDL_ShowOpenFolderDialog(picked, &p, parent(), folder.empty() ? nullptr : folder.c_str(), false);
    return waitFor(p);
}

}  // namespace pfapp
