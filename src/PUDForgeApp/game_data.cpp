#include "game_data.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "mods/mod_graphics.h"
#include "text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace pfapp {
namespace {

const char* kInside[] = {"", "/x86/Data", "/Data", "/data", "/War2Dat"};

std::vector<std::string> usualPlaces() {
    std::vector<std::string> out;
#ifdef _WIN32
    for (const char* p : {"C:/Program Files (x86)/War2Combat", "C:/War2Combat", "C:/Program Files (x86)/Warcraft II Remastered",
                          "C:/Program Files/Warcraft II Remastered", "C:/Program Files (x86)/Warcraft II BNE", "C:/Program Files/Warcraft II BNE",
                          "C:/Program Files (x86)/GOG Galaxy/Games/Warcraft II BNE"})
        out.push_back(p);
#elif defined(__APPLE__)
    out.push_back("/Applications/Warcraft II");
    if (const char* h = std::getenv("HOME")) out.push_back(std::string(h) + "/Applications/Warcraft II");
#else
    if (const char* h = std::getenv("HOME")) {
        const std::string home = h;
        for (const char* p : {"/.wine/drive_c/Program Files (x86)/War2Combat", "/.wine/drive_c/Program Files (x86)/Warcraft II BNE",
                              "/Games/warcraft-ii/drive_c/Program Files (x86)/Warcraft II BNE", "/.local/share/War2Combat"})
            out.push_back(home + p);
    }
#endif
    return out;
}

std::string trimmed(std::string p) {
    while (!p.empty() && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return p;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Whether the game's data can be read out of exactly this folder. Not adopt():
// adopting installs the folder's string table into the core, and a probe must
// leave the running program's names alone.
bool hasDataAt(const std::string& folder) {
    if (folder.empty()) return false;
    std::error_code ec;
    if (!fs::is_directory(pathOf(folder), ec)) return false;
    pf_data_source* source = pf_data_source_create();
    if (!source) return false;
    pf_data_source_add_files(source, folder.c_str());
    pf_data_source_add_directory(source, folder.c_str());
    pf_tileset_art* probe = pf_tileset_art_open_source(source, 0, nullptr);
    const bool ok = probe != nullptr;
    if (probe) pf_tileset_art_free(probe);
    pf_data_source_free(source);
    return ok;
}

#ifdef _WIN32
std::string regString(HKEY root, const wchar_t* path, const wchar_t* value) {
    wchar_t buf[1024] = {};
    DWORD size = sizeof buf;
    if (RegGetValueW(root, path, value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
    return narrow(buf);
}

void registryCandidates(std::vector<GameInstall>& out) {
    // The BNE key points at the map editor rather than the install, so its parent is what we want.
    const std::string editor = trimmed(regString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Blizzard Entertainment\\Warcraft II BNE", L"War2CD"));
    if (const size_t up = editor.find_last_of("\\/"); up != std::string::npos) out.push_back({"Warcraft II BNE", editor.substr(0, up)});
    for (const wchar_t* root : {L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, root, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        for (DWORD i = 0;; ++i) {
            wchar_t name[256] = {};
            DWORD len = 256;
            if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            const std::wstring sub = std::wstring(root) + L"\\" + name;
            const std::string shown = regString(HKEY_LOCAL_MACHINE, sub.c_str(), L"DisplayName");
            const std::string l = lower(shown);
            if (l.find("warcraft ii") == std::string::npos && l.find("war2") == std::string::npos) continue;
            const std::string where = trimmed(regString(HKEY_LOCAL_MACHINE, sub.c_str(), L"InstallLocation"));
            if (!where.empty()) out.push_back({shown, where});
        }
        RegCloseKey(key);
    }
}
#endif

std::string programDir() {
    const char* base = SDL_GetBasePath();
    return base ? trimmed(base) : std::string();
}

}  // namespace

std::string findDataIn(const std::string& root) {
    if (root.empty()) return {};
    const std::string base = trimmed(root);
    for (const char* inside : kInside)
        if (hasDataAt(base + inside)) return base + inside;
    return {};
}

std::vector<GameInstall> findGameInstalls() {
    std::vector<GameInstall> candidates;
    // PUDForge.ini beside the program, [Game] Path=: a copy on a stick can say where the game is.
    {
        std::ifstream ini(pathOf(programDir() + "/PUDForge.ini"));
        std::string line;
        while (std::getline(ini, line))
            if (lower(line).rfind("path=", 0) == 0) {
                std::string p = line.substr(5);
                while (!p.empty() && (p.back() == '\r' || p.back() == ' ')) p.pop_back();
                candidates.push_back({"PUDForge.ini", p});
            }
    }
#ifdef _WIN32
    registryCandidates(candidates);
#endif
    for (const std::string& p : usualPlaces()) candidates.push_back({"", p});
    std::vector<GameInstall> found;
    for (const GameInstall& c : candidates) {
        std::string data = findDataIn(c.path);
        if (data.empty()) continue;
        // One spelling of each folder: the registry writes back slashes, the usual places forward ones, and the same
        // install must not be offered twice.
        data = utf8Of(pathOf(data).lexically_normal().make_preferred());
        while (data.size() > 3 && (data.back() == '/' || data.back() == '\\')) data.pop_back();
        const std::string ld = lower(data);
        if (std::any_of(found.begin(), found.end(), [&](const GameInstall& k) {
                const std::string lk = lower(k.path);
                return lk.find(ld) != std::string::npos || ld.find(lk) != std::string::npos;
            }))
            continue;
        // Named after the folder it resolved to: the BNE key is written by
        // War2Combat's installer as well as Blizzard's.
        const std::string label = ld.find("remastered") != std::string::npos   ? "Warcraft II Remastered"
                                  : ld.find("war2combat") != std::string::npos ? "War2Combat"
                                  : !c.label.empty()                          ? c.label
                                                                              : "Warcraft II";
        found.push_back({label, data});
    }
    return found;
}

GameData::~GameData() {
    for (pf_tileset_art* a : arts_)
        if (a) pf_tileset_art_free(a);
    if (hd_) pf_hd_cache_free(hd_);
    for (pf_sprite* s : portraits_)
        if (s) pf_sprite_free(s);
    if (strings_) pf_strings_free(strings_);  // (first: freeing one uninstalls it)
    if (source_) pf_data_source_free(source_);
}

void GameData::useGameStrings() {
    pf_strings* opened = source_ ? pf_strings_open_source(source_, nullptr) : nullptr;
    if (!opened) return;
    pf_use_strings(opened);
    if (strings_) pf_strings_free(strings_);
    strings_ = opened;
}

bool GameData::adopt(const std::string& folder) {
    if (folder.empty()) return false;
    pf_data_source* source = pf_data_source_create();
    if (!source) return false;
    // Loose files beat archives, a patch archive beats the base one: the core's precedence.
    pf_data_source_add_files(source, folder.c_str());
    pf_data_source_add_directory(source, folder.c_str());
    pf_tileset_art* probe = pf_tileset_art_open_source(source, 0, nullptr);
    if (!probe) {
        pf_data_source_free(source);
        return false;
    }
    for (pf_tileset_art*& a : arts_)
        if (a) pf_tileset_art_free(a), a = nullptr;
    for (pf_sprite*& s : portraits_)
        if (s) pf_sprite_free(s), s = nullptr;
    arts_[0] = probe;
    if (hd_) pf_tileset_art_use_hd(probe, hd_, 0);
    if (source_) pf_data_source_free(source_);
    source_ = source;
    folder_ = folder;
    useGameStrings();
    return true;
}

bool GameData::searchNearProgram() {
    std::string dir = programDir();
    for (int depth = 0; depth < 6 && !dir.empty(); ++depth) {
        if (hasDataAt(dir) && adopt(dir)) return true;
        if (hasDataAt(dir + "/War2Dat") && adopt(dir + "/War2Dat")) return true;
        const size_t up = dir.find_last_of("\\/");
        if (up == std::string::npos || up < 2) break;
        dir.resize(up);
    }
    return false;
}

bool GameData::searchUsualPlaces() {
    for (const std::string& p : usualPlaces())
        if (adoptTree(p)) return true;
    return false;
}

pf_tileset_art* GameData::tileset(int tileset) {
    if (!source_ || tileset < 0 || tileset > 3) return nullptr;
    pf_tileset_art*& art = arts_[size_t(tileset)];
    if (!art) {
        art = pf_tileset_art_open_source(source_, tileset, nullptr);
        // Drawn *through* the tileset: it still says which megatile a tile value means.
        if (art && hd_) pf_tileset_art_use_hd(art, hd_, tileset);
    }
    return art;
}

pf_sprite* GameData::openUnitSprite(int unit, int tileset) const {
    if (!source_) return nullptr;
    pf_sprite* s = pf_sprite_open_source(source_, unit, tileset, nullptr);
    if (!s && tileset != 0) s = pf_sprite_open_source(source_, unit, 0, nullptr);
    return s;
}

const pf_sprite* GameData::portraits(int tileset) {
    if (!source_ || tileset < 0 || tileset > 3) return nullptr;
    pf_sprite*& sheet = portraits_[size_t(tileset)];
    if (!sheet) {
        char path[128] = {};
        if (pf_portrait_path(tileset, path, sizeof path) <= 0) return nullptr;
        size_t len = 0;
        uint8_t* bytes = pf_data_source_read(source_, path, &len);
        if (!bytes) return nullptr;
        sheet = pf_sprite_open_memory(bytes, len, nullptr);
        pf_buffer_free(bytes);
    }
    return sheet;
}

int GameData::addMissingSprites(const pf_map* map, pf_sprite_set* set, bool hd, const pf_hd_cache* from) const {
    if (!source_ || !map || !set) return 0;
    const int ts = pf_map_tileset(map);
    const pf_hd_cache* cache = from ? from : hd_;
    int added = 0;
    for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK || pf_sprite_set_has(set, u.type, u.owner)) continue;
        // A unit the Remastered artwork has nothing for (the Circle of Power) is the game's own sprite, not a hole.
        // The tileset's own where the sheets have one: a winter keep has snow on it.
        pf_sprite* s = hd && cache ? pf_hd_cache_tileset_sprite(cache, u.type, ts, u.owner, nullptr) : nullptr;
        if (!s) s = openUnitSprite(u.type, ts);
        if (s && pf_sprite_set_add(set, u.type, u.owner, s) == PF_OK) ++added;
    }
    return added;
}

std::vector<uint8_t> GameData::readFile(const std::string& path) const {
    if (!source_ || path.empty()) return {};
    size_t len = 0;
    uint8_t* bytes = pf_data_source_read(source_, path.c_str(), &len);
    if (!bytes) return {};
    std::vector<uint8_t> out(bytes, bytes + len);
    std::free(bytes);
    return out;
}

// ------------------------------------------------- the Remastered artwork

namespace {

bool readWhole(const std::string& path, std::vector<uint8_t>& out) {
    out.clear();
    std::ifstream in(pathOf(path), std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamoff size = in.tellg();
    if (size <= 0 || size > (int64_t(512) << 20)) return false;
    out.resize(size_t(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(out.data()), size)) return out.clear(), false;
    return true;
}

// Written beside and renamed into place: a cache cut off half way would be read back next run as one with holes.
bool writeWhole(const std::string& path, const uint8_t* bytes, size_t length) {
    const fs::path to = pathOf(path), part = pathOf(path + ".part");
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out || !out.write(reinterpret_cast<const char*>(bytes), std::streamsize(length))) return false;
    }
    std::error_code ec;
    fs::rename(part, to, ec);
    if (ec) fs::remove(part, ec);
    return !ec;
}

std::string sheetOf(const std::string& sidecar) { return sidecar.substr(0, sidecar.size() - 5) + ".png"; }

// The biggest sheet answers for the set: a patch that changes the artwork changes this, and one that does not leaves
// the cache alone.
std::string hdStamp(const std::string& dir) {
    std::error_code ec;
    const fs::path probe = pathOf(dir + "/unit/units_human_common_sprites.png");
    const auto size = fs::file_size(probe, ec);
    if (ec) return {};
    const auto when = fs::last_write_time(probe, ec);
    if (ec) return {};
    return std::to_string(size) + "-" + std::to_string(int64_t(when.time_since_epoch().count()));
}

}  // namespace

std::string findHdArtIn(const std::string& dataFolder) {
    if (dataFolder.empty()) return {};
    const std::string base = trimmed(dataFolder);
    std::error_code ec;
    for (const char* inside : kInside)
        if (fs::is_directory(pathOf(base + inside + "/Art/hd/unit"), ec)) return base + inside + "/Art/hd";
    return {};
}

pf_hd_cache* buildHdArt(const HdRequest& request, HdProgress* progress) {
    auto cancelled = [&] { return progress && progress->cancel.load(); };
    auto step = [&] {
        if (progress) ++progress->done;
    };
    // The kept one first, which is the whole point of having written it.
    std::vector<uint8_t> held;
    if (!request.cachePath.empty() && readWhole(request.cachePath, held))
        if (pf_hd_cache* loaded = pf_hd_cache_load(held.data(), held.size(), request.tilePx, request.stamp.c_str(), nullptr)) {
            if (progress) progress->fromCache = true;
            return loaded;
        }
    held = {};

    const std::string& dir = request.dir;
    pf_hd_cache* cache = pf_hd_cache_create(request.tilePx, request.stamp.c_str());
    if (!cache) return nullptr;
    auto text = [](const std::vector<uint8_t>& v) { return reinterpret_cast<const char*>(v.data()); };
    // A sheet is known by its name in the game's folder (the masks are matched to the sprites by it); its bytes come
    // from the overlay when the project has that file (pfe::mods::hdSheetFile).
    const fs::path gameArt = pathOf(dir), overlayArt = request.overlay.empty() ? fs::path() : pathOf(request.overlay);
    auto unitSheets = [&](const char* suffix) {
        std::vector<std::string> out;
        for (const std::string& name : pfe::mods::hdSheetNames(gameArt, overlayArt, "unit", suffix)) out.push_back(dir + "/unit/" + name);
        return out;
    };
    auto fileOf = [&](const std::string& path) {
        return utf8Of(pfe::mods::hdSheetFile(gameArt, overlayArt, path.substr(dir.size() + 1)));
    };

    // Which sheets are worth decoding, asked of the sidecars alone: five of the forty-two unit sheets hold everything
    // an editor draws, and a sheet is a quarter of a second and 235 MB. The masks are matched to the sprites already
    // taken, so they can only be asked once those are in; counted here by name.
    struct Sheet {
        std::string sidecar;
        std::vector<uint8_t> json;
    };
    std::vector<Sheet> sprites;
    for (const std::string& sidecar : unitSheets("_sprites.json")) {
        Sheet sh{sidecar, {}};
        if (!readWhole(fileOf(sidecar), sh.json) || pf_hd_cache_add_atlas(cache, sidecar.c_str(), text(sh.json), sh.json.size(), nullptr, 0) <= 0)
            continue;
        sprites.push_back(std::move(sh));
    }
    std::vector<std::string> masks;
    for (const std::string& sidecar : unitSheets("_masks.json")) {
        const std::string partner = sidecar.substr(0, sidecar.size() - 11) + "_sprites.json";
        if (std::any_of(sprites.begin(), sprites.end(), [&](const Sheet& sh) { return sh.sidecar == partner; })) masks.push_back(sidecar);
    }
    // Named for the artwork rather than the tileset ids, and the last two do not pair the way their names suggest:
    // bgs_Swamp is the wasteland and bgs_XSwamp is the swamp, which is what the megatile counts say.
    struct Terrain {
        const char* file;
        int tileset;
    };
    static const Terrain kTerrain[] = {
        {"bgs_Forest", PF_TILESET_FOREST}, {"bgs_Ice", PF_TILESET_WINTER}, {"bgs_Swamp", PF_TILESET_WASTELAND}, {"bgs_XSwamp", PF_TILESET_SWAMP}};
    const bool icons = request.iconW > 0 && request.iconH > 0 && !request.unitsOnly;
    const size_t terrains = request.unitsOnly ? 0 : std::size(kTerrain);
    if (progress) progress->total = int(sprites.size() + masks.size() + terrains) + (icons ? 2 : 0);

    std::vector<uint8_t> json, png;
    for (const Sheet& sh : sprites) {
        if (cancelled()) return pf_hd_cache_free(cache), nullptr;
        if (readWhole(fileOf(sheetOf(sh.sidecar)), png))
            pf_hd_cache_add_atlas(cache, sh.sidecar.c_str(), text(sh.json), sh.json.size(), png.data(), png.size());
        step();
    }
    sprites.clear();
    // The team colours. Without them every unit is the colour the artwork was rendered in.
    for (const std::string& sidecar : masks) {
        if (cancelled()) return pf_hd_cache_free(cache), nullptr;
        if (readWhole(fileOf(sidecar), json) && pf_hd_cache_add_masks(cache, sidecar.c_str(), text(json), json.size(), nullptr, 0) > 0 &&
            readWhole(fileOf(sheetOf(sidecar)), png))
            pf_hd_cache_add_masks(cache, sidecar.c_str(), text(json), json.size(), png.data(), png.size());
        step();
    }
    // The command icons: one sheet holds all four tilesets' runs, and its mask sheet beside it the team colour. -1 takes
    // the four out of one decode; the face sheet is the biggest the game ships.
    if (icons)
        for (const char* sheet : {"Portrait-face", "Portrait-mask"}) {
            if (cancelled()) return pf_hd_cache_free(cache), nullptr;
            const std::string base = dir + "/HUD/" + sheet;
            const bool face = std::string(sheet) == "Portrait-face";
            if (readWhole(base + ".json", json) && readWhole(base + ".png", png)) {
                if (face) pf_hd_cache_add_portraits(cache, -1, text(json), json.size(), png.data(), png.size(), request.iconW, request.iconH);
                else pf_hd_cache_add_portrait_masks(cache, -1, text(json), json.size(), png.data(), png.size(), request.iconW, request.iconH);
            }
            step();
        }
    for (const Terrain& t : kTerrain) {
        if (request.unitsOnly) break;
        if (cancelled()) return pf_hd_cache_free(cache), nullptr;
        const std::string base = dir + "/bgs/" + t.file;
        if (readWhole(base + ".json", json) && pf_hd_cache_add_terrain(cache, t.tileset, text(json), json.size(), nullptr, 0) > 0 &&
            readWhole(base + ".png", png))
            pf_hd_cache_add_terrain(cache, t.tileset, text(json), json.size(), png.data(), png.size());
        step();
    }
    png = {};
    if (pf_hd_cache_sprite_count(cache) <= 0) return pf_hd_cache_free(cache), nullptr;

    // Kept for next time. A cache that cannot be written is not a failure: the artwork is in memory, and the import
    // simply happens again next run.
    size_t length = 0;
    if (uint8_t* bytes = pf_hd_cache_save(cache, &length)) {
        if (!request.cachePath.empty()) writeWhole(request.cachePath, bytes, length);
        pf_buffer_free(bytes);
    }
    return cache;
}

const std::string& GameData::hdFolder() {
    if (hdLooked_ && hdFolderFor_ == folder_) return hdFolder_;
    hdLooked_ = true;
    hdFolderFor_ = folder_;
    hdFolder_ = findHdArtIn(folder_);
    // Beside the data in use first; else any Remastered install on this machine. The tilesets are the same megatile
    // for megatile, so War2Combat's data can be drawn with Remastered's art.
    if (hdFolder_.empty())
        for (const GameInstall& g : findGameInstalls())
            if (hdFolder_ = findHdArtIn(g.path); !hdFolder_.empty()) break;
    return hdFolder_;
}

bool GameData::prepareHd(int tilePx, HdRequest& out) {
    out = HdRequest();
    if (tilePx <= 0 || hdFolder().empty()) return false;
    out.dir = hdFolder_;
    out.tilePx = tilePx;
    out.stamp = hdStamp(out.dir);
    // The icons' box from the game's own sheet, read here because it is in the archives and the import runs on a
    // thread that must not touch them. Twice the game's, whatever the tile size: a palette cell is 56 px at 100 %, so
    // that is sharp to about 135 % and filtered above, and three times cost 33 MB more (59 MB against 26) for cells
    // only a 200 % screen draws that big.
    if (const pf_sprite* classic = portraits(0)) {
        out.iconW = pf_sprite_width(classic) * 2;
        out.iconH = pf_sprite_height(classic) * 2;
        out.stamp += "-icons" + std::to_string(out.iconW) + "x" + std::to_string(out.iconH);
    }
    return true;
}

void GameData::adoptHd(pf_hd_cache* cache) {
    if (hd_ == cache) return;
    if (hd_) pf_hd_cache_free(hd_);
    hd_ = cache;
    ++hdGen_;
    // A null cache takes the Remastered tiles off: the maps hold these tilesets' pointers, so they are not reopened.
    for (size_t i = 0; i < arts_.size(); ++i)
        if (arts_[i]) pf_tileset_art_use_hd(arts_[i], hd_, int(i));
}

pf_ai_scripts* GameData::openAiScripts() const { return source_ ? pf_ai_scripts_open_source(source_, nullptr) : nullptr; }

}  // namespace pfapp
