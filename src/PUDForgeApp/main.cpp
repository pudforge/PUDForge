// PUDForge on SDL3: one program for Windows, macOS and Linux. The UI is the kit's views (src/kit) drawn by Dear ImGui's
// rasterizer on the SDL GPU device (src/kit_sdl); the map logic is the core's, behind its C ABI.
//
// usage: PUDForge [map.pud ...] [--data <folder>] [--snapshot <out.png>] [--size <w>x<h>] [--scale <s>]
//   --snapshot: draws the main window once without showing it, writes the picture and exits (no settings are read
//   or written, so a snapshot is the same on every machine).
//   --run <command id>: with --snapshot, runs the command before the picture (repeatable). A dialog it opens is drawn
//   to <out>-<n>.png (its own size) and closed, so every dialog can be checked without a window.
//   --click <x>,<y>: with --snapshot, a left click at that point of the window after the commands (repeatable).
//   --rclick <x>,<y>: as --click, with the right button (in order with the clicks: a menu it opens takes the next).
//   --drag <x1>,<y1>,<x2>,<y2>[,hold]: with --snapshot, a left drag after the clicks (repeatable); hold: the button is
//   still down in the picture (a drop's mark shows).
//   --immersive: with --snapshot, Immersive mode unlocked and on for the run (the edits the commands make give feedback).
//   --wait <ms>: with --snapshot, a frame is drawn after the commands, then the picture `ms` later (the effects moved on).
//   --hover <x>,<y>: with --snapshot, the mouse rests at that point last, and its tooltip shows in the picture.
//   --crash-test [<folder>]: crashes on purpose after the crash handler is in, with no window; the report goes to
//   <folder>/<time>/report.txt (default: the settings folder's crashes/, which the next start asks about).
//
// A start with maps while PUDForge is open gives them to that program and ends (single_instance.h); snapshots and
// --crash-test never do.
//   --theme dark|light|system, --accent <0-7>: the look for this run (a snapshot is dark with the blue accent unless
//   asked); not saved.
//   --lang <code>: the language for this run (en, or a res/lang/<code>.tsv's); not saved. A snapshot is in English
//   unless asked.

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app.h"
#include "app_commands.h"
#include "canvas_imgui.h"
#include "crash.h"
#include "language.h"
#include "cli_render.h"
#include "dialogs.h"
#include "immersive.h"
#include "hd_art.h"
#include "main_window.h"
#include "mods/mods_app.h"
#include "mods/project_tab.h"
#include "native_shell.h"
#include "sdl_host.h"
#include "single_instance.h"
#include "sound.h"
#include "text.h"
#include "theme.h"
#include "appearance.h"
#include "options.h"
#include "updates.h"
#include "tips.h"
#include "window_place.h"
#include "version.h"
#include <cstring>

using namespace pfapp;

