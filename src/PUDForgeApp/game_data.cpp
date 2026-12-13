#include "game_data.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>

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
    if (!arts_[size_t(tileset)]) arts_[size_t(tileset)] = pf_tileset_art_open_source(source_, tileset, nullptr);
    return arts_[size_t(tileset)];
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

int GameData::addMissingSprites(const pf_map* map, pf_sprite_set* set) const {
    if (!source_ || !map || !set) return 0;
    const int ts = pf_map_tileset(map);
    int added = 0;
    for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK || pf_sprite_set_has(set, u.type, u.owner)) continue;
        if (pf_sprite* s = openUnitSprite(u.type, ts); s && pf_sprite_set_add(set, u.type, u.owner, s) == PF_OK) ++added;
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

pf_ai_scripts* GameData::openAiScripts() const { return source_ ? pf_ai_scripts_open_source(source_, nullptr) : nullptr; }

}  // namespace pfapp
