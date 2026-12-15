#pragma once
// The pictures of unit types, out of the game's own artwork: the command-button portrait where the game has one, the
// unit's sprite where it has not (fourteen types: the critters, the start locations, the runtime leftovers). Kept per
// type, owner and tileset, because a palette repaints a hundred and ten of them and decoding a .grp is the slow part.
//
// Shared by the units palette, the inspector and anything else that shows a unit by its type (the map's placement
// ghost can ask for the sprite). With the Remastered artwork on, the command icons are its own, cut at twice or three
// times the game's size (hd_art.h); a unit it has no icon for keeps the game's.

#include <memory>
#include <string>
#include <vector>

#include "canvas.h"
#include "pudforge/pudforge.h"

namespace pfapp {

struct UnitIcon {
    std::shared_ptr<ui::draw::Bitmap> bitmap;  // null: the game has no picture of it
    // A portrait is cropped to a square and fills its box; a sprite keeps its margin, since a cropped sprite loses
    // its silhouette.
    bool portrait = false;
    // Painted rather than pixelled (the Remastered artwork): filtered however it is scaled.
    bool smooth = false;
};

// The palette's picture of a type for an owner on a tileset (-1: the active map's, else forest). The sprite throughout
// when View/UnitArt is 1.
UnitIcon unitIcon(int type, int owner, int tileset = -1);
// The unit's own sprite, frame 0 (facing south, or a finished building), on the sprite's whole canvas. Null: none.
std::shared_ptr<ui::draw::Bitmap> unitSprite(int type, int owner, int tileset = -1);
// The same in the Remastered artwork, the tileset's own where it has one, cut for the tile size the cache was; null
// when the artwork is off or has nothing for the unit. `tilePx`: that size, which the caller scales by.
std::shared_ptr<ui::draw::Bitmap> unitSpriteHd(int type, int owner, int tileset, int* tilePx);
// Draws unitIcon in `box`; the unit's initials when there is no artwork, so cells can still be told apart.
void drawUnitIcon(ui::draw::Canvas& c, ui::draw::Rect box, int type, int owner, int tileset = -1);
// Throws the pictures away (the game folder changed).
void forgetUnitIcons();

// ---- what the unit panels and the Units menu share (units_commands.cpp)

// The player slots the game supports (the eight players and neutral), in the order a list shows them.
const std::vector<int>& playerSlots();
// "Player 1 (Red)", and with a map, its race inside the brackets: "Player 1 (Red, Human)".
std::wstring playerLabel(int slot, const pf_map* map = nullptr);
// Every type a palette lists, `lead`'s race first ('o' or 'h'; 0: human), each race by kind, then the neutral units,
// then the start locations. The quick pick walks the same order.
std::vector<int> unitsInPaletteOrder(char lead, bool withUnused);
// The palette heading a type sits under: "HUMAN LAND UNITS", "NEUTRAL", "MARKERS".
std::wstring unitGroupHeading(int type);
// The Units palette's search text, so the Space pie offers what the palette shows; and whether a type's name has it.
std::wstring& unitPaletteSearch();
bool unitMatchesSearch(int type, const std::wstring& query);
// The owner a placed unit of `type` really gets: scenery is always neutral, whoever is chosen.
int paletteOwner(int type, int placingOwner);

// The player menus, as the Win32 client's: every slot the game supports (the eight and Neutral), named by the core
// ("Player 1 (Red)"). Give: what the number keys do (an armed paste, the next unit, or the selection is for `owner`).
// Select: that player's units, said in the status bar.
void giveToPlayer(int owner);
void selectByPlayer(int owner);
std::string playerMenuLabel(int owner);

}  // namespace pfapp
