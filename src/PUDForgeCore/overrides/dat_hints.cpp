// How an editor should present each UDTA and UGRD field: the scale a value is
// shown at, whether it is offered for editing, and a line of help.
//
// From RuneFoundry's .dat editor, which shares this layout:
//
//   - goldCost, lumberCost and oilCost of a unit are stored in tens; the game
//     shows 400 for a stored 40. An upgrade's costs are 16-bit and stored as
//     shown, so only the unit table scales.
//   - overlapFrames, obsoleteFrames and swampFrames are sprite frame numbers,
//     art data rather than balance, so they are read-only. So is an upgrade's
//     flags: it holds exactly one bit, the research's slot in the player's
//     researched mask, and changing it desynchronises saves and maps.
//   - Three flag bits are named but uncertain, because the retail membership
//     fits the name badly:
//       bit 2  "Explodes when killed" is on Ballista and Catapult only, not on
//              the Demolition Squad and Sappers that actually explode.
//       bit 14 "Can attack ground" is on four units, exactly the splash-damage
//              siege weapons, while forty-nine have attacks.
//       bit 25 "Killed by invisibility" is on exactly the Demolition Squad and
//              Sappers, which reads like bit 2's description.

#include <cstring>

#include "../constants.hpp"

namespace pf {
namespace {

bool named(const UdtaSegment* table, int count, int field, const char* name) {
  return field >= 0 && field < count && std::strcmp(table[field].name, name) == 0;
}

struct Help {
  const char* field;
  const char* text;
};

const Help kUnitHelp[] = {
    {"overlapFrames", "Sprite frame index. Art data, not balance."},
    {"obsoleteFrames", "Four 127-entry frame tables, one per original tileset."},
    {"sight", "Tiles revealed around the unit."},
    {"hasMagic", "Draws a mana bar and lets the unit hold spell points."},
    {"goldCost", "Stored in tens, so costs move in steps of 10 and stop at 2550."},
    {"unitSize", "Width and height in pixels."},
    {"boxSize", "Width and height of the selection rectangle, in pixels."},
    {"reactRangeComputer", "How far a computer-controlled unit looks for something to attack."},
    {"priority", "Higher wins when a drag-select covers several units."},
    {"basicDamage", "Reduced by the target's armor."},
    {"piercingDamage", "Ignores armor."},
    {"decayRate", "How quickly the corpse fades."},
    {"annoyComputerFactor", "How strongly the computer is drawn to attack this unit."},
    {"secondMouseButton", "Only the first 58 units carry one."},
    {"pointValue", "Score awarded for killing it."},
    {"swampFrames", "Added by the remaster. Absent from unitdato.dat."},
};

const Help kUpgradeHelp[] = {
    {"oilCost", "Only the four ship attack researches spend oil."},
    {"icon", "Index into the icon sheet."},
    {"group", "Research category. For spells this is the spell id, and flags is 1 << group."},
    {"flags", "The upgrade's slot in the player's researched mask. Changing it desynchronises "
              "saves and maps."},
};

}  // namespace

int udta_field_scale(int field) {
  for (const char* name : {"goldCost", "lumberCost", "oilCost"}) {
    if (named(kUdtaSegments, kUdtaSegmentCount, field, name)) return 10;
  }
  return 1;
}

bool udta_field_editable(int field) {
  if (field < 0 || field >= kUdtaSegmentCount) return false;
  for (const char* name : {"useDefaultData", "overlapFrames", "obsoleteFrames", "swampFrames"}) {
    if (named(kUdtaSegments, kUdtaSegmentCount, field, name)) return false;
  }
  return true;
}

const char* udta_field_help(int field) {
  for (const Help& h : kUnitHelp) {
    if (named(kUdtaSegments, kUdtaSegmentCount, field, h.field)) return h.text;
  }
  return nullptr;
}

bool udta_option_certain(int field, uint32_t value) {
  if (!named(kUdtaSegments, kUdtaSegmentCount, field, "flags")) return true;
  return value != (1u << 2) && value != (1u << 14) && value != (1u << 25);
}

bool ugrd_field_editable(int field) {
  if (field < 0 || field >= kUgrdSegmentCount) return false;
  return !named(kUgrdSegments, kUgrdSegmentCount, field, "useDefaultData") &&
         !named(kUgrdSegments, kUgrdSegmentCount, field, "flags");
}

const char* ugrd_field_help(int field) {
  for (const Help& h : kUpgradeHelp) {
    if (named(kUgrdSegments, kUgrdSegmentCount, field, h.field)) return h.text;
  }
  return nullptr;
}

}  // namespace pf
