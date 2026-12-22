#pragma once
// File > Surprise map: a whole map from one number, ready to play. The generator's dialog has a dozen settings, and
// most rolls of them are not a fair map; this rolls the settings itself and keeps only a map that passes: a start for
// each player, gold near each, no finding of Check map, and a way on foot from
// each start to each other. Window-free, so what
// it promises is tested (src/Tests/test_surprise.cpp).

#include <cstdint>
#include <string>

#include "pudforge/pudforge.h"

namespace pfe {

struct SurpriseMap {
    pf_map* map = nullptr;  // the caller's (pf_map_free); null: no roll passed, which no seed in the tests gives
    std::string name;       // "Frozen Ford": its description and its tab
    int players = 0;
};
SurpriseMap surpriseMap(uint32_t seed);

}  // namespace pfe
