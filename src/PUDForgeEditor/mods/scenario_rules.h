#pragma once

// A mission's own victory and defeat rules, as its author wrote them (RuneFoundry's ScenarioRules), and their JSON.
//
// The JSON is .NET's for positional records: PascalCase keys ("Victory", "Kind", "Counter"), enums as numbers, and a
// null left out. Enums are only ever appended to; the numbers are what the files store. The evaluator and the engine
// that read these against a running game are phase 7's (scenario_engine.*).

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "json.h"

namespace pfe::mods {

enum class Match { All = 0, Any = 1 };

enum class ConditionKind {
    OwnCount = 0,          // how many of a counted thing a player owns (scoreboard counters)
    EnemyHasNone = 1,      // no player hostile to the local one owns any of a counted thing
    PlayerEliminated = 2,  // no buildings, and no units that count towards defeat
    UnitAlive = 3,         // a named unit type is alive somewhere
    Delivered = 4,         // units brought to the Circle of Power, heroes counted apart
    Rescued = 5,
    Resource = 6,          // gold, lumber or oil held
    Kills = 7,
    Razings = 8,
    OwnUnits = 9,          // 0.6.1: alive units of a named set, by walking the unit records
};

enum class Compare { AtLeast = 0, AtMost = 1, Exactly = 2 };

// The number a file stores is kept as read, so a kind this build has no name for survives a round trip.
struct Condition {
    static constexpr int kAnyPlayer = -1;  // whichever player: the slots are 0 to 15, so it cannot collide

    int kind = 0;
    std::optional<int> player;   // none: the player at the keyboard
    std::optional<std::string> counter;
    int op = 0;
    int count = 1;
    int heroes = 0;              // Delivered: how many must be heroes
    bool finishedOnly = false;
    bool invert = false;
    bool latch = false;

    bool isAnyPlayer() const { return player && *player == kAnyPlayer; }
    bool operator==(const Condition& o) const;
    bool operator!=(const Condition& o) const { return !(*this == o); }
};

struct ConditionSet {
    int match = 0;
    std::vector<Condition> conditions;
    std::vector<ConditionSet> groups;
    // Whether the file had "Groups" (a set written before nesting has none): written back as read, "Groups": [] and
    // no key alike. Setting a group sets it.
    bool hasGroups = false;

    // An empty set asks nothing, so it is never met.
    bool isEmpty() const;
    // Value equality (RuneFoundry's records compared their lists by reference, so an equal copy was a change there).
    bool operator==(const ConditionSet& o) const;
    bool operator!=(const ConditionSet& o) const { return !(*this == o); }
};

struct ScenarioRules {
    // The rule shape a mod carries in "scenarioVersion". 2: OwnUnits.
    static constexpr int kVersion = 2;

    ConditionSet victory;
    ConditionSet defeat;

    bool isEmpty() const { return victory.isEmpty() && defeat.isEmpty(); }
    bool operator==(const ScenarioRules& o) const { return victory == o.victory && defeat == o.defeat; }
    bool operator!=(const ScenarioRules& o) const { return !(*this == o); }
};

// Rules by mission slot, in file order (a Dictionary<int, ...> in RuneFoundry, whose order is insertion order).
using SlotRules = std::vector<std::pair<int, ScenarioRules>>;
// Numbers by slot ("objectives", "thresholds"), likewise.
using SlotNumbers = std::vector<std::pair<int, int>>;

Json rulesToJson(const ScenarioRules& rules);
bool rulesFromJson(const Json& json, ScenarioRules& out, std::string& error);

// A {"31": ...} object of rules or numbers. A key that is not a number, or a value of the wrong type, is an error, as
// it was for .NET; a repeated key keeps the last.
bool slotRulesFromJson(const Json& json, SlotRules& out, std::string& error);
bool slotNumbersFromJson(const Json& json, SlotNumbers& out, std::string& error);
Json slotRulesToJson(const SlotRules& rules);
Json slotNumbersToJson(const SlotNumbers& numbers);

// Find, set (in place, or appended) and remove by slot.
const ScenarioRules* findSlot(const SlotRules& rules, int slot);
std::optional<int> findSlot(const SlotNumbers& numbers, int slot);
template <class T>
void setSlot(std::vector<std::pair<int, T>>& list, int slot, T value) {
    for (auto& [s, v] : list)
        if (s == slot) return void(v = std::move(value));
    list.emplace_back(slot, std::move(value));
}
template <class T>
bool removeSlot(std::vector<std::pair<int, T>>& list, int slot) {
    for (auto it = list.begin(); it != list.end(); ++it)
        if (it->first == slot) return list.erase(it), true;
    return false;
}

}  // namespace pfe::mods
