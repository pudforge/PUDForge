#pragma once
// Updates, as StarDraft's (sdl_updates.inc, SVC-19 to SVC-28) and the Win32 client's Update.cpp: a quiet check at the
// start (at most once a day, in the background), an Update button in the top bar while a newer release is known, the
// release notes window, Help > Check for Updates, and on Windows the install: the release's zip downloaded, checked
// against GitHub's SHA-256 of it, unpacked, put in the program's place (the old files renamed .old, removed at the
// next start; elevated with --install-update when the folder is not the user's), and a restart offered. Nothing is
// installed without the user's click. Two tracks, as StarDraft's (releases.inc newest): the stable releases, and the
// alpha builds (.github/workflows/alpha.yml: every few hours, from `master`) with them. Options > General > Alpha builds
// chooses; an alpha build (PF_ALPHA_STAMP) follows the alphas until it is turned off, a stable build the stable ones.
// On the alpha track the check runs at every start and then every three hours, as often as alphas come.

#include <string>

namespace pfapp {

// The network (help_dialogs.cpp): one GET, off the UI thread with the program still drawing when `wait` is true (else
// on the calling thread: a worker's own).
struct HttpReply {
    bool reached = false;
    int status = 0;
    std::string body;
    std::wstring why;
};
HttpReply httpRequest(const std::wstring& url, const wchar_t* headers, bool wait);
bool networkAvailable();

bool isAlphaBuild();
// The running build's version as releases name it ("0.1.90", an alpha "0.1.90-alpha.202612150917").
std::string runningVersion();

bool updateCheckOn();
void setUpdateCheckOn(bool on);
// The alpha track: the update check offers the alpha builds too.
bool followAlphas();
void setFollowAlphas(bool on);
// At the start, once the main window shows: the quiet check, when it is on and the last was a day ago or more.
void startQuietUpdateCheck();
bool updateCheckRunning();
// Help > Check for Updates.
void checkForUpdatesNow();
// A newer release is known (the top bar's Update button shows), and its version.
bool updateAvailable();
std::wstring updateVersion();
// The release notes window of the newer release: Install (Windows), Release Page, Later.
void showReleaseNotes();

// At the start: the files an earlier update renamed aside go.
void removeOldUpdateFiles();
// Starts the program again with the maps that are open (a language chosen in Options); false: it did not.
bool restartProgram();
// At the start, once the main window shows (Windows): the retired Win32 client's updater replaces its one file,
// PUDForge.exe, with the release's PUDForge.exe and leaves the rest of the release behind (res\, the user guide). With
// no icon atlas beside the program, this offers to install the rest: this version's Windows zip, by the install above.
void completeInstall();
// `--install-update <folder>` (Windows): the elevated half of an install, run from the unpacked release: its files
// over `folder`. The exit code is the Win32 error.
bool wantsInstallUpdate(int argc, char** argv);
int runInstallUpdate(int argc, char** argv);

}  // namespace pfapp
