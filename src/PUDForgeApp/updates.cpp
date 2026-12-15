// The quiet update check, the Update button's release notes, Help > Check for Updates and the install (updates.h).
// The install is the retired Win32 client's (src/PUDForgeWin/Update.cpp at tag v0.1.80) for a program that is a
// folder: the release's Windows zip, not one exe.

#include "updates.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "UpdateFeed.hpp"
#include "app_commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "options.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "version.h"
#include "ui_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif
#endif

namespace pfapp {
namespace kit = ui::kit;
namespace fs = std::filesystem;

namespace {

constexpr char kReleasesUrl[] = "https://github.com/pudforge/PUDForge/releases";
// The list rather than releases/latest, which leaves the pre-releases out: the alpha track is pre-releases.
constexpr wchar_t kFeedUrl[] = L"https://api.github.com/repos/pudforge/PUDForge/releases?per_page=30";
constexpr wchar_t kFeedHeaders[] = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";

struct Found {
    bool ok = false;
    pfwin::ReleaseInfo info;
    std::wstring why;
};

std::atomic<bool> gChecking{false};
std::mutex gMutex;
bool gKnown = false;  // a newer release is known (under gMutex: the quiet check's thread sets it)
pfwin::ReleaseInfo gNewest;

Found readFeed(bool wait) {
    Found out;
    const HttpReply r = httpRequest(kFeedUrl, kFeedHeaders, wait);
    if (!r.reached) out.why = r.why;
    else if (r.status != 200) out.why = format(pfe::tr(L"GitHub answered with status %d."), r.status);
    else if (!pfwin::ParseNewestRelease(r.body, followAlphas(), out.info)) out.why = pfe::tr(L"The reply from GitHub could not be read.");
    else out.ok = true;
    return out;
}

bool newer(const pfwin::ReleaseInfo& r) { return pfwin::CompareReleaseVersions(r.version, runningVersion()) > 0; }

void know(const pfwin::ReleaseInfo& r) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gKnown = true;
        gNewest = r;
    }
    if (app().main) app().main->editorChanged();  // (the tool bar's Update button)
}

int today() {
    using namespace std::chrono;
    return int(duration_cast<hours>(system_clock::now().time_since_epoch()).count() / 24);
}

// ------------------------------------------------------------------ the install (Windows)

#ifdef _WIN32
fs::path thisExe() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

std::wstring errorText(DWORD code) {
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                                   reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring out = n && text ? std::wstring(text, n) : format(pfe::tr(L"Error %d"), int(code));
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == L'\n' || out.back() == L'\r' || out.back() == L' ')) out.pop_back();
    return out;
}

// SHA-256 as lower-case hex, through the system's own provider.
std::string sha256Hex(const std::string& bytes) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
    std::string hex;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        UCHAR digest[32] = {};
        if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), ULONG(bytes.size()), 0) == 0 &&
            BCryptFinishHash(hash, digest, sizeof digest, 0) == 0) {
            static const char kDigits[] = "0123456789abcdef";
            for (UCHAR b : digest) hex += kDigits[b >> 4], hex += kDigits[b & 15];
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return hex;
}

