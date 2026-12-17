#include "location_edit.h"

#include <algorithm>
#include <cmath>

namespace pfe::triggers {

namespace {
constexpr size_t kNameBytes = 64;
int area(const Location& l) { return (l.right - l.left) * (l.bottom - l.top); }

// How far (dx, dy) can go before one of them meets the map's edge.
void limit(const std::vector<Location>& all, int& dx, int& dy, LocationRoom room) {
    for (const Location& l : all) {
        dx = std::max(std::min(dx, room.w - l.right), -l.left);
        dy = std::max(std::min(dy, room.h - l.bottom), -l.top);
    }
}
void shift(Location& l, int dx, int dy) { l.left += dx, l.right += dx, l.top += dy, l.bottom += dy; }
}  // namespace

int locationAt(const Document& d, int tx, int ty) {
    const Location* best = nullptr;
    for (const Location& l : d.locations)
        if (tx >= l.left && tx < l.right && ty >= l.top && ty < l.bottom && (!best || area(l) < area(*best))) best = &l;
    return best ? best->id : 0;
}

LocationGrip gripAt(const Location& l, double x, double y, double reach) {
    if (x < l.left - reach || x > l.right + reach || y < l.top - reach || y > l.bottom + reach) return LocationGrip::None;
    const double dl = std::abs(x - l.left), dr = std::abs(x - l.right), dt = std::abs(y - l.top), db = std::abs(y - l.bottom);
    // (inside, no more than a quarter of it: the middle of a small one, or one seen from far, still moves it)
    const double rx = x > l.left && x < l.right ? std::min(reach, (l.right - l.left) / 4.0) : reach;
    const double ry = y > l.top && y < l.bottom ? std::min(reach, (l.bottom - l.top) / 4.0) : reach;
    const bool left = dl <= rx && dl <= dr, right = !left && dr <= rx, top = dt <= ry && dt <= db, bottom = !top && db <= ry;
    if (top) return left ? LocationGrip::TopLeft : right ? LocationGrip::TopRight : LocationGrip::Top;
    if (bottom) return left ? LocationGrip::BottomLeft : right ? LocationGrip::BottomRight : LocationGrip::Bottom;
    return left ? LocationGrip::Left : right ? LocationGrip::Right : LocationGrip::None;
}

Location resized(Location l, LocationGrip g, int ex, int ey, LocationRoom room) {
    using G = LocationGrip;
    if (g == G::Left || g == G::TopLeft || g == G::BottomLeft) l.left = std::clamp(ex, 0, l.right - 1);
    if (g == G::Right || g == G::TopRight || g == G::BottomRight) l.right = std::clamp(ex, l.left + 1, std::max(l.left + 1, room.w));
    if (g == G::Top || g == G::TopLeft || g == G::TopRight) l.top = std::clamp(ey, 0, l.bottom - 1);
    if (g == G::Bottom || g == G::BottomLeft || g == G::BottomRight) l.bottom = std::clamp(ey, l.top + 1, std::max(l.top + 1, room.h));
    return l;
}

bool moveLocations(Document& d, const std::set<int>& ids, int dx, int dy, LocationRoom room) {
    std::vector<Location> moved;
    for (const Location& l : d.locations)
        if (ids.count(l.id)) moved.push_back(l);
    limit(moved, dx, dy, room);
    if (moved.empty() || (!dx && !dy)) return false;
    for (Location& l : d.locations)
        if (ids.count(l.id)) shift(l, dx, dy);
    return true;
}

std::set<int> locationsIn(const Document& d, int x0, int y0, int x1, int y1) {
    std::set<int> out;
    for (const Location& l : d.locations)
        if (l.left <= x1 && l.right > x0 && l.top <= y1 && l.bottom > y0) out.insert(l.id);
    return out;
}

std::string copyName(const Document& d, const std::string& name) {
    for (int n = 1;; ++n) {
        const std::string tail = n == 1 ? " copy" : " copy " + std::to_string(n);
        std::string base = name;
        if (base.size() + tail.size() > kNameBytes) {
            size_t end = kNameBytes - tail.size();
            while (end && (static_cast<unsigned char>(base[end]) & 0xC0) == 0x80) --end;  // (no half of a letter)
            base.resize(end);
        }
        base += tail;
        if (std::none_of(d.locations.begin(), d.locations.end(), [&](const Location& l) { return l.name == base; })) return base;
    }
}

std::set<int> addCopies(Document& d, const std::vector<Location>& from, int dx, int dy, LocationRoom room) {
    std::set<int> out;
    std::vector<Location> copies = from;
    // (from a bigger map: no more than this one has)
    for (Location& l : copies) {
        const int w = std::min(l.right - l.left, room.w), h = std::min(l.bottom - l.top, room.h);
        l.left = std::clamp(l.left, 0, room.w - w), l.top = std::clamp(l.top, 0, room.h - h);
        l.right = l.left + w, l.bottom = l.top + h;
    }
    limit(copies, dx, dy, room);
    Document next = d;
    for (Location& l : copies) {
        l.id = freeLocation(next);
        if (!l.id) return {};
        l.name = copyName(next, l.name);
        shift(l, dx, dy);
        next.locations.push_back(l);
        out.insert(l.id);
    }
    d = std::move(next);
    return out;
}

std::set<int> deleteLocations(Document& d, const std::set<int>& ids) {
    std::set<int> kept;
    for (int id : ids)
        if (d.location(id) && !usesOf(d, NameKind::Location, std::to_string(id)).empty()) kept.insert(id);
    d.locations.erase(std::remove_if(d.locations.begin(), d.locations.end(), [&](const Location& l) { return ids.count(l.id) && !kept.count(l.id); }),
                      d.locations.end());
    return kept;
}

}  // namespace pfe::triggers
