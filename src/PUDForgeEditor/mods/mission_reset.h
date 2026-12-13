#pragma once

// Putting one campaign mission back to the game's own (RuneFoundry's MissionReset): every file of it the project
// overrides, every text entry of it the mod changed, and its rule. Window-free, tested in Tests/test_scenario.cpp
// (RF 150). Prepare says what would go before anything does, so the question can name it.

#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {

struct MissionResetPlan {
    std::vector<std::string> files;     // the mission's map and briefing recordings the project overrides
    std::vector<std::string> textKeys;  // the mission's entries whose text differs from the game's
    bool scenarioRule = false;          // an objective, a target or rules of the project's own
    bool buildRestrictions = false;     // the overridden map carries an ALOW section, which goes with it

    bool empty() const { return files.empty() && textKeys.empty() && !scenarioRule; }
    // "the map, including its build restrictions, 2 briefing recordings, 1 text entry, the scenario rule"; English.
    std::string describe() const;
};

// The mission's files (map, then each briefing page's recording) and its text entries (name, objectives, summary,
// then each page), as the campaign tables give them.
std::vector<std::string> missionFiles(int campaign, int mission, const pf_game_strings* stock);
std::vector<std::string> missionTextKeys(int campaign, int mission, const pf_game_strings* stock);

// `mod` and `stock`: the language file as the project has it and as the game ships it; either null leaves text out.
// `map`: the overridden map's bytes, for the restrictions note; null without one.
MissionResetPlan prepareMissionReset(const ModProject& project, int campaign, int mission, const pf_game_strings* mod,
                                     const pf_game_strings* stock, const std::vector<uint8_t>* map = nullptr);
// True when it changed `mod`, which the caller then saves; false with `error` set when a file could not go. A key the game does not have goes, rather than being set
// to an empty string the game would show.
bool applyMissionReset(ModProject& project, int campaign, int mission, const MissionResetPlan& plan, pf_game_strings* mod,
                       const pf_game_strings* stock, std::string& error);

}  // namespace pfe::mods
