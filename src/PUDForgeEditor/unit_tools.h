#pragma once
// The units' small tools that a window only asks: the stack under a tile and which unit a second click picks
// (StarDraft's OBJ-23), the arrow keys' nudge with its undo step for a burst (OBJ-25), the Units list's rows and its
// search (OBJ-34, units_list.inc), Copy Position's text (VIEW-78) and the zone round a gold mine where a town hall may
// not stand (OBJ-81). Window-free, so the rules are tested (src/Tests/test_unit_tools.cpp).

#include <cstdint>
#include <string>
#include <vector>

#include "Editor.hpp"

namespace pfe {

// The units that cover a tile, the one a click picks first: the smallest footprint (a flier over a hall, a peasant at
// a mine's door), then the one placed last, which is the one drawn on top.
std::vector<int> unitsAt(const pf_map* map, int x, int y);

// The unit after `current` in the stack at (x, y), round to the first; -1 when the stack holds fewer than two units or
// not `current`.
int nextInStack(const pf_map* map, int x, int y, int current);

// The arrow keys move the selected units by (dx, dy) tiles, all or none (the move's refusal rule: last_refusal says
// why). The presses of a burst (each within kNudgeBurstMs of the one before, with no other edit between) are one undo
// step. `nowMs`: the press's time.
constexpr uint64_t kNudgeBurstMs = 1000;
class Nudger {
public:
    bool nudge(pfwin::Editor& e, int dx, int dy, uint64_t nowMs);

private:
    const pfwin::Editor* editor_ = nullptr;
    int revision_ = -1;
    uint64_t last_ = 0;
};

// The Units list: the map's units in its order, those whose type and owner have every word of `search` (the words
// are split at spaces; the case does not count). Type and owner are named as the list shows them.
std::string unitsListOwner(int owner);
std::vector<int> unitsListRows(const pf_map* map, const std::string& search);

// Copy Position: "x, y" in tiles, a line for each selected unit in the map's order; with none selected, the tile
// (hx, hy) (the unit's place when one stands there). Empty: nothing to copy.
std::string copyPositionText(const pfwin::Editor& e, int hx, int hy);

// Where a town hall may not stand: each gold mine's box grown by the clearance a hall keeps from it.
std::vector<pfwin::TileRect> mineZones(const pf_map* map);

}  // namespace pfe