// The zip unpacked into `dir` by the system's tar.exe (Windows 10 1803 and later), which keeps the res\ folder.
DWORD unpack(const fs::path& zip, const fs::path& dir) {
    wchar_t sys[MAX_PATH] = L"";
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + (fs::path(sys) / L"tar.exe").wstring() + L"\" -xf \"" + zip.wstring() + L"\" -C \"" + dir.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return GetLastError();
    DWORD code = ERROR_GEN_FAILURE;
    WaitForSingleObject(pi.hProcess, 120000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return code == 0 ? ERROR_SUCCESS : ERROR_BAD_FORMAT;
}

// Every file under `from` put at the same place under `to`: a file that is there is renamed aside as .old first (a
// running program can be renamed, not overwritten). On a failure the files placed so far go back as they were, so a
// half-done update leaves the program that was there.
DWORD placeFiles(const fs::path& from, const fs::path& to) {
    struct Placed {
        fs::path dst;
        bool hadOld;
    };
    std::vector<Placed> placed;
    auto rollBack = [&] {
        for (auto it = placed.rbegin(); it != placed.rend(); ++it) {
            DeleteFileW(it->dst.c_str());
            if (it->hadOld) MoveFileExW((it->dst.wstring() + L".old").c_str(), it->dst.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    };
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path dst = to / fs::relative(it->path(), from, ec);
        fs::create_directories(dst.parent_path(), ec);
        const bool there = GetFileAttributesW(dst.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (there) {
            const std::wstring old = dst.wstring() + L".old";
            DeleteFileW(old.c_str());
            if (!MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                const DWORD e = GetLastError();
                rollBack();
                return e;
            }
        }
        placed.push_back({dst, there});
        if (!CopyFileW(it->path().c_str(), dst.c_str(), FALSE)) {
            const DWORD e = GetLastError();
            rollBack();
            return e;
        }
    }
    return ec ? DWORD(ec.value()) : ERROR_SUCCESS;
}

// The same, done by the new program run elevated: Windows asks; ERROR_CANCELLED is the user saying no.
DWORD placeElevated(const fs::path& freshExe, const fs::path& target) {
    const std::wstring params = L"--install-update \"" + target.wstring() + L"\"";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = freshExe.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) return GetLastError();
    DWORD code = ERROR_GEN_FAILURE;
    if (info.hProcess) {
        WaitForSingleObject(info.hProcess, INFINITE);
        GetExitCodeProcess(info.hProcess, &code);
        CloseHandle(info.hProcess);
    }
    return code;
}

// Restart: the maps that are open go to the settings and the new program opens them (options.h); this one ends.
void restartInto(const fs::path& exe) {
    App& a = app();
    for (int i = int(a.docs.size()) - 1; i >= 0; --i) {
        a.activate(i);
        if (!a.confirmDiscard(*a.docs[size_t(i)])) return;
    }
    saveSession();
    a.setNumber("Start/ReopenOnce", 1);
    const std::wstring dir = exe.parent_path().wstring();
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL)) <= 32) {
        a.setNumber("Start/ReopenOnce", 0);
        message(pfe::tr(L"Update PUDForge"), pfe::tr(L"The new version is installed, but it did not start. Start PUDForge again."), true);
        return;
    }
    if (a.main) a.main->saveLayout();
    if (a.host) a.host->quit();
}

// Download, check, unpack, place, and offer the restart. False: the reason was shown.
void install(const pfwin::ReleaseInfo& r) {
    const std::wstring version = widen(r.version);
    auto fail = [&](const std::wstring& why) {
        app().status({});
        app().log(format(L"Update to %ls not installed: %ls", version.c_str(), why.c_str()), 1);
        if (ask(pfe::tr(L"Update PUDForge"), format(pfe::tr(L"PUDForge %ls was not installed.\n\n%ls"), version.c_str(), why.c_str()),
                {{pfe::tr(L"Release &page"), 1}, {pfe::tr(L"Close"), 0, true, true}}, MsgIcon::Error) == 1)
            openUrl(r.page_url.empty() ? std::string(kReleasesUrl) : r.page_url);
    };
    app().status(format(pfe::tr(L"Downloading PUDForge %ls"), version.c_str()));
    const HttpReply got = httpRequest(widen(r.zip_url), nullptr, true);
    if (!got.reached) return fail(got.why);
    if (got.status != 200) return fail(format(pfe::tr(L"The download answered with status %d."), got.status));
    // GitHub's own measure of the file. A release without one is not refused (the file came over TLS from the release
    // itself), but the log says it went unchecked.
    if (!r.zip_sha256.empty()) {
        if (sha256Hex(got.body) != r.zip_sha256) return fail(pfe::tr(L"The download is not the file the release holds (its SHA-256 differs)."));
    } else {
        app().log(L"The update's download has no SHA-256 to check it against.", 1);
    }
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("PUDForge-update-" + r.version), files = dir / "files", zip = dir / "update.zip";
    fs::remove_all(dir, ec);
    fs::create_directories(files, ec);
    {
        HANDLE f = CreateFileW(zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        const bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, got.body.data(), DWORD(got.body.size()), &written, nullptr) && written == got.body.size();
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (!ok) return fail(errorText(GetLastError()));
    }
    app().status(format(pfe::tr(L"Installing PUDForge %ls"), version.c_str()));
    if (const DWORD e = unpack(zip, files); e != ERROR_SUCCESS || !fs::exists(files / "PUDForge.exe", ec))
        return fail(pfe::tr(L"The download could not be unpacked."));
    const fs::path self = thisExe(), target = self.parent_path();
    DWORD code = placeFiles(files, target);
    if (code == ERROR_ACCESS_DENIED) {
        // Not the user's folder (under Program Files): the new program does it with permission asked for, and this
        // says so first, since the prompt names a program in a temporary folder.
        message(pfe::tr(L"Update PUDForge"), format(pfe::tr(L"PUDForge is in a folder that needs permission to change:\n\n%ls\n\nWindows asks for it next."),
                                           target.wstring().c_str()));
        code = placeElevated(files / "PUDForge.exe", target);
    }
    fs::remove_all(dir, ec);
    app().status({});
    if (code == ERROR_CANCELLED) return fail(pfe::tr(L"Permission to change the program's folder was not given."));
    if (code != ERROR_SUCCESS) return fail(errorText(code));
    app().log(format(L"PUDForge %ls is installed.", version.c_str()));
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gKnown = false;  // (installed: nothing newer to show until the restart)
    }
    if (app().main) app().main->editorChanged();
    if (ask(pfe::tr(L"Update PUDForge"), format(pfe::tr(L"PUDForge %ls is installed. Restart now to use it?\n\nThe maps you have open open again."), version.c_str()),
            {{pfe::tr(L"&Restart now"), 1, true}, {pfe::tr(L"&Later"), 0, false, true}}, MsgIcon::Info) == 1)
        restartInto(self);
}
#endif

