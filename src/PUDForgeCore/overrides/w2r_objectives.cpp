// What each campaign objective id means: how the mission is won, the defeat it
// adds, what it changes before play, and what the map must hold for it to work.
//
// From RuneFoundry's reading of the dispatcher (W2R-RE-NOTES.md 5f). Each win
// branch was read to the end of its function, not to the first return: three
// keep their win path after an early return and look defeat-only otherwise.
// Only decoded ids are listed; describing one wrongly would be worse than
// leaving it out, since this text is what a mission is designed against.
//
// `needs` is the part easy to get wrong. A condition tests what is on the
// map, so "destroy the Dark Portal" on a map with no Portal can never be won,
// and "leave no enemy Refinery" on a map with none is won on the first tick.
//
// Labels are instructions, verb first, read as a list. Where a rule names
// units they are named too: the types are compiled into the condition.

#include "../w2r/exe_tables.hpp"

namespace pf {
namespace w2r {
namespace {

const ObjectiveRule kRules[] = {
    // destroy
    {0x0100, "Destroy all enemy units and structures", nullptr, nullptr, nullptr},
    {2, "Destroy all enemy Refineries", nullptr, nullptr,
     "an enemy Refinery, or it is won on the first tick"},
    {6, "Destroy all enemy Transports, Oil Platforms and Shipyards", nullptr, nullptr,
     "at least one of those, or it is won on the first tick"},
    {8, "Destroy the Dark Portal", nullptr, nullptr, "a Dark Portal owned by player 15"},
    {9, "Capture a Runestone and destroy all enemy Castles", nullptr, nullptr,
     "a Runestone to capture and enemy Castles"},
    {16, "Destroy all Daemons", nullptr,
     "turns player 1's Knights into Paladins and grants their upgrades", "at least one Daemon"},
    {18, "Destroy everything player 3 owns", nullptr, nullptr, "player 3 as an opponent"},
    {27, "Destroy player 5's Castles and player 4's Runestones", nullptr,
     "recharges every Runestone on the map to 400", "those buildings, owned by those players"},
    {7, "Destroy all enemy units and structures (Lothar cannot be rescued)", nullptr,
     "takes Lothar out of the rescue pool, so he cannot be delivered or counted", nullptr},
    {21, "Destroy all enemy units and structures (Danath must survive)", "Danath dies", nullptr, "Danath"},
    {13, "Destroy all enemy units and structures (Teron Gorefiend must survive)", "Teron Gorefiend dies",
     nullptr, "Teron Gorefiend"},
    {12, "Destroy all enemy units and structures (Kargath and Dentarg must survive)",
     "fewer than 2 of Kargath Bladefist and Dentarg are alive", nullptr, "both of them"},
    {29, "Destroy all enemy units and structures (Khadgar, Turalyon and Alleria must survive)",
     "fewer than 3 of Khadgar, Turalyon and Alleria are alive",
     "turns your and player 0's Knights into Paladins, and grants upgrades", "all three of them"},
    {28, "Destroy all enemy units and structures (Danath, Khadgar, Turalyon and Alleria must survive)",
     "fewer than 4 of Danath, Khadgar, Turalyon and Alleria are alive", nullptr, "all four of them"},
    {25, "Destroy everything player 4 owns", "fewer than 2 of Turalyon and Danath are alive", nullptr,
     "player 4 as an opponent, and both heroes"},
    {26, "Kill Deathwing", "fewer than 3 of Alleria, Khadgar and Kurdran are alive",
     "turns your and player 3's Knights into Paladins, and grants upgrades",
     "Deathwing, and all three heroes"},
    {11, "Destroy every Death Knight and their Temple (Grom must survive)", "Grommash Hellscream dies",
     nullptr, "Death Knights and a Temple of the Damned to destroy, and Grom"},
    {30, "Destroy the Dark Portal (Khadgar must survive)", "Khadgar dies", nullptr,
     "a Dark Portal owned by player 15, and Khadgar"},
    {19, "Destroy all enemy units and structures, while you hold a Dark Portal",
     "no Dark Portal is left, yours or player 15's", "adds every Dark Portal to the rescue pool",
     "a Dark Portal you own"},
    // build
    {0, "Build 4 Farms and a Barracks", nullptr, nullptr, nullptr},
    {1, "Build 4 Oil Platforms", nullptr, nullptr, "oil patches to build on"},
    {3, "Build a Castle or Fortress, or destroy all enemies", nullptr,
     "turns player 4's Peasants into Attack Peasants, and changes diplomacy", nullptr},
    {10, "Build a Castle and Shipyard in the marked region", nullptr, nullptr,
     "a Circle of Power standing on the target region"},
    {24, "Build 3 Shipyards and destroy every enemy Shipyard", nullptr, nullptr,
     "enemy Shipyards, or it is won as soon as you have three"},
    {15, "Build 5 Shipyards and destroy every enemy ship", nullptr, nullptr,
     "an enemy navy: Shipyards, Tankers, Destroyers, Battleships or Submarines"},
    {23, "Build a Castle or Fortress, and defeat every player but player 7", nullptr, nullptr,
     "player 7 left out of the fight"},
    {14, "Own a Dragon Roost and destroy player 2's air units",
     "neither you nor player 2 has a Gryphon Aviary or Dragon Roost", nullptr,
     "a Dragon Roost, and player 2 with air units"},
    // bring to the Circle of Power
    {0x0200, "Bring units to the Circle of Power",
     "the units to deliver are killed, so delivered plus still alive falls below the number required",
     nullptr, "a Circle of Power, and units owned by a rescue-passive or rescue-active player"},
    {22, "Bring Turalyon to the Circle of Power", "Turalyon dies", nullptr,
     "Turalyon, and a Circle of Power"},
    {20, "Bring Turalyon, Danath and Alleria to the Circle of Power", "fewer than 3 of them are alive",
     nullptr, "all three, and a Circle of Power"},
    // other
    {17, "Defeat players 0, 2 and 6", "no Mage of yours or player 4's is alive", nullptr,
     "a Mage, and those three as opponents"},
    {5, "Rescue anyone, then destroy all enemies", nullptr, nullptr, "rescuable units"},
};

/// Human 10 ships id 4, and the dispatcher's first act is to rewrite the state
/// to 0x200 (0x004F43E0), so it is the delivery rule. Not offered separately:
/// two entries reading the same is a choice nobody can make meaningfully.
int alias(int id) { return id == 4 ? 0x0200 : id; }

}  // namespace

/// Every condition first calls the common check, so it is not repeated above.
const char* const kUniversalLose = "you have no units and no producing building";

int objective_rule_count() { return int(sizeof(kRules) / sizeof(kRules[0])); }

const ObjectiveRule* objective_rule(int index) {
  return index >= 0 && index < objective_rule_count() ? &kRules[index] : nullptr;
}

const ObjectiveRule* objective_rule_for(int id) {
  const int actual = alias(id);
  for (const ObjectiveRule& rule : kRules) {
    if (rule.id == actual) return &rule;
  }
  return nullptr;
}

std::string objective_describe(int id) {
  const ObjectiveRule* rule = objective_rule_for(id);
  return rule ? rule->label : "Objective " + std::to_string(id) + ", not yet decoded";
}

}  // namespace w2r
}  // namespace pf
