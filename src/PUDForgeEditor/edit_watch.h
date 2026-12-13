#pragma once
// What the last edit changed, for Immersive mode's feedback: the tiles painted (with the kind of ground each gained)
// and the units placed and removed. Found by comparing the map with a copy taken the frame before, not by hooking each
// edit, so every way of editing (a brush, a fill, a paste, a dialog) is heard alike and none can be missed. Window-free,
// so the rules are tested (src/Tests/test_immersive.cpp); the program turns the answer into sounds and particles.

#include <cstdint>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfe {

// What a terrain sounds like underfoot: the ten terrain classes in six kinds.
enum class Ground { None, Water, Coast, Land, Forest, Rock, Wall };
Ground groundOfTerrain(int terrain);

// The parts of a map an edit is heard in.
struct MapCopy {
    int width = 0, height = 0;
    std::vector<uint16_t> tiles;
    std::vector<pf_unit> units;
    void take(const pf_map* map);
};

struct EditChanges {
    struct Tile {
        int x = 0, y = 0;
        uint16_t tile = 0;  // the tile now
        Ground ground = Ground::None;  // what it gained (grass painted on dirt: Land; a tile drawn again: its own)
    };
    std::vector<Tile> tiles;
    // What the edit painted: the ground most of its whole new tiles are, else most of what the tiles gained. A grass
    // stroke on water is Land, not the Coast of the shore round it.
    Ground ground = Ground::None;
    // Units that came and went. A unit that only moved, changed owner or was set active is neither: a pair of the
    // same type and owner (or at the same place) counts as the one unit.
    std::vector<pf_unit> placed, removed;
    bool empty() const { return tiles.empty() && placed.empty() && removed.empty(); }
};

// The edit from `before` to `after`; nothing for two maps of different sizes (a resize is not painting).
EditChanges compareMaps(const MapCopy& before, const MapCopy& after);

// The copy of the last frame, kept between frames.
class EditWatch {
public:
    // The map as `owner` (its document) has it now. `revision` changes with each edit, `loadMark` each time the map is
    // read anew (open, undo, redo, a step in the history); another owner, another load mark or another size only take
    // a new copy and report nothing, so an undo is not heard as a burst of painting.
    EditChanges look(const void* owner, const pf_map* map, int revision, int loadMark);
    // The next look only takes a copy.
    void forget() { armed_ = false; }

private:
    bool armed_ = false;
    const void* owner_ = nullptr;
    int revision_ = 0, loadMark_ = 0;
    MapCopy copy_;
};

}  // namespace pfe
