#include "unit_tools.h"

#include <algorithm>
#include <cctype>

namespace pfe {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

std::vector<int> unitsAt(const pf_map* map, int x, int y) {
    std::vector<std::pair<int, int>> hit;  // (area, index)
    if (!map) return {};
    for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK) continue;
        int w = 1, h = 1;
        pf_map_unit_footprint(map, u.type, &w, &h);
        if (x >= u.x && x < u.x + w && y >= u.y && y < u.y + h) hit.push_back({w * h, i});
    }
    std::sort(hit.begin(), hit.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second > b.second; });
    std::vector<int> out;
    for (const auto& h : hit) out.push_back(h.second);
    return out;
}

int nextInStack(const pf_map* map, int x, int y, int current) {
    const std::vector<int> stack = unitsAt(map, x, y);
    if (stack.size() < 2) return -1;
    const auto it = std::find(stack.begin(), stack.end(), current);
    if (it == stack.end()) return -1;
    return std::next(it) == stack.end() ? stack.front() : *std::next(it);
}

bool Nudger::nudge(pfwin::Editor& e, int dx, int dy, uint64_t nowMs) {
    if (!e.HasSelection() || (dx == 0 && dy == 0)) return false;
    // One step for the burst: the presses since the last pause, with nothing else edited in between (an undo, a
    // paint or a click lands a revision of its own, and the next press starts a new step).
    const bool burst = editor_ == &e && revision_ == e.revision() && nowMs - last_ < kNudgeBurstMs;
    if (!e.MoveSelectionBy(dx, dy, !burst)) {
        // A refused press keeps the burst going: holding an arrow against a coast is still one gesture.
        if (burst) last_ = nowMs;
        return false;
    }
    editor_ = &e;
    revision_ = e.revision();
    last_ = nowMs;
    return true;
}

std::string unitsListOwner(int owner) {
    const char* n = pf_player_name(owner);
    return n ? std::string(n) : "Player " + std::to_string(owner + 1);
}

std::vector<int> unitsListRows(const pf_map* map, const std::string& search) {
    std::vector<std::string> words;
    std::string word;
    for (char c : search + " ") {
        if (c == ' ') {
            if (!word.empty()) words.push_back(lower(word));
            word.clear();
        } else {
            word.push_back(c);
        }
    }
    std::vector<int> rows;
    if (!map) return rows;
    for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK) continue;
        const char* name = pf_unit_name(u.type);
        const std::string text = lower(std::string(name ? name : "") + " " + unitsListOwner(u.owner));
        if (std::all_of(words.begin(), words.end(), [&](const std::string& w) { return text.find(w) != std::string::npos; })) rows.push_back(i);
    }
    return rows;
}

std::string copyPositionText(const pfwin::Editor& e, int hx, int hy) {
    const pf_map* map = e.map();
    if (!map) return {};
    std::string out;
    auto line = [&](int x, int y) {
        if (!out.empty()) out += "\n";
        out += std::to_string(x) + ", " + std::to_string(y);
    };
    if (e.HasSelection()) {
        for (int i : e.selected()) {
            pf_unit u{};
            if (pf_map_unit(map, i, &u) == PF_OK) line(u.x, u.y);
        }
        return out;
    }
    if (hx < 0 || hy < 0 || hx >= pf_map_width(map) || hy >= pf_map_height(map)) return {};
    const int under = pf_map_unit_at(map, hx, hy);
    pf_unit u{};
    if (under >= 0 && pf_map_unit(map, under, &u) == PF_OK) line(u.x, u.y);
    else line(hx, hy);
    return out;
}

std::vector<pfwin::TileRect> mineZones(const pf_map* map) {
    std::vector<pfwin::TileRect> out;
    if (!map) return out;
    const int clear = pf_mine_clearance_tiles();
    const int mw = pf_map_width(map), mh = pf_map_height(map);
    for (int i = 0, n = pf_map_unit_count(map); i < n; ++i) {
        pf_unit u{};
        if (pf_map_unit(map, i, &u) != PF_OK || !((pf_unit_flags(u.type) >> 22) & 1)) continue;
        int w = 1, h = 1;
        pf_map_unit_footprint(map, u.type, &w, &h);
        const int x0 = std::max(0, u.x - clear), y0 = std::max(0, u.y - clear);
        const int x1 = std::min(mw, u.x + w + clear), y1 = std::min(mh, u.y + h + clear);
        if (x1 > x0 && y1 > y0) out.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    return out;
}

}  // namespace pfe
