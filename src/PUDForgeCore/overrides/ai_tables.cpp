// Names for the things inside ai.bin, for the editor that writes it.
//
// Two sources, kept apart because they answer different questions:
//
//   - WarDraft's own data files: AIEd.ini for the 84 slots and the long wait
//     wordings, aidefs.inc for the variable identifiers. WarDraft is the editor
//     the community has used for these scripts since 1997, so its identifiers
//     are what a pasted script uses, and the text form reads and writes them.
//   - Names written for someone deciding what a script should do. The ini's
//     wording is phrased for a compiler ("set # Peasants"); a dropdown wants
//     "Peasants / Peons". Where a unit differs between races the Human name
//     comes first, since one script serves both sides.
//
// Transcribed from RuneFoundry, which generated the first set by script. The
// notes were read out of the game rather than guessed, except where they say
// otherwise. overrides/ai_opcodes.cpp and ai_scripts.cpp are the viewer's own
// wording and stay as they are; this is the editor's.

#include <algorithm>
#include <cstdio>
#include <map>

#include "../w2r/ai_bin.hpp"

namespace pf {
namespace w2r {
namespace {

const char* const kSlotNames[AiBin::kScriptCount] = {
    "Land Attack", "Passive", "Orc 3", "Human 4", "Orc 4", "Human 5", "Orc 5", "Human 6",
    "Orc 6", "Human 7", "Orc 7", "Human 8", "Orc 8", "Human 9", "Orc 9", "Human 10",
    "Orc 10", "Human 11", "Orc 11", "Human 12", "Orc 12", "Human 13", "Orc 13",
    "Human 14 (Orange)", "Orc 14 (Blue)", "Sea Attack", "Air Attack", "Human 14 (Red)",
    "Human 14 (White)", "Human 14 (Black)", "Orc 14 (Green)", "Orc 14 (White)",
    "Orc Exp. 4", "Orc Exp. 5", "Orc Exp. 7a", "Orc Exp. 9", "Orc Exp.10", "Orc Exp.12",
    "Orc Exp. 6a", "Orc Exp. 6b", "Orc Exp.11a", "Orc Exp.11b", "Hum Exp. 2a (Red)",
    "Hum Exp. 2b (Black)", "Hum Exp. 2c (Yellow)", "Hum Exp. 3a (Orange)",
    "Hum Exp. 3b (Red)", "Hum Exp. 3c (Violet)", "Hum Exp. 4a (Black)", "Hum Exp. 4b (Red)",
    "Hum Exp. 4c (White)", "Hum Exp. 5a (Green)", "Hum Exp. 5b (Orange)",
    "Hum Exp. 5c (Violet)", "Hum Exp. 5d (Yellow)", "Hum Exp. 6a (Green)",
    "Hum Exp. 6b (Black)", "Hum Exp. 6c (Orange)", "Hum Exp. 6d (Red)",
    "Hum Exp. 8a (White)", "Hum Exp. 8b (Yellow)", "Hum Exp. 8c (Violet)",
    "Hum Exp. 9a (Black)", "Hum Exp. 9b (Red)", "Hum Exp. 9c (Green)", "Hum Exp. 9d (White)",
    "Hum Exp.10a (Violet)", "Hum Exp.10b (Green)", "Hum Exp.10c (Black)", "Hum Exp.11a",
    "Hum Exp.11b", "Hum Exp.12a", "Orc Exp. 5b", "Hum Exp. 7a", "Hum Exp. 7b", "Hum Exp. 7c",
    "Orc Exp.12a", "Orc Exp.12b", "Orc Exp.12c", "Orc Exp.12d", "Orc Exp. 2", "Orc Exp. 7b",
    "Orc Exp. 3", "Custom (compiled) AI",
};

const std::map<int, const char*> kIdentifiers = {
    {0x09, "land_attack"}, {0x0A, "naval_attack"}, {0x0B, "air_attack"}, {0x0C, "strategy"},
    {0x0D, "size_land"},   {0x0E, "ptys_land"},    {0x0F, "size_water"}, {0x10, "ptys_water"},
    {0x11, "size_air"},    {0x12, "ptys_air"},     {0x13, "peasants"},   {0x14, "footmen"},
    {0x15, "archers"},     {0x16, "ballistas"},    {0x17, "knights"},    {0x18, "tankers"},
    {0x19, "destroyers"},  {0x1A, "transports"},   {0x1B, "battleships"}, {0x1C, "submarines"},
    {0x1D, "mages"},       {0x1E, "flyers"},       {0x1F, "demosquads"}, {0x20, "gryphons"},
    {0x21, "aggression"},  {0x22, "items"},
};

const std::map<int, const char*> kWaitsLong = {
    {0x01, "wait until you have a Keep / Stronghold"},
    {0x02, "wait until you have a Castle / Fortress"},
    {0x03, "wait until peasants are complete / wait until peons are complete"},
    {0x04, "wait until land attack parties are complete"},
    {0x05, "wait until naval attack parties are complete"},
    {0x06, "wait until air attack parties are complete"},
    // 0x4ca200 walks all eight players and answers yes on the first one this
    // player is not allied with (0x919578, the table that decides whether two
    // units may fight) whose worker count is above zero. Used once in the
    // shipped file, and missing from AIEd.ini.
    {0x07, "wait until an enemy still has workers"},
};

const std::map<int, const char*> kWaitsShort = {
    {0x01, "a Keep / Stronghold"},  {0x02, "a Castle / Fortress"},
    {0x03, "workers are ready"},    {0x04, "land parties are ready"},
    {0x05, "naval parties are ready"}, {0x06, "air parties are ready"},
};

const std::map<int, const char*> kItems = {
    {0x3A, "Farm"},
    {0x3C, "Barracks"},
    {0x3E, "Church / Altar of Storms"},
    {0x40, "Scout Tower"},
    {0x42, "Stables / Ogre Mound"},
    {0x44, "Gnomish Inventor / Goblin Alchemist"},
    {0x46, "Gryphon Aviary / Dragon Roost"},
    {0x48, "Shipyard"},
    {0x4A, "Town Hall / Great Hall"},
    {0x4C, "Lumber mill"},
    {0x4E, "Foundry"},
    {0x50, "Mage Tower / Temple of the Damned"},
    {0x52, "Blacksmith"},
    {0x54, "Refinery"},
    {0x56, "Oil well"},
    {0x80, "Arrow upgrade (1/2) / Axe upgrade (1/2)"},
    {0x81, "Arrow upgrade (2/2) / Axe upgrade (2/2)"},
    {0x82, "upgrade Archers to Rangers / upgrade Axethrowers to Berserkers"},
    {0x83, "Ranger upgrade A / Berserker upgrade A"},
    {0x84, "Ranger upgrade B / Berserker upgrade B"},
    {0x85, "Ranger upgrade C / Berserker upgrade C"},
    {0x86, "Footman,Knight upgrade A (1/2) / Grunt,Ogre upgrade A (1/2)"},
    {0x87, "Footman,Knight upgrade A (2/2) / Grunt,Ogre upgrade A (2/2)"},
    {0x88, "Footman,Knight upgrade B (1/2) / Grunt,Ogre upgrade B (1/2)"},
    {0x89, "Footman,Knight upgrade B (2/2) / Grunt,Ogre upgrade B (2/2)"},
    {0x8A, "Ballista upgrade (1/2) / Catapult upgrade (1/2)"},
    {0x8B, "Ballista upgrade (1/2) / Catapult upgrade (1/2)"},
    {0x8C, "Ship cannons upgrade (1/2)"},
    {0x8D, "Ship cannons upgrade (2/2)"},
    {0x8E, "Ship armor upgrade (1/2)"},
    {0x8F, "Ship armor upgrade (2/2)"},
    {0x90, "upgrade Knights to Paladins / upgrade Ogres to Ogre-Mages"},
    {0x91, "Paladin spell A / Ogre-Mage spell A"},
    {0x92, "Paladin spell B / Ogre-Mage spell B"},
    {0x93, "Mage spell A / Death Knight spell A"},
    {0x94, "Mage spell B / Death Knight spell B"},
    {0x95, "Mage spell C / Death Knight spell C"},
    {0x96, "Mage spell D / Death Knight spell D"},
    {0x97, "Mage spell E / Death Knight spell E"},
    {0x98, "upgrade Townhall to Keep / upgrade Great Hall to Stronghold"},
    {0x99, "upgrade Keep to Castle / upgrade Stronghold to Fortress"},
};

const std::map<int, const char*> kFriendly = {
    {0x09, "Land attack"},       {0x0A, "Naval attack"},     {0x0B, "Air attack"},
    {0x0C, "Scattered attacks"},
    {0x0D, "Land party size"},   {0x0E, "Land party count"},
    {0x0F, "Naval party size"},  {0x10, "Naval party count"},
    {0x11, "Air party size"},    {0x12, "Air party count"},
    {0x13, "Peasants / Peons"},  {0x14, "Footmen / Grunts"},  {0x15, "Archers / Axethrowers"},
    {0x16, "Ballistas / Catapults"}, {0x17, "Knights / Ogres"}, {0x18, "Oil tankers"},
    {0x19, "Destroyers"},        {0x1A, "Transports"},        {0x1B, "Battleships / Juggernauts"},
    {0x1C, "Submarines / Turtles"}, {0x1D, "Mages / Death Knights"},
    {0x1E, "Flying Machines / Zeppelins"}, {0x1F, "Demo Squads / Sappers"},
    {0x20, "Gryphons / Dragons"},
    {0x21, "Unused ($21)"},
    {0x22, "Build list limit"},
};

const std::map<int, const char*> kNotes = {
    {0x0C, "A yes or no, not an amount: the shipped scripts only ever set 0 or 1. "
           "Set to 1, the computer picks where to attack with a random spread "
           "across the map. Set to 0, it takes a direct path."},
    {0x0E, "Multiplies the land party size beside it. The game waits until it has "
           "size times this many. Almost always 1."},
    {0x10, "Multiplies the sea party size beside it. Almost always 1."},
    {0x12, "Multiplies the air party size beside it. Almost always 1."},
    {0x09, "Every wave ends by setting this, almost always right after the land "
           "party wait. Nothing in the game appears to read it: the attack "
           "machinery runs off other fields ($2B to $2F) that no script can "
           "write. Leave it as the shipped scripts have it."},
    {0x0A, "The sea version of $09, and the same story: written after the wait, "
           "with no reader found."},
    {0x0B, "The air version of $09, and the same story: written after the wait, "
           "with no reader found."},
    {0x1F, "Every shipped script sets this to 0 and nothing in the game reads it."},
    {0x21, "Written by every shipped script, as 0 or 255, and read by nothing in "
           "the game. It has no effect. The name it used to carry here "
           "(\"Aggressiveness\") was a guess."},
    {0x22, "How far down the build list the computer may work, not a position in "
           "it. The game starts this at 255, meaning the whole list, and every "
           "script's opening block sets it to 0 to hold the list back. Raising "
           "it later releases the next few buildings and upgrades. It only "
           "covers buildings and upgrades, never units."},
};

std::string hex2(uint8_t n) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02X", n);
  return buf;
}

template <typename Map>
const char* find(const Map& map, uint8_t key) {
  const auto it = map.find(key);
  return it == map.end() ? nullptr : it->second;
}

}  // namespace

const char* ai_slot_name(int index) {
  return index >= 0 && index < AiBin::kScriptCount ? kSlotNames[index] : nullptr;
}

const char* ai_variable_identifier(uint8_t number) { return find(kIdentifiers, number); }

std::string ai_variable_name(uint8_t number) {
  if (const char* name = find(kFriendly, number)) return name;
  // Above the labelled range the numbers are build items: the shipped scripts
  // write variables as high as 0x4A, and those are the build list's codes, so
  // "var 3A = 2" is two Farms rather than "Variable $3A".
  if (const char* item = find(kItems, number)) return item;
  return "Variable $" + hex2(number);
}

bool ai_is_build_item(uint8_t number) { return !find(kFriendly, number) && find(kItems, number); }

const char* ai_variable_note(uint8_t number) { return find(kNotes, number); }

std::string ai_wait_short(uint8_t condition) {
  if (const char* name = find(kWaitsShort, condition)) return name;
  return "condition " + std::to_string(condition);
}

std::string ai_wait_name(uint8_t condition) {
  if (const char* name = find(kWaitsLong, condition)) return name;
  return "condition " + std::to_string(condition);
}

std::string ai_item_name(uint8_t code) {
  if (code == 0x00) return "nothing";
  if (code == 0xff) return "end of group";
  if (const char* name = find(kItems, code)) return name;
  return "item $" + hex2(code);
}

bool ai_is_known_item(uint8_t code) { return find(kItems, code) != nullptr; }

bool ai_is_plausible_item(uint8_t code) {
  // Item codes sit in two narrow bands, $3A-$56 for buildings and $80-$99 for
  // upgrades, so a run of bytes outside them is not a build list.
  return code == 0x00 || code == 0xff || ai_is_known_item(code);
}

const std::vector<uint8_t>& ai_variables_ordered() {
  static const std::vector<uint8_t> ordered = [] {
    std::vector<uint8_t> out;
    for (const auto& entry : kFriendly) out.push_back(uint8_t(entry.first));
    return out;
  }();
  return ordered;
}

const std::vector<uint8_t>& ai_waits_ordered() {
  static const std::vector<uint8_t> ordered = [] {
    std::vector<uint8_t> out;
    for (const auto& entry : kWaitsShort) out.push_back(uint8_t(entry.first));
    return out;
  }();
  return ordered;
}

}  // namespace w2r
}  // namespace pf
