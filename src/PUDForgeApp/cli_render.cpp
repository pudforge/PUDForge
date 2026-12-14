// The headless runs: a map or a tileset to a PNG, the usage and the version, with no window (the Win32 client's
// Capture.cpp, which scripts, CI and bug reports still call). The arguments and the pixels are
// PUDForgeEditor/render_cli's; here the game is found and the file written.
//
// And the first run's import of the Win32 client's settings: the registry is read here (only read: no key or value is
// written or deleted, so the Win32 client keeps working as it was), and win32_settings decides what each value becomes.

#include "cli_render.h"

#include <cstdio>
#include <filesystem>
#include <iterator>

#include "app.h"
#include "file_write.h"
#include "game_data.h"
#include "render_cli.h"
#include "settings.h"
#include "text.h"
#include "version.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace pfapp {

namespace {

#ifdef _WIN32
// A program started from Explorer has no console; one started from a shell that is not a console's (a script's
// redirect) has its streams already. Only when neither: the parent's console, so the answer is seen.
void attachParentConsole() {
    if (GetConsoleWindow() || !AttachConsole(ATTACH_PARENT_PROCESS)) return;
    auto redirected = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        return h && h != INVALID_HANDLE_VALUE;
    };
    FILE* unused = nullptr;
    if (!redirected(STD_OUTPUT_HANDLE)) freopen_s(&unused, "CONOUT$", "w", stdout);
    if (!redirected(STD_ERROR_HANDLE)) freopen_s(&unused, "CONOUT$", "w", stderr);
}
#endif

void say(const std::string& text) {
    std::fputs(text.c_str(), stdout);
    std::fflush(stdout);
}

bool writePng(const std::string& path, const std::vector<uint32_t>& px, int w, int h) {
    size_t len = 0;
    uint8_t* png = pf_png_encode(px.data(), w, h, &len);
    if (!png) return false;
    std::string error;
    const bool ok = pfe::writeFile(pathOf(path), std::string_view(reinterpret_cast<const char*>(png), len), error);
    pf_buffer_free(png);
    return ok;
}

// The folder the editor would use: the one chosen last time, the Win32 client's on a first run, then the guesses.
bool findGame(GameData& data) {
    const pfe::Settings settings(pathOf(settingsPath()));
    if (const auto chosen = settings.text("Game/Path"); chosen && data.adoptTree(*chosen)) return true;
    if (!settings.has("Game/Path"))
        for (const pfe::Win32Value& v : readWin32Settings())
            if (v.key.empty() && v.name == "GamePath" && data.adoptTree(v.text)) return true;
    return data.searchNearProgram() || data.searchUsualPlaces();
}

int renderMap(const pfe::RenderArgs& args, GameData& data) {
    pf_status status = PF_OK;
    pf_map* map = pf_map_open_file(args.map.c_str(), &status);
    if (!map) {
        say("cannot open " + args.map + " (status " + std::to_string(int(status)) + ")\n");
        return 1;
    }
    pfe::MapImage what;
    what.x0 = args.x, what.y0 = args.y;
    what.cols = args.haveRect ? args.w : pf_map_width(map);
    what.rows = args.haveRect ? args.h : pf_map_height(map);
    if (what.x0 < 0 || what.y0 < 0 || what.cols <= 0 || what.rows <= 0 || what.x0 + what.cols > pf_map_width(map) ||
        what.y0 + what.rows > pf_map_height(map)) {
        say(narrow(format(L"the tile rectangle is not inside a %dx%d map\n", pf_map_width(map), pf_map_height(map))));
        pf_map_free(map);
        return 2;
    }
    const int tilePx = pfe::renderTilePx(args, what.cols, what.rows);
    if (args.remastered) {
        // The editor's own import and its cache (hd_art.cpp names them alike), so a second render, or one after the
        // editor has shown the artwork, reads the cache instead of the atlases.
        HdRequest request;
        if (!data.prepareHd(tilePx, request)) {
            say("--art remastered: no Warcraft II Remastered artwork found on this computer\n");
            pf_map_free(map);
            return 1;
        }
        if (const std::string dir = dataDir(); !dir.empty()) request.cachePath = dir + "hd-" + std::to_string(tilePx) + ".cache";
        pf_hd_cache* cache = buildHdArt(request, nullptr);
        if (!cache) {
            say("--art remastered: could not read the Warcraft II Remastered artwork\n");
            pf_map_free(map);
            return 1;
        }
        data.adoptHd(cache);
    }
    const pf_tileset_art* art = data.tileset(pf_map_tileset(map));
    pf_sprite_set* sprites = nullptr;
    if (args.units && art && (sprites = pf_sprite_set_create())) data.addMissingSprites(map, sprites, args.remastered, data.hd());
    // Not fatal, and worth saying: flat colours still show the shape of a map and every rule about it still holds.
    if (!art) say("no game artwork found; drawing flat terrain colours\n");
    what.art = art;
    what.sprites = sprites;
    what.overlay = args.overlay;
    what.grid = args.grid;
    what.scale = args.scale;
    what.tilePx = tilePx;
    std::vector<uint32_t> px;
    int w = 0, h = 0;
    const bool composed = pfe::composeMapImage(map, what, px, w, h);
    if (composed && (args.outW > 0 || args.outH > 0)) {
        int ow = w, oh = h;
        pfe::fitSize(w, h, args.outW, args.outH, ow, oh);
        px = pfe::resizePixels(px, w, h, ow, oh);
        w = ow, h = oh;
    }
    int code = 0;
    if (!composed) {
        say("composition failed\n");
        code = 3;
    } else if (writePng(args.out, px, w, h)) {
        say(narrow(format(L"wrote %ls  %dx%d px, tiles %d,%d %dx%d, %ls artwork at %d px a tile\n", widen(args.out).c_str(), w, h, what.x0, what.y0,
                          what.cols, what.rows, args.remastered ? L"Remastered" : L"classic", tilePx)));
    } else {
        say("cannot write " + args.out + "\n");
        code = 4;
    }
    if (sprites) pf_sprite_set_free(sprites);
    pf_map_free(map);
    return code;
}

