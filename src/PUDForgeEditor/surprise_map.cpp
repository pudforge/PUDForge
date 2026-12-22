#include "surprise_map.h"

#include <algorithm>
#include <iterator>

#include "map_overview.h"
#include "pathing.h"

namespace pfe {

namespace {

// Small, the same on every system (std's distributions are not), so a seed is one map everywhere.
struct Roll {
    uint32_t s;
    uint32_t next() {
        s += 0x9E3779B9u;
        uint32_t z = s;
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        return z ^ (z >> 16);
    }
    int between(int least, int most) { return least + int(next() % uint32_t(most - least + 1)); }
};

// What each tileset's land is like, and what the place is.
const char* const kLike[4][6] = {{"Green", "Mossy", "Quiet", "Elder", "Misty", "Sunlit"},
                                 {"Frozen", "White", "Bitter", "Silent", "Pale", "Winter"},
                                 {"Burning", "Broken", "Ashen", "Rusted", "Barren", "Scorched"},
                                 {"Sunken", "Murky", "Crooked", "Drowned", "Rotting", "Gloomy"}};
const char* const kPlaces[] = {"Ford", "Pass", "Hollow", "Crossing", "Marches", "Reach", "Vale", "Crown", "Divide", "Shores"};

pf_map* attempt(Roll& r, int size, int tileset, int players, int mirrors) {
    const uint32_t seed = r.next();
    // The dialog's three octaves and weights: the land, its coast, its detail.
    const pf_noise_layer layers[] = {{float(r.between(18, 45)) / 1000.0f, seed, 1.0f},
                                     {float(r.between(60, 120)) / 1000.0f, seed * 2654435761u, 0.30f},
                                     {float(r.between(140, 260)) / 1000.0f, seed * 40503u + 7u, 0.10f}};
    pf_generate_params p{};
    p.width = p.height = size;
    p.tileset = tileset;
    p.water = float(r.between(8, 32)) / 100.0f;
    p.coast = float(r.between(6, 14)) / 100.0f;
    p.forest = float(r.between(18, 38)) / 100.0f;
    p.rock = float(r.between(3, 14)) / 100.0f;
    p.detail_seed = seed ^ 0x5bd1u;
    p.detail_scale = 0.10f;
    p.clearings = players;
    p.clearing_radius = r.between(7, 9);
    p.mirrors = mirrors;
    pf_status st = PF_OK;
    pf_map* map = pf_map_generate(&p, layers, 3, &st);
    if (!map) return nullptr;
    // More mines than players: somewhere to expand to.
    pf_map_place_gold_mines(map, players + (size >= 96 ? players : 0), mirrors);
    for (int s = 0; s < 8; ++s) pf_map_set_owner(map, s, s < players ? PF_OWNER_HUMAN : PF_OWNER_NOBODY);
    pf_map_place_start_locations(map, mirrors);
    return map;
}

bool fair(const pf_map* map, int players) {
    const MapOverview o = mapOverview(map);
    if (!o.ready() || o.errors || o.warnings || o.startsPlaced != players) return false;
    // On foot from each start to each other from the first minute (pf_map_start_landmasses counts a forest as ground: a
    // base behind one waits for its peasants to cut a way out), and not next door.
    for (const Route& w : rushRoutes(groundMap(map), startPoints(map)))
        if (!w.reachable || w.steps < pf_map_width(map) / 3) return false;
    int64_t least = INT64_MAX, most = 0;
    for (const OverviewPlayer& p : o.players)
        if (p.needsStart) least = std::min(least, p.goldInReach), most = std::max(most, p.goldInReach);
    return least * 2 >= most;
}

}  // namespace

SurpriseMap surpriseMap(uint32_t seed) {
    Roll r{seed};
    SurpriseMap out;
    // The tileset, the size and the shape are rolled once: the tries after a map that is not fair change only the land,
    // or the kinds that pass most easily would be most of the maps.
    static const int kSizes[] = {64, 64, 96, 96, 128};
    const int size = kSizes[r.between(0, 4)], tileset = r.between(PF_TILESET_FOREST, PF_TILESET_SWAMP);
    const int players = size == 64 ? 2 : r.between(0, 2) ? 4 : 2;
    static const int kTwo[] = {PF_MIRROR_LEFT_RIGHT, PF_MIRROR_TOP_BOTTOM, PF_MIRROR_DIAG_NW_SE, PF_MIRROR_DIAG_SW_NE};
    const int mirrors = players == 4 ? PF_MIRROR_LEFT_RIGHT | PF_MIRROR_TOP_BOTTOM : kTwo[r.between(0, 3)];
    const std::string name = std::string(kLike[tileset & 3][r.between(0, 5)]) + " " + kPlaces[r.between(0, int(std::size(kPlaces)) - 1)];
    for (int i = 0; i < 200; ++i) {
        pf_map* map = attempt(r, size, tileset, players, mirrors);
        if (!map) continue;
        if (fair(map, players)) {
            pf_map_set_description(map, name.c_str());
            out.map = map, out.name = name, out.players = players;
            return out;
        }
        pf_map_free(map);
    }
    return out;
}

}  // namespace pfe
