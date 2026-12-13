#include "edit_watch.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <tuple>

namespace pfe {

Ground groundOfTerrain(int terrain) {
    switch (terrain) {
    case PF_TERRAIN_WATER_DARK:
    case PF_TERRAIN_WATER_LIGHT: return Ground::Water;
    case PF_TERRAIN_COAST_DARK:
    case PF_TERRAIN_COAST_LIGHT: return Ground::Coast;
    case PF_TERRAIN_GROUND_LIGHT:
    case PF_TERRAIN_GROUND_DARK: return Ground::Land;
    case PF_TERRAIN_FOREST: return Ground::Forest;
    case PF_TERRAIN_MOUNTAIN: return Ground::Rock;
    case PF_TERRAIN_WALL_HUMAN:
    case PF_TERRAIN_WALL_ORC: return Ground::Wall;
    default: return Ground::None;
    }
}

void MapCopy::take(const pf_map* map) {
    width = map ? pf_map_width(map) : 0, height = map ? pf_map_height(map) : 0;
    const uint16_t* t = map ? pf_map_tiles(map) : nullptr;
    tiles.assign(t, t ? t + size_t(width) * size_t(height) : t);
    const int n = map ? pf_map_unit_count(map) : 0;
    units.resize(size_t(std::max(n, 0)));
    for (int i = 0; i < n; ++i) pf_map_unit(map, i, &units[size_t(i)]);
}

namespace {

constexpr size_t kGrounds = size_t(Ground::Wall) + 1;

auto key(const pf_unit& u) { return std::make_tuple(u.type, u.owner, u.x, u.y, u.value); }

// Takes the pairs `same` says are one unit out of both lists.
template <class Same>
void pairOff(std::vector<pf_unit>& added, std::vector<pf_unit>& gone, Same same) {
    for (auto a = added.begin(); a != added.end();) {
        const auto g = std::find_if(gone.begin(), gone.end(), [&](const pf_unit& u) { return same(*a, u); });
        if (g == gone.end()) {
            ++a;
            continue;
        }
        gone.erase(g), a = added.erase(a);
    }
}

}  // namespace

EditChanges compareMaps(const MapCopy& before, const MapCopy& after) {
    EditChanges out;
    if (before.width != after.width || before.height != after.height || before.tiles.size() != after.tiles.size()) return out;

    // Terrain: the gained ground of each changed tile, and the whole new tiles that say what was painted.
    std::array<int, kGrounds> gained{}, whole{}, drawn{};
    for (size_t i = 0; i < after.tiles.size(); ++i) {
        if (after.tiles[i] == before.tiles[i]) continue;
        uint8_t now[4], was[4];
        pf_tile_quadrants(after.tiles[i], now);
        pf_tile_quadrants(before.tiles[i], was);
        std::array<int, kGrounds> mine{};
        for (uint8_t t : now)
            if (std::find(std::begin(was), std::end(was), t) == std::end(was)) ++mine[size_t(groundOfTerrain(t))];
        mine[0] = 0;
        Ground g = Ground(std::max_element(mine.begin(), mine.end()) - mine.begin());
        if (g == Ground::None) g = groundOfTerrain(pf_tile_dominant_terrain(after.tiles[i]));
        else ++gained[size_t(g)];
        ++drawn[size_t(g)];
        if (now[0] == now[1] && now[0] == now[2] && now[0] == now[3] && std::find(std::begin(was), std::end(was), now[0]) == std::end(was))
            ++whole[size_t(groundOfTerrain(now[0]))];
        EditChanges::Tile t;
        t.x = int(i % size_t(after.width)), t.y = int(i / size_t(after.width)), t.tile = after.tiles[i], t.ground = g;
        out.tiles.push_back(t);
    }
    for (auto* count : {&whole, &gained, &drawn}) {
        (*count)[0] = 0;
        const auto top = std::max_element(count->begin(), count->end());
        if (*top > 0) {
            out.ground = Ground(top - count->begin());
            break;
        }
    }

    // Units: what is in one list and not the other (as multisets), then the pairs that are one unit.
    std::vector<pf_unit> was = before.units, now = after.units;
    auto less = [](const pf_unit& a, const pf_unit& b) { return key(a) < key(b); };
    std::sort(was.begin(), was.end(), less), std::sort(now.begin(), now.end(), less);
    std::set_difference(now.begin(), now.end(), was.begin(), was.end(), std::back_inserter(out.placed), less);
    std::set_difference(was.begin(), was.end(), now.begin(), now.end(), std::back_inserter(out.removed), less);
    // At the same place first (a new owner, a converted race, a value), then a move (the same type and owner).
    pairOff(out.placed, out.removed, [](const pf_unit& a, const pf_unit& b) { return a.x == b.x && a.y == b.y; });
    pairOff(out.placed, out.removed, [](const pf_unit& a, const pf_unit& b) { return a.type == b.type && a.owner == b.owner; });
    return out;
}

EditChanges EditWatch::look(const void* owner, const pf_map* map, int revision, int loadMark) {
    if (!map) {
        armed_ = false;
        return {};
    }
    const bool fresh = !armed_ || owner != owner_ || loadMark != loadMark_ || pf_map_width(map) != copy_.width ||
                       pf_map_height(map) != copy_.height;
    if (!fresh && revision == revision_) return {};
    MapCopy now;
    now.take(map);
    EditChanges out;
    if (!fresh) out = compareMaps(copy_, now);
    copy_ = std::move(now);
    armed_ = true, owner_ = owner, revision_ = revision, loadMark_ = loadMark;
    return out;
}

}  // namespace pfe