int renderTilesheet(const pfe::RenderArgs& args, GameData& data) {
    const pf_tileset_art* art = data.tileset(args.tilesheet);
    if (!art) {
        say(narrow(format(L"no artwork for tileset %d. Is the game folder right?\n", args.tilesheet)));
        return 1;
    }
    std::vector<uint32_t> px;
    int w = 0, h = 0, count = 0;
    pfe::composeTilesheet(art, args.columns, args.scale, px, w, h, count);
    const bool ok = writePng(args.out, px, w, h);
    say(narrow(format(ok ? L"wrote %ls  %d megatiles\n" : L"cannot write %ls (%d megatiles)\n", widen(args.out).c_str(), count)));
    return ok ? 0 : 4;
}

}  // namespace

bool runRenderCli(int argc, char** argv, int& code) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (!pfe::wantsRenderCli(args)) return false;
#ifdef _WIN32
    attachParentConsole();
#endif
    const pfe::RenderCommand c = pfe::parseRenderCli(args, PF_APP_VERSION_STR);
    if (c.kind == pfe::RenderCommand::Kind::Print) {
        say(c.text);
        code = c.code;
        return true;
    }
    const pfe::RenderArgs& a = c.args;
    GameData data;
    if (!a.data.empty()) {
        // A folder given must not be ignored: a picture in flat colours because a path was wrong looks like a bug.
        if (!data.adoptTree(a.data)) {
            say("no Warcraft II data in " + a.data + "\n");
            return code = 1, true;
        }
    } else {
        findGame(data);
    }
    if (a.tilesheet >= 0) {
        if (a.tilesheet > 3) return say("--tilesheet wants 0 to 3\n"), code = 2, true;
        return code = renderTilesheet(a, data), true;
    }
    if (a.map.empty()) return say(pfe::renderUsage()), code = 2, true;
    return code = renderMap(a, data), true;
}

// ------------------------------------------------------------------ the Win32 client's settings

std::vector<pfe::Win32Value> readWin32Settings() {
    std::vector<pfe::Win32Value> out;
#ifdef _WIN32
    for (const char* sub : {"", "Recent", "Settings"}) {
        const std::wstring path = std::wstring(L"Software\\PUDForge") + (*sub ? L"\\" + widen(sub) : L"");
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        for (DWORD i = 0;; ++i) {
            wchar_t name[256];
            DWORD nameLen = DWORD(std::size(name)), type = 0, size = 0;
            LSTATUS st = RegEnumValueW(key, i, name, &nameLen, nullptr, &type, nullptr, &size);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) continue;
            std::vector<uint8_t> bytes(size_t(size) + sizeof(wchar_t), 0);
            nameLen = DWORD(std::size(name));
            DWORD got = size;
            if (RegEnumValueW(key, i, name, &nameLen, nullptr, &type, bytes.data(), &got) != ERROR_SUCCESS) continue;
            pfe::Win32Value v;
            v.key = sub;
            v.name = narrow(std::wstring(name, nameLen));
            if (type == REG_DWORD && got == sizeof(DWORD)) {
                v.kind = pfe::Win32Value::Kind::Number;
                v.number = uint32_t(bytes[0]) | uint32_t(bytes[1]) << 8 | uint32_t(bytes[2]) << 16 | uint32_t(bytes[3]) << 24;
            } else if (type == REG_SZ) {
                v.kind = pfe::Win32Value::Kind::Text;
                // (the stored size may or may not count the terminator)
                const wchar_t* w = reinterpret_cast<const wchar_t*>(bytes.data());
                v.text = narrow(std::wstring(w, wcsnlen(w, got / sizeof(wchar_t))));
            } else if (type == REG_BINARY) {
                v.kind = pfe::Win32Value::Kind::Bytes;
                v.bytes.assign(bytes.begin(), bytes.begin() + got);
            } else {
                continue;
            }
            out.push_back(std::move(v));
        }
        RegCloseKey(key);
    }
#endif
    return out;
}

void importWin32Settings(App& a) {
#ifdef _WIN32
    if (a.settingsOff) return;
    std::error_code ec;
    if (std::filesystem::exists(pathOf(settingsPath()), ec) || ec) return;
    const auto values = pfe::win32SettingsImport(readWin32Settings());
    if (values.empty()) return;
    for (const auto& [name, value] : values) a.settings().set(name, value);
    a.log(format(L"Brought over %d settings from the Win32 PUDForge", int(values.size())));
#else
    (void)a;
#endif
}

}  // namespace pfapp
