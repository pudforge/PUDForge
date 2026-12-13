#include "mods/mod_graphics.h"

#include <algorithm>
#include <map>

#include "mods/path_safety.h"

namespace pfe::mods {
namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool endsWith(const std::string& s, const std::string& end) { return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0; }

}  // namespace

std::vector<std::string> unitArtOverrides(const ModProject& project) {
    std::vector<std::string> out;
    for (const std::string& path : project.enumerateOverrides()) {
        const std::string l = lower(path);
        if (l.rfind("art/hd/unit/", 0) == 0 && (endsWith(l, ".png") || endsWith(l, ".json"))) out.push_back(path);
    }
    return out;
}

bool modGraphicsDefault(const ModProject& project) { return !unitArtOverrides(project).empty(); }

std::string modGraphicsSetting(const fs::path& projectPath) {
    std::error_code ec;
    std::string s = pathUtf8(fs::absolute(projectPath, ec).lexically_normal());
    std::replace(s.begin(), s.end(), '\\', '/');
#ifdef _WIN32
    s = lower(s);
#endif
    return "ModGraphics/" + s;
}

std::string unitArtStamp(const ModProject& project) {
    std::string stamp;
    for (const std::string& path : unitArtOverrides(project)) {
        fs::path full;
        std::string error;
        if (!project.resolveContentPath(path, full, error)) continue;
        std::error_code ec;
        const auto size = fs::file_size(full, ec);
        if (ec) continue;
        const auto when = fs::last_write_time(full, ec);
        if (ec) continue;
        stamp += lower(path) + ":" + std::to_string(size) + ":" + std::to_string(int64_t(when.time_since_epoch().count())) + ";";
    }
    return stamp;
}

std::vector<std::string> hdSheetNames(const fs::path& gameArt, const fs::path& overlayArt, const std::string& sub, const std::string& suffix) {
    std::map<std::string, std::string> byName;  // by the name without case: one sheet, whoever spells it how
    const std::string lowSuffix = lower(suffix);
    for (const fs::path& base : {gameArt, overlayArt}) {
        if (base.empty()) continue;
        std::error_code ec;
        for (fs::directory_iterator it(base / u8path(sub), ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string name = pathUtf8(it->path().filename());
            if (name.size() <= suffix.size() || !endsWith(lower(name), lowSuffix)) continue;
            byName.emplace(lower(name), name);  // (the game's spelling first: the cache knows a sheet by it)
        }
    }
    std::vector<std::string> out;
    for (const auto& [key, name] : byName) out.push_back(name);
    std::sort(out.begin(), out.end());
    return out;
}

fs::path hdSheetFile(const fs::path& gameArt, const fs::path& overlayArt, const std::string& relative) {
    std::error_code ec;
    if (!overlayArt.empty())
        if (const fs::path own = overlayArt / u8path(relative); fs::is_regular_file(own, ec)) return own;
    return gameArt / u8path(relative);
}

}  // namespace pfe::mods
