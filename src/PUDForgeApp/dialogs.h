#pragma once
// The small questions every part of the program asks: a message, a choice of buttons, a file or a folder. The file
// dialogs are the system's own (SDL's), and each call waits for the answer with the program still drawing.

#include <memory>
#include <string>
#include <vector>

#include "dialog.h"
#include "ui_text.h"

namespace pfapp {

// The icon at the left of a message box (StarDraft SHL-120): Automatic is Question for a choice of buttons, else Info.
enum class MsgIcon { Automatic, None, Error, Warning, Question, Info };

void message(const std::wstring& title, const std::wstring& text, bool error = false);
// The button's result; the cancel button's (or kDialogClosed) when the window is closed. A button's "&" marks its
// access key: typing the letter presses it.
int ask(const std::wstring& title, const std::wstring& text, std::vector<ui::kit::DialogButton> buttons, MsgIcon icon = MsgIcon::Automatic);
// ask() with a check box under the text ("Do not ask again"): `checked` gives its start and gets what it was when the
// dialog closed.
int askWithCheck(const std::wstring& title, const std::wstring& text, std::vector<ui::kit::DialogButton> buttons, const std::wstring& check,
                 bool& checked, MsgIcon icon = MsgIcon::Automatic);
inline bool confirm(const std::wstring& title, const std::wstring& text, const std::wstring& yes) {
    return ask(title, text, {{yes, 1, true}, {pfe::tr(L"Cancel"), 0, false, true}}) == 1;
}

struct FileFilter {
    const char* name;     // "Warcraft II maps"
    const char* pattern;  // "pud;PUD"
};
// UTF-8 paths; empty: cancelled.
std::string openFileDialog(const std::vector<FileFilter>& filters, const std::string& folder = {});
std::string saveFileDialog(const std::string& defaultName, const std::vector<FileFilter>& filters = {});
// --pick <path> (a recording, main.cpp): the next file or folder dialog returns this path and does not show.
void queuePick(const std::string& path);
std::string pickFolder(const std::string& folder = {});

extern const std::vector<FileFilter> kPudFilters;

// Tools > AI Scripts, at script `start` (the Players page opens it at the script a player has): the AI Scripts
// workspace of the map open, or with no map a window (showAiScriptsWindow).
void showAiScripts(int start = 0);
void showAiScriptsWindow(int start = 0);
// The AI scripts' list and listing (tools_dialogs.cpp), in the AI Scripts workspace or a window.
class AiScriptsView : public ui::draw::View {
public:
    virtual void select(int script) = 0;
    virtual void focusList() = 0;
};
std::unique_ptr<AiScriptsView> makeAiScriptsView();

}  // namespace pfapp
