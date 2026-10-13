// Report an Issue: from the Help menu, from every right-click menu, and for a
// crash, from the next start.

#pragma once

#include <windows.h>

#include <string>

namespace pfwin {

/// Ask what happened and send it to the issue list. Modal; says how it went.
///
/// `about` is what was right-clicked to get here, empty from the Help menu. It
/// names the window and leads the issue's title, so a report that says "this
/// is wrong" still says what "this" was.
///
/// Nothing secret is compiled in. It posts to the same Worker the Discord
/// command uses, and that holds the GitHub token - see Report.cpp for why the
/// alternative is not an alternative.
void ShowReportIssue(HWND owner, HINSTANCE instance, const std::wstring& about = {});

/// File one issue. `summary` becomes the title, `log` the folded block under it.
/// Blocks for up to twenty seconds.
/// @param answer the issue's address, or why it was not filed
/// @return whether the issue was filed
bool SendReport(const std::wstring& summary, const std::wstring& log,
                std::wstring& answer);

/// The home folder written as %USERPROFILE%, everywhere in `text`.
///
/// What leaves the machine is published, and a log full of the person's own
/// paths publishes their account name. The rest of a path is what makes a log
/// worth reading, so only the part that identifies them goes.
std::wstring WithoutHome(std::wstring text);

/// Show a context menu with "Report an Issue with <thing>..." at the end, and
/// handle that item here.
///
/// Every context menu goes through this, which is what makes the item be
/// everywhere rather than wherever somebody remembered it. `about` names the
/// thing; empty asks what is under `screen`.
/// @return the id picked, 0 for nothing or for the report item
int TrackContextMenu(HMENU menu, int x, int y, HWND owner,
                     const std::wstring& about = {});

/// Called by the message loop before it dispatches each message, so a menu
/// opened inside a dialog's own loop cannot count for the main window's next
/// right click.
void ReportBeforeDispatch(const MSG& msg);

/// A right-click that opened no menu gets one with only the report item.
///
/// Called by the message loop after each WM_RBUTTONUP, so a panel that has
/// nothing of its own to offer still offers this. The canvas, the ring and text
/// boxes are left alone: there a right click already means something.
void ReportAfterRightClick(const MSG& msg, HWND main);

/// Sent to a window to ask what is at a client point. `lparam` is a
/// `ReportQuery*`; the window fills `name` or leaves it empty.
constexpr UINT kMsgReportName = WM_APP + 60;
struct ReportQuery {
  POINT at;
  std::wstring name;
};

}  // namespace pfwin
