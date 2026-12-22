#include "overview_card.h"

#include <algorithm>

#include "app_commands.h"
#include "main_window.h"
#include "map_window.h"
#include "sdl_host.h"
#include "text.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// Checking a map compares every pair of its units, which a full map feels at each tile of a stroke.
constexpr int kSettleMs = 350;

struct Kept {
    const Document* doc = nullptr;
    int revision = -1, waiting = -1;
    bool stale = false;
    int timer = 0;
    pfe::MapOverview overview;
};
Kept& kept() {
    static Kept k;
    return k;
}

void settle() {
    Kept& k = kept();
    k.timer = 0;
    Document* d = app().doc();
    if (!d || d != k.doc) return;
    if (d->ed->revision() != k.waiting) {  // still at work: when it rests
        k.waiting = d->ed->revision();
        k.timer = app().host->timer(kSettleMs, settle);
        return;
    }
    k.revision = k.waiting, k.stale = false;
    k.overview = pfe::mapOverview(d->map);
    if (app().main) app().main->overviewChanged();
}

int goldMineType() {
    static const int type = [] {
        for (int t = 0; t < PF_UNIT_COUNT; ++t)
            if (pf_unit_resource(t) == PF_RESOURCE_GOLD) return t;
        return -1;
    }();
    return type;
}

std::wstring thousands(int64_t v) {
    std::wstring s = std::to_wstring(v);
    for (int at = int(s.size()) - 3; at > 0; at -= 3) s.insert(size_t(at), L",");
    return s;
}

void goTo(int x, int y) {
    // The unit there is selected as well: the place alone is hard to see on a busy map.
    if (Editor* e = app().ed()) {
        if (const int at = pf_map_unit_at(e->map(), x, y); at >= 0) {
            e->SetMode(Mode::kUnit);
            e->SetTool(Tool::kSelect);
            e->SelectOnly(at);
        }
    }
    app().main->mapView().centreOn(x, y);
    app().viewChanged();
    app().editorChanged();
}

}  // namespace

const pfe::MapOverview& currentOverview() {
    static const pfe::MapOverview kNone;
    Document* d = app().doc();
    if (!d) return kNone;
    Kept& k = kept();
    // Another map, or a snapshot (which has no moment after): now.
    if (d != k.doc || app().settingsOff) {
        if (d != k.doc || k.stale || k.revision != d->ed->revision())
            k.doc = d, k.revision = k.waiting = d->ed->revision(), k.stale = false, k.overview = pfe::mapOverview(d->map);
        return k.overview;
    }
    if ((k.stale || k.revision != d->ed->revision()) && !k.timer && app().host) {
        k.waiting = d->ed->revision();
        k.timer = app().host->timer(kSettleMs, settle);
    }
    return k.overview;
}

void overviewStale() { kept().stale = true; }
void overviewForget(const Document* d) {
    if (kept().doc == d) kept().doc = nullptr;
}

Verdict overviewVerdict(const pfe::MapOverview& o) {
    Verdict v;
    if (o.faults > 0) v.level = 2, v.text = format(o.faults == 1 ? pfe::tr(L"%d problem") : pfe::tr(L"%d problems"), o.faults);
    else if (!o.ready()) v.level = 1, v.setup = true, v.text = format(pfe::tr(L"Setup: %d of %d done"), o.stepsDone(), pfe::kReadySteps);
    else if (o.warnings > 0) v.level = 1, v.text = format(o.warnings == 1 ? pfe::tr(L"%d warning") : pfe::tr(L"%d warnings"), o.warnings);
    else v.text = pfe::tr(L"Ready to play");
    return v;
}

void OverviewCard::refresh() { invalidate(); }

int OverviewCard::spotAt(draw::Point p) const {
    for (int i = int(spots_.size()) - 1; i >= 0; --i)
        if (spots_[size_t(i)].r.contains(p)) return i;
    return -1;
}

