#pragma once
// A map at a glance: who plays and where they start, what there is to mine, what Check map finds, and the short list
// of what a map needs before anyone can play it. The Inspector shows it while nothing is selected and the status bar
// its verdict. Window-free, so the rules are tested (src/Tests/test_overview.cpp); the findings are the core's
// (pf_map_validate), never a second set of rules.

#include <cstdint>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfe {

struct OverviewPlayer {
    int slot = 0;
    int owner = 0;  // PF_OWNER_*
    int race = 0;   // PF_RACE_*
    int units = 0;  // without the start locations
    int startX = -1, startY = -1;  // -1: no start location
    bool needsStart = false;       // a person or a computer starts a base; a passive or rescue slot may have none
    int64_t goldInReach = 0;
    int errors = 0, warnings = 0;  // the findings about this slot
};

// The steps to a map that can be played, in the order a map maker takes them.
enum class ReadyStep { Players, Starts, Gold, NoErrors };
constexpr int kReadySteps = 4;

struct MapOverview {
    std::vector<OverviewPlayer> players;  // the slots in play, and those that own a unit
    int mines = 0, oilPatches = 0;
    int64_t gold = 0, oil = 0;
    std::vector<pf_issue> issues;  // errors first
    int errors = 0, warnings = 0;
    // The errors no other step stands for: a map just made has no start locations, which is work to do, not a fault.
    int faults = 0;
    int startsWanted = 0, startsPlaced = 0;
    bool done[kReadySteps] = {};
    bool step(ReadyStep s) const { return done[int(s)]; }
    int stepsDone() const;
    bool ready() const { return stepsDone() == kReadySteps; }
};

MapOverview mapOverview(const pf_map* map);
// Whether a finding is one of the steps itself (nobody plays, a missing start location, no gold in reach).
bool isStepFinding(const pf_issue& issue);

}  // namespace pfe
