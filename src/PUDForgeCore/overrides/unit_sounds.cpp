// Which sounds each unit plays, and the noise each building makes.
//
// RuneFoundry's table (UnitSounds, BuildingSounds), which was checked against
// every file the Remastered edition ships, now stands for both editions: the
// classic archives keep the same names under gamesfx/<folder>/, lowercased.
// No rule derives it. The names are irregular (the Footman is Hready.wav, the
// Knight Knready.wav, the Archer Eready.wav but Ewhat1.wav) and several units
// share a voice — a Paladin rides a Knight and sounds like one, Cho'gall is
// an Ogre-Mage. That judgement is why this is in `overrides/`.
//
// Race decides the file, not just the folder. The sound registry at
// 0x008C1FFC holds two parallel banks, the orc one exactly 0x163 above the
// human (Hyessir1 is 0x012, Oyessir1 0x175; Hfarm 0x033, Ofarm 0x196), so a
// Grunt and a Footman share a picker and still say different things.
//
// The table this replaced had Deathwing and the Skeleton swapped (0x23 is
// Deathwing, 0x37 the Skeleton), which left Gamesfx/DeathWng unreachable and
// the Skeleton saying "yes, my lord"; it also gave the heroes who ride a
// Knight or wear an Ogre-Mage's robe no voice at all.
//
// Buildings: the unit pickers at [0x008C36C8 + type*4] are 58 entries long
// and buildings start at type 58, so they do not cover buildings. Each
// building sound is a constant compiled into the routine for one event
// (0x004C7950 pushes 0x42, wzrdtowr.wav; 0x004C7A77 pushes 0x3C,
// lumbmill.wav), so nothing is indexed by building type, and the association
// below is a judgement written down once and checked. Buildings not listed
// make no sound of their own.

#include <algorithm>
#include <cctype>
#include <string>

#include "../constants.hpp"
#include "../w2r/w2r_art.hpp"

