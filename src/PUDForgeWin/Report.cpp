// Report an Issue: what a user types here becomes an issue on the repo.
//
// It posts to the same Worker the Discord command talks to, which holds the
// GitHub token and files the issue. Nothing secret ships in the exe, which is
// the whole reason it goes the long way round: a token compiled into a program
// people download is a token those people have, and not committing it to git
// does nothing about that - the binary is the distribution.
//
// So the exe carries a URL. The worst anybody can do with it is file issues,
// which is what it is for, and the answer to abuse is a change at the Worker
// rather than a key to revoke and a release to push.

#include "Report.hpp"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <shlobj.h>
#include <winhttp.h>

#include <algorithm>
#include <string>
#include <utility>

#include "Log.hpp"
#include "Strings.hpp"
#include "resource.h"
#include "strings.h"
#include "version.h"

#pragma comment(lib, "winhttp.lib")

namespace pfwin {
namespace {

// The Worker's own address. Public on purpose; see the note at the top.
constexpr wchar_t kHost[] = L"pudforge-feedback.pudforge.workers.dev";
constexpr wchar_t kPath[] = L"/report";
// What the Worker keeps of a summary before it cuts it; the issue title is the
// first 120 of these.
constexpr size_t kSummaryLimit = 300;

/// Wide to UTF-8, because that is what the wire wants and what the issue is.
std::string Utf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()),
                                    nullptr, 0, nullptr, nullptr);
  std::string out(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), n,
                      nullptr, nullptr);
  return out;
}

std::wstring Wide(const std::string& text) {
  if (text.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()),
                                    nullptr, 0);
  std::wstring out(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), n);
  return out;
}

/// A JSON string, escaped. Hand-rolled because one object with three members is
/// not worth a JSON library, and everything that goes in it is text somebody
/// typed - so it is escaped properly rather than hopefully.
std::string JsonString(const std::string& text) {
  std::string out = "\"";
  for (const unsigned char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += char(c);
        }
    }
  }
  out += '"';
  return out;
}

/// Pull one string member out of the Worker's answer.
///
/// Enough of a parser for two known keys and no more. The Worker is ours and
/// answers `{"url": ...}` or `{"error": ...}`; anything else is reported as the
/// raw body, which is more use to somebody debugging than "unexpected reply".
std::string JsonMember(const std::string& body, const char* key) {
  const std::string needle = std::string("\"") + key + "\"";
  size_t at = body.find(needle);
  if (at == std::string::npos) return {};
  at = body.find(':', at + needle.size());
  if (at == std::string::npos) return {};
  at = body.find('"', at);
  if (at == std::string::npos) return {};
  std::string out;
  for (size_t i = at + 1; i < body.size(); i++) {
    if (body[i] == '\\' && i + 1 < body.size()) {
      const char c = body[++i];
      out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
      continue;
    }
    if (body[i] == '"') break;
    out += body[i];
  }
  return out;
}