bool canInstall(const pfwin::ReleaseInfo& r) {
#ifdef _WIN32
    return !r.zip_url.empty();
#else
    (void)r;
    return false;
#endif
}

// The window of a newer release: what is new, and what can be done with it.
void offerRelease(const pfwin::ReleaseInfo& r) {
    kit::Label head(format(pfe::tr(L"PUDForge %ls is available. You have %ls."), widen(r.version).c_str(), widen(runningVersion()).c_str()));
    kit::Label label(format(pfe::tr(L"What is new in %ls:"), widen(r.version).c_str()), kit::LabelTone::Dim);
    kit::TextField notes;
    notes.setMultiline(true);
    notes.setWrap(true);
    notes.setReadOnly(true);
    notes.setText(widen(pfwin::ReleaseNotesPlain(r.notes)));
    const bool installable = canInstall(r);
    kit::Label how(installable ? pfe::tr(L"Install downloads it, checks it and puts it in place of this version. Then PUDForge restarts.")
                               : pfe::tr(L"Download it from the release page."),
                   kit::LabelTone::Dim);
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
    enum { kLater = 0, kPage = 1, kInstall = 2 };
    if (installable) d.setButtons({{pfe::tr(L"Release &page"), kPage, false, false, true}, {pfe::tr(L"&Install"), kInstall, true}, {pfe::tr(L"Later"), kLater, false, true}});
    else d.setButtons({{pfe::tr(L"Release &page"), kPage, true}, {pfe::tr(L"Later"), kLater, false, true}});
    const int choice = runDialog(d, L"Release notes", kit::px(560), kit::px(360));
    if (choice == kPage) openUrl(r.page_url.empty() ? std::string(kReleasesUrl) : r.page_url);
#ifdef _WIN32
    if (choice == kInstall) app().later([r] { install(r); });
#endif
}

void quietCheck() {
    if (gChecking.exchange(true)) return;
    app().setNumber("Update/LastCheckDay", today());
    auto result = std::make_shared<Found>();
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::thread([result, done] {
        *result = readFeed(false);
        *done = true;
        ui::kit_sdl::SdlHost::wake();
    }).detach();
    // Polled on the UI thread: the window and the settings are its own.
    auto poll = std::make_shared<std::function<void()>>();
    *poll = [result, done, poll] {
        if (!done->load()) {
            if (app().host) app().host->timer(500, *poll);
            return;
        }
        *poll = nullptr;  // (the cycle ends: the timer runs a copy of it)
        gChecking = false;
        if (!result->ok) return app().log(format(L"Update check failed: %ls", result->why.c_str()), 1);
        if (newer(result->info)) {
            know(result->info);
            app().log(format(L"PUDForge %ls is available: the Update button shows what is new.", widen(result->info.version).c_str()));
        }
    };
    if (app().host) app().host->timer(500, *poll);
}

