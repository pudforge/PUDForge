// The Help menu: the user guide, Check for Updates, Report an Issue and About.
//
// SDL has no HTTP. The network is WinHTTP on Windows and libcurl elsewhere, loaded when first needed rather than linked,
// so a Linux system without it still starts the program; a build or a system without either gets a link to the same
// page instead of an answer. The check asks GitHub's releases API; a report posts to the feedback Worker, which holds the
// GitHub token and files the issue, so nothing secret ships in the program (a token in a download is a token everyone
// who downloads it has).

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <thread>

#include "UpdateFeed.hpp"
#include "app_commands.h"
#include "check_box.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "immersive.h"
#include "label.h"
#include "link.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "tips.h"
#include "version.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#elif defined(PF_HAVE_CURL)
#include <curl/curl.h>
#include <dlfcn.h>

#include <mutex>
#include <type_traits>
#endif

namespace pfapp {
namespace kit = ui::kit;

namespace {

constexpr char kGuideUrl[] = "https://github.com/pudforge/PUDForge/blob/master/docs/user_guide.md";
constexpr char kReleasesUrl[] = "https://github.com/pudforge/PUDForge/releases";
constexpr char kIssuesUrl[] = "https://github.com/pudforge/PUDForge/issues";

// ------------------------------------------------------------------ the network

struct Reply {
    bool reached = false;  // an answer came, whatever its status
    int status = 0;
    std::string body;
    std::wstring why;  // when it did not
};

#ifdef _WIN32
std::wstring errorText(DWORD code) {
    wchar_t* text = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD n = FormatMessageW(flags, GetModuleHandleW(L"winhttp.dll"), code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring out = n && text ? std::wstring(text, n) : format(L"Error %d", int(code));
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == L'\n' || out.back() == L'\r' || out.back() == L' ')) out.pop_back();
    return out;
}

// One HTTPS request into memory, following redirects. Named after the program and its version, so a stuck client can
// be told from a current one without asking the person.
Reply request(const wchar_t* method, const std::wstring& url, const wchar_t* headers, const std::string& body) {
    Reply r;
    wchar_t host[256] = {}, path[2048] = {};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = DWORD(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = DWORD(std::size(path));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return r.why = errorText(GetLastError()), r;
    const std::wstring agent = std::wstring(L"PUDForge/") + PF_APP_VERSION_WSTR;
    HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return r.why = errorText(GetLastError()), r;
    // Twenty seconds all told: long enough for a slow line, short enough that nobody concludes the program hung.
    WinHttpSetTimeouts(session, 10000, 10000, 10000, 20000);
    if (HINTERNET con = WinHttpConnect(session, host, parts.nPort, 0)) {
        if (HINTERNET req = WinHttpOpenRequest(con, method, path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) {
            void* data = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
            if (WinHttpSendRequest(req, headers ? headers : WINHTTP_NO_ADDITIONAL_HEADERS, headers ? DWORD(-1) : 0, data, DWORD(body.size()),
                                   DWORD(body.size()), 0) &&
                WinHttpReceiveResponse(req, nullptr)) {
                DWORD status = 0, size = sizeof(status);
                WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                    WINHTTP_NO_HEADER_INDEX);
                r.reached = true;
                r.status = int(status);
                for (;;) {
                    DWORD available = 0, read = 0;
                    if (!WinHttpQueryDataAvailable(req, &available) || !available) break;
                    std::string chunk(size_t(available), '\0');
                    if (!WinHttpReadData(req, chunk.data(), available, &read)) break;
                    r.body.append(chunk, 0, size_t(read));
                }
            } else {
                r.why = errorText(GetLastError());
            }
            WinHttpCloseHandle(req);
        } else {
            r.why = errorText(GetLastError());
        }
        WinHttpCloseHandle(con);
    } else {
        r.why = errorText(GetLastError());
    }
    WinHttpCloseHandle(session);
    return r;
}
bool haveNetwork() { return true; }
#elif defined(PF_HAVE_CURL)
// The few functions of libcurl used here. Its ABI has been stable since 2006 (libcurl.so.4), and the option numbers
// are part of it, so the header this was built with fits any copy a system has.
struct Curl {
    CURLcode (*global_init)(long);
    CURL* (*easy_init)();
    CURLcode (*easy_setopt)(CURL*, CURLoption, ...);
    CURLcode (*easy_perform)(CURL*);
    CURLcode (*easy_getinfo)(CURL*, CURLINFO, ...);
    void (*easy_cleanup)(CURL*);
    const char* (*easy_strerror)(CURLcode);
    curl_slist* (*slist_append)(curl_slist*, const char*);
    void (*slist_free_all)(curl_slist*);
};

// The system's libcurl, or null. Loaded rather than linked: a desktop may have only the GnuTLS build, and a missing
// library must cost the two Help items their answer, not the whole program its start.
const Curl* curl() {
    static Curl c{};
    static bool ok = false;
    static std::once_flag once;
    std::call_once(once, [] {
#if defined(__APPLE__)
        const char* names[] = {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib", "libcurl.dylib"};
#else
        const char* names[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
#endif
        void* lib = nullptr;
        for (const char* n : names)
            if ((lib = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) return;
        auto get = [&](auto& fn, const char* name) { return (fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib, name))) != nullptr; };
        ok = get(c.global_init, "curl_global_init") && get(c.easy_init, "curl_easy_init") && get(c.easy_setopt, "curl_easy_setopt") &&
             get(c.easy_perform, "curl_easy_perform") && get(c.easy_getinfo, "curl_easy_getinfo") && get(c.easy_cleanup, "curl_easy_cleanup") &&
             get(c.easy_strerror, "curl_easy_strerror") && get(c.slist_append, "curl_slist_append") &&
             get(c.slist_free_all, "curl_slist_free_all") && c.global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    });
    return ok ? &c : nullptr;
}

size_t appendBody(char* data, size_t size, size_t count, void* out) {
    static_cast<std::string*>(out)->append(data, size * count);
    return size * count;
}

// As the WinHTTP one: one HTTPS request into memory, following redirects, named after the program and its version.
Reply request(const wchar_t* method, const std::wstring& url, const wchar_t* headers, const std::string& body) {
    Reply r;
    const Curl* c = curl();
    if (!c) return r.why = L"libcurl was not found on this system.", r;
    CURL* h = c->easy_init();
    if (!h) return r.why = L"libcurl could not start a request.", r;
    const std::string u = narrow(url), m = narrow(method), agent = std::string("PUDForge/") + PF_APP_VERSION_STR;
    curl_slist* list = nullptr;
    // The headers come as WinHTTP takes them, each ended by CR LF.
    const std::string all = headers ? narrow(headers) : std::string();
    for (size_t at = 0, end; at < all.size(); at = end + 2) {
        if ((end = all.find("\r\n", at)) == std::string::npos) end = all.size();
        if (end > at) list = c->slist_append(list, all.substr(at, end - at).c_str());
    }
    char error[CURL_ERROR_SIZE] = {};
    c->easy_setopt(h, CURLOPT_URL, u.c_str());
    c->easy_setopt(h, CURLOPT_USERAGENT, agent.c_str());
    c->easy_setopt(h, CURLOPT_HTTPHEADER, list);
    c->easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    c->easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
    c->easy_setopt(h, CURLOPT_NOSIGNAL, 1L);  // (off the main thread: no SIGALRM for the timeouts)
    // As WinHTTP's: ten seconds to connect, and a ceiling on the whole so nobody concludes the program hung.
    c->easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    c->easy_setopt(h, CURLOPT_TIMEOUT, 30L);
    c->easy_setopt(h, CURLOPT_ERRORBUFFER, error);
    c->easy_setopt(h, CURLOPT_WRITEFUNCTION, &appendBody);
    c->easy_setopt(h, CURLOPT_WRITEDATA, &r.body);
    if (m == "POST") {
        c->easy_setopt(h, CURLOPT_POSTFIELDSIZE, long(body.size()));
        c->easy_setopt(h, CURLOPT_POSTFIELDS, body.c_str());
    } else if (m != "GET") {
        c->easy_setopt(h, CURLOPT_CUSTOMREQUEST, m.c_str());
    }
    const CURLcode res = c->easy_perform(h);
    if (res == CURLE_OK) {
        long status = 0;
        c->easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
        r.reached = true;
        r.status = int(status);
    } else {
        r.body.clear();
        r.why = widen(error[0] ? error : c->easy_strerror(res));
    }
    c->easy_cleanup(h);
    c->slist_free_all(list);
    return r;
}
bool haveNetwork() { return curl() != nullptr; }
#else
Reply request(const wchar_t*, const std::wstring&, const wchar_t*, const std::string&) {
    Reply r;
    r.why = L"This version of PUDForge cannot reach the network on this system yet.";
    return r;
}
bool haveNetwork() { return false; }
#endif

// `job` on a thread of its own, with the program still drawing until it is done: a bad connection takes seconds to
// say so, and the window should not hang for them.
template <class T>
T offThread(std::function<T()> job) {
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto out = std::make_shared<T>();
    std::thread([job, done, out] {
        *out = job();
        *done = true;
    }).detach();
    if (app().host) app().host->waitUntil([&] { return done->load(); });
    while (!done->load()) SDL_Delay(10);  // (quitting: the answer is still owed to the caller)
    return *out;
}

// ------------------------------------------------------------------ user guide

// The guide beside the program when it ships one (user-guide.html, made from docs/user_guide.md), else online: a
// browser already has find, zoom, print and a back button.
void openGuide() {
    const char* base = SDL_GetBasePath();
    const std::string local = std::string(base ? base : "") + "user-guide.html";
    std::error_code ec;
    if (std::filesystem::exists(pathOf(local), ec)) {
        std::string url = (local.rfind('/', 0) == 0 ? "file://" : "file:///") + local;  // (a macOS or Linux path has its own /)
        for (char& c : url)
            if (c == '\\') c = '/';
        if (openUrl(url)) return;
    }
    if (!openUrl(kGuideUrl)) app().status(L"Could not open the user guide.", 2);
}

// ------------------------------------------------------------------ check for updates

struct Release {
    bool ok = false;
    pfwin::ReleaseInfo info;
    std::wstring why;
};

std::atomic<bool> gChecking{false};

void offerRelease(const pfwin::ReleaseInfo& r) {
    kit::Label head(format(L"PUDForge %ls is available. You have %ls.", widen(r.version).c_str(), PF_APP_VERSION_WSTR));
    kit::Label label(format(L"What is new in %ls:", widen(r.version).c_str()), kit::LabelTone::Dim);
    kit::TextField notes;
    notes.setMultiline(true);
    notes.setWrap(true);
    notes.setReadOnly(true);
    notes.setText(widen(pfwin::ReleaseNotesPlain(r.notes)));
    kit::Label how(L"Download it from the release page.", kit::LabelTone::Dim);
    Pane pane;
    pane.add(head, {});
    pane.add(label, {});
    pane.add(notes, {});
    pane.add(how, {});
    pane.place = [&](Pane& p) {
        const int lh = kit::px(22);
        head.setFrame({0, 0, p.width(), lh});
        label.setFrame({0, lh + kit::px(8), p.width(), 2 * lh + kit::px(8)});
        notes.setFrame({0, 2 * lh + kit::px(12), p.width(), p.height() - lh - kit::px(8)});
        how.setFrame({0, p.height() - lh, p.width(), p.height()});
    };
    kit::Dialog d;
    d.setContent(pane);
    d.setButtons({{L"Release Page", 1, true}, {L"Later", 0, false, true}});
    if (runDialog(d, L"Check for Updates", kit::px(520), kit::px(320)) == 1)
        openUrl(r.page_url.empty() ? std::string(kReleasesUrl) : r.page_url);
}

void checkForUpdates() {
    if (!haveNetwork()) {
        if (confirm(L"Check for Updates", L"This version of PUDForge cannot check for updates on this system yet.\n\nOpen the releases page?",
                    L"Open"))
            openUrl(kReleasesUrl);
        return;
    }
    if (gChecking.exchange(true)) return;
    app().status(L"Checking for updates");
    const Release found = offThread<Release>([] {
        Release out;
        const Reply r = request(L"GET", L"https://api.github.com/repos/pudforge/PUDForge/releases/latest",
                                L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n", {});
        if (!r.reached) out.why = r.why;
        else if (r.status != 200) out.why = format(L"GitHub answered with status %d.", r.status);
        else if (!pfwin::ParseLatestRelease(r.body, out.info)) out.why = L"The reply from GitHub could not be read.";
        else out.ok = true;
        return out;
    });
    gChecking = false;
    app().status({});
    if (!found.ok) {
        app().log(format(L"Update check failed: %ls", found.why.c_str()), 1);
        message(L"Check for Updates", format(L"Could not check for updates.\n\n%ls", found.why.c_str()), true);
        return;
    }
    app().log(format(L"Update check: the newest release is %ls", widen(found.info.version).c_str()));
    if (pfwin::CompareVersions(found.info.version, PF_APP_VERSION_STR) <= 0) {
        message(L"Check for Updates", format(L"You have the newest version, PUDForge %ls.", PF_APP_VERSION_WSTR));
        return;
    }
    offerRelease(found.info);
}

// ------------------------------------------------------------------ report an issue

// Escaped properly rather than hopefully: everything that goes in it is text somebody typed.
std::string jsonString(const std::string& text) {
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
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += char(c);
                }
        }
    }
    return out + "\"";
}

// One member of the Worker's answer, which is {"url": ...} or {"error": ...}; anything else is shown raw, which is more
// use to somebody debugging than "unexpected reply".
std::string jsonMember(const std::string& body, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t at = body.find(needle);
    if (at == std::string::npos || (at = body.find(':', at + needle.size())) == std::string::npos ||
        (at = body.find('"', at)) == std::string::npos)
        return {};
    std::string out;
    for (size_t i = at + 1; i < body.size(); ++i) {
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

// The person's home folder out of the log, which quotes whatever paths the file dialogs handed back: the issue is
// public.
std::wstring withoutHome(std::wstring text) {
    const char* homeDir = SDL_GetUserFolder(SDL_FOLDER_HOME);
    std::wstring home = homeDir ? widen(homeDir) : L"";
    while (!home.empty() && (home.back() == L'\\' || home.back() == L'/')) home.pop_back();
    if (home.size() < 4) return text;
    auto lower = [](std::wstring s) {
        for (wchar_t& c : s) c = wchar_t(std::towlower(c));
        return s;
    };
    const std::wstring lowHome = lower(home);
    std::wstring low = lower(text);
    for (size_t at = 0; (at = low.find(lowHome, at)) != std::wstring::npos;) {
        text.replace(at, home.size(), L"~");
        low.replace(at, home.size(), L"~");
        ++at;
    }
    return text;
}

void reportSent(const std::wstring& url) {
    kit::Label main(L"Thank you. Your report was received.");
    kit::Label follow(L"You can follow its progress here:", kit::LabelTone::Dim);
    kit::Link link(url, [url] { openUrl(narrow(url)); });
    Pane pane;
    pane.add(main, {});
    pane.add(follow, {});
    pane.add(link, {});
    pane.place = [&](Pane& p) {
        const int lh = kit::px(22);
        main.setFrame({0, 0, p.width(), lh});
        follow.setFrame({0, lh + kit::px(8), p.width(), 2 * lh + kit::px(8)});
        link.setFrame({0, 2 * lh + kit::px(8), p.width(), 3 * lh + kit::px(8)});
    };
    kit::Dialog d;
    d.setContent(pane);
    d.setButtons({{L"OK", 1, true, true}});
    runDialog(d, L"Report an Issue", kit::px(460), kit::px(80));
}

// `on`: the thing a right click's Report Feedback names (empty: Help > Report an Issue). Its name starts the text, so
// the issue's title says what it is about; the user can still change it.
void reportIssue(const std::wstring& on) {
    // What the Worker keeps of a summary before it cuts it; the issue title is the first 120 of these.
    constexpr size_t kSummaryLimit = 300;
    kit::Label prompt(L"Please describe the issue. If you know the steps that cause it, include them.");
    prompt.setWrap(true);
    kit::TextField text;
    text.setMultiline(true);
    text.setWrap(true);
    const std::wstring lead = on.empty() ? std::wstring() : L"About " + on + L": ";
    if (!lead.empty()) text.setText(lead);
    kit::CheckBox withLog(L"Include the message log", true);
    kit::Label version(format(L"PUDForge %ls", PF_APP_VERSION_WSTR), kit::LabelTone::Dim);
    const std::wstring hint = haveNetwork() ? L"Your report is published to the PUDForge issue list, where you can follow its progress. Please "
                                             L"do not include personal information."
                                           : L"This version of PUDForge cannot send reports on this system yet. Send opens the issue list "
                                             L"in your browser instead.";
    kit::Label note(hint, kit::LabelTone::Dim);
    note.setWrap(true);
    Pane pane;
    for (draw::View* v : std::initializer_list<draw::View*>{&prompt, &text, &withLog, &version, &note}) pane.add(*v, {});
    pane.place = [&](Pane& p) {
        const int ph = kit::px(40), g = kit::px(8), row = kit::px(24), nh = kit::px(40);
        const int bottom = p.height() - nh - row - row - 2 * g;
        prompt.setFrame({0, 0, p.width(), ph});
        text.setFrame({0, ph, p.width(), bottom});
        withLog.setFrame({0, bottom + g, p.width(), bottom + g + row});
        version.setFrame({0, bottom + g + row, p.width(), bottom + g + 2 * row});
        note.setFrame({0, p.height() - nh, p.width(), p.height()});
    };
    kit::Dialog d;
    d.setContent(pane);
    enum { kCancel = 0, kSend = 1 };
    bool sending = false;
    std::wstring sentTo;
    d.setButtons({{L"Send Report", kSend, true, false, false, 0, true}, {L"Cancel", kCancel, false, true}});
    // The window stays open while sending and after a failure, with the text still in it: losing what somebody wrote
    // because the network was down is the one outcome worth avoiding.
    d.setAllow([&](int) { return !sending; });
    d.stepped = [&](int) {
        std::wstring said = text.text();
        while (!said.empty() && std::iswspace(said.back())) said.pop_back();
        if (said.empty() || (!lead.empty() && said + L" " == lead)) {
            note.setText(L"Please describe the issue before you send the report.");
            note.setTone(kit::LabelTone::Warn);
            text.focus();
            return;
        }
        if (!haveNetwork()) {
            openUrl(kIssuesUrl);
            return d.close(kCancel);
        }
        // A report longer than the summary travels whole in the log rather than losing its end, which is where the
        // steps usually are.
        std::wstring log;
        if (said.size() > kSummaryLimit) log = said + L"\n\n";
        if (withLog.on())
            for (const LogLine& l : app().logLines()) log += (l.level > 0 ? L"! " : L"  ") + l.text + L"\n";
        std::string body = "{\"summary\":" + jsonString(narrow(said));
        body += ",\"version\":" + jsonString(PF_APP_VERSION_STR);
        if (!log.empty()) body += ",\"log\":" + jsonString(narrow(withoutHome(log)));
        body += "}";
        sending = true;
        d.setEnabledFor(kSend, false);
        d.setEnabledFor(kCancel, false);
        note.setText(L"Sending the report...");
        note.setTone(kit::LabelTone::Dim);
        const Reply r = offThread<Reply>([body] {
            return request(L"POST", L"https://pudforge-feedback.pudforge.workers.dev/report", L"Content-Type: application/json\r\n", body);
        });
        sending = false;
        d.setEnabledFor(kSend, true);
        d.setEnabledFor(kCancel, true);
        note.setText(hint);
        const std::string url = jsonMember(r.body, "url");
        if (r.reached && r.status >= 200 && r.status < 300 && !url.empty()) {
            app().log(L"Report sent: " + widen(url));
            sentTo = widen(url);
            return d.close(kSend);
        }
        std::wstring why = r.why;
        if (r.reached) {
            const std::string e = jsonMember(r.body, "error");
            why = widen(e.empty() ? r.body : e);
            if (why.empty()) why = format(L"The server said %d.", r.status);
        }
        message(L"Report an Issue",
                format(L"The report was not sent and has not been saved.\n\n%ls\n\nPlease copy your text from the window before you close it. "
                       L"You can also report the issue at github.com/pudforge/PUDForge/issues",
                       why.c_str()),
                true);
    };
    if (runDialog(d, on.empty() ? L"Report an Issue" : L"Report Feedback", kit::px(480), kit::px(300)) == kSend && !sentTo.empty()) reportSent(sentTo);
}

void addHelpCommands() {
    auto always = [] { return true; };
    defineCommand("help.guide", "&User Guide", "Help", {"F1"}, openGuide, always);
    defineCommand("help.update", "&Check for Updates...", "Help", {}, checkForUpdates, [] { return !gChecking.load(); });
    defineCommand("help.report", "&Report an Issue...", "Help", {}, [] { reportIssue({}); }, always);
}
MoreCommands registerHelp(addHelpCommands);

}  // namespace

void reportFeedback(const std::wstring& on) { reportIssue(on); }

// ------------------------------------------------------------------ about

void showAbout() {
    // The mark and the name; its 20th click while Immersive mode is locked unlocks it (immersive.cpp).
    AboutLogo title;
    // Only the client's version leads: a window quoting two numbers asks every bug report to explain which was which.
    // The core's is beside it, smaller, for the reports that need it.
    kit::Label version(format(L"Version %ls (core %ls)", PF_APP_VERSION_WSTR, widen(pf_version()).c_str()), kit::LabelTone::Dim);
    kit::Label body(
        L"PUDForge is a Warcraft II map editor.\n\nAcknowledgements and thanks to:\n\nDaniel Lemberg, Simon Pelsser and Lasse Jensen: PUD.TXT "
        L"revision 3, the community format specification\nAlexander Cech: PUDDraft and WarDraft\nSimon Pelsser: War2Unit\nScott Sipe: "
        L"UDTAed\nMistral: War2mod and the War2 Trigger Editor\nLadislav Zezula: StormLib\nMark Adler: zlib's blast.c, which the PKWARE "
        L"decoder derives from");
    body.setWrap(true);
    kit::Label legal(
        L"Warcraft II and all related intellectual property are owned by Blizzard Entertainment. This project is an unofficial fan-made "
        L"tool and is not affiliated with, endorsed by, or sponsored by Blizzard Entertainment.",
        kit::LabelTone::Faint);
    legal.setWrap(true);
    kit::Link site(L"github.com/pudforge/PUDForge", [] { openUrl("https://github.com/pudforge/PUDForge"); });
    Pane pane;
    for (draw::View* v : std::initializer_list<draw::View*>{&title, &version, &body, &legal, &site}) pane.add(*v, {});
    pane.place = [&](Pane& p) {
        const int w = p.width();
        title.setFrame({0, 0, w, kit::px(52)});
        version.setFrame({0, kit::px(56), w, kit::px(76)});
        body.setFrame({0, kit::px(90), w, kit::px(320)});
        legal.setFrame({0, kit::px(328), w, kit::px(392)});
        site.setFrame({0, p.height() - kit::px(20), w, p.height()});
    };
    kit::Dialog d;
    d.setContent(pane);
    d.setButtons({{L"OK", 1, true, true}});
    runDialog(d, L"About PUDForge", kit::px(500), kit::px(422));
}

}  // namespace pfapp
