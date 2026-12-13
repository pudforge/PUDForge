// PUDForge on SDL3: one program for Windows, macOS and Linux. The UI is the kit's views (src/kit) drawn by Dear ImGui's
// rasterizer on the SDL GPU device (src/kit_sdl); the map logic is the core's, behind its C ABI.
//
// usage: PUDForge [map.pud ...] [--data <folder>] [--snapshot <out.png>] [--size <w>x<h>] [--scale <s>]
//   --snapshot: draws the main window once without showing it, writes the picture and exits (no settings are read
//   or written, so a snapshot is the same on every machine).
//   --run <command id>: with --snapshot, runs the command before the picture (repeatable). A dialog it opens is drawn
//   to <out>-<n>.png (its own size) and closed, so every dialog can be checked without a window.

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app.h"
#include "app_commands.h"
#include "canvas_imgui.h"
#include "dialogs.h"
#include "main_window.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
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

// The first run, or a remembered folder that has gone: the game is required, so ask for it until it is found or the
// user gives up.
bool askForGame(App& a) {
    for (;;) {
        const int r = ask(L"Find Warcraft II",
                          L"PUDForge draws maps with the game's own artwork, so it needs a copy of Warcraft II: War2Combat, "
                          L"Warcraft II Battle.net Edition or Warcraft II Remastered.\n\nChoose the folder the game is installed in.",
                          {{L"Choose Folder...", 1, true}, {L"Quit", 0, false, true}});
        if (r != 1) return false;
        const std::string folder = pickFolder();
        if (folder.empty()) continue;
        if (a.data.adoptTree(folder)) {
            a.setText("Game/Path", folder);
            return true;
        }
        message(L"Find Warcraft II", format(L"There is no Warcraft II data in %ls.", widen(folder).c_str()), true);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string snapshot, dataFolder;
    std::vector<std::string> files, runs;
    int width = 1400, height = 900;
    float scaleArg = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--snapshot") snapshot = next();
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &width, &height);
        else if (a == "--scale") scaleArg = float(std::atof(next().c_str()));
        else if (a == "--data") dataFolder = next();
        else if (a == "--run") runs.push_back(next());
        else if (a == "--version") return std::printf("PUDForge %s\n", PF_APP_VERSION_STR), 0;
        else if (!a.empty() && a[0] != '-') files.push_back(a);
    }
    if (!snapshot.empty() && !std::getenv("SDL_VIDEODRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_SetAppMetadata("PUDForge", PF_APP_VERSION_STR, "io.github.pudforge");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) return std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()), 1;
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
        if (!dataFolder.empty()) a.data.adoptTree(dataFolder);
        else a.restoreGameData();
        registerCommands();
        MainWindow win;
        a.main = &win;
        host.setQuitRequest([] { app().later([] { app().requestQuit(); }); });
        host.setDropHook([](const std::string& path) { app().later([path] { app().openPath(path); }); });
        win.menusChanged();
        for (const std::string& f : files) a.openPath(f);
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
            if (!runs.empty()) host.snapshotInput(win, width, height, {});
            for (const std::string& id : runs)
                if (!a.commands.run(id)) std::fprintf(stderr, "--run %s: no such command, or it cannot run now\n", id.c_str());
            a.runLater();
            host.snapshot(win, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            const bool ok = writeSnapshot(device, tex, width, height, snapshot);
            std::printf("%s %s\n", ok ? "wrote" : "could not write", snapshot.c_str());
            code = ok ? 0 : 1;
            SDL_WaitForGPUIdle(device);
            SDL_ReleaseGPUTexture(device, tex);
        } else {
            if (!host.show(win, L"PUDForge", width, height)) return std::fprintf(stderr, "could not open a window\n"), 1;
            win.applyLayout();
            win.mapView().showReach = a.number("View/Reach", 0) != 0;
            if (a.number("View/AnimateWater", 0)) win.mapView().setWaterAnimated(true);
            a.updateTitle();
            if (!a.data.ready() && !askForGame(a)) {
                code = 1;
            } else {
                if (a.docs.empty()) a.status(a.data.ready() ? L"Warcraft II data: " + widen(a.data.folder()) : L"");
                host.run();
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