/// POST the report. `answer` receives the issue's URL, or the reason it failed.
/// @return whether the issue was filed
bool Post(const std::string& body, std::wstring& answer) {
  // Named after the program and its version, so a stuck client can be told from
  // a current one in a log somewhere without asking the person.
  const std::wstring agent = std::wstring(L"PUDForge/") + PF_APP_VERSION_WSTR;
  HINTERNET session = WinHttpOpen(agent.c_str(),
                                  WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) { answer = L"No network."; return false; }

  // Twenty seconds all told. Long enough for a slow line, short enough that
  // somebody does not conclude the program has hung.
  WinHttpSetTimeouts(session, 10000, 10000, 10000, 20000);

  bool sent = false;
  HINTERNET connection = WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (connection) {
    HINTERNET request = WinHttpOpenRequest(
        connection, L"POST", kPath, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (request) {
      const wchar_t kType[] = L"Content-Type: application/json\r\n";
      if (WinHttpSendRequest(request, kType, DWORD(-1),
                             const_cast<char*>(body.data()), DWORD(body.size()),
                             DWORD(body.size()), 0) &&
          WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(request,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                            WINHTTP_NO_HEADER_INDEX);

        std::string reply;
        for (;;) {
          DWORD available = 0;
          if (!WinHttpQueryDataAvailable(request, &available) || !available) break;
          std::string chunk(size_t(available), '\0');
          DWORD read = 0;
          if (!WinHttpReadData(request, chunk.data(), available, &read)) break;
          reply.append(chunk, 0, size_t(read));
        }

        const std::string url = JsonMember(reply, "url");
        if (status >= 200 && status < 300 && !url.empty()) {
          answer = Wide(url);
          sent = true;
        } else {
          const std::string why = JsonMember(reply, "error");
          answer = why.empty() ? Wide(reply) : Wide(why);
          if (answer.empty()) answer = L"The server said " + std::to_wstring(status) + L".";
        }
      } else {
        answer = L"Could not reach the server.";
      }
      WinHttpCloseHandle(request);
    }
    WinHttpCloseHandle(connection);
  } else {
    answer = L"Could not reach the server.";
  }
  WinHttpCloseHandle(session);
  return sent;
}

/// The task dialog's own callback, so a clicked link opens.
///
/// A hyperlink in a task dialog is not a control that does anything by itself.
/// The dialog reports the click and the program decides; which is the right way
/// round, because "open this in a browser" is a decision and not a side effect.
HRESULT CALLBACK ReportLinkProc(HWND, UINT message, WPARAM, LPARAM lparam,
                                LONG_PTR) {
  if (message == TDN_HYPERLINK_CLICKED) {
    ShellExecuteW(nullptr, L"open", reinterpret_cast<const wchar_t*>(lparam),
                  nullptr, nullptr, SW_SHOWNORMAL);
  }
  return S_OK;
}

/// Say it worked, with the issue's address as something to click.
///
/// A message box would show the same URL as dead text, and an address somebody
/// has to retype is an address nobody visits. A task dialog carries links, so
/// this is one.
void SaySent(HWND owner, const std::wstring& url) {
  // The anchor is markup rather than prose, so it is built here; the sentences
  // around it are in the string table where a translator can reach them.
  const std::wstring content =
      Str(IDS_REPORT_SENT_FOLLOW) + L"\n<a href=\"" + url + L"\">" + url + L"</a>";
  const std::wstring title = Str(IDS_REPORT_TITLE);
  const std::wstring main = Str(IDS_REPORT_SENT_MAIN);

  TASKDIALOGCONFIG config = {};
  config.cbSize = sizeof(config);
  config.hwndParent = owner;
  config.dwFlags = TDF_ENABLE_HYPERLINKS | TDF_ALLOW_DIALOG_CANCELLATION;
  config.dwCommonButtons = TDCBF_OK_BUTTON;
  config.pszWindowTitle = title.c_str();
  config.pszMainIcon = TD_INFORMATION_ICON;
  config.pszMainInstruction = main.c_str();
  config.pszContent = content.c_str();
  config.pfCallback = ReportLinkProc;
  config.lpCallbackData = reinterpret_cast<LONG_PTR>(url.c_str());

  // Falls back to a message box if the task dialog cannot be had - an old
  // comctl32, or a manifest that did not take. The link is not clickable then,
  // which is worse but not useless.
  if (FAILED(TaskDialogIndirect(&config, nullptr, nullptr, nullptr))) {
    MessageBoxW(owner, Format(IDS_REPORT_SENT, url.c_str()).c_str(),
                title.c_str(), MB_OK | MB_ICONINFORMATION);
  }
}

INT_PTR CALLBACK ReportProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_INITDIALOG: {
      const auto* about = reinterpret_cast<const std::wstring*>(lparam);
      SetWindowLongPtrW(dialog, DWLP_USER, LONG_PTR(about));
      if (about && !about->empty()) {
        SetWindowTextW(dialog, Format(IDS_REPORT_TITLE_ABOUT, about->c_str()).c_str());
      }
      CheckDlgButton(dialog, IDC_REPORT_LOG, BST_CHECKED);
      SetDlgItemTextW(dialog, IDC_REPORT_VERSION,
                      Format(IDS_REPORT_VERSION, PF_APP_VERSION_WSTR).c_str());
      SetDlgItemTextW(dialog, IDC_REPORT_NOTE, Str(IDS_REPORT_HINT).c_str());
      SetFocus(GetDlgItem(dialog, IDC_REPORT_TEXT));
      return FALSE;   // focus set by hand
    }
    case WM_COMMAND: {
      const int id = LOWORD(wparam);
      if (id == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
      if (id != IDOK) return FALSE;

      wchar_t typed[4096] = {};
      GetDlgItemTextW(dialog, IDC_REPORT_TEXT, typed, ARRAYSIZE(typed));
      std::wstring said(typed);
      while (!said.empty() && iswspace(said.back())) said.pop_back();
      if (said.empty()) {
        SetDlgItemTextW(dialog, IDC_REPORT_NOTE, Str(IDS_REPORT_EMPTY).c_str());
        SetFocus(GetDlgItem(dialog, IDC_REPORT_TEXT));
        return TRUE;
      }

      const auto* about =
          reinterpret_cast<const std::wstring*>(GetWindowLongPtrW(dialog, DWLP_USER));
      const std::wstring summary =
          about && !about->empty() ? *about + L": " + said : said;
      // The Worker keeps 300 characters of the summary and 30,000 of the log,
      // so a report longer than the first travels whole in the second rather
      // than losing its end - which is where the steps usually are.
      std::wstring log;
      if (summary.size() > kSummaryLimit) log = summary + L"\r\n\r\n";
      if (IsDlgButtonChecked(dialog, IDC_REPORT_LOG) == BST_CHECKED) {
        log += Log::The().AsText();
      }

      // Sent on this thread, which stops the window for as long as it takes.
      // A wait cursor and a disabled button rather than a background thread:
      // the window has nothing else to do until it knows, and a person who
      // pressed Send once should not be able to press it four times.
      EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
      EnableWindow(GetDlgItem(dialog, IDCANCEL), FALSE);
      SetDlgItemTextW(dialog, IDC_REPORT_NOTE, Str(IDS_REPORT_SENDING).c_str());
      HCURSOR was = SetCursor(LoadCursorW(nullptr, IDC_WAIT));

      std::wstring answer;
      const bool sent = SendReport(summary, log, answer);

      SetCursor(was);
      EnableWindow(GetDlgItem(dialog, IDOK), TRUE);
      EnableWindow(GetDlgItem(dialog, IDCANCEL), TRUE);

      if (sent) {
        SaySent(dialog, answer);
        EndDialog(dialog, IDOK);
      } else {
        // The window stays open with the text still in it. Losing what somebody
        // wrote because the network was down is the one outcome worth avoiding.
        MessageBoxW(dialog, Format(IDS_REPORT_FAILED, answer.c_str()).c_str(),
                    Str(IDS_REPORT_TITLE).c_str(), MB_OK | MB_ICONWARNING);
        SetDlgItemTextW(dialog, IDC_REPORT_NOTE, Str(IDS_REPORT_HINT).c_str());
      }
      return TRUE;
    }
    default:
      return FALSE;
  }
}