void OverviewCard::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    c.fill({0, 0, width(), height()}, t.panel);
    spots_.clear();
    Document* d = app().doc();
    if (!d) return;
    const pfe::MapOverview& o = currentOverview();
    const int pad = kit::px(12), rowH = kit::px(28), is = kit::px(16), x0 = pad, x1 = width() - pad;
    const auto rad = float(kit::px(kit::kRadius));
    scroll_ = std::clamp(scroll_, 0, std::max(0, contentH_ - height()));
    int y = pad - scroll_;
    const draw::Font bold = c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), false, false, false, 600});
    const draw::Font small = c.font(draw::FontDesc{draw::Face::Ui, kit::px(12)});
    // A row that does something when it is clicked lights up under the mouse.
    auto spot = [&](Rect r, std::function<void()> run, std::wstring tip) {
        if (hot_ == int(spots_.size()) && run) c.roundBox(r, t.rowHot, draw::kNone, rad);
        spots_.push_back({r, std::move(run), std::move(tip)});
    };
    auto heading = [&](const std::wstring& text) {
        y += kit::px(14);
        const draw::Font was = c.setFont(small);
        c.text({x0, y, x1, y + kit::px(18)}, text, t.dim, draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        y += kit::px(22);
    };

    // The verdict: how far the map is, as a bar of the steps, then the steps.
    const Verdict v = overviewVerdict(o);
    const draw::Color tone = v.setup ? t.text : v.level == 2 ? t.bad : v.level == 1 ? t.warn : t.good;
    {
        const draw::Font was = c.setFont(bold);
        c.text({x0, y, x1, y + kit::px(22)}, v.text, tone, draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        y += kit::px(28);
        const int gap = kit::px(4), n = pfe::kReadySteps, bh = kit::px(5), bw = (x1 - x0 - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) {
            const int bx = x0 + i * (bw + gap);
            c.roundBox({bx, y, bx + bw, y + bh}, i < o.stepsDone() ? t.good : t.ctlHot, draw::kNone, float(bh) / 2);
        }
        y += bh + kit::px(10);
    }
    struct Step {
        std::wstring text, todo;  // what it asks for; what a click does about it while it is open
        std::string command;
        std::wstring action;  // its button's word
    };
    const Step steps[pfe::kReadySteps] = {
        {pfe::tr(L"Two or more players"), pfe::tr(L"Set who plays, in Player properties"), "map.players", pfe::tr(L"Set up")},
        {o.startsWanted ? format(pfe::tr(L"Start locations: %d of %d"), o.startsPlaced, o.startsWanted) : std::wstring(pfe::tr(L"Start locations")),
         pfe::tr(L"Place the missing start locations on open ground, near gold"), "map.placeStarts", pfe::tr(L"Place")},
        {pfe::tr(L"Gold near each start"), pfe::tr(L"Place gold mines: click on the map"), "units.place." + std::to_string(goldMineType()), pfe::tr(L"Add")},
        {pfe::tr(L"No errors"), pfe::tr(L"Show what Check map found"), "map.check", pfe::tr(L"Show")},
    };
    for (int i = 0; i < pfe::kReadySteps; ++i) {
        const Step& s = steps[i];
        const Rect r{x0 - kit::px(4), y, x1 + kit::px(4), y + rowH};
        const bool done = o.done[i];
        spot(r, done ? std::function<void()>() : [id = s.command] { app().later([id] { app().run(id); }); }, done ? std::wstring() : s.todo);
        const Rect mark{x0, y + (rowH - is) / 2, x0 + is, y + (rowH + is) / 2};
        if (done) c.icon(mark, int(UiIcon::Check), t.good, is);
        else c.ring({mark.left + kit::px(2), mark.top + kit::px(2), mark.right - kit::px(2), mark.bottom - kit::px(2)}, t.borderStrong, std::max(1, kit::px(1)));
        const int aw = done ? 0 : c.measure(s.action) + kit::px(20);
        c.text({x0 + is + kit::px(8), y, x1 - aw - kit::px(4), y + rowH}, s.text, done ? t.dim : t.text, draw::kMiddle | draw::kEllipsis);
        if (!done) {
            const Rect b{x1 - aw, y + kit::px(3), x1, y + rowH - kit::px(3)};
            c.roundBox(b, hot_ == i ? t.selHot : t.sel, t.accentLine, rad);
            c.text(b, s.action, t.accent, draw::kMiddle | draw::kCenter);
        }
        y += rowH;
    }

    // The players: a click goes to the start location.
    heading(pfe::tr(L"Players"));
    for (const pfe::OverviewPlayer& p : o.players) {
        const Rect r{x0 - kit::px(4), y, x1 + kit::px(4), y + rowH};
        const bool start = p.startX >= 0;
        spot(r, start ? std::function<void()>([x = p.startX, y2 = p.startY] { app().later([x, y2] { goTo(x, y2); }); })
                      : p.needsStart ? std::function<void()>([] { app().later([] { app().run("map.placeStarts"); }); }) : std::function<void()>(),
             start ? pfe::tr(L"Go to the start location") : p.needsStart ? pfe::tr(L"Place the missing start locations on open ground, near gold") : std::wstring());
        const uint32_t rgb = pf_player_color(p.slot);
        const int sw = kit::px(12);
        c.roundBox({x0 + (is - sw) / 2, y + (rowH - sw) / 2, x0 + (is + sw) / 2, y + (rowH + sw) / 2},
                   draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)), t.border, float(kit::px(3)));
        std::wstring note;
        draw::Color noteColor = t.dim;
        if (p.owner == PF_OWNER_NOBODY) note = pfe::tr(L"Not in play"), noteColor = t.warn;
        else if (p.needsStart && !start) note = pfe::tr(L"No start");
        else if (start && p.goldInReach <= 0) note = pfe::tr(L"No gold near"), noteColor = t.warn;
        else if (start) note = format(pfe::tr(L"%ls gold near"), thousands(p.goldInReach).c_str());
        else note = plural(p.units, L"unit", L"units");
        const draw::Font was = c.setFont(small);
        const int nw = c.measure(note);
        c.text({x1 - nw - kit::px(2), y, x1, y + rowH}, note, noteColor, draw::kMiddle | draw::kRight);
        c.setFont(was);
        c.text({x0 + is + kit::px(8), y, x1 - nw - kit::px(10), y + rowH}, playerLabel(p.slot, d->map), t.text, draw::kMiddle | draw::kEllipsis);
        y += rowH;
    }
    if (o.players.empty()) c.text({x0, y, x1, y + rowH}, pfe::tr(L"None"), t.dim, draw::kMiddle), y += rowH;

    // What there is to mine.
    heading(pfe::tr(L"Resources"));
    auto resource = [&](UiIcon icon, const std::wstring& what, int64_t amount) {
        c.icon({x0, y, x0 + is, y + rowH}, int(icon), t.dim, is);
        const std::wstring n = thousands(amount);
        c.text({x0 + is + kit::px(8), y, x1, y + rowH}, what, t.text, draw::kMiddle | draw::kEllipsis);
        c.text({x0, y, x1, y + rowH}, n, t.dim, draw::kMiddle | draw::kRight);
        y += rowH;
    };
    resource(UiIcon::GoldMine, plural(o.mines, L"gold mine", L"gold mines"), o.gold);
    resource(UiIcon::Oil, plural(o.oilPatches, L"oil patch", L"oil patches"), o.oil);

    // The findings, errors first; a click goes to the place.
    std::vector<const pf_issue*> found;
    for (const pf_issue& f : o.issues)
        if (!pfe::isStepFinding(f)) found.push_back(&f);
    if (!found.empty()) {
        heading(pfe::tr(L"Findings"));
        constexpr size_t kShown = 12;
        for (size_t i = 0; i < std::min(kShown, found.size()); ++i) {
            const pf_issue& f = *found[i];
            const std::wstring text = widen(f.message);
            const int tw = x1 - x0 - is - kit::px(8), th = c.measureBox(text, tw, draw::kWrap).y, h = std::max(rowH, th + kit::px(10));
            const bool place = f.x >= 0 && f.y >= 0;
            spot({x0 - kit::px(4), y, x1 + kit::px(4), y + h}, place ? std::function<void()>([x = f.x, y2 = f.y] { app().later([x, y2] { goTo(x, y2); }); }) : std::function<void()>(),
                 place ? format(pfe::tr(L"Go to %d, %d"), f.x, f.y) : std::wstring());
            const bool error = f.severity == PF_SEVERITY_ERROR, warning = f.severity == PF_SEVERITY_WARNING;
            c.icon({x0, y, x0 + is, y + h}, int(error ? UiIcon::Error : warning ? UiIcon::Warning : UiIcon::Info), error ? t.bad : warning ? t.warn : t.dim, is);
            c.text({x0 + is + kit::px(8), y + (h - th) / 2, x1, y + h}, text, t.text, draw::kWrap);
            y += h;
        }
        if (found.size() > kShown) {
            const Rect r{x0 - kit::px(4), y, x1 + kit::px(4), y + rowH};
            spot(r, [] { app().later([] { app().run("map.check"); }); }, {});
            c.text({x0 + is + kit::px(8), y, x1, y + rowH}, format(pfe::tr(L"Show all %d\x2026"), int(o.issues.size())), t.accent, draw::kMiddle);
            y += rowH;
        }
    }
    contentH_ = y + scroll_ + pad;
}

