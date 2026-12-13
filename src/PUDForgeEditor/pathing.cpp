#include "pathing.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace pfe {

namespace {

// The unit whose feet decide the ground: a footman (a grunt stands where it stands).
int walkerType() {
    static const int type = [] {
        for (int t = 0; t < PF_UNIT_COUNT; ++t)
            if (const char* n = pf_unit_name(t); n && std::strcmp(n, "Footman") == 0) return t;
        return 0;
    }();
    return type;
}

// What stays where it is: a unit walks round it rather than waiting for it to move.
bool blocksWalking(int type) {
    return pf_unit_in_group(type, PF_GROUP_BUILDINGS) || pf_unit_in_group(type, PF_GROUP_RESOURCES);
}

constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
constexpr int kDy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

// A step from (x, y) in direction d: a diagonal needs one of the two straight tiles beside it free, or the unit would
// squeeze between two corners.
bool canStep(const GroundMap& g, int x, int y, int d) {
    const int nx = x + kDx[d], ny = y + kDy[d];
    if (!g.walkable(nx, ny)) return false;
    if (d < 4) return true;
    return g.walkable(nx, y) || g.walkable(x, ny);
}

// Where a walk from or to (x, y) begins: the tile, or when something stands on it (a town hall on its start
// location) the nearest walkable tiles round it, up to four tiles out.
std::vector<int> seeds(const GroundMap& g, int x, int y) {
    std::vector<int> out;
    if (g.walkable(x, y)) return {y * g.width + x};
    for (int r = 1; r <= 4 && out.empty(); ++r)
        for (int yy = y - r; yy <= y + r; ++yy)
            for (int xx = x - r; xx <= x + r; ++xx)
                if ((std::abs(xx - x) == r || std::abs(yy - y) == r) && g.walkable(xx, yy)) out.push_back(yy * g.width + xx);
    return out;
}

}  // namespace

GroundMap groundMap(const pf_map* map) {
    GroundMap g;
    if (!map) return g;
    g.width = pf_map_width(map), g.height = pf_map_height(map);
    const size_t n = size_t(g.width) * size_t(g.height);
    g.walk.assign(n, 0);
    g.island.assign(n, 0);
    const int walker = walkerType();
    for (int y = 0; y < g.height; ++y)
        for (int x = 0; x < g.width; ++x)
            g.walk[size_t(y) * size_t(g.width) + size_t(x)] = pf_map_placement_check(map, x, y, walker) == PF_PLACE_OK;
    for (int i = 0, count = pf_map_unit_count(map); i < count; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK || !blocksWalking(u.type)) continue;
        int fw = 1, fh = 1;
        pf_map_unit_footprint(map, u.type, &fw, &fh);
        for (int y = u.y; y < u.y + fh && y < g.height; ++y)
            for (int x = u.x; x < u.x + fw && x < g.width; ++x) g.walk[size_t(y) * size_t(g.width) + size_t(x)] = 0;
    }
    // The islands: what one walk can reach, by the same steps a route takes.
    std::vector<int> queue;
    for (int start = 0; start < int(n); ++start) {
        if (!g.walk[size_t(start)] || g.island[size_t(start)]) continue;
        const int id = ++g.islands;
        queue.assign(1, start);
        g.island[size_t(start)] = id;
        for (size_t q = 0; q < queue.size(); ++q) {
            const int x = queue[q] % g.width, y = queue[q] / g.width;
            for (int d = 0; d < 8; ++d) {
                if (!canStep(g, x, y, d)) continue;
                const int k = (y + kDy[d]) * g.width + x + kDx[d];
                if (g.island[size_t(k)]) continue;
                g.island[size_t(k)] = id;
                queue.push_back(k);
            }
        }
    }
    return g;
}

std::vector<StartPoint> startPoints(const pf_map* map) {
    std::vector<StartPoint> out;
    if (!map) return out;
    for (int i = 0, count = pf_map_unit_count(map); i < count; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK || !pf_unit_in_group(u.type, PF_GROUP_START_LOCATIONS)) continue;
        if (std::any_of(out.begin(), out.end(), [&](const StartPoint& s) { return s.player == u.owner; })) continue;
        out.push_back({u.owner, u.x, u.y});
    }
    std::sort(out.begin(), out.end(), [](const StartPoint& a, const StartPoint& b) { return a.player < b.player; });
    return out;
}

Route groundRoute(const GroundMap& g, int x0, int y0, int x1, int y1) {
    Route r;
    const std::vector<int> from = seeds(g, x0, y0), to = seeds(g, x1, y1);
    if (from.empty() || to.empty()) return r;
    const size_t n = size_t(g.width) * size_t(g.height);
    std::vector<uint8_t> goal(n, 0);
    for (int k : to) goal[size_t(k)] = 1;
    std::vector<int> parent(n, -2);  // -2: not reached; -1: a seed
    std::vector<int> queue;
    for (int k : from) parent[size_t(k)] = -1, queue.push_back(k);
    int found = -1;
    for (size_t q = 0; q < queue.size() && found < 0; ++q) {
        const int k = queue[q];
        if (goal[size_t(k)]) {
            found = k;
            break;
        }
        const int x = k % g.width, y = k / g.width;
        for (int d = 0; d < 8; ++d) {
            if (!canStep(g, x, y, d)) continue;
            const int nk = (y + kDy[d]) * g.width + x + kDx[d];
            if (parent[size_t(nk)] != -2) continue;
            parent[size_t(nk)] = k;
            queue.push_back(nk);
        }
    }
    if (found < 0) return r;
    for (int k = found; k >= 0; k = parent[size_t(k)]) r.path.push_back({k % g.width, k / g.width});
    std::reverse(r.path.begin(), r.path.end());
    r.reachable = true;
    r.steps = int(r.path.size()) - 1;
    return r;
}

std::vector<Route> rushRoutes(const GroundMap& ground, const std::vector<StartPoint>& starts) {
    std::vector<Route> out;
    for (size_t a = 0; a < starts.size(); ++a)
        for (size_t b = a + 1; b < starts.size(); ++b) {
            Route r = groundRoute(ground, starts[a].x, starts[a].y, starts[b].x, starts[b].y);
            r.from = int(a), r.to = int(b);
            out.push_back(std::move(r));
        }
    return out;
}

// A footman's walk is 32 pixels in 16 game cycles, straight or diagonal (Wargus's animation of it, which is timed
// against the game), and the game runs 30 cycles a second at Normal speed. An estimate: the game's own pathing finds
// other ways round units in the way.
double walkSeconds(int steps) { return steps * 16.0 / 30.0; }

}  // namespace pfe