/// A menu item's text without its accelerator mark, its shortcut or its dots.
std::wstring Plain(std::wstring text) {
  if (const size_t tab = text.find(L'\t'); tab != std::wstring::npos) text.resize(tab);
  std::wstring out;
  for (const wchar_t c : text) {
    if (c != L'&') out += c;
  }
  while (!out.empty() && (out.back() == L'.' || out.back() == L'\x2026' ||
                          out.back() == L':' || iswspace(out.back()))) {
    out.pop_back();
  }
  return out;
}

/// A name short enough to be a menu item and the start of a title.
std::wstring Short(std::wstring text) {
  if (const size_t line = text.find_first_of(L"\r\n"); line != std::wstring::npos) {
    text.resize(line);
  }
  text = Plain(text);
  if (text.size() > 48) text = text.substr(0, 47) + L"\x2026";
  return text;
}

std::wstring ClassOf(HWND window) {
  wchar_t name[64] = L"";
  GetClassNameW(window, name, ARRAYSIZE(name));
  return name;
}

bool IsClass(const std::wstring& cls, const wchar_t* name) {
  return _wcsicmp(cls.c_str(), name) == 0;
}

/// Whether a caption says anything: a swatch's "■" or an arrow is not a name.
bool Readable(const std::wstring& text) {
  return std::any_of(text.begin(), text.end(), [](wchar_t c) { return iswalpha(c) != 0; });
}

