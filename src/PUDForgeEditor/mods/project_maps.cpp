#include "mods/project_maps.h"

#include <algorithm>

#include "mods/project_doc.h"
#include "mods/scenario_engine.h"

namespace pfe::mods {
namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

bool isPud(const std::string& path) { return path.size() > 4 && lower(path.substr(path.size() - 4)) == ".pud"; }

std::string slashed(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

}  // namespace

std::vector<ProjectMap> projectMaps(const ModProject& project, const pf_game_strings* text) {
    std::vector<ProjectMap> out;
    for (int c = 0; c < pf_w2r_campaign_count(); ++c)
        for (int m = 1; m <= pf_w2r_campaign_mission_count(c); ++m) {
            ProjectMap e;
            char path[260] = {}, key[96] = {};
            pf_w2r_mission_map_path(c, m, path, sizeof path);
            e.path = path;
            e.mission = true;
            e.own = project.hasOverride(e.path);
            e.label = slotName(pf_w2r_mission_exe_slot(c, m));
            pf_w2r_mission_key(c, m, PF_W2R_KEY_NAME, key, sizeof key);
            if (const char* name = text ? pf_game_strings_get(text, key) : nullptr; name && *name) e.label += std::string(" · ") + name;
            out.push_back(e);
        }
    std::vector<ProjectMap> others;
    for (const std::string& o : project.enumerateOverrides()) {
        if (!isPud(o) || findProjectMap(out, o) >= 0) continue;
        ProjectMap e;
        e.path = o;
        e.label = o;
        e.own = true;
        others.push_back(e);
    }
    std::sort(others.begin(), others.end(), [](const ProjectMap& a, const ProjectMap& b) { return lower(a.path) < lower(b.path); });
    out.insert(out.end(), others.begin(), others.end());
    return out;
}

int findProjectMap(const std::vector<ProjectMap>& maps, const std::string& path) {
    const std::string want = lower(slashed(path));
    for (size_t i = 0; i < maps.size(); ++i)
        if (lower(slashed(maps[i].path)) == want) return int(i);
    return -1;
}

bool sameGamePath(const std::string& a, const std::string& b) { return lower(slashed(a)) == lower(slashed(b)); }

bool stepTouchesMap(const std::vector<std::string>& paths, const std::string& shown) {
    if (shown.empty()) return false;
    for (const std::string& p : paths)
        if (sameGamePath(p, shown)) return true;
    return false;
}

std::string contentPathOf(const ModProject& project, const fs::path& file) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(project.contentRoot(), ec);
    if (ec) return {};
    const fs::path full = fs::weakly_canonical(file, ec);
    if (ec) return {};
    const fs::path rel = full.lexically_relative(root);
    if (rel.empty() || rel.native().empty()) return {};
    const auto u8 = rel.u8string();  // (char8_t under C++20, char under C++17)
    const std::string s = slashed(std::string(reinterpret_cast<const char*>(u8.data()), u8.size()));
    if (s == "." || s.rfind("..", 0) == 0) return {};
    return s;
}

bool projectHolding(const fs::path& file, fs::path& projectFile) {
    std::error_code ec;
    fs::path dir = fs::weakly_canonical(file, ec).parent_path();
    if (ec) return false;
    // A content folder sits beside its project file: each folder up is a content folder if a project there names it.
    for (int depth = 0; depth < 12 && !dir.empty() && dir.has_parent_path() && dir.parent_path() != dir; ++depth, dir = dir.parent_path()) {
        const fs::path parent = dir.parent_path();
        for (fs::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec)) {
            if (!isProjectFile(it->path())) continue;
            ModProject p;
            std::string error;
            if (!ModProject::load(it->path(), p, error)) continue;
            const fs::path root = fs::weakly_canonical(p.contentRoot(), ec);
            if (!ec && root == dir) {
                projectFile = it->path();
                return true;
            }
            ec.clear();
        }
        ec.clear();
    }
    return false;
}

}  // namespace pfe::mods
