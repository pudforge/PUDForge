#include "mods/rf_settings_import.h"

#include "recent_files.h"

namespace pfe::mods {

std::vector<std::pair<std::string, Settings::Value>> rfSettingsImport(const RfSettings& rf, const std::vector<std::string>& recent, bool gameFolderSet,
                                                                      const std::function<bool(const std::string&)>& isRemastered) {
    std::vector<std::pair<std::string, Settings::Value>> out;
    if (!gameFolderSet && !rf.gameRoot.empty() && isRemastered && isRemastered(rf.gameRoot)) out.push_back({"Game/Path", rf.gameRoot});
    // RuneFoundry's projects after PUDForge's own files: the user's last work here stays on top.
    std::vector<std::string> merged = recent;
    for (const std::string& p : rf.recentProjects) {
        bool have = false;
        for (const std::string& r : merged) have = have || samePath(r, p);
        if (!have && merged.size() < kRecentMax) merged.push_back(p);
    }
    if (merged != recent) out.push_back({"Recent", merged});
    out.push_back({"Mods/LaunchMethod", int64_t(rf.launchMethod)});
    if (!rf.campaignLocale.empty()) out.push_back({"Mods/CampaignLocale", rf.campaignLocale});
    out.push_back({"Mods/TicksPerSecond", int64_t(rf.ticksPerSecond)});
    out.push_back({"Mods/LastAiScript", int64_t(rf.lastAiScript)});
    return out;
}

}  // namespace pfe::mods