/// The tooltip a window shows at `at`, from this thread's tooltip controls.
std::wstring TipAt(HWND window, POINT at) {
  struct Search {
    HWND window;
    POINT at;
    std::wstring text;
  } search{window, at, {}};
  EnumThreadWindows(
      GetCurrentThreadId(),
      [](HWND tip, LPARAM lparam) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(lparam);
        if (!IsClass(ClassOf(tip), TOOLTIPS_CLASSW)) return TRUE;
        TTHITTESTINFOW hit = {};
        hit.hwnd = search.window;
        hit.pt = search.at;
        hit.ti.cbSize = sizeof(TOOLINFOW);
        if (!SendMessageW(tip, TTM_HITTESTW, 0, LPARAM(&hit))) return TRUE;
        wchar_t text[256] = L"";
        hit.ti.lpszText = text;
        SendMessageW(tip, TTM_GETTEXTW, ARRAYSIZE(text), LPARAM(&hit.ti));
        if (!Readable(text)) return TRUE;
        search.text = text;
        return FALSE;
      },
      LPARAM(&search));
  return search.text;
}

/// What is at `screen`: the thing itself where the window can say, else the
/// panel it is in. Only this thread's windows, so no message here can reach
/// into another process.
std::wstring ThingAt(POINT screen) {
  HWND window = WindowFromPoint(screen);
  if (!window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) {
    return Str(IDS_REPORT_THING_EDITOR);
  }
  POINT at = screen;
  ScreenToClient(window, &at);

  // A painted panel knows its own cells; ask it, then its parents.
  for (HWND w = window; w; w = GetParent(w)) {
    ReportQuery query{screen, {}};
    ScreenToClient(w, &query.at);
    SendMessageW(w, kMsgReportName, 0, LPARAM(&query));
    if (!query.name.empty()) return Short(query.name);
    if (!(GetWindowLongW(w, GWL_STYLE) & WS_CHILD)) break;
  }

  const std::wstring cls = ClassOf(window);
  wchar_t text[256] = L"";
  if (IsClass(cls, TOOLBARCLASSNAMEW)) {
    // The strip's buttons are menu commands, and the menu already names them.
    const int index = int(SendMessageW(window, TB_HITTEST, 0, LPARAM(&at)));
    TBBUTTON button = {};
    if (index >= 0 &&
        SendMessageW(window, TB_GETBUTTON, WPARAM(index), LPARAM(&button)) &&
        GetMenuStringW(GetMenu(GetAncestor(window, GA_ROOT)), UINT(button.idCommand),
                       text, ARRAYSIZE(text), MF_BYCOMMAND) > 0) {
      return Short(text);
    }
    return Str(IDS_REPORT_THING_TOOLBAR);
  }
  if (const std::wstring tip = TipAt(window, at); !tip.empty()) return Short(tip);
  if (IsClass(cls, WC_LISTBOXW)) {
    const LRESULT hit = SendMessageW(window, LB_ITEMFROMPOINT, 0, MAKELPARAM(at.x, at.y));
    if (!HIWORD(hit) && SendMessageW(window, LB_GETTEXTLEN, LOWORD(hit), 0) < 255 &&
        SendMessageW(window, LB_GETTEXT, LOWORD(hit), LPARAM(text)) > 0) {
      return Short(text);
    }
  }
  if (IsClass(cls, WC_LISTVIEWW)) {
    LVHITTESTINFO hit = {};
    hit.pt = at;
    if (ListView_HitTest(window, &hit) >= 0 && hit.iItem >= 0) {
      ListView_GetItemText(window, hit.iItem, 0, text, ARRAYSIZE(text));
      if (text[0]) return Short(text);
    }
  }
  if (IsClass(cls, WC_BUTTONW) || IsClass(cls, WC_STATICW) || IsClass(cls, WC_COMBOBOXW)) {
    if (GetWindowTextW(window, text, ARRAYSIZE(text)) > 0 && Readable(Short(text))) {
      return Short(text);
    }
  }
  if (IsClass(cls, STATUSCLASSNAMEW)) return Str(IDS_REPORT_THING_STATUS);

  // The panel, by its class, walking out from the window under the pointer.
  // The names are the ones each panel registers.
  const struct { const wchar_t* cls; UINT name; } kPanels[] = {
      {L"PUDForgeMap", IDS_REPORT_THING_MAP},
      {L"PUDForgeMinimap", IDS_REPORT_THING_MINIMAP},
      {L"PUDForgePalette", IDS_REPORT_THING_PALETTE},
      {L"PUDForgeForm", IDS_REPORT_THING_FORM},
      {L"PUDForgeTerrainPanel", IDS_REPORT_THING_TERRAIN},
      {L"PUDForgeUnitsPanel", IDS_REPORT_THING_UNITS},
  };
  for (HWND w = window; w; w = GetParent(w)) {
    const std::wstring name = ClassOf(w);
    for (const auto& panel : kPanels) {
      if (IsClass(name, panel.cls)) return Str(panel.name);
    }
    // A dialog: its caption is what the person calls it.
    if (name == L"#32770" && GetWindowTextW(w, text, ARRAYSIZE(text)) > 0) {
      return Short(text);
    }
    if (!(GetWindowLongW(w, GWL_STYLE) & WS_CHILD)) break;
  }
  return Str(IDS_REPORT_THING_EDITOR);
}

