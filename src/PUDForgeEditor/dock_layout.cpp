#include "dock_layout.h"

#include <algorithm>
#include <set>
#include <sstream>

namespace pfe {

DockLayout DockLayout::defaults() {
    DockLayout d;
    d.left.width = 300;
    d.left.groups = {{{"terrain", "units", "movement", "locations", "customTerrain"}, 0, 0}};
    d.right.width = 280;
    // The minimap's height 0: its shape decides (the window lays it out, SHL-7) until a splitter is dragged.
    d.right.groups = {{{"minimap"}, 0, 0}, {{"inspector", "unitsList", "history", "log"}, 0, 0}};
    return d;
}

bool DockLayout::find(const std::string& panel, DockSide& side, int& group, int& tab) const {
    for (DockSide s : {DockSide::Left, DockSide::Right}) {
        const DockColumn& c = column(s);
        for (size_t g = 0; g < c.groups.size(); ++g) {
            const auto& p = c.groups[g].panels;
            if (auto it = std::find(p.begin(), p.end(), panel); it != p.end()) {
                side = s, group = int(g), tab = int(it - p.begin());
                return true;
            }
        }
    }
    return false;
}

bool DockLayout::isFloating(const std::string& panel) const {
    return std::any_of(floating.begin(), floating.end(), [&](const FloatingPanel& f) { return f.panel == panel; });
}

bool DockLayout::isHidden(const std::string& panel) const { return std::find(hidden.begin(), hidden.end(), panel) != hidden.end(); }

bool DockLayout::remove(const std::string& panel) {
    bool was = false;
    for (DockSide s : {DockSide::Left, DockSide::Right}) {
        auto& gs = column(s).groups;
        for (size_t g = 0; g < gs.size();) {
            auto& p = gs[g].panels;
            if (auto it = std::find(p.begin(), p.end(), panel); it != p.end()) {
                const int at = int(it - p.begin());
                p.erase(it);
                was = true;
                if (gs[g].selected > at || gs[g].selected >= int(p.size())) gs[g].selected = std::max(0, gs[g].selected - 1);
            }
            if (p.empty()) gs.erase(gs.begin() + std::ptrdiff_t(g));
            else ++g;
        }
    }
    const size_t before = floating.size();
    floating.erase(std::remove_if(floating.begin(), floating.end(), [&](const FloatingPanel& f) { return f.panel == panel; }), floating.end());
    was = was || floating.size() != before;
    hidden.erase(std::remove(hidden.begin(), hidden.end(), panel), hidden.end());
    return was;
}

void DockLayout::move(const std::string& panel, const DockTarget& t, int x, int y) {
    if (t.kind == DockTarget::Kind::None) return;
    DockSide fromSide = DockSide::Right;
    int fromGroup = -1, fromTab = -1;
    const bool docked = find(panel, fromSide, fromGroup, fromTab);
    // A drop onto its own lone group, or above or below it, changes nothing; and the group indexes of the target are
    // the layout's before the panel leaves, so they move up when its group goes.
    DockTarget to = t;
    if (docked && (to.kind == DockTarget::Kind::Tab || to.kind == DockTarget::Kind::Above || to.kind == DockTarget::Kind::Below) &&
        to.side == fromSide) {
        const DockGroup& g = column(fromSide).groups[size_t(fromGroup)];
        if (g.panels.size() == 1 && to.group == fromGroup) return;
        if (to.kind == DockTarget::Kind::Tab && to.group == fromGroup && to.index > fromTab) --to.index;
        if (g.panels.size() == 1 && to.group > fromGroup) --to.group;
    }
    FloatingPanel was;
    for (const FloatingPanel& f : floating)
        if (f.panel == panel) was = f;
    remove(panel);
    if (to.kind == DockTarget::Kind::Float) {
        FloatingPanel f = was.panel.empty() ? FloatingPanel{} : was;
        f.panel = panel, f.x = x, f.y = y;
        if (docked) f.home = fromSide;
        floating.push_back(f);
        return;
    }
    auto& gs = column(to.side).groups;
    if (to.kind == DockTarget::Kind::Tab && to.group >= 0 && to.group < int(gs.size())) {
        auto& p = gs[size_t(to.group)].panels;
        const int at = to.index < 0 || to.index > int(p.size()) ? int(p.size()) : to.index;
        p.insert(p.begin() + at, panel);
        gs[size_t(to.group)].selected = at;
        return;
    }
    int at = int(gs.size());
    if (to.kind == DockTarget::Kind::Above) at = std::clamp(to.group, 0, int(gs.size()));
    if (to.kind == DockTarget::Kind::Below) at = std::clamp(to.group + 1, 0, int(gs.size()));
    gs.insert(gs.begin() + at, DockGroup{{panel}, 0, 0});
}

void DockLayout::show(const std::string& panel) {
    if (isDocked(panel) || isFloating(panel)) {
        select(panel);
        return;
    }
    hidden.erase(std::remove(hidden.begin(), hidden.end(), panel), hidden.end());
    DockColumn& c = right.groups.empty() && !left.groups.empty() ? left : right;
    if (c.groups.empty()) c.groups.push_back({{panel}, 0, 0});
    else {
        c.groups.back().panels.push_back(panel);
        c.groups.back().selected = int(c.groups.back().panels.size()) - 1;
    }
}

void DockLayout::hide(const std::string& panel) {
    remove(panel);
    hidden.push_back(panel);
}

void DockLayout::select(const std::string& panel) {
    DockSide s;
    int g, t;
    if (find(panel, s, g, t)) column(s).groups[size_t(g)].selected = t;
}

void DockLayout::normalize(const std::vector<std::string>& known, DockSide fallback, const std::vector<std::string>& copyable) {
    std::set<std::string> seen;
    auto keep = [&](const std::string& p) {
        const bool ok = isCopy(p) ? std::find(copyable.begin(), copyable.end(), baseOf(p)) != copyable.end()
                                  : std::find(known.begin(), known.end(), p) != known.end();
        if (!ok) return false;
        return seen.insert(p).second;
    };
    for (DockSide s : {DockSide::Left, DockSide::Right}) {
        auto& gs = column(s).groups;
        for (DockGroup& g : gs) {
            std::vector<std::string> ps;
            for (const std::string& p : g.panels)
                if (keep(p)) ps.push_back(p);
            g.panels = std::move(ps);
            g.selected = std::clamp(g.selected, 0, std::max(0, int(g.panels.size()) - 1));
        }
        gs.erase(std::remove_if(gs.begin(), gs.end(), [](const DockGroup& g) { return g.panels.empty(); }), gs.end());
        column(s).width = std::clamp(column(s).width, 120, 900);
    }
    floating.erase(std::remove_if(floating.begin(), floating.end(), [&](const FloatingPanel& f) { return !keep(f.panel); }), floating.end());
    // A closed copy is gone, not hidden.
    hidden.erase(std::remove_if(hidden.begin(), hidden.end(), [&](const std::string& p) { return isCopy(p) || !keep(p); }), hidden.end());
    for (const std::string& p : known)
        if (!seen.count(p)) {
            // The Locations palette goes with the other modes' palettes, where the user has those.
            DockSide side = DockSide::Left;
            int g = 0, t = 0;
            if (p == "locations" && find("movement", side, g, t)) {
                DockGroup& with = column(side).groups[size_t(g)];
                with.panels.insert(with.panels.begin() + t + 1, p);
                if (with.selected > t) ++with.selected;
                continue;
            }
            auto& gs = column(fallback).groups;
            if (gs.empty()) gs.push_back({{p}, 0, 0});
            else gs.back().panels.push_back(p);
        }
}

std::string DockLayout::baseOf(const std::string& panel) { return panel.substr(0, panel.find('#')); }

int DockLayout::copyNumber(const std::string& panel) {
    const size_t at = panel.find('#');
    if (at == std::string::npos) return 1;
    int n = 0;
    for (size_t i = at + 1; i < panel.size(); ++i) {
        if (panel[i] < '0' || panel[i] > '9' || n > 100000) return 1;
        n = n * 10 + (panel[i] - '0');
    }
    return n > 1 ? n : 1;
}

std::vector<std::string> DockLayout::copies() const {
    std::vector<std::string> out;
    auto note = [&](const std::string& p) {
        if (isCopy(p) && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    };
    for (DockSide s : {DockSide::Left, DockSide::Right})
        for (const DockGroup& g : column(s).groups)
            for (const std::string& p : g.panels) note(p);
    for (const FloatingPanel& f : floating) note(f.panel);
    return out;
}

std::string DockLayout::duplicate(const std::string& panel) {
    const std::string base = baseOf(panel);
    int n = 2;
    while (holds(base + "#" + std::to_string(n))) ++n;
    const std::string id = base + "#" + std::to_string(n);
    DockSide s;
    int g, t;
    if (find(panel, s, g, t)) {
        DockGroup& grp = column(s).groups[size_t(g)];
        grp.panels.insert(grp.panels.begin() + t + 1, id);
        grp.selected = t + 1;
        return id;
    }
    for (const FloatingPanel& f : floating)
        if (f.panel == panel) {
            // Its window a little down and right of the original's, so both show.
            FloatingPanel c = f;
            c.panel = id, c.x += 32, c.y += 32, c.collapsed = false;
            floating.push_back(c);
            return id;
        }
    return {};
}

void DockLayout::close(const std::string& panel) {
    if (isCopy(panel)) remove(panel);
    else hide(panel);
}

std::string DockLayout::toText() const {
    std::ostringstream o;
    auto list = [](const std::vector<std::string>& v) {
        std::string s;
        for (const std::string& p : v) s += (s.empty() ? "" : ",") + p;
        return s;
    };
    for (DockSide s : {DockSide::Left, DockSide::Right}) {
        const DockColumn& c = column(s);
        o << (s == DockSide::Left ? "L " : "R ") << c.width << "\n";
        for (const DockGroup& g : c.groups) o << "G " << g.height << " " << g.selected << " " << list(g.panels) << "\n";
    }
    for (const FloatingPanel& f : floating)
        o << "F " << f.panel << " " << f.x << " " << f.y << " " << f.w << " " << f.h << " " << (f.home == DockSide::Left ? "L" : "R") << (f.collapsed ? " C" : "") << "\n";
    for (const std::string& h : hidden) o << "H " << h << "\n";
    return o.str();
}

DockLayout DockLayout::fromText(const std::string& text) {
    DockLayout d;
    std::istringstream in(text);
    std::string line;
    DockColumn* col = nullptr;
    bool any = false;
    while (std::getline(in, line)) {
        std::istringstream l(line);
        std::string tag;
        l >> tag;
        if (tag == "L" || tag == "R") {
            col = tag == "L" ? &d.left : &d.right;
            l >> col->width;
            any = true;
        } else if (tag == "G" && col) {
            DockGroup g;
            std::string ps;
            l >> g.height >> g.selected >> ps;
            std::stringstream ss(ps);
            for (std::string p; std::getline(ss, p, ',');)
                if (!p.empty()) g.panels.push_back(p);
            if (!g.panels.empty()) col->groups.push_back(g);
        } else if (tag == "F") {
            FloatingPanel f;
            std::string home, collapsed;
            l >> f.panel >> f.x >> f.y >> f.w >> f.h >> home >> collapsed;
            f.home = home == "L" ? DockSide::Left : DockSide::Right;
            f.collapsed = collapsed == "C";
            if (!f.panel.empty()) d.floating.push_back(f);
        } else if (tag == "H") {
            std::string p;
            l >> p;
            if (!p.empty()) d.hidden.push_back(p);
        }
    }
    return any ? d : defaults();
}

}  // namespace pfe