void addUpdateCommands() {
    defineCommand("help.whatsNew", "&Release notes…", "Help", {}, showReleaseNotes, [] { return updateAvailable(); });
}
MoreCommands registerUpdates(addUpdateCommands);

}  // namespace

bool isAlphaBuild() {
#ifdef PF_ALPHA_STAMP
    return true;
#else
    return false;
#endif
}

std::string runningVersion() {
#ifdef PF_ALPHA_STAMP
#define PF_STR2(x) #x
#define PF_STR(x) PF_STR2(x)
    return std::string(PF_APP_VERSION_STR) + "-alpha." PF_STR(PF_ALPHA_STAMP);
#else
    return PF_APP_VERSION_STR;
#endif
}

bool updateCheckOn() { return app().number("Update/Check", 1) != 0; }
void setUpdateCheckOn(bool on) { app().setNumber("Update/Check", on ? 1 : 0); }
bool followAlphas() { return app().number("Update/Alpha", isAlphaBuild() ? 1 : 0) != 0; }
void setFollowAlphas(bool on) {
    app().setNumber("Update/Alpha", on ? 1 : 0);
    {
        // What was found was for the other track: the next check says what is newest on this one.
        std::lock_guard<std::mutex> lock(gMutex);
        gKnown = false;
    }
    if (app().main) app().main->editorChanged();
}
bool updateCheckRunning() { return gChecking.load(); }

namespace {
// The alpha track's check every three hours while the program runs; the stable track's at most once a day, at start.
constexpr int kAlphaCheckMs = 3 * 60 * 60 * 1000;
void alphaCheckLater() {
    if (!app().host) return;
    app().host->timer(kAlphaCheckMs, [] {
        if (updateCheckOn() && followAlphas() && networkAvailable()) quietCheck();
        alphaCheckLater();
    });
}
}  // namespace

void startQuietUpdateCheck() {
    if (app().settingsOff || !networkAvailable()) return;
    alphaCheckLater();
    if (!updateCheckOn()) return;
    if (!followAlphas() && today() - app().number("Update/LastCheckDay", 0) < 1) return;
    quietCheck();
}

bool updateAvailable() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gKnown;
}

std::wstring updateVersion() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gKnown ? widen(gNewest.version) : std::wstring();
}

void showReleaseNotes() {
    pfwin::ReleaseInfo r;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gKnown) return;
        r = gNewest;
    }
    offerRelease(r);
}

void checkForUpdatesNow() {
    if (!networkAvailable()) {
        if (confirm(pfe::tr(L"Check for updates"), pfe::tr(L"This version of PUDForge cannot check for updates on this system yet.\n\nOpen the releases page?"),
                    pfe::tr(L"&Open")))
            openUrl(kReleasesUrl);
        return;
    }
    if (gChecking.exchange(true)) return;
    app().status(pfe::tr(L"Checking for updates"));
    const Found found = readFeed(true);
    gChecking = false;
    app().status({});
    if (!found.ok) {
        app().log(format(L"Update check failed: %ls", found.why.c_str()), 1);
        message(pfe::tr(L"Check for updates"), format(pfe::tr(L"Could not check for updates.\n\n%ls"), found.why.c_str()), true);
        return;
    }
    app().setNumber("Update/LastCheckDay", today());
    app().log(format(L"Update check: the newest release is %ls", widen(found.info.version).c_str()));
    if (!newer(found.info)) {
        message(pfe::tr(L"Check for updates"), format(pfe::tr(L"You have the newest version, PUDForge %ls."), widen(runningVersion()).c_str()));
        return;
    }
    know(found.info);
    offerRelease(found.info);
}

void removeOldUpdateFiles() {
#ifdef _WIN32
    std::error_code ec;
    const fs::path dir = thisExe().parent_path();
    // The program's folder and its own folders (res\): only the .old files an update leaves.
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() >= 1) it.disable_recursion_pending();
        if (it->is_regular_file(ec) && it->path().extension() == L".old") DeleteFileW(it->path().c_str());
    }
#endif
}

