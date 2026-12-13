// .pud files open with PUDForge (StarDraft's apps/common/file_types.h; RND-64, RND-66), only when the user says so:
// Options > General > Files (the command tools.fileTypes, in no menu), and one question after the first run's setup. Nothing is
// registered silently. A .w2proj opens its mod project; a .w2mod goes to the Mods window (docs/MOD_PROJECTS.md 3.9).
//
// Windows: HKCU\Software\Classes (this Windows user, no administrator), with the exe's second icon
// (res/pudforge-document.ico) on the files. Linux and the BSDs: a .desktop file and a MIME type in ~/.local/share
// (packaging/linux has the same two files for a package). macOS: the bundle's Info.plist says it (CFBundleDocumentTypes),
// so there is nothing to do here.

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <string>

#include "app.h"
#include "app_commands.h"
#include "dialogs.h"
#include "main_window.h"
#include "text.h"
#include "ui_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#endif

namespace fs = std::filesystem;

namespace pfapp {

namespace {

constexpr char kProgId[] = "PUDForge.Map";
// The mod project's file and the mod (RuneFoundry's formats, which PUDForge opens now).
constexpr char kProjectProgId[] = "PUDForge.ModProject";
constexpr char kModProgId[] = "PUDForge.Mod";

#ifdef _WIN32

std::wstring exePath() {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return self;
}

bool putClasses(const std::wstring& key, const std::wstring& value, const wchar_t* name = nullptr, DWORD type = REG_SZ) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + key).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr)) return false;
    const LONG r = RegSetValueExW(k, name, 0, type, reinterpret_cast<const BYTE*>(value.c_str()),
                                  type == REG_NONE ? 0 : DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

std::wstring classesValue(const std::wstring& key) {
    wchar_t now[1024] = L"";
    DWORD size = sizeof now;
    if (RegGetValueW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + key).c_str(), nullptr, RRF_RT_REG_SZ, nullptr, now, &size)) return {};
    return now;
}

// A program the user chose for .pud in Windows' own Open with window, other than PUDForge: only Settings changes it.
bool userChoiceElsewhere() {
    for (const wchar_t* sub : {L"\\UserChoice", L"\\UserChoiceLatest"}) {
        wchar_t progId[256] = L"";
        DWORD size = sizeof progId;
        const std::wstring key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.pud") + sub;
        if (!RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"ProgId", RRF_RT_REG_SZ, nullptr, progId, &size) && std::wstring(progId) != widen(kProgId))
            return true;
    }
    return false;
}

bool pudFilesOpenHere() {
    const std::wstring command = L"\"" + exePath() + L"\" \"%1\"";
    return classesValue(L".pud") == widen(kProgId) && _wcsicmp(classesValue(widen(kProgId) + L"\\shell\\open\\command").c_str(), command.c_str()) == 0 &&
           classesValue(L".w2proj") == widen(kProjectProgId) && classesValue(L".w2mod") == widen(kModProgId) && !userChoiceElsewhere();
}

// True: a double-click opens PUDForge now. False with `why`: it could not, or Windows keeps the user's own choice.
bool registerPudFiles(std::wstring& why) {
    const std::wstring exe = exePath(), id = widen(kProgId);
    bool ok = putClasses(id, pfe::tr(L"Warcraft II map"));
    ok &= putClasses(id + L"\\DefaultIcon", L"\"" + exe + L"\",1");  // (the exe's second icon: the document icon)
    ok &= putClasses(id + L"\\shell\\open\\command", L"\"" + exe + L"\" \"%1\"");
    ok &= putClasses(L".pud\\OpenWithProgids", L"", id.c_str(), REG_NONE);
    ok &= putClasses(L".pud", id);
    // .w2proj and .w2mod the same way, each with its own name.
    const struct {
        const char* progId;
        const wchar_t* ext;
        const wchar_t* name;
    } more[] = {{kProjectProgId, L".w2proj", L"Warcraft II mod project"}, {kModProgId, L".w2mod", L"Warcraft II Remastered mod"}};
    for (const auto& m : more) {
        const std::wstring mid = widen(m.progId);
        ok &= putClasses(mid, pfe::tr(m.name));
        ok &= putClasses(mid + L"\\DefaultIcon", L"\"" + exe + L"\",1");
        ok &= putClasses(mid + L"\\shell\\open\\command", L"\"" + exe + L"\" \"%1\"");
        ok &= putClasses(std::wstring(m.ext) + L"\\OpenWithProgids", L"", mid.c_str(), REG_NONE);
        ok &= putClasses(m.ext, mid);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (!ok) {
        why = pfe::tr(L"Windows did not let PUDForge write its file type.");
        return false;
    }
    if (userChoiceElsewhere()) {
        why = pfe::tr(L"Windows keeps the program you chose for .pud files yourself. In Settings > Default apps, search for .pud and choose PUDForge.");
        return false;
    }
    return true;
}

bool canRegister() { return true; }

#elif !defined(__APPLE__)

std::string exePath() {
    // An AppImage runs from a mount that goes when it ends: the file to start is the AppImage itself.
    if (const char* image = std::getenv("APPIMAGE"); image && *image) return image;
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).string();
}

fs::path dataHome() {
    const char* x = std::getenv("XDG_DATA_HOME");
    if (x && *x) return x;
    const char* h = std::getenv("HOME");
    return h ? fs::path(h) / ".local" / "share" : fs::path();
}

constexpr char kDesktopId[] = "io.github.pudforge.PUDForge.desktop";
constexpr char kMime[] = "application/x-warcraft2-map";
constexpr char kProjectMime[] = "application/x-warcraft2-mod-project";
constexpr char kModMime[] = "application/x-warcraft2-mod";