bool OverviewCard::mouse(const draw::MouseEvent& e) {
    switch (e.kind) {
    case draw::MouseKind::Move:
    case draw::MouseKind::Leave: {
        const int at = e.kind == draw::MouseKind::Move ? spotAt(e.pt) : -1;
        if (at != hot_) hot_ = at, invalidate();
        return true;
    }
    case draw::MouseKind::Wheel: {
        const int to = std::clamp(scroll_ - int(draw::wheelDistance(e, float(kit::px(28) * 3))), 0, std::max(0, contentH_ - height()));
        if (to != scroll_) scroll_ = to, invalidate();
        return true;
    }
    case draw::MouseKind::Up:
        if (e.button != 0) return false;
        if (const int at = spotAt(e.pt); at >= 0 && spots_[size_t(at)].run) {
            const auto run = spots_[size_t(at)].run;  // (the run can repaint, which makes the spots again)
            run();
        }
        return true;
    default: return e.button == 0;
    }
}

draw::Cursor OverviewCard::cursor(draw::Point p) {
    const int at = spotAt(p);
    return at >= 0 && spots_[size_t(at)].run ? draw::Cursor::Hand : draw::Cursor::Arrow;
}

std::wstring OverviewCard::tip(draw::Point p) {
    const int at = spotAt(p);
    return at >= 0 ? spots_[size_t(at)].tip : std::wstring();
}

std::wstring OverviewCard::feedbackName(draw::Point p) {
    const std::wstring t = tip(p);
    return t.empty() ? std::wstring(pfe::tr(L"the map overview")) : t;
}

}  // namespace pfapp