namespace pf {
namespace w2r {

const std::vector<Voice>& voices() {
  // Lists by SoundKind: ready, acknowledge, select, annoyed, work done, help,
  // death. An empty list is a line the game never recorded for that speaker.
  static const std::vector<Voice> kVoices = {
      {"Human", "Human", {{"Hready.wav"}, {"Hyessir1.wav", "Hyessir2.wav", "Hyessir3.wav", "Hyessir4.wav"}, {"Hwhat1.wav", "Hwhat2.wav", "Hwhat3.wav", "Hwhat4.wav", "Hwhat5.wav", "Hwhat6.wav"}, {"Hdempis4.wav", "Hdempis5.wav", "Hdempis6.wav", "Hdempis7.wav", "Hpissed1.wav", "Hpissed2.wav", "Hpissed3.wav", "Hpissed4.wav", "Hpissed5.wav", "Hpissed6.wav", "Hpissed7.wav"}, {"Hwrkdone.wav"}, {"Hhelp1.wav", "Hhelp2.wav"}, {"Hdead.wav"}}},   //  0
      {"Orc", "Orc", {{"Oready.wav"}, {"Oyessir1.wav", "Oyessir2.wav", "Oyessir3.wav", "Oyessir4.wav"}, {"Owhat1.wav", "Owhat2.wav", "Owhat3.wav", "Owhat4.wav", "Owhat5.wav", "Owhat6.wav"}, {"Odempis4.wav", "Odempis5.wav", "Odempis6.wav", "Odempis7.wav", "Opissed1.wav", "Opissed2.wav", "Opissed3.wav", "Opissed4.wav", "Opissed5.wav", "Opissed6.wav", "Opissed7.wav"}, {"Owrkdone.wav"}, {"Ohelp1.wav", "Ohelp2.wav"}, {"Odead.wav"}}},   //  1
      {"Peasant", "Peasant", {{"Psready.wav"}, {"Psyessr1.wav", "Psyessr2.wav", "Psyessr3.wav", "Psyessr4.wav"}, {"Pswhat1.wav", "Pswhat2.wav", "Pswhat3.wav", "Pswhat4.wav"}, {"Pspissd1.wav", "Pspissd2.wav", "Pspissd3.wav", "Pspissd4.wav", "Pspissd5.wav", "Pspissd6.wav", "Pspissd7.wav"}, {"Pswrkdon.wav"}, {}, {}}},   //  2
      {"Peon", "Peon", {{"Pnready.wav"}, {}, {}, {}, {}, {}, {}}},   //  3
      {"Knight", "Knight", {{"Knready.wav"}, {"Knyessr1.wav", "Knyessr2.wav", "Knyessr3.wav", "Knyessr4.wav"}, {"Knwhat1.wav", "Knwhat2.wav", "Knwhat3.wav", "Knwhat4.wav"}, {"Knpissd1.wav", "Knpissd2.wav", "Knpissd3.wav"}, {}, {}, {}}},   //  4
      {"Ogre", "Ogre", {{"Ogready.wav"}, {"Ogyessr1.wav", "Ogyessr2.wav", "Ogyessr3.wav"}, {"Ogwhat1.wav", "Ogwhat2.wav", "Ogwhat3.wav", "Ogwhat4.wav"}, {"Ogpissd1.wav", "Ogpissd2.wav", "Ogpissd3.wav", "Ogpissd4.wav", "Ogpissd5.wav"}, {}, {}, {}}},   //  5
      {"Elves", "Elves", {{"Eready.wav"}, {"Eyessir1.wav", "Eyessir2.wav", "Eyessir3.wav", "Eyessir4.wav"}, {"Ewhat1.wav", "Ewhat2.wav", "Ewhat3.wav", "Ewhat4.wav"}, {"Epissed1.wav", "Epissed2.wav", "Epissed3.wav"}, {}, {}, {}}},   //  6
      {"Troll", "Troll", {{"Trready.wav"}, {"Tryessr1.wav", "Tryessr2.wav", "Tryessr3.wav"}, {"Trwhat1.wav", "Trwhat2.wav", "Trwhat3.wav"}, {"Trpissd1.wav", "Trpissd2.wav", "Trpissd3.wav"}, {}, {}, {}}},   //  7
      {"Wizard", "Wizard", {{"Wzready.wav"}, {"Wzyessr1.wav", "Wzyessr2.wav", "Wzyessr3.wav"}, {"Wzwhat1.wav", "Wzwhat2.wav", "Wzwhat3.wav"}, {"Wzpissd1.wav", "Wzpissd2.wav", "Wzpissd3.wav"}, {}, {}, {}}},   //  8
      {"DeathKnt", "DeathKnt", {{"Dkready.wav"}, {"Dkyessr1.wav", "Dkyessr2.wav", "Dkyessr3.wav"}, {"Dkwhat1.wav", "Dkwhat2.wav"}, {"Dkpissd1.wav", "Dkpissd2.wav", "Dkpissd3.wav"}, {}, {}, {}}},   //  9
      {"Paladin", "Paladin", {{"Pkready.wav"}, {"Pkyessr1.wav", "Pkyessr2.wav", "Pkyessr3.wav", "Pkyessr4.wav"}, {"Pkwhat1.wav", "Pkwhat2.wav", "Pkwhat3.wav", "Pkwhat4.wav"}, {"Pkpissd1.wav", "Pkpissd2.wav", "Pkpissd3.wav"}, {}, {}, {}}},   // 10
      {"Ogremage", "Ogremage", {{"Omready.wav"}, {"Omyessr1.wav", "Omyessr2.wav", "Omyessr3.wav"}, {"Omwhat1.wav", "Omwhat2.wav", "Omwhat3.wav", "Omwhat4.wav"}, {"Ompissd1.wav", "Ompissd2.wav", "Ompissd3.wav"}, {}, {}, {}}},   // 11
      {"Dwarf", "Dwarf", {{"Dwready.wav"}, {"Dwyessr1.wav", "Dwyessr2.wav", "Dwyessr3.wav", "Dwyessr4.wav", "Dwyessr5.wav"}, {"Dwhat1.wav", "Dwhat2.wav"}, {"Dwpissd1.wav", "Dwpissd2.wav", "Dwpissd3.wav"}, {}, {}, {}}},   // 12
      {"Goblin", "Goblin", {{"Goready.wav"}, {"Goyessr1.wav", "Goyessr2.wav", "Goyessr3.wav", "Goyessr4.wav"}, {"Gowhat1.wav", "Gowhat2.wav", "Gowhat3.wav", "Gowhat4.wav"}, {"Gopissd1.wav", "Gopissd2.wav", "Gopissd3.wav"}, {}, {}, {}}},   // 13
      {"Gnome", "Gnome", {{"Gnready.wav"}, {"Gnyessr1.wav"}, {}, {"Gnpissd1.wav", "Gnpissd2.wav", "Gnpissd3.wav", "Gnpissd4.wav", "Gnpissd5.wav"}, {}, {}, {}}},   // 14
      {"Zeppelin", "Zeppelin", {{"Gbready.wav"}, {"Gbyessr1.wav"}, {}, {"Gbpissd1.wav", "Gbpissd2.wav"}, {}, {}, {}}},   // 15
      {"Griffon", "Griffon", {{}, {}, {"Grwhat.wav"}, {}, {}, {}, {}}},   // 16
      {"Dragon", "Dragon", {{"Drready.wav"}, {"Dryessr1.wav", "Dryessr2.wav"}, {"Drwhat.wav"}, {}, {}, {}, {}}},   // 17
      {"ShipHuman", "Ships", {{}, {"Hshpyes1.wav", "Hshpyes2.wav", "Hshpyes3.wav"}, {"Hshpwht1.wav", "Hshpwht2.wav", "Hshpwht3.wav"}, {}, {}, {}, {}}},   // 18
      {"ShipOrc", "Ships", {{}, {"Oshpyes1.wav", "Oshpyes2.wav", "Oshpyes3.wav"}, {"Oshpwht1.wav", "Oshpwht2.wav", "Oshpwht3.wav"}, {}, {}, {}, {}}},   // 19
      {"Aleria", "Aleria", {{}, {"Alyessr1.wav", "Alyessr2.wav", "Alyessr3.wav"}, {"Alwhat1.wav", "Alwhat2.wav", "Alwhat3.wav"}, {"Alpissd1.wav", "Alpissd2.wav", "Alpissd3.wav"}, {}, {}, {}}},   // 20
      {"Danath", "Danath", {{}, {"Dnyessr1.wav", "Dnyessr2.wav", "Dnyessr3.wav"}, {"Dnwhat1.wav", "Dnwhat2.wav", "Dnwhat3.wav"}, {"Dnpisd1.wav", "Dnpisd2.wav", "Dnpisd3.wav"}, {}, {}, {}}},   // 21
      {"Kargath", "Kargath", {{}, {"Kayessr1.wav", "Kayessr2.wav", "Kayessr3.wav"}, {"Kawhat1.wav", "Kawhat2.wav", "Kawhat3.wav"}, {"Kapissd1.wav", "Kapissd2.wav", "Kapissd3.wav"}, {}, {}, {}}},   // 22
      {"Khadgar", "Khadgar", {{}, {"Khyessr1.wav", "Khyessr2.wav", "Khyessr3.wav"}, {"Khwhat1.wav", "Khwhat2.wav", "Khwhat3.wav"}, {"Khpissd1.wav", "Khpissd2.wav", "Khpissd3.wav"}, {}, {}, {}}},   // 23
      {"Kurdran", "Kurdran", {{}, {"Kuyessr1.wav", "Kuyessr2.wav", "Kuyessr3.wav"}, {"Kuwhat1.wav", "Kuwhat2.wav", "Kuwhat3.wav"}, {"Kupissd1.wav", "Kupissd2.wav", "Kupissd3.wav"}, {}, {}, {}}},   // 24
      {"Teron", "Teron", {{}, {"Teyessr1.wav", "Teyessr2.wav", "Teyessr3.wav"}, {"Tewhat1.wav", "Tewhat2.wav", "Tewhat3.wav"}, {"Tepissd1.wav", "Tepissd2.wav", "Tepissd3.wav"}, {}, {}, {}}},   // 25
      {"Turalyon", "Turalyon", {{}, {"Tuyessr1.wav", "Tuyessr2.wav", "Tuyessr3.wav"}, {"Tuwhat1.wav", "Tuwhat2.wav", "Tuwhat3.wav"}, {"Tupissd1.wav", "Tupissd2.wav", "Tupissd3.wav"}, {}, {}, {}}},   // 26
      {"Grom", "Grom", {{}, {"Gryessr1.wav", "Gryessr2.wav", "Gryessr3.wav"}, {"Grwhat1.wav", "Grwhat2.wav", "Grwhat3.wav"}, {"Grpissd1.wav", "Grpissd2.wav", "Grpissd3.wav"}, {}, {}, {}}},   // 27
      {"Dentarg", "Dentarg", {{}, {"Odyessr1.wav", "Odyessr2.wav", "Odyessr3.wav"}, {"Odwhat1.wav", "Odwhat2.wav", "Odwhat3.wav"}, {"Odpissd1.wav", "Odpissd2.wav", "Odpissd3.wav"}, {}, {}, {}}},   // 28
      {"Skeleton", "Misc", {{}, {"Skeleton Move.wav"}, {}, {}, {}, {}, {"Skeleton Death.wav"}}},   // 29
      {"DeathWng", "DeathWng", {{}, {"Deyessr1.wav", "Deyessr2.wav", "Deyessr3.wav"}, {"Dewhat1.wav", "Dewhat2.wav", "Dewhat3.wav"}, {"Depissd1.wav", "Depissd2.wav", "Depissd3.wav"}, {}, {}, {}}},   // 30
  };
  return kVoices;
}

namespace {

constexpr int kNoVoice = -1;

/// Which voice each unit answers in, by unit id; ids not listed have none.
const struct {
  int unit;
  int voice;
} kUnitVoice[] = {
    {0x00, 0},    // Footman
    {0x01, 1},    // Grunt
    {0x02, 2},    // Peasant
    {0x03, 3},    // Peon
    {0x04, kNoVoice},   // Ballista: a machine; the game gives it Catyessr.wav
    {0x05, kNoVoice},   // Catapult, likewise
    {0x06, 4},    // Knight
    {0x07, 5},    // Ogre
    {0x08, 6},    // Archer
    {0x09, 7},    // Axethrower
    {0x0A, 8},    // Mage
    {0x0B, 9},    // Death Knight
    {0x0C, 10},   // Paladin
    {0x0D, 11},   // Ogre-Mage
    {0x0E, 12},   // Dwarven Demolition Squad
    {0x0F, 13},   // Goblin Sappers
    {0x10, 2},    // Attack Peasant: the same worker with a sword
    {0x11, 3},    // Attack Peon
    {0x12, 6},    // Ranger: an Elven Archer, and sounds like one
    {0x13, 7},    // Berserker
    {0x14, 20},   // Alleria
    {0x15, 25},   // Teron Gorefiend
    {0x16, 24},   // Kurdran and Sky'ree
    {0x17, 28},   // Dentarg
    {0x18, 23},   // Khadgar
    {0x19, 27},   // Grom Hellscream
    {0x1A, 18},   // Human Oil Tanker
    {0x1B, 19},   // Orc Oil Tanker
    {0x1C, 18},   // Human Transport
    {0x1D, 19},   // Orc Transport
    {0x1E, 18},   // Elven Destroyer
    {0x1F, 19},   // Troll Destroyer
    {0x20, 18},   // Battleship
    {0x21, 19},   // Ogre Juggernaught
    {0x23, 30},   // Deathwing: his own voice, in Gamesfx/DeathWng
    {0x26, 18},   // Gnomish Submarine
    {0x27, 19},   // Giant Turtle
    {0x28, 14},   // Gnomish Flying Machine
    {0x29, 15},   // Goblin Zeppelin
    {0x2A, 16},   // Gryphon Rider
    {0x2B, 17},   // Dragon
    {0x2C, 26},   // Turalyon
    {0x2D, kNoVoice},   // Eye of Kilrogg: one movement loop, not speech
    {0x2E, 21},   // Danath
    {0x2F, 22},   // Korgath Bladefist
    {0x31, 11},   // Cho'gall: an Ogre-Mage, and sounds like one
    {0x32, 4},    // Lothar: rides a Knight
    {0x33, 9},    // Gul'dan
    {0x34, 10},   // Uther Lightbringer
    {0x35, 7},    // Zul'jin
    {0x37, 29},   // Skeleton: two clips under Misc, and no speech at all
    {0x38, kNoVoice},   // Daemon: the game gives it the interface click
    {0x39, kNoVoice},   // Critter: sheep, seals and pigs, under Misc
};

/// Units whose sound is one file rather than a speaker's whole voice.
const struct {
  int unit;
  const char* file;
} kOneOffs[] = {
    {0x04, "Catyessr.wav"},
    {0x05, "Catyessr.wav"},
    {0x2D, "Eye of Killrog Move.wav"},
    {0x38, "Button.wav"},
    {0x39, "WARTHOG.wav"},
};

/// Shared entries are shared in the game too: both shipyards ring the same
/// bell, and both lumber mills, foundries, smiths, refineries and oil rigs
/// use one file each.
const struct {
  int unit;
  BuildingSound sound;
} kBuildings[] = {
    {0x3A, {"Hfarm.wav", 0x033, "Farm"}},
    {0x3B, {"Ofarm.wav", 0x196, "Pig Farm"}},
    {0x3E, {"Hchant.wav", 0x031, "Church"}},
    {0x3F, {"Ochant.wav", 0x194, "Altar of Storms"}},
    {0x42, {"Stables.wav", 0x032, "Stables"}},
    {0x43, {"Ogrecamp.wav", 0x195, "Ogre Mound"}},
    {0x44, {"Inventor.wav", 0x041, "Gnomish Inventor"}},
    {0x45, {"Alchemst.wav", 0x1A4, "Goblin Alchemist"}},
    {0x46, {"Aviary.wav", 0x03F, "Gryphon Aviary"}},
    {0x47, {"Dragon.wav", 0x1A2, "Dragon Roost"}},
    {0x48, {"Shipbell.wav", 0x038, "Human Shipyard"}},
    {0x49, {"Shipbell.wav", 0x19B, "Orc Shipyard"}},
    {0x4C, {"Lumbmill.wav", 0x03C, "Elven Lumber Mill"}},
    {0x4D, {"Lumbmill.wav", 0x19F, "Troll Lumber Mill"}},
    {0x4E, {"Foundry.wav", 0x040, "Human Foundry"}},
    {0x4F, {"Foundry.wav", 0x1A3, "Orc Foundry"}},
    {0x50, {"Wzrdtowr.wav", 0x042, "Mage Tower"}},
    {0x51, {"Dthtower.wav", 0x1A5, "Temple of the Damned"}},
    {0x52, {"Smith.wav", 0x030, "Human Blacksmith"}},
    {0x53, {"Smith.wav", 0x193, "Orc Blacksmith"}},
    {0x54, {"Oilrefin.wav", 0x03B, "Human Refinery"}},
    {0x55, {"Oilrefin.wav", 0x19E, "Orc Refinery"}},
    {0x56, {"Oilplat.wav", 0x03A, "Human Oil Well"}},
    {0x57, {"Oilplat.wav", 0x19D, "Orc Oil Well"}},
    {0x5C, {"Mine.wav", 0x034, "Gold Mine"}},
};

int voice_index(int unit) {
  for (const auto& entry : kUnitVoice) {
    if (entry.unit == unit) return entry.voice;
  }
  return kNoVoice;
}

const char* one_off(int unit) {
  for (const auto& entry : kOneOffs) {
    if (entry.unit == unit) return entry.file;
  }
  return nullptr;
}

}  // namespace

std::vector<UnitSound> unit_sounds(int unit) {
  std::vector<UnitSound> out;
  if (const char* file = one_off(unit)) {
    out.push_back({SoundKind::Acknowledge, file});
    return out;
  }
  const Voice* voice = voice_of(unit);
  if (!voice) return out;
  for (int kind = 0; kind < 7; kind++) {
    for (const char* file : voice->lists[kind]) out.push_back({SoundKind(kind), file});
  }
  return out;
}

bool unit_sound_known(int unit) { return one_off(unit) || voice_index(unit) >= 0; }

const Voice* voice_of(int unit) {
  const int index = voice_index(unit);
  return index >= 0 ? &voices()[size_t(index)] : nullptr;
}

const BuildingSound* building_sound(int unit) {
  for (const auto& entry : kBuildings) {
    if (entry.unit == unit) return &entry.sound;
  }
  return nullptr;
}

std::vector<BuildingSound> building_sounds() {
  std::vector<BuildingSound> out;
  for (const auto& entry : kBuildings) {
    const bool seen = std::any_of(out.begin(), out.end(), [&](const BuildingSound& s) {
      return s.sound_id == entry.sound.sound_id;
    });
    if (!seen) out.push_back(entry.sound);
  }
  std::stable_sort(out.begin(), out.end(), [](const BuildingSound& a, const BuildingSound& b) {
    return a.sound_id < b.sound_id;
  });
  return out;
}

}  // namespace w2r

namespace {

std::string lowered(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

std::string unit_sound_path(int unit_id, int kind, int salt) {
  if (unit_id < 0 || unit_id >= kUnitCount) return {};

  if (const w2r::Voice* voice = w2r::voice_of(unit_id)) {
    const std::string folder = "gamesfx/" + lowered(voice->folder) + "/";
    const auto& ready = voice->lists[int(w2r::SoundKind::Ready)];
    const auto& select = voice->lists[int(w2r::SoundKind::Select)];
    if (kind == kSoundReady && !ready.empty()) return folder + lowered(ready[0]);
    if (kind == kSoundSelected && !select.empty()) {
      // One of the lines, chosen by the caller's salt, so a footman clicked
      // twice answers differently the way the game does. Deciding it here
      // would make this untestable for a policy that is not the core's.
      const int count = int(select.size());
      return folder + lowered(select[size_t((salt % count + count) % count)]);
    }
  }

  // A building announces itself with the noise it makes while it works;
  // everything else gets the interface click rather than speech the game
  // never recorded, so an edit is always audible.
  if (const w2r::BuildingSound* noise = w2r::building_sound(unit_id)) {
    if (kind == kSoundReady) return "gamesfx/bldg/" + lowered(noise->file);
  }
  return "sfx/button.wav";
}

}  // namespace pf
