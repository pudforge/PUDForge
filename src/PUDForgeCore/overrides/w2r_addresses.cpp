// Which build of Warcraft II Remastered the core knows the insides of, and
// every address a running game is read at.
//
// From RuneFoundry's GameBuild and GameAddresses, each from a section of its
// W2R-RE-NOTES.md or CUSTOM-SCENARIOS.md. They describe one exact executable:
// nothing in the file says where a table moved to, and comparing memory with
// the same address on disk does not catch a moved table, since both read the
// same wrong place and agree. Only the identity of the whole file does, so an
// unknown build is refused, never guessed at. Adding a hash here is a claim
// that its addresses were re-checked, not that it launched.
//
// Addresses are virtual, from the preferred base 0x00400000; a running image
// can load elsewhere, so a reader adds the slide the module reports.

#include <cctype>
#include <cstring>

#include "../w2r/exe_tables.hpp"

namespace pf {
namespace w2r {
namespace {

const char* const kKnownBuilds[] = {
    // x86\Warcraft II.exe, 5,558,992 bytes.
    "1a396a77b123bbae46c6a2d92adc2ec6714134c24023ed8218f7a160a80ec162",
};

const W2rAddress kAddresses[] = {
    {"PreferredBase", 0x00400000},
    // What the game is doing now (notes 3.4).
    {"GameState", 0x0091C184},       // word; 3 while a mission is played
    {"PreviousState", 0x0091C188},   // word
    {"MissionSlot", 0x009191AC},     // word; the campaign slot, 0 to 51
    {"GameMode", 0x00918BE8},        // byte; 1 in the single-player campaign
    {"CustomGame", 0x00922F5B},      // byte; set for skirmish and multiplayer
    {"LocalPlayer", 0x00918CCD},     // byte; who is at the keyboard
    {"Flags", 0x0091B270},           // dword
    {"ResolvedBit", 0x200},          // in Flags: the mission is over
    // The seam (notes 2).
    {"ObjectiveState", 0x009191C4},  // word; the id the dispatcher switches on
    {"VictoryFunction", 0x0093766C}, // dword; the function that decides the mission
    {"Countdown", 0x00937668},       // word; ticks to the next evaluation
    {"WinTerminal", 0x004F4100},
    {"LoseTerminal", 0x004F40C0},
    // Never wins: falls straight to the defeat check, leaving the game waiting
    // for rules a mod supplies.
    {"InertTerminal", 0x004F43E0},
    // Every shipped condition lives in [ConditionsLow, ConditionsHigh); a
    // pointer outside it is not the game's, and a sign of an unknown build.
    {"ConditionsLow", 0x004F40C0},
    {"ConditionsHigh", 0x004F5940},
    {"InertObjective", 0x003F},      // the id that selects InertTerminal
    // The campaign tables a launch writes into (exe_tables.hpp): word[52] each,
    // read into ObjectiveState and the threshold when a mission loads.
    {"ObjectiveTable", 0x008C1BB8},
    {"ThresholdTable", 0x008C1C20},
    // Scoreboards (notes 3.3).
    {"Gold", 0x00919128},            // dword[16]
    {"Lumber", 0x009190E8},          // dword[16]
    {"Oil", 0x00919168},             // dword[16]
    {"Kills", 0x00919478},           // word[16]
    {"Razings", 0x00919498},         // word[16]
    {"Rescued", 0x009191F0},         // word[16]
    // word[16]. A delivery adds 1 and a Hero a further HeroWeight.
    {"Delivered", 0x009191D0},
    {"HeroWeight", 0x1000},
    // The counters the defeat check uses (notes 3.1).
    {"UnitsAlive", 0x0091B38C},
    {"BuildingsAlive", 0x0091B3AC},
    {"Tankers", 0x0091B68C},
    {"Transports", 0x0091B78C},
    {"Flyers", 0x0091B80C},
    // The unit records. The game's own keep-the-hero rules walk these rather
    // than read the counters (XOrc01 at 0x004F5700 looks for type 0x19).
    {"UnitArray", 0x0091C704},       // dword; a heap pointer, so no slide
    {"UnitCount", 0x0091BFB8},       // dword
    {"UnitStride", 0x98},
    {"UnitTypeOffset", 0x27},
    {"UnitOwnerOffset", 0x2C},
    {"UnitStateOffset", 0x1E},
    {"UnitDyingMask", 0x07},         // any of these bits: dying or removed
    // dword[16]: each player's live units. A dead unit is unlinked here while
    // its slot in UnitArray can keep its old bytes, so this is the walk to use.
    {"UnitListHeads", 0x00934848},
    {"UnitNextOffset", 0x68},
    // A count above this is a bad read, not a unit array.
    {"MaxUnits", 4096},
    {"PlayerCount", 16},
    {"CounterStride", 2},
};

}  // namespace

bool w2r_build_known(const char* sha256_hex) {
  if (!sha256_hex) return false;
  for (const char* known : kKnownBuilds) {
    if (std::strlen(sha256_hex) != std::strlen(known)) continue;
    bool same = true;
    for (size_t i = 0; known[i] && same; i++) {
      same = std::tolower(static_cast<unsigned char>(sha256_hex[i])) == known[i];
    }
    if (same) return true;
  }
  return false;
}

int w2r_address_count() { return int(sizeof(kAddresses) / sizeof(kAddresses[0])); }

const W2rAddress* w2r_address(int index) {
  return index >= 0 && index < w2r_address_count() ? &kAddresses[index] : nullptr;
}

int64_t w2r_address_named(const char* name) {
  if (!name) return -1;
  for (const W2rAddress& a : kAddresses) {
    if (std::strcmp(a.name, name) == 0) return a.value;
  }
  return -1;
}

}  // namespace w2r
}  // namespace pf