namespace {

bool writeSnapshot(SDL_GPUDevice* device, SDL_GPUTexture* tex, int w, int h, const std::string& out) {
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    ti.size = uint32_t(w * h * 4);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device, &ti);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src{};
    src.texture = tex, src.w = uint32_t(w), src.h = uint32_t(h), src.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = tb;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);
    std::vector<uint32_t> px(size_t(w) * size_t(h));
    const uint8_t* p = static_cast<const uint8_t*>(SDL_MapGPUTransferBuffer(device, tb, false));
    std::memcpy(px.data(), p, px.size() * 4);
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    for (uint32_t& v : px) v |= 0xFF000000u;
    size_t len = 0;
    uint8_t* png = pf_png_encode(px.data(), w, h, &len);
    if (!png) return false;
    FILE* f = std::fopen(out.c_str(), "wb");
    const bool ok = f && std::fwrite(png, 1, len, f) == len;
    if (f) std::fclose(f);
    pf_buffer_free(png);
    return ok;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (int code = 0; runRenderCli(argc, argv, code)) return code;  // --render, --tilesheet, --help, --version: no window
    if (wantsInstallUpdate(argc, argv)) return runInstallUpdate(argc, argv);  // (an update's elevated half: updates.h)
    if (wantsModApply(argc, argv)) return runModApply(argc, argv);  // (an apply's elevated half: mods/mods_app.h)
    std::string snapshot, dataFolder;
    std::vector<std::string> files, runs;
    std::vector<std::pair<float, float>> hovers;
    struct Click {
        float x, y;
        Uint8 button;
    };
    std::vector<Click> clicks;
    struct Drag {
        float x1, y1, x2, y2;
        bool hold;
    };
    std::vector<Drag> drags;
    int width = 1400, height = 900;
    float scaleArg = 0;
    int waitMs = -1;
    bool immersive = false;
    bool crashTestRun = false;
    std::string crashFolder;
    std::string themeArg;  // --theme dark, light or system; --accent 0 to 7 (a snapshot's look, not saved)
    int accentArg = -1;
    std::string langArg;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--snapshot") snapshot = next();
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &width, &height);
        else if (a == "--scale") scaleArg = float(std::atof(next().c_str()));
        else if (a == "--data") dataFolder = next();
        else if (a == "--run") runs.push_back(next());
        else if (a == "--wait") waitMs = std::atoi(next().c_str());
        else if (a == "--click") {
            float x = 0, y = 0;
            if (std::sscanf(next().c_str(), "%f,%f", &x, &y) == 2) clicks.push_back({x, y, SDL_BUTTON_LEFT});
        }
        else if (a == "--rclick") {
            float x = 0, y = 0;
            if (std::sscanf(next().c_str(), "%f,%f", &x, &y) == 2) clicks.push_back({x, y, SDL_BUTTON_RIGHT});
        }
        else if (a == "--drag") {
            Drag d{};
            char hold[8] = {};
            const int n = std::sscanf(next().c_str(), "%f,%f,%f,%f,%7s", &d.x1, &d.y1, &d.x2, &d.y2, hold);
            d.hold = n == 5 && std::string(hold) == "hold";
            if (n >= 4) drags.push_back(d);
        }
        else if (a == "--hover") {
            float x = 0, y = 0;
            if (std::sscanf(next().c_str(), "%f,%f", &x, &y) == 2) hovers.push_back({x, y});
        }
        else if (a == "--immersive") immersive = true;
        else if (a == "--crash-test") {
            crashTestRun = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') crashFolder = next();
        }
        else if (a == "--theme") themeArg = next();
        else if (a == "--accent") accentArg = std::atoi(next().c_str());
        else if (a == "--lang") langArg = next();
        else if (!a.empty() && a[0] != '-') files.push_back(a);
    }
    if (!snapshot.empty() && !std::getenv("SDL_VIDEODRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    // The one app id (packaging/linux: the .desktop file's name; Wayland's app id and X11's class; Info.plist).
    SDL_SetAppMetadata("PUDForge", PF_APP_VERSION_STR, "io.github.pudforge.PUDForge");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) return std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()), 1;
    // A picture or a test is a program of its own; a start with maps while PUDForge is open gives them to it and ends.
    if (snapshot.empty() && !crashTestRun) {
        const InstanceStart is = sendOrListen(files, [](std::vector<std::string> got) {
            if (App* a = appIfAny())
                a->later([got] {
                    raiseMainWindow();
                    for (const std::string& f : got) app().openPath(f);
                });
        });
        if (is == InstanceStart::Sent) {
            SDL_Quit();
            return 0;
        }
    }
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXBC | SDL_GPU_SHADERFORMAT_DXIL |
                                                    SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB,
                                                false, nullptr);
    if (!device) return std::fprintf(stderr, "SDL_CreateGPUDevice: %s\n", SDL_GetError()), 1;
    const char* basePath = SDL_GetBasePath();
    const std::string base = basePath ? basePath : "";
    int code = 0;
    {
        ui::kit_sdl::SdlHost host(device);
        host.setScale(scaleArg);
        ui::kit_sdl::loadFonts(base + "fonts/");
        if (!ui::kit_sdl::loadIconAtlases(device, base + "res/")) std::fprintf(stderr, "PUDForge: no icon atlases in %sres/\n", base.c_str());
        App a;
        a.host = &host;
        a.device = device;
        a.settingsOff = !snapshot.empty();
        if (crashTestRun) {
            a.settingsOff = true;
            installCrashHandler(crashFolder);
            crashTest();
        }
        if (snapshot.empty()) installCrashHandler();
        importWin32Settings(a);  // the first run on Windows: the Win32 client's settings
        importRuneFoundrySettings(a);  // and RuneFoundry's, once (mods/project_tab.cpp)
        // A snapshot is a picture: it plays nothing.
        setSoundsSilent(!snapshot.empty());
        if (immersive && !snapshot.empty()) forceImmersive();
        chooseUiLanguage(langArg.empty() && !snapshot.empty() ? std::string("en") : langArg);
        loadAppearance(themeArg, accentArg, !snapshot.empty());
        watchSystemTheme();
        if (!dataFolder.empty()) a.data.adoptTree(dataFolder);
        else a.restoreGameData();
        registerCommands();
        MainWindow win;
        a.main = &win;
        host.setQuitRequest([] { app().later([] { app().requestQuit(); }); });
        host.setDropHook([](const std::string& path) { app().later([path] { app().openDropped(path); }); });
        host.setHoverHook(tipHover);
        host.setRightClickHook(windowRightClick);
        host.setModifierHook([] { if (app().main) app().main->modifiersChanged(); });
        if (snapshot.empty()) useNativeShell();  // (macOS: the system's menu bar; a snapshot has no Cocoa window)
        win.menusChanged();
        for (const std::string& f : files) a.openPath(f);
        if (files.empty() && snapshot.empty() && !reopenSession()) openLastMap();  // (Options > General: SHL-125's order)
        win.documentsChanged();
        if (!snapshot.empty()) {
            SDL_GPUTextureCreateInfo ti{};
            ti.type = SDL_GPU_TEXTURETYPE_2D;
            ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            ti.width = uint32_t(width), ti.height = uint32_t(height), ti.layer_count_or_depth = 1, ti.num_levels = 1;
            SDL_GPUTexture* tex = SDL_CreateGPUTexture(device, &ti);
            if (!tex) return std::fprintf(stderr, "snapshot texture: %s\n", SDL_GetError()), 1;
            // Two frames: the first fills the font atlas with the glyphs the text needs; the second is the picture.
            host.snapshot(win, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            a.runLater();
            int dialogs = 0;
            host.setSnapshotModalHook([&](draw::View& content) {
                const int w = std::max(200, content.width()), h = std::max(120, content.height());
                SDL_GPUTextureCreateInfo di = ti;
                di.width = uint32_t(w), di.height = uint32_t(h);
                SDL_GPUTexture* dt = SDL_CreateGPUTexture(device, &di);
                if (!dt) return false;
                const std::string out = snapshot.substr(0, snapshot.rfind('.')) + "-" + std::to_string(++dialogs) + ".png";
                host.snapshot(content, dt, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                host.snapshot(content, dt, w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                std::printf("%s %s\n", writeSnapshot(device, dt, w, h, out) ? "wrote" : "could not write", out.c_str());
                SDL_WaitForGPUIdle(device);
                SDL_ReleaseGPUTexture(device, dt);
                return false;
            });
            // A window of the snapshot's own, so a dialog opened from it is one too (runModal then asks the hook).
            if (!runs.empty() || !clicks.empty() || !drags.empty() || !hovers.empty()) {
                host.snapshotInput(win, width, height, {});
                win.reopenFloats();  // (the floating panels' windows as the input window's: the mouse reaches them)
            }
            for (const std::string& id : runs)
                if (!a.commands.run(id)) std::fprintf(stderr, "--run %s: no such command, or it cannot run now\n", id.c_str());
            a.runLater();
            for (const auto& [x, y, button] : clicks) {
                SDL_Event e[3] = {};
                e[0].type = SDL_EVENT_MOUSE_MOTION, e[0].motion.x = x, e[0].motion.y = y;
                e[1].type = SDL_EVENT_MOUSE_BUTTON_DOWN, e[1].button.button = button, e[1].button.down = true, e[1].button.clicks = 1;
                e[1].button.x = x, e[1].button.y = y;
                e[2] = e[1], e[2].type = SDL_EVENT_MOUSE_BUTTON_UP, e[2].button.down = false;
                host.snapshotMouse(win, {e[0], e[1], e[2]});
                a.runLater();
            }
            for (const Drag& d : drags) {
                std::vector<SDL_Event> ev;
                SDL_Event m{};
                m.type = SDL_EVENT_MOUSE_MOTION, m.motion.x = d.x1, m.motion.y = d.y1;
                ev.push_back(m);
                SDL_Event b{};
                b.type = SDL_EVENT_MOUSE_BUTTON_DOWN, b.button.button = SDL_BUTTON_LEFT, b.button.down = true, b.button.clicks = 1;
                b.button.x = d.x1, b.button.y = d.y1;
                ev.push_back(b);
                for (int k = 1; k <= 8; ++k) {
                    m.motion.x = d.x1 + (d.x2 - d.x1) * float(k) / 8, m.motion.y = d.y1 + (d.y2 - d.y1) * float(k) / 8;
                    m.motion.state = SDL_BUTTON_LMASK;
                    ev.push_back(m);
                }
                if (!d.hold) {
                    b.type = SDL_EVENT_MOUSE_BUTTON_UP, b.button.down = false, b.button.x = d.x2, b.button.y = d.y2;
                    ev.push_back(b);
                }
                host.snapshotMouse(win, ev);
                a.runLater();
            }
            for (const auto& [x, y] : hovers) {
                SDL_Event m{};
                m.type = SDL_EVENT_MOUSE_MOTION, m.motion.x = x, m.motion.y = y;
                host.snapshotMouse(win, {m});
                // (a snapshot's input tells no hover hook: the tip is asked for here, as the host asks after a move)
                const draw::Point pt{int(x), int(y)};
                tipHover(win, pt, draw::Router(win).tip(pt), false);
                host.snapshotTimers(700);  // (the tip's wait)
                std::printf("tip: %s\n", narrow(shownTip()).c_str());
            }
            if (waitMs >= 0) {
                host.snapshot(win, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                advanceImmersive(waitMs);
            }
            host.snapshot(win, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            const bool ok = writeSnapshot(device, tex, width, height, snapshot);
            std::printf("%s %s\n", ok ? "wrote" : "could not write", snapshot.c_str());
            code = ok ? 0 : 1;
            SDL_WaitForGPUIdle(device);
            SDL_ReleaseGPUTexture(device, tex);
        } else {
            // The window where it was last time (placeWindow, before it shows), and maximized again after.
            host.setWindowMadeHook([](SDL_Window* w) { placeWindow(w); });
            const bool shown = host.show(win, L"PUDForge", width, height);
            host.setWindowMadeHook(nullptr);
            if (!shown) return std::fprintf(stderr, "could not open a window\n"), 1;
            windowShown(host.mainWindow());
            win.applyLayout();
            win.mapView().showReach = a.number("View/Reach", 0) != 0;
            if (a.number("View/AnimateWater", 0)) win.mapView().setWaterAnimated(true);
            restoreHdArt();
            a.updateTitle();
            // Where Warcraft II is: asked on the first run even when one was found (two products can be installed, with
            // different artwork), and on any run where the remembered folder has gone. Quit closes the program.
            const bool firstRun = a.number("Game/SetupSeen", 0) == 0;
            if ((firstRun || !a.data.ready()) && !showGameSetup(true)) {
                code = 1;
            } else {
                a.setNumber("Game/SetupSeen", 1);
                if (firstRun) offerFileTypesOnce();
                askAboutCrashes();
                removeOldUpdateFiles();
                startQuietUpdateCheck();
                completeInstall();  // (Windows: after the Win32 client's updater, which brings only the exe)
                if (a.docs.empty()) a.status(a.data.ready() ? L"Warcraft II data: " + widen(a.data.folder()) : L"");
                host.run();
                saveWindowPlace(host.mainWindow());
            }
        }
        a.main = nullptr;
        a.host = nullptr;
    }
    ui::kit_sdl::unloadIconAtlases();
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return code;
}