bool pudFilesOpenHere() {
    std::ifstream in(dataHome() / "applications" / kDesktopId);
    for (std::string line; std::getline(in, line);)
        if (line.rfind("Exec=", 0) == 0) return line.find(exePath()) != std::string::npos;
    return false;
}

// The text of a .desktop Exec key: the path in quotes, with the characters the spec escapes escaped.
std::string quoted(const std::string& p) {
    std::string q = "\"";
    for (char c : p) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') q += '\\';
        q += c;
    }
    return q + "\"";
}

bool registerPudFiles(std::wstring& why) {
    const fs::path home = dataHome();
    const std::string exe = exePath();
    if (home.empty() || exe.empty()) {
        why = pfe::tr(L"There is no folder for programs' settings here (no HOME).");
        return false;
    }
    std::error_code ec;
    fs::create_directories(home / "applications", ec);
    fs::create_directories(home / "mime" / "packages", ec);
    // (the same two files as packaging/linux, with this program's path)
    std::ofstream(home / "applications" / kDesktopId) << "[Desktop Entry]\nType=Application\nName=PUDForge\nComment=Warcraft II map editor\n"
                                                         "Exec=" << quoted(exe) << " %f\nIcon=io.github.pudforge.PUDForge\nStartupWMClass=io.github.pudforge.PUDForge\nTerminal=false\n"
                                                         "Categories=Game;Development;\nMimeType=" << kMime << ";" << kProjectMime << ";" << kModMime << ";\n";
    std::ofstream(home / "mime" / "packages" / "io.github.pudforge.PUDForge.xml")
        << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
           "  <mime-type type=\"" << kMime << "\">\n    <comment>Warcraft II map</comment>\n"
           "    <icon name=\"io.github.pudforge.PUDForge-map\"/>\n    <glob pattern=\"*.pud\" case-sensitive=\"false\"/>\n"
           "  </mime-type>\n"
           "  <mime-type type=\"" << kProjectMime << "\">\n    <comment>Warcraft II mod project</comment>\n"
           "    <sub-class-of type=\"application/json\"/>\n    <glob pattern=\"*.w2proj\" case-sensitive=\"false\"/>\n"
           "  </mime-type>\n"
           "  <mime-type type=\"" << kModMime << "\">\n    <comment>Warcraft II Remastered mod</comment>\n"
           "    <sub-class-of type=\"application/zip\"/>\n    <glob pattern=\"*.w2mod\" case-sensitive=\"false\"/>\n"
           "  </mime-type>\n</mime-info>\n";
    // The icons, when they came with the program (icons/hicolor beside it).
    // (from the program's own folder, not exePath's: an AppImage has them inside)
    const char* base = SDL_GetBasePath();
    const fs::path icons = fs::path(base ? base : fs::path(exe).parent_path().string() + "/") / "icons" / "hicolor";
    if (fs::is_directory(icons, ec))
        fs::copy(icons, home / "icons" / "hicolor", fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    const std::string mimeDir = (home / "mime").string(), appDir = (home / "applications").string();
    std::system(("update-mime-database " + quoted(mimeDir) + " >/dev/null 2>&1").c_str());
    std::system(("update-desktop-database " + quoted(appDir) + " >/dev/null 2>&1").c_str());
    for (const char* mime : {kMime, kProjectMime, kModMime})
        std::system((std::string("xdg-mime default ") + kDesktopId + " " + mime + " >/dev/null 2>&1").c_str());
    if (!pudFilesOpenHere()) {
        why = pfe::tr(L"The file type could not be written to ~/.local/share/applications.");
        return false;
    }
    return true;
}

bool canRegister() { return true; }

#else

bool pudFilesOpenHere() { return true; }
bool registerPudFiles(std::wstring&) { return true; }
bool canRegister() { return false; }  // (Info.plist)

#endif

void askAndRegister() {
    if (!confirm(pfe::tr(L"Open Files with PUDForge"),
                 pfe::tr(L"Open Warcraft II maps (.pud), mod projects (.w2proj) and mods (.w2mod) with PUDForge when you double-click them?\n\n"
                 L"This changes the file types for your user only. Tools > Open .pud, .w2proj and .w2mod Files with PUDForge asks again later."),
                 pfe::tr(L"Open with PUDForge")))
        return;
    std::wstring why;
    if (registerPudFiles(why)) app().status(pfe::tr(L"Made .pud, .w2proj and .w2mod files open with PUDForge"));
    else {
        message(pfe::tr(L"Open Files with PUDForge"), why, true);
#ifdef _WIN32
        if (userChoiceElsewhere()) SDL_OpenURL("ms-settings:defaultapps");
#endif
    }
    if (app().main) app().main->menusChanged();
}

void addFileTypeCommands() {
    defineCommand("tools.fileTypes", "Open .pud, .w2proj and .w2mod &Files with PUDForge...", "Options", {}, askAndRegister, [] { return canRegister(); },
                  [] { return canRegister() && !app().settingsOff && pudFilesOpenHere(); });  // (a snapshot reads no registry)
}
MoreCommands registerFileTypes(addFileTypeCommands);

}  // namespace

// After the first run's setup: asked once, never answered for the user.
void offerFileTypesOnce() {
    if (!canRegister() || app().number("Files/AskedPud", 0) || pudFilesOpenHere()) return;
    app().setNumber("Files/AskedPud", 1);
    askAndRegister();
}

}  // namespace pfapp
