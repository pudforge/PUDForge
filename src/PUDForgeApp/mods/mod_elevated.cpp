// The elevated half of an apply (RuneFoundry's ElevatedApply; docs/MOD_PROJECTS.md 3.8). PUDForge stays an ordinary
// program; only the copying into Program Files runs with an administrator's rights, as `PUDForge --mod-apply
// <request.json>`: no window, no SDL, the request in a file and the answer beside it. The game is never started from
// here: an elevated game cannot reach the user's Battle.net session.
//
// Before it applies, the helper makes the vault writable again for the user who asked. Everything a run with an
// administrator's rights makes under ProgramData belongs to Administrators and is read-only to everyone else, so
// without this one elevated run would leave every later apply needing elevation too.

#include <random>

#include "app.h"
#include "file_write.h"
#include "mods/mods_app.h"
#include "text.h"
#include "ui_text.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <SDL3/SDL.h>

#include "sdl_host.h"
#pragma comment(lib, "advapi32.lib")
#endif

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;

#ifdef _WIN32
namespace {

std::string sidOfThisUser() {
    std::string out;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return out;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size ? size : 1);
    LPWSTR text = nullptr;
    if (size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text)) {
        out = narrow(text);
        LocalFree(text);
    }
    CloseHandle(token);
    return out;
}

// Grants `sid` Modify on one file or folder, inheritable on a folder. Only ever widens: GRANT_ACCESS merges with
// what is there.
void grantModify(const fs::path& item, PSID sid, bool folder) {
    PACL old = nullptr, fresh = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (GetNamedSecurityInfoW(item.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &old, nullptr, &sd) != ERROR_SUCCESS)
        return;
    EXPLICIT_ACCESSW ea{};
    ea.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = folder ? SUB_CONTAINERS_AND_OBJECTS_INHERIT : NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
    ea.Trustee.ptstrName = static_cast<LPWSTR>(sid);
    if (SetEntriesInAclW(1, &ea, old, &fresh) == ERROR_SUCCESS) {
        SetNamedSecurityInfoW(const_cast<LPWSTR>(item.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, fresh, nullptr);
        LocalFree(fresh);
    }
    LocalFree(sd);
}

// The vault, and everything in it, writable by the caller. Never outside the vault: links are not followed.
void repairVault(const fs::path& root, const std::string& callerSid) {
    const std::string sidText = callerSid.empty() ? sidOfThisUser() : callerSid;
    PSID sid = nullptr;
    if (sidText.empty() || !ConvertStringSidToSidW(widen(sidText).c_str(), &sid)) return;
    std::error_code ec;
    if (fs::is_directory(root, ec)) {
        grantModify(root, sid, true);
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_symlink(ec)) {
                it.disable_recursion_pending();
                continue;
            }
            grantModify(it->path(), sid, it->is_directory(ec));
        }
    }
    LocalFree(sid);
}

fs::path thisProgram() {
    std::wstring buffer(MAX_PATH * 4, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
    buffer.resize(n < buffer.size() ? n : 0);
    return fs::path(buffer);
}

}  // namespace
#endif

bool wantsModApply(int argc, char** argv) { return argc >= 3 && std::string(argv[1]) == "--mod-apply"; }

int runModApply(int argc, char** argv) {
    if (!wantsModApply(argc, argv)) return 2;
#ifdef _WIN32
    // The request's path from the wide command line: argv is in the system's code page.
    int n = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &n);
    const fs::path request = wide && n >= 3 ? fs::path(wide[2]) : pathOf(argv[2]);
    if (wide) LocalFree(wide);
    return mods::executeApplyRequest(request, repairVault);
#else
    return mods::executeApplyRequest(pathOf(argv[2]));
#endif
}

bool runningElevated() {
#ifdef _WIN32
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION e{};
    DWORD size = sizeof e;
    const bool elevated = GetTokenInformation(token, TokenElevation, &e, sizeof e, &size) && e.TokenIsElevated;
    CloseHandle(token);
    return elevated;
#else
    return false;
#endif
}

pfe::mods::ApplyResult applyElevated(const pfe::mods::GameFolder& game, const pfe::mods::Vault& vault, const std::string& modId) {
    mods::ApplyResult r;
    r.succeeded = false;
#ifdef _WIN32
    mods::ApplyRequest request;
    request.gameRoot = utf8Of(game.root);
    request.vaultRoot = utf8Of(vault.root);
    if (const std::string sid = sidOfThisUser(); !sid.empty()) request.callerSid = sid;
    if (!modId.empty()) request.modId = modId;
    std::error_code ec;
    std::random_device rd;
    const fs::path file = fs::temp_directory_path(ec) / ("PUDForge-mod-apply-" + std::to_string(rd()) + ".json");
    {
        std::string error;
        if (!pfe::writeFile(file, request.toJson(), error)) {
            r.failureMessage = narrow(pfe::tr(L"Could not write the request for the elevated helper: ")) + error;
            return r;
        }
    }
    const std::wstring params = L"--mod-apply \"" + file.wstring() + L"\"";
    const fs::path exe = thisProgram();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    // (the permission prompt over PUDForge, not behind it)
    if (app().host)
        if (SDL_Window* w = static_cast<ui::kit_sdl::SdlHost*>(app().host)->mainWindow())
            info.hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!ShellExecuteExW(&info)) {
        const DWORD code = GetLastError();
        fs::remove(file, ec);
        r.failureMessage = code == ERROR_CANCELLED
                               ? narrow(pfe::tr(L"Permission to change the game folder was not given. Nothing changed."))
                               : narrow(format(pfe::tr(L"Could not start the elevated helper (error %lu). Nothing changed."), code));
        return r;
    }
    if (info.hProcess) {
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
    }
    r = mods::readApplyResponse(file).toResult();
    fs::remove(file, ec);
#else
    (void)game, (void)vault, (void)modId;
    r.failureMessage = narrow(pfe::tr(L"Installing into the game folder needs rights this program does not have."));
#endif
    return r;
}

}  // namespace pfapp
