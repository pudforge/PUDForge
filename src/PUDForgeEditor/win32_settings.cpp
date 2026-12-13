#include "win32_settings.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "Editor.hpp"

namespace pfe {

namespace {

// The new program's one Remastered tile size (PUDForgeApp/hd_art.h kHdTilePx): the Win32 client offered 64 and 96,
// and either asked for the Remastered artwork.
constexpr int kRemasteredTilePx = 64;

// WINDOWPLACEMENT as the Win32 client stored it whole: length, flags, showCmd, ptMinPosition, ptMaxPosition,
// rcNormalPosition, all 32-bit.
constexpr size_t kPlacementBytes = 44;
constexpr uint32_t kShowMaximized = 3;  // SW_SHOWMAXIMIZED

int32_t word(const std::vector<uint8_t>& b, size_t at) {
    uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = v << 8 | b[at + size_t(i)];
    int32_t s;
    std::memcpy(&s, &v, sizeof s);
    return s;
}

}  // namespace

std::vector<std::pair<std::string, Settings::Value>> win32SettingsImport(const std::vector<Win32Value>& values) {
    using Kind = Win32Value::Kind;
    std::vector<std::pair<std::string, Settings::Value>> out;
    std::map<std::string, uint32_t> numbers;  // Settings' DWORDs by name
    std::map<int, std::string> recent;        // File<n> by n
    const Win32Value* placement = nullptr;
    for (const Win32Value& v : values) {
        if (v.key.empty() && v.name == "GamePath" && v.kind == Kind::Text && !v.text.empty())
            out.push_back({"Game/Path", v.text});
        else if (v.key == "Recent" && v.kind == Kind::Text && !v.text.empty() && v.name.rfind("File", 0) == 0) {
            const std::string n = v.name.substr(4);
            if (!n.empty() && n.size() <= 2 && n.find_first_not_of("0123456789") == std::string::npos) recent[std::stoi(n)] = v.text;
        } else if (v.key == "Settings" && v.kind == Kind::Number)
            numbers[v.name] = v.number;
        else if (v.key == "Settings" && v.name == "Placement" && v.kind == Kind::Bytes)
            placement = &v;
    }
    if (!recent.empty()) {
        std::vector<std::string> list;
        for (const auto& [n, path] : recent)
            if (n < 10) list.push_back(path);
        if (!list.empty()) out.push_back({"Recent", list});
    }
    auto number = [&](const char* name, const std::string& setting) {
        if (const auto it = numbers.find(name); it != numbers.end()) out.push_back({setting, int64_t(int32_t(it->second))});
    };
    for (const pfwin::Editor::Option& o : pfwin::Editor::SavedOptions())
        if (std::strcmp(o.name, "HdArtTilePx") != 0) number(o.name, std::string("Editor/") + o.name);
    // A Win32 user who already chose a game in its setup is not asked again: the setup only exists to find the game.
    if (const auto seen = numbers.find("SetupSeen"); seen != numbers.end() && seen->second &&
        std::any_of(out.begin(), out.end(), [](const auto& kv) { return kv.first == "Game/Path"; }))
        out.push_back({"Game/SetupSeen", int64_t(1)});
    if (const auto it = numbers.find("HdArtTilePx"); it != numbers.end())
        out.push_back({"View/RemasteredArt", int64_t(int32_t(it->second) > 0 ? kRemasteredTilePx : 0)});
    number("UnitArt", "View/UnitArt");
    number("VaryFacing", "View/VaryFacing");
    number("UnitSounds", "View/UnitSounds");
    number("Water", "View/AnimateWater");
    // Written by the Win32 client's earlier releases (its update check could be turned off then): a no kept.
    number("CheckUpdates", "Update/Check");
    const auto toolbar = numbers.find("ShowToolbar"), status = numbers.find("ShowStatus");
    if (toolbar != numbers.end() || status != numbers.end())
        out.push_back({"View/Bars", int64_t((toolbar != numbers.end() && toolbar->second) || (status != numbers.end() && status->second))});
    if (placement && placement->bytes.size() == kPlacementBytes && uint32_t(word(placement->bytes, 0)) == kPlacementBytes) {
        const int32_t left = word(placement->bytes, 28), top = word(placement->bytes, 32);
        const int32_t right = word(placement->bytes, 36), bottom = word(placement->bytes, 40);
        if (right > left && bottom > top) {
            out.push_back({"Window/X", int64_t(left)});
            out.push_back({"Window/Y", int64_t(top)});
            out.push_back({"Window/Width", int64_t(right - left)});
            out.push_back({"Window/Height", int64_t(bottom - top)});
            out.push_back({"Window/Maximized", int64_t(uint32_t(word(placement->bytes, 8)) == kShowMaximized)});
        }
    }
    return out;
}

}  // namespace pfe
