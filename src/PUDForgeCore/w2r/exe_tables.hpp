// Tables read out of `x86/Warcraft II.exe`: each campaign mission's victory
// condition, its delivery threshold, and what it lets the player build.
//
// None of this is in the maps. The game reads a mission's objective id into
// its objective-state word before the map is parsed, so no PUD edit changes
// how a mission is won; and a campaign mission's tech comes from three dword
// tables, not from the map. All of it sits in one grid of 52-entry tables,
// which is how the tech tables were found: the gaps are exactly 52 wide.
//
// Read from the file, never written back to it: build 1.0.2.2818 checks its
// own image, and RuneFoundry measured that one changed byte anywhere, even in
// the DOS stub, kills it at startup. The tables are for knowing what a mission
// does, and what a running game should be checked against.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pf {
namespace w2r {

constexpr int kCampaignSlots = 52;   ///< 14 Human and 14 Orc interleaved, then 12 and 12

constexpr uint32_t kObjectiveTable = 0x008C1BB8;
constexpr uint32_t kThresholdTable = 0x008C1C20;
constexpr uint32_t kTechUnitsTable = 0x008C1AE8;
// RuneFoundry had these two the other way round; overrides/w2r_alow_fanout.cpp.
constexpr uint32_t kTechUpgradesTable = 0x008C1D58;
constexpr uint32_t kTechSpellsTable = 0x008C1C88;

/// Bit 8, which the check at 0x004F4316 tests: every other player wiped out.
constexpr uint16_t kDestroyAllEnemies = 0x0100;
constexpr uint16_t kDeliverToCircle = 0x0200;
/// Threshold bit 12: deliveries count only from a Hero-flagged unit type.
constexpr uint16_t kHeroRequired = 0x1000;
constexpr uint32_t kTechEverything = 0xFFFFFFFFu;

/// Where a virtual address of the image sits in the file, by walking the PE
/// section headers. Enough PE for one lookup, and a refusal for anything else.
bool exe_file_offset(const uint8_t* image, size_t size, uint32_t address, size_t& offset,
                     std::string& error);

/// The 52 objective ids. False with a reason when the bytes there do not look
/// like objective ids, which is the case worth refusing: the alternative is
/// reading or writing the middle of something else.
bool exe_objectives(const uint8_t* image, size_t size, std::vector<uint16_t>& out, std::string& error);
/// Rewrites one slot in a copy of the image. For a copy the game never loads
/// (see the note at the top); the same check guards it.
bool exe_set_objective(std::vector<uint8_t>& image, int slot, uint16_t id, std::string& error);
bool exe_thresholds(const uint8_t* image, size_t size, std::vector<uint16_t>& out, std::string& error);

enum class TechTable { kUnits, kUpgrades, kSpells };
bool exe_tech(const uint8_t* image, size_t size, TechTable table, std::vector<uint32_t>& out,
              std::string& error);

// An ALOW section as the game reads it: six blocks of 16 players, in the PUD
// format's order. Which block a tech table fills, and the seeds of the others,
// are overrides/w2r_alow_fanout.cpp's.
constexpr int kAlowArrayBlocks = 6;
constexpr int kAlowArrayPlayers = 16;
constexpr int kAlowArrayValues = kAlowArrayBlocks * kAlowArrayPlayers;
extern const int kTechAlowBlock[3];                    ///< by TechTable
extern const int64_t kAlowFanoutSeed[kAlowArrayBlocks];  ///< -1: a table's block

/// The section the game's own fanout would leave for a mission with these
/// masks, with the players in `openPlayers` (bit p: player p) given every
/// unit, upgrade and spell (RuneFoundry's CampaignTech.AllowArrays). With every
/// player open it is what the game uses for any game that is no campaign.
void campaign_alow(uint32_t units, uint32_t upgrades, uint32_t spells, uint32_t openPlayers,
                   uint32_t out[kAlowArrayValues]);
/// Whether a section opens all three masks for every player in `players`
/// (none: false).
bool alow_opens_everything(const uint32_t arrays[kAlowArrayValues], uint32_t players);

/// How many units must arrive, and how many of those must be Heroes. The
/// Heroes count within the total: H among T leave the counter at (H<<12)|T.
inline uint16_t objective_threshold(int count, int heroes) {
  return uint16_t(((heroes & 0xF) << 12) | (count & 0xFF));
}
inline int threshold_count(uint16_t threshold) { return threshold & 0xFF; }
inline int threshold_heroes(uint16_t threshold) { return (threshold >> 12) & 0xF; }
/// The bonus is gated on bit 12 alone (0x004BE486), so an even number of
/// Heroes leaves it clear and is never granted.
inline bool hero_count_works(int heroes) { return heroes == 0 || (heroes & 1) == 1; }
inline bool objective_is_destroy_all(uint16_t id) { return (id & kDestroyAllEnemies) != 0; }

// The hand-written halves: overrides/w2r_objectives.cpp and w2r_addresses.cpp.

struct ObjectiveRule {
  uint16_t id;
  const char* label;     ///< how the mission is won
  const char* lose;      ///< the defeat this rule adds to the universal one; or null
  const char* also;      ///< what it changes about the map before play; or null
  const char* needs;     ///< what the map must have for it to work; or null
};
int objective_rule_count();
const ObjectiveRule* objective_rule(int index);
/// The rule an id selects, after aliases; null when not decoded.
const ObjectiveRule* objective_rule_for(int id);
std::string objective_describe(int id);
extern const char* const kUniversalLose;

/// Whether a SHA-256 (hex, either case) is a build whose addresses are known.
bool w2r_build_known(const char* sha256_hex);

struct W2rAddress {
  const char* name;
  uint32_t value;
};
int w2r_address_count();
const W2rAddress* w2r_address(int index);
/// By name; -1 when there is no such address.
int64_t w2r_address_named(const char* name);

}  // namespace w2r
}  // namespace pf