void completeInstall() {
#ifdef _WIN32
    if (app().settingsOff || isAlphaBuild()) return;  // (an alpha comes as the zip: it has its files)
    std::error_code ec;
    const fs::path res = thisExe().parent_path() / "res";
    for (auto it = fs::directory_iterator(res, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->path().filename().wstring().rfind(L"atlas-", 0) == 0) return;
    if (ask(pfe::tr(L"Finish update"),
            pfe::tr(L"This version of PUDForge was installed by the older PUDForge, which installs only the program file. The icons and the "
            L"user guide are not there yet.\n\nDownload them from the release now? PUDForge checks the download, puts the files beside "
            L"the program, and then restarts."),
            {{pfe::tr(L"&Download"), 1, true}, {pfe::tr(L"Not now"), 0, false, true}}, MsgIcon::Info) != 1)
        return;
    const std::wstring tag = L"v" + widen(runningVersion());
    const HttpReply got = httpRequest(L"https://api.github.com/repos/pudforge/PUDForge/releases/tags/" + tag, kFeedHeaders, true);
    pfwin::ReleaseInfo r;
    if (!got.reached || got.status != 200 || !pfwin::ParseLatestRelease(got.body, r) || r.zip_url.empty()) {
        const std::wstring why = !got.reached ? got.why : got.status != 200 ? format(pfe::tr(L"GitHub answered with status %d."), got.status)
                                                                             : pfe::tr(L"The release has no Windows package.");
        app().log(L"The rest of the install was not downloaded: " + why, 1);
        if (ask(pfe::tr(L"Finish update"), pfe::tr(L"The files could not be downloaded.\n\n") + why + pfe::tr(L"\n\nDownload the Windows zip from the release page "
                L"and unpack it over this folder."),
                {{pfe::tr(L"Release &page"), 1, true}, {pfe::tr(L"Close"), 0, false, true}}, MsgIcon::Error) == 1)
            openUrl(std::string(kReleasesUrl) + "/tag/" + narrow(tag));
        return;
    }
    install(r);
#endif
}

bool wantsInstallUpdate(int argc, char** argv) { return argc >= 3 && std::string(argv[1]) == "--install-update"; }

int runInstallUpdate(int argc, char** argv) {
#ifdef _WIN32
    if (!wantsInstallUpdate(argc, argv)) return int(ERROR_INVALID_PARAMETER);
    // The folder from the wide command line: argv is in the system's code page, and a user name can be in other letters.
    int n = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &n);
    const fs::path target = wide && n >= 3 ? fs::path(wide[2]) : pathOf(argv[2]);
    if (wide) LocalFree(wide);
    return int(placeFiles(thisExe().parent_path(), target));
#else
    (void)argc, (void)argv;
    return 1;
#endif
}

}  // namespace pfapp

namespace pfapp {

// The program again, with the maps that are open (as after an update's restart: options.h's session); false: it did
// not start (this one goes on), or a map's unsaved changes were kept.
bool restartProgram() {
    App& a = app();
    for (int i = int(a.docs.size()) - 1; i >= 0; --i) {
        a.activate(i);
        if (!a.confirmDiscard(*a.docs[size_t(i)])) return false;
    }
    saveSession();
    a.setNumber("Start/ReopenOnce", 1);
    bool started = false;
#ifdef _WIN32
    wchar_t self[MAX_PATH * 4] = {};
    const DWORD n = GetModuleFileNameW(nullptr, self, DWORD(std::size(self)));
    if (n > 0 && n < std::size(self)) {
        const std::wstring dir = fs::path(self).parent_path().wstring();
        started = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", self, nullptr, dir.c_str(), SW_SHOWNORMAL)) > 32;
    }
#else
    std::error_code ec;
#if defined(__APPLE__)
    // The bundle's program: SDL_GetBasePath() is Contents/Resources in a bundle.
    const char* base = SDL_GetBasePath();
    std::string self = base ? std::string(base) + "../MacOS/PUDForge" : std::string();
    if (!fs::exists(self, ec) && base) self = std::string(base) + "PUDForge";
#else
    const std::string self = fs::read_symlink("/proc/self/exe", ec).string();
#endif
    if (!self.empty()) {
        const char* args[] = {self.c_str(), nullptr};
        if (SDL_Process* p = SDL_CreateProcess(args, false)) started = true, SDL_DestroyProcess(p);
    }
#endif
    if (!started) {
        a.setNumber("Start/ReopenOnce", 0);
        return false;
    }
    if (a.main) a.main->saveLayout();
    if (a.host) a.host->quit();
    return true;
}

}  // namespace pfapp
