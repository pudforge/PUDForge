// The portrait sheet, Art/hd/HUD/Portrait-face.json, and which icon each unit
// draws.
//
// Every icon the game draws is a frame named <tileset>_<id>, and the id is the
// game's own icon number: upgrades.dat's icon field indexes straight into it.
// Which icon a unit draws is compiled in, so a swap changes what a frame reads
// from — frame 2 given frame 9's rectangle draws the Ogre wherever icon 2 is
// drawn — and it is made in all four tilesets, or a portrait would change in
// the forest alone.

#include <algorithm>
#include <cstdlib>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

const char* const kIconTilesets[4] = {"forest", "ice", "swamp", "xswamp"};

namespace {

/// "forest_12_team" -> ("forest", 12) for the mask's suffix; -1 when the
/// name is not an icon. Without the suffix every mask frame read as id
/// "team" and the whole sheet came back empty.
bool split(const std::string& full, const std::string& suffix, std::string& prefix, int& id) {
  std::string name = full;
  if (!suffix.empty()) {
    if (name.size() < suffix.size() ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
      return false;
    }
    name.erase(name.size() - suffix.size());
  }
  const size_t cut = name.rfind('_');
  if (cut == std::string::npos) return false;
  const std::string digits = name.substr(cut + 1);
  if (digits.empty() || digits.size() > 9) return false;
  for (size_t i = 0; i < digits.size(); i++) {
    if (!(digits[i] >= '0' && digits[i] <= '9') && !(i == 0 && digits[i] == '-' && digits.size() > 1)) {
      return false;
    }
  }
  prefix = name.substr(0, cut);
  id = std::atoi(digits.c_str());
  return true;
}

}  // namespace

std::string icon_frame_name(const std::string& tileset, int id, const std::string& suffix) {
  return tileset + "_" + std::to_string(id) + suffix;
}

