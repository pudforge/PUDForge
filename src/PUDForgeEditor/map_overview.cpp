#include "map_overview.h"

#include <algorithm>

namespace pfe {

int MapOverview::stepsDone() const { return int(std::count(std::begin(done), std::end(done), true)); }

bool isStepFinding(const pf_issue& issue) {
    return issue.code == PF_ISSUE_NO_PLAYERS || issue.code == PF_ISSUE_NO_START_LOCATION || issue.code == PF_ISSUE_NO_RESOURCES ||
           issue.code == PF_ISSUE_START_NO_GOLD;
}

MapOverview mapOverview(const pf_map* map) {
    MapOverview o;
    if (!map) return o;
    // The game's eight players; the slots after them are Neutral and what the format has room for.
    constexpr int kPlayers = 8;
    OverviewPlayer slots[kPlayers];
    for (int p = 0; p < kPlayers; ++p) {
        OverviewPlayer& s = slots[p];
        s.slot = p, s.owner = pf_map_owner(map, p), s.race = pf_map_race(map, p);
        s.needsStart = s.owner == PF_OWNER_HUMAN || s.owner == PF_OWNER_COMPUTER;
    }
    for (int i = 0; i < pf_map_unit_count(map); ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK) continue;
        if (const int r = pf_unit_resource(u.type); r == PF_RESOURCE_GOLD) {
            ++o.mines, o.gold += pf_resource_amount(u.value);
            continue;
        } else if (r == PF_RESOURCE_OIL) {
            ++o.oilPatches, o.oil += pf_resource_amount(u.value);
        }
        if (u.owner < 0 || u.owner >= kPlayers) continue;
        OverviewPlayer& s = slots[u.owner];
        if (!pf_unit_in_group(u.type, PF_GROUP_START_LOCATIONS)) ++s.units;
        else if (s.startX < 0) s.startX = u.x, s.startY = u.y;
    }

    if (const int n = pf_map_validate(map, nullptr, 0); n > 0) {
        o.issues.resize(size_t(n));
        pf_map_validate(map, o.issues.data(), n);
    }
    bool noGold = o.mines == 0;
    for (const pf_issue& is : o.issues) {
        const bool error = is.severity == PF_SEVERITY_ERROR, warning = is.severity == PF_SEVERITY_WARNING;
        o.errors += error, o.warnings += warning, o.faults += error && !isStepFinding(is);
        noGold |= is.code == PF_ISSUE_START_NO_GOLD;
        if (is.player >= 0 && is.player < kPlayers) slots[is.player].errors += error, slots[is.player].warnings += warning;
    }

    int playing = 0;
    for (OverviewPlayer& s : slots) {
        if (s.needsStart) {
            ++playing, ++o.startsWanted;
            if (s.startX >= 0) ++o.startsPlaced;
        }
        if (s.startX >= 0) s.goldInReach = std::max<int64_t>(0, pf_map_start_gold_in_reach(map, s.slot));
        if (s.owner != PF_OWNER_NOBODY || s.units > 0 || s.startX >= 0) o.players.push_back(s);
    }
    o.done[int(ReadyStep::Players)] = playing >= 2;
    o.done[int(ReadyStep::Starts)] = o.startsWanted > 0 && o.startsPlaced == o.startsWanted;
    o.done[int(ReadyStep::Gold)] = !noGold;
    o.done[int(ReadyStep::NoErrors)] = o.faults == 0;
    return o;
}

}  // namespace pfe
