// PUDForge Testing: runs the newest test build at once; `--build` first builds the newest commit of `master` into it, so
// the tester only waits for a build when the maintainer did not make one. It builds in a checkout of its own (<repo>/.testing/tree, a git worktree), not the working tree: work in
// progress there must not break the tester's build, and whatever build folder compiled this launcher must not matter.
// It runs a copy of the build (.testing/run): a running PUDForge.exe blocks the next link (CLAUDE.md), and the copy
// keeps the last good build when a build fails.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

int run(std::wstring cmd) {
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return int(code);
}

void pause(const char* why) {
    std::printf("\n%s\nPress Enter to close.", why);
    std::getchar();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const bool build_first = argc > 1 && std::wstring(argv[1]) == L"--build";
    if (!build_first) FreeConsole();  // (a double click: no console beside PUDForge)
    SetConsoleTitleW(L"PUDForge Testing");
    // (Without its trailing separator: a quoted path that ends in a backslash escapes its own closing quote.)
    const fs::path repo = fs::path(PF_TESTING_REPO).lexically_normal().parent_path();
    const fs::path tree = repo / L".testing" / L"tree";
    const fs::path build = repo / L".testing" / L"build";
    const fs::path out = build / L"Release";
    const fs::path testing = repo / L".testing" / L"run";
    const fs::path exe = testing / L"PUDForge.exe";
    const std::wstring q = L"\"";

    int built = 0;
    if (build_first) {
        std::printf("Getting the newest version of master...\n");
        built = fs::exists(tree / L".git") ? run(L"git -C " + q + tree.wstring() + q + L" checkout -q -f --detach master")
                                                : run(L"git -C " + q + repo.wstring() + q + L" worktree add -f --detach " + q + tree.wstring() + q + L" master");
        if (built == 0 && !fs::exists(build / L"CMakeCache.txt")) {
            std::printf("\nSetting up the build. The first time takes several minutes (it fetches SDL and the other libraries).\n\n");
            built = run(L"cmake -S " + q + (tree / L"src").wstring() + q + L" -B " + q + build.wstring() + q + L" -G \"Visual Studio 17 2022\" -A x64");
        }
        if (built == 0) {
            std::printf("\nBuilding...\n\n");
            built = run(L"cmake --build " + q + build.wstring() + q + L" --config Release --target PUDForgeApp -- -m -v:m -nologo");
        }
    }

    if (build_first && built == 0) {
        std::error_code ec;
        fs::create_directories(testing, ec);
        fs::copy_file(out / L"PUDForge.exe", exe, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            // PUDForge Testing is already open: the copy is in use.
            pause("Could not update the test copy. Close PUDForge and try again.");
            return 1;
        }
        fs::copy(out / L"res", testing / L"res", fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        fs::copy_file(out / L"user-guide.html", testing / L"user-guide.html", fs::copy_options::overwrite_existing, ec);
    } else if (!build_first && fs::exists(exe)) {
        // (Nothing to build: run the test build as it is.)
    } else if (fs::exists(exe)) {
        pause("The build failed (see above). Press Enter to run the last version that built.");
    } else if (!build_first) {
        MessageBoxW(nullptr, L"There is no test build yet. Ask for one, or run PUDForge Testing --build.", L"PUDForge Testing", MB_ICONINFORMATION);
        return 1;
    } else {
        pause("The build failed (see above), and there is no earlier version to run.");
        return 1;
    }

    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    for (int i = build_first ? 2 : 1; i < argc; ++i) cmd += L" \"" + std::wstring(argv[i]) + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    const std::wstring dir = testing.wstring();
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, build_first ? CREATE_NEW_CONSOLE : 0, nullptr, dir.c_str(), &si, &pi)) {
        pause("Could not start PUDForge.");
        return 1;
    }
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return 0;
}
