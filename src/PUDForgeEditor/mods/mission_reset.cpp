#include "mods/mission_reset.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "mods/mod_package.h"

namespace pfe::mods {
namespace {

int hasKey(const char* key, void* context) {
    return pf_game_strings_get(static_cast<const pf_game_strings*>(context), key) != nullptr;
}

std::vector<int> pagesOf(int campaign, int mission, const pf_game_strings* stock) {
    int pages[32];
    const int n = pf_w2r_mission_pages(campaign, mission, stock ? hasKey : nullptr, const_cast<pf_game_strings*>(stock), pages, 32);
    return std::vector<int>(pages, pages + std::max(0, std::min(n, 32)));
}

bool endsWithPud(const std::string& s) {
    if (s.size() < 4) return false;
    std::string tail = s.substr(s.size() - 4);
    for (char& c : tail) c = char(std::tolower(static_cast<unsigned char>(c)));
    return tail == ".pud";
}

}  // namespace

std::vector<std::string> missionFiles(int campaign, int mission, const pf_game_strings* stock) {
    std::vector<std::string> out;
    char path[260];
    if (pf_w2r_mission_map_path(campaign, mission, path, sizeof path) > 0) out.push_back(path);
    for (int page : pagesOf(campaign, mission, stock))
        if (pf_w2r_mission_speech_path(campaign, mission, page, path, sizeof path) > 0) out.push_back(path);
    return out;
}

std::vector<std::string> missionTextKeys(int campaign, int mission, const pf_game_strings* stock) {
    std::vector<std::string> out;
    char key[128];
    for (int which : {PF_W2R_KEY_NAME, PF_W2R_KEY_OBJECTIVES, PF_W2R_KEY_SUMMARY})
        if (pf_w2r_mission_key(campaign, mission, which, key, sizeof key) > 0) out.push_back(key);
    for (int page : pagesOf(campaign, mission, stock))
        if (pf_w2r_mission_page_key(campaign, mission, page, key, sizeof key) > 0) out.push_back(key);
    return out;
}

std::string MissionResetPlan::describe() const {
    std::vector<std::string> parts;
    const size_t maps = size_t(std::count_if(files.begin(), files.end(), endsWithPud)), speech = files.size() - maps;
    if (maps > 0) parts.push_back(buildRestrictions ? "the map, including its build restrictions" : "the map");
    if (speech == 1) parts.push_back("1 briefing recording");
    else if (speech > 1) parts.push_back(std::to_string(speech) + " briefing recordings");
    if (textKeys.size() == 1) parts.push_back("1 text entry");
    else if (textKeys.size() > 1) parts.push_back(std::to_string(textKeys.size()) + " text entries");
    if (scenarioRule) parts.push_back("the scenario rule");
    if (parts.empty()) return "nothing";
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) out += (i ? ", " : "") + parts[i];
    return out;
}

MissionResetPlan prepareMissionReset(const ModProject& project, int campaign, int mission, const pf_game_strings* mod,
                                     const pf_game_strings* stock, const std::vector<uint8_t>* map) {
    MissionResetPlan plan;
    // Every page the campaign could give it, not only the ones the language file has: a recording or an entry the mod
    // added for a page the game does not show is still this mission's.
    for (const std::string& file : missionFiles(campaign, mission, nullptr))
        if (project.hasOverride(file)) plan.files.push_back(file);
    if (mod && stock)
        for (const std::string& key : missionTextKeys(campaign, mission, nullptr)) {
            const char* a = pf_game_strings_get(mod, key.c_str());
            const char* b = pf_game_strings_get(stock, key.c_str());
            if ((a == nullptr) != (b == nullptr) || (a && std::strcmp(a, b) != 0)) plan.textKeys.push_back(key);
        }
    const int slot = pf_w2r_mission_exe_slot(campaign, mission);
    plan.scenarioRule = project.objectiveFor(slot) || project.thresholdFor(slot) || project.scenarioFor(slot);
    // Only worth saying apart because it is not obvious that it lives in the map.
    uint32_t arrays[PF_W2R_ALOW_VALUES];
    plan.buildRestrictions = map && readAllow(*map, arrays);
    return plan;
}

bool applyMissionReset(ModProject& project, int campaign, int mission, const MissionResetPlan& plan, pf_game_strings* mod,
                       const pf_game_strings* stock, std::string& error) {
    for (const std::string& file : plan.files)
        if (!project.removeOverride(file, error)) return false;
    if (plan.scenarioRule) {
        const int slot = pf_w2r_mission_exe_slot(campaign, mission);
        project.setObjective(slot, std::nullopt);
        project.setThreshold(slot, std::nullopt);
        project.setScenario(slot, nullptr);
    }
    if (!mod || !stock || plan.textKeys.empty()) return false;
    for (const std::string& key : plan.textKeys) {
        if (const char* value = pf_game_strings_get(stock, key.c_str())) pf_game_strings_set(mod, key.c_str(), value);
        else pf_game_strings_remove(mod, key.c_str());
    }
    return true;
}

}  // namespace pfe::mods