/// Set by every context menu, read by the message loop: whether the right
/// click it just dispatched already opened one.
bool g_menu_shown = false;

/// The id the report item carries. Above every menu command, so no menu it is
/// appended to can already be using it.
constexpr UINT kReportItem = 0xFEED;

}  // namespace

void ShowReportIssue(HWND owner, HINSTANCE instance, const std::wstring& about) {
  DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_REPORT), owner, ReportProc,
                  LPARAM(&about));
}

bool SendReport(const std::wstring& summary, const std::wstring& log,
                std::wstring& answer) {
  std::string body = "{\"summary\":" + JsonString(Utf8(summary));
  body += ",\"version\":" + JsonString(Utf8(PF_APP_VERSION_WSTR));
  if (!log.empty()) body += ",\"log\":" + JsonString(Utf8(WithoutHome(log)));
  body += "}";
  return Post(body, answer);
}

std::wstring WithoutHome(std::wstring text) {
  wchar_t* home = nullptr;
  if (SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &home) != S_OK) return text;
  const std::wstring from = home;
  CoTaskMemFree(home);
  if (from.size() < 4) return text;
  const std::wstring to = L"%USERPROFILE%";
  // Case-blind, because Windows paths are, and the log quotes whatever the
  // file dialog handed back.
  for (size_t at = 0;;) {
    const auto it = std::search(text.begin() + std::ptrdiff_t(at), text.end(),
                                from.begin(), from.end(), [](wchar_t a, wchar_t b) {
                                  return towlower(a) == towlower(b);
                                });
    if (it == text.end()) break;
    at = size_t(it - text.begin());
    text.replace(at, from.size(), to);
    at += to.size();
  }
  return text;
}

int TrackContextMenu(HMENU menu, int x, int y, HWND owner, const std::wstring& about) {
  g_menu_shown = true;
  const std::wstring thing = about.empty() ? ThingAt(POINT{x, y}) : Short(about);
  if (GetMenuItemCount(menu) > 0) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kReportItem,
              Format(IDS_REPORT_MENU_ABOUT, thing.c_str()).c_str());
  const int picked = int(TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
                                        x, y, 0, owner, nullptr));
  if (picked != int(kReportItem)) return picked;
  ShowReportIssue(owner, GetModuleHandleW(nullptr), thing);
  return 0;
}

void ReportBeforeDispatch(const MSG& msg) {
  if (msg.message == WM_RBUTTONUP) g_menu_shown = false;
}

void ReportAfterRightClick(const MSG& msg, HWND main) {
  if (msg.message != WM_RBUTTONUP) return;
  if (std::exchange(g_menu_shown, false)) return;
  // A dialog is open over the window: a right click there is the dialog's.
  if (!IsWindowEnabled(main) || GetAncestor(msg.hwnd, GA_ROOT) != main) return;
  // Where a right click already means something: the canvas cancels and
  // paints with it, the ring is picked with it, a text box has its own menu.
  const std::wstring cls = ClassOf(msg.hwnd);
  if (IsClass(cls, L"PUDForgeMap") || IsClass(cls, L"PUDForgeTerrainRing") ||
      IsClass(cls, WC_EDITW)) {
    return;
  }
  // Where the button came up, not where the pointer is by now.
  POINT at{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
  ClientToScreen(msg.hwnd, &at);
  HMENU menu = CreatePopupMenu();
  if (!menu) return;
  TrackContextMenu(menu, at.x, at.y, main);
  DestroyMenu(menu);
  g_menu_shown = false;
}

}  // namespace pfwin