std::vector<int> icon_ids(const SpriteAtlas& atlas, const std::string& suffix) {
  std::vector<int> ids;
  for (size_t i = 0; i < atlas.frame_count(); i++) {
    std::string prefix;
    int id = 0;
    if (split(atlas.frame_name(i), suffix, prefix, id) && prefix == kIconTilesets[0]) {
      ids.push_back(id);
    }
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

bool icon_rect(const SpriteAtlas& atlas, const std::string& suffix, const std::string& tileset,
               int id, Rect& out) {
  const JsonPtr entry = atlas.entry(icon_frame_name(tileset, id, suffix));
  const JsonPtr box = entry ? entry->get("frame") : nullptr;
  if (!box || !box->is_object()) return false;
  out = Rect{box->get_int("x", 0), box->get_int("y", 0), box->get_int("w", 0),
             box->get_int("h", 0)};
  return true;
}

int icon_remap(SpriteAtlas& atlas, const std::string& suffix, int id, int from,
               const SpriteAtlas* stock) {
  const SpriteAtlas& art = stock ? *stock : atlas;
  int written = 0;
  for (const char* tileset : kIconTilesets) {
    // From the game's own copy, so "draw icon 2 with icon 9" always means the
    // same, and picking an icon's own number puts it back.
    //
    // RuneFoundry looked the source up without the suffix, so on the mask
    // sheet it found nothing and a swap left team colour painted in the old
    // portrait's shape — the very bug its suffix was added to fix.
    const JsonPtr source = art.entry(icon_frame_name(tileset, from, suffix));
    if (!source || !source->is_object()) continue;
    const std::string target = icon_frame_name(tileset, id, suffix);
    const JsonPtr mine = atlas.entry(target);
    if (!mine || !mine->is_object()) continue;
    atlas.set_entry(target, source->clone());
    written++;
  }
  return written;
}

int icon_restore(SpriteAtlas& atlas, const std::string& suffix, const SpriteAtlas& stock, int id) {
  int written = 0;
  for (const char* tileset : kIconTilesets) {
    const std::string key = icon_frame_name(tileset, id, suffix);
    const JsonPtr was = stock.entry(key);
    const JsonPtr mine = atlas.entry(key);
    if (!was || !was->is_object() || !mine || !mine->is_object()) continue;
    if (JsonValue::equal(was.get(), mine.get())) continue;
    atlas.set_entry(key, was->clone());
    written++;
  }
  return written;
}

std::vector<int> icon_changed(const SpriteAtlas& atlas, const std::string& suffix,
                              const SpriteAtlas& stock) {
  std::vector<int> out;
  for (int id : icon_ids(atlas, suffix)) {
    for (const char* tileset : kIconTilesets) {
      const std::string key = icon_frame_name(tileset, id, suffix);
      const JsonPtr was = stock.entry(key);
      const JsonPtr mine = atlas.entry(key);
      if (was && was->is_object() && mine && mine->is_object() &&
          !JsonValue::equal(was.get(), mine.get())) {
        out.push_back(id);
        break;
      }
    }
  }
  return out;
}

namespace {

// word[0x008C6308 + type * 16], read out of build 1.0.2.2818: the portrait
// code does `movzx eax, byte [ecx+0x27]; shl eax, 4; movzx eax, word
// [eax+0x008C6308]`. A test reads it back from the installed executable, the
// only way this could quietly go wrong. The empty unit ids and the two oil
// wells read 0, the Peasant, rather than a portrait of their own.
const uint16_t kIcons[] = {
    2,   3,   0,   1,     // Footman, Grunt, Peasant, Peon
    16,  17,  8,   9,     // Ballista, Catapult, Knight, Ogre
    4,   5,   14,  15,    // Elven Archer, Troll Axethrower, Mage, Death Knight
    10,  11,  12,  13,    // Paladin, Ogre-Mage, Dwarven Demolition Squad, Goblin Sappers
    0,   1,   6,   7,     // Attack Peasant, Attack Peon, Ranger, Berserker
    187, 189, 191, 194,   // Alleria, Teron Gorefiend, Kurdran and Sky'ree, Dentarg
    193, 190, 18,  19,    // Khadgar, Grommash Hellscream, Oil Tankers
    20,  21,  22,  23,    // Transports, Destroyers
    24,  25,  0,   192,   // Battleship, Juggernaught, empty slot 34, Deathwing
    0,   0,   26,  27,    // empty slots 36 and 37, Submarine, Giant Turtle
    28,  29,  30,  31,    // Flying Machine, Zeppelin, Gryphon Rider, Dragon
    195, 111, 188, 186,   // Turalyon, Eye of Kilrogg, Danath, Korgath Bladefist
    0,   36,  32,  33,    // empty slot 48, Cho'gall, Lothar, Gul'dan
    34,  35,  0,   114,   // Uther Lightbringer, Zuljin, empty slot 54, Skeleton
    37,  115, 38,  39,    // Daemon, Critter, Farm, Pig Farm
    42,  43,  62,  63,    // Barracks, Church, Altar of Storms
    60,  61,  56,  57,    // Scout Towers, Town Hall, Great Hall
    58,  59,  72,  73,    // Lumber Mills, Stables, Ogre Mound
    48,  49,  40,  41,    // Inventor, Alchemist, Aviary, Roost
    44,  45,  52,  53,    // Shipyards, Refineries
    64,  65,  46,  47,    // Foundries, Mage Tower, Temple of the Damned
    50,  51,  54,  55,    // Blacksmiths, the second pair of shipyards
    66,  67,  70,  71,    // Keep, Stronghold, Castle, Fortress
    74,  79,  0,   0,     // Gold Mine, Oil Patch, the two oil wells (no icon)
    75,  77,  76,  78,    // Guard Towers, Cannon Towers
    81,  80,  82,  92,    // Circle of Power, Dark Portal, Runestone, Human Wall
    93,                   // Orc Wall
};

}  // namespace

int icon_for_unit(int unit) {
  return unit >= 0 && unit < icon_unit_count() ? kIcons[unit] : -1;
}

int icon_unit_count() { return int(sizeof(kIcons) / sizeof(kIcons[0])); }

}  // namespace w2r
}  // namespace pf
