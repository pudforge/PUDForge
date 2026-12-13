#pragma once
// The hover tooltips (StarDraft's views_tip.inc and sdl_tips.inc), and Report Feedback on whatever is under a right
// click (StarDraft's sdlPopupMenu and sdlWindowRightClick). The host says where the mouse is (SdlHost::setHoverHook)
// and which right clicks no view took (SdlHost::setRightClickHook); these do the rest.

#include <string>
#include <vector>

#include "menu.h"
#include "view.h"

namespace pfapp {

// SdlHost::setHoverHook's function: the tip under the mouse shows after a wait, as StarDraft's does.
void tipHover(ui::draw::View& root, ui::draw::Point pt, const std::wstring& tip, bool reset);
// The text the tooltip window shows now (empty: none). For tests and snapshots.
const std::wstring& shownTip();

// What Report Feedback calls the thing at `at` in `root`: the first view from the one under the point up that has a
// name (its feedbackName, else a panel's name), else `fallback`.
std::wstring feedbackNameAt(ui::draw::View& root, ui::draw::Point at, const std::wstring& fallback);
// A context menu: `items`, a line, then "Report Feedback on <on>...". Every context menu of the program opens this way.
void contextMenu(ui::draw::View& from, ui::draw::Point at, std::vector<ui::kit::MenuItem> items, const std::wstring& on);
// SdlHost::setRightClickHook's function, and the main window's right click that no view took: a menu with only the
// feedback item, about the thing under the mouse (else the window's title). Not on a text field, which has its own.
void windowRightClick(ui::draw::View& root, ui::draw::Point at, const std::wstring& title);
// Help > Report an Issue about `on` (empty: about nothing in particular): its text starts with the thing's name.
void reportFeedback(const std::wstring& on);

}  // namespace pfapp
