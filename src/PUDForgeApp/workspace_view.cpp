// The rail and the workspaces it opens (workspace_view.h). The map pages are the ones the Map window had
// (map_window*.cpp), each tab of the map its own copies: made when their tab first shows, read again when the map
// changed under a page with no edits, written by Apply, dropped by Revert.

#include "workspace_view.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "app_commands.h"
#include "dialogs.h"
#include "main_window.h"
#include "map_window.h"
#include "map_window_pages.h"
#include "mods/project_tab.h"
#include "text.h"
#include "theme.h"
#include "triggers_ui.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

// A tab's workspaces: which shows, and the map pages' working copies (Document::workspaces).
struct DocWorkspaces {
    pfe::Workspaces state;
    mapwin::Icons icons;
    std::unique_ptr<mapwin::Page> pages[pfe::kMapPageCount];
    int startRow[pfe::kMapPageCount] = {0, 0, 0, 0, 0, 0};  // the row a page is made on (showMapWindow's)
    std::unique_ptr<AiScriptsView> ai;
    std::unique_ptr<TriggersView> triggers;
    int aiStart = 0;
};

namespace {

DocWorkspaces& of(Document& d) {
    if (!d.workspaces) d.workspaces = std::make_shared<DocWorkspaces>();
    return *d.workspaces;
}

// The tab whose workspaces show: the active map or mod project, unless the start page covers it.
Document* shownDoc() {
    Document* d = app().activeDoc();
    if (!d || !app().main || app().main->startShown()) return nullptr;
    return d;
}

int uiIconOf(const char* id) {
    for (int i = 0; i < int(UiIcon::Count); ++i)
        if (std::strcmp(uiIconId(UiIcon(i)), id) == 0) return i;
    return int(UiIcon::Help);
}

// Each page asked whether it holds edits (they say so as they are edited; the rail and the bar ask at each paint).
void pollEdited(DocWorkspaces& w) {
    for (int p = 0; p < pfe::kMapPageCount; ++p)
        if (w.pages[p]) w.state.setEdited(p, w.pages[p]->edited());
}

const wchar_t* pageName(int page) {
    switch (page) {
    case pfe::kMapPageProperties: return L"Map";
    case pfe::kMapPagePlayers: return L"Players";
    case pfe::kMapPageUnits: return L"Units";
    case pfe::kMapPageUpgrades: return L"Upgrades";
    case pfe::kMapPageRestrictions: return L"Restrictions";
    default: return L"Statistics";
    }
}
UiIcon pageIcon(int page) {
    switch (page) {
    case pfe::kMapPageProperties: return UiIcon::Tag;
    case pfe::kMapPagePlayers: return UiIcon::Players;
    case pfe::kMapPageUnits: return UiIcon::DatUnits;
    case pfe::kMapPageUpgrades: return UiIcon::DatUpgrades;
    case pfe::kMapPageRestrictions: return UiIcon::Lock;
    default: return UiIcon::Info;
    }
}

// The page of `d`, made from its map when there is none, or when the map changed under a page with no edits.
mapwin::Page* pageOf(Document& d, int p, bool remake, draw::View*& shown) {
    DocWorkspaces& w = of(d);
    if (w.pages[p]) w.state.setEdited(p, w.pages[p]->edited());
    if (w.pages[p] && !(remake && w.state.stale(p, d.ed->revision()))) return w.pages[p].get();
    std::unique_ptr<mapwin::Page> made;
    switch (p) {
    case pfe::kMapPageProperties: made = mapwin::makePropertiesPage(d.map); break;
    case pfe::kMapPagePlayers: made = mapwin::makePlayersPage(d.map, w.startRow[p]); break;
    case pfe::kMapPageUnits: made = mapwin::makeUnitsPage(d.map, w.icons, w.startRow[p]); break;
    case pfe::kMapPageUpgrades: made = mapwin::makeUpgradesPage(d.map, w.icons); break;
    case pfe::kMapPageRestrictions: made = mapwin::makeRestrictionsPage(d.map); break;
    default: made = mapwin::makeStatisticsPage(d.map); break;
    }
    // (the page that goes leaves the window first)
    if (w.pages[p] && w.pages[p]->parent()) w.pages[p]->parent()->remove(*w.pages[p]);
    if (shown == w.pages[p].get()) shown = nullptr;
    w.pages[p] = std::move(made);
    w.state.read(p, d.ed->revision());
    return w.pages[p].get();
}

}  // namespace

// ------------------------------------------------------------------ the active tab

pfe::DocKind activeDocKind() {
    const Document* d = shownDoc();
    return !d ? pfe::DocKind::None : d->project ? pfe::DocKind::ModProject : pfe::DocKind::Map;
}

void showDocWorkspace(Document& d, pfe::Workspace ws) { of(d).state.show(ws); }

bool mapAreaShown() {
    const Document* d = shownDoc();
    return shownWorkspace() == pfe::Workspace::Map && !(d && !d->map);
}

pfe::Workspace shownWorkspace() {
    Document* d = shownDoc();
    return d ? of(*d).state.shown() : pfe::Workspace::Map;
}

std::vector<pfe::RailItem> activeRailItems() { return pfe::railItems(activeDocKind()); }

void showWorkspace(pfe::Workspace ws) {
    if (ws == pfe::Workspace::Help) {
        app().run("help.guide");
        return;
    }
    Document* d = shownDoc();
    if (!d || !app().main) return;
    of(*d).state.show(ws);
    app().main->workspaceChanged();
}

bool workspaceEdited(Document& d, pfe::Workspace ws) {
    if (d.project && projectWorkspaceEdited(d, ws)) return true;
    if (!d.workspaces) return false;
    pollEdited(*d.workspaces);
    return d.workspaces->state.edited(ws);
}

bool confirmUnapplied(Document& d) {
    if (!d.workspaces || !d.map) return true;  // (a mod project's own pages ask in confirmProjectDiscard)
    DocWorkspaces& w = *d.workspaces;
    pollEdited(w);
    std::wstring names;
    std::vector<mapwin::Page*> pages;
    for (pfe::Workspace ws : {pfe::Workspace::Data, pfe::Workspace::Properties})
        if (w.state.edited(ws)) {
            names += (names.empty() ? L"" : L", ") + std::wstring(pfe::tr(pfe::railItemOf(ws)->label));
            for (int p : pfe::mapPagesOf(ws))
                if (w.pages[p]) pages.push_back(w.pages[p].get());
        }
    if (names.empty()) return true;
    const int r = ask(pfe::tr(L"Unapplied changes"),
                      format(pfe::tr(L"These pages of %ls have changes that are not applied: %ls.\n\nApply them to the map?"), widen(d.name).c_str(),
                             names.c_str()),
                      {{pfe::tr(L"&Apply"), 1, true}, {pfe::tr(L"Do &not apply"), 2}, {pfe::tr(L"Cancel"), 0, false, true}});
    if (r == 0) return false;
    if (r == 1) mapwin::applyPages(d, pages);
    return true;
}

void forgetMapPages(Document& d) {
    if (app().main) app().main->forgetDocument(&d);  // (the window lets go of the map and the pages first)
    if (!d.workspaces) return;
    for (int p = 0; p < pfe::kMapPageCount; ++p) {
        d.workspaces->pages[p].reset();
        d.workspaces->state.forget(p);
    }
    d.workspaces->triggers.reset();  // (it is the map's too)
}

std::wstring railTip(const std::vector<pfe::RailItem>& items, size_t i) {
    std::wstring tip = pfe::tr(items[i].tip);
    const auto& keys = app().keymap.keys(pfe::railKeyCommand(int(i) + 1));
    if (!keys.empty()) tip += L" (" + widen(pfe::keysText(keys.front())) + L")";
    return tip;
}

void showAiScriptsNow(int start);

// The Map window's way in: the page in its workspace, on the row asked for.
void showMapWindow(int page, int row) {
    Document* d = app().doc();
    if (!d || !app().main || page < 0 || page >= pfe::kMapPageCount) return;
    if (app().main->startShown()) app().main->showStart(false);
    DocWorkspaces& w = of(*d);
    if (row >= 0) {
        w.startRow[page] = row;
        if (w.pages[page]) w.pages[page]->selectRow(row);
    }
    w.state.showPage(page);
    app().main->workspaceChanged();
}

TriggersView* showTriggers(int tab) {
    Document* d = app().doc();
    if (!d || !app().main) return nullptr;
    if (app().main->startShown()) app().main->showStart(false);
    DocWorkspaces& w = of(*d);
    w.state.show(pfe::Workspace::Triggers);
    w.state.setTab(pfe::Workspace::Triggers, tab);
    app().main->workspaceChanged();
    return w.triggers.get();
}

void showAiScripts(int start) {
    // After the event: the Players page's button asks, and its page leaves the window.
    app().later([start] { showAiScriptsNow(start); });
}

void showAiScriptsNow(int start) {
    Document* d = app().doc();
    if (!d || !app().main) return showAiScriptsWindow(start);
    if (app().main->startShown()) app().main->showStart(false);
    DocWorkspaces& w = of(*d);
    w.aiStart = start;
    if (w.ai) w.ai->select(start);
    w.state.show(pfe::Workspace::AiScripts);
    app().main->workspaceChanged();
}

// ------------------------------------------------------------------ the rail

namespace {
constexpr int kItemH = 54, kItemGap = 4, kItemPad = 6;
}

void RailView::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    c.fill({0, 0, width(), height()}, t.panel);
    c.fill({width() - 1, 0, width(), height()}, t.border);
    const std::vector<pfe::RailItem> items = activeRailItems();
    const pfe::Workspace on = shownWorkspace();
    Document* d = shownDoc();
    hits_.clear();
    const draw::Font label = c.font(draw::FontDesc{draw::Face::Ui, kit::px(12)});
    const draw::Font was = c.setFont(label);
    const int m = kit::px(kItemPad), itemH = kit::px(kItemH);
    int y = kit::px(8);
    for (size_t i = 0; i < items.size(); ++i) {
        const pfe::RailItem& it = items[i];
        // Help, the last item: at the bottom.
        if (it.ws == pfe::Workspace::Help) y = std::max(y, height() - kit::px(8) - itemH);
        const Rect r{m, y, width() - m - 1, y + itemH};
        const bool lit = d && it.ws == on && it.ws != pfe::Workspace::Help, hot = hot_ == int(i);
        if (lit || hot) c.roundBox(r, lit ? t.sel : t.rowHot, draw::kNone, float(kit::px(9)) / 2.0f);
        if (lit) c.fill({0, r.top + kit::px(12), kit::px(3), r.bottom - kit::px(12)}, t.accent);
        c.icon({r.left, r.top + kit::px(6), r.right, r.top + kit::px(30)}, uiIconOf(it.icon), lit ? t.accent : t.text, kit::px(20));
        c.text({r.left, r.top + kit::px(30), r.right, r.bottom - kit::px(4)}, pfe::tr(it.label), lit ? t.accent : t.dim,
               draw::kCenter | draw::kMiddle | draw::kEllipsis);
        // The workspace's pages have changes that are not applied (SHL-15).
        if (d && workspaceEdited(*d, it.ws)) {
            const int rr = kit::px(3), cx = r.right - kit::px(10), cy = r.top + kit::px(10);
            c.ellipse({cx - rr, cy - rr, cx + rr + 1, cy + rr + 1}, t.good, draw::kNone);
        }
        if (hasFocus() && kit::keyboardFocus() && keyAt_ == int(i)) kit::paintFocusRing(c, r);
        hits_.push_back({r, it.command, railTip(items, i), pfe::tr(it.label)});
        y += itemH + kit::px(kItemGap);
    }
    c.setFont(was);
    if (keyAt_ >= int(hits_.size())) keyAt_ = int(hits_.size()) - 1;
}

int RailView::hitAt(draw::Point p) const {
    for (size_t i = 0; i < hits_.size(); ++i)
        if (hits_[i].r.contains(p)) return int(i);
    return -1;
}

void RailView::run(size_t i) {
    if (i >= hits_.size()) return;
    const std::string id = hits_[i].command;
    app().later([id] { app().run(id); });
}

bool RailView::mouse(const draw::MouseEvent& e) {
    switch (e.kind) {
    case draw::MouseKind::Move: {
        const int h = hitAt(e.pt);
        if (h != hot_) hot_ = h, invalidate();
        return true;
    }
    case draw::MouseKind::Leave:
        if (hot_ >= 0) hot_ = -1, invalidate();
        return true;
    case draw::MouseKind::Down:
        if (e.button == 0) kit::keyboardFocus() = false;  // (no ring after a click)
        return true;
    case draw::MouseKind::Up:
        if (e.button != 0) return false;
        if (const int h = hitAt(e.pt); h >= 0) run(size_t(h));
        return true;
    default:
        return false;
    }
}

std::wstring RailView::tip(draw::Point p) {
    const int h = hitAt(p);
    return h >= 0 ? hits_[size_t(h)].tip : std::wstring();
}

void RailView::tabbedTo(bool back) {
    keyAt_ = hits_.empty() ? -1 : back ? int(hits_.size()) - 1 : 0;
    invalidate();
}

bool RailView::tabWithin(bool back) {
    const int next = keyAt_ + (back ? -1 : 1);
    if (next < 0 || next >= int(hits_.size())) return false;
    keyAt_ = next;
    invalidate();
    return true;
}

bool RailView::key(const draw::KeyEvent& e) {
    if (!e.down || e.mods || hits_.empty()) return false;
    keyAt_ = std::clamp(keyAt_, 0, int(hits_.size()) - 1);
    if (e.key == draw::Key::Up || e.key == draw::Key::Down) {
        keyAt_ = std::clamp(keyAt_ + (e.key == draw::Key::Up ? -1 : 1), 0, int(hits_.size()) - 1);
        kit::keyboardFocus() = true;
        invalidate();
        return true;
    }
    if (e.key == draw::Key::Enter || e.key == draw::Key::Space) {
        run(size_t(keyAt_));
        return true;
    }
    return false;
}

std::wstring RailView::focusedItem() const { return keyAt_ >= 0 && keyAt_ < int(hits_.size()) ? hits_[size_t(keyAt_)].name : std::wstring(); }

// ------------------------------------------------------------------ the workspace's page

namespace {
// StarDraft's page frame (views_map_pages.inc): the title, the tabs under it, the bar at the bottom.
constexpr int kTitleH = 56, kTabsH = 40, kBarH = 52;
}

WorkspaceView::WorkspaceView() {
    tabs_.movable = false;
    tabs_.fitText = true;
    tabs_.onSelect = [this](int i) {
        if (!doc_) return;
        of(*doc_).state.setTab(ws_, i);
        sync();
    };
    add(tabs_, {});
    apply_.setTone(kit::Tone::Primary);
    apply_.setText(pfe::tr(L"Apply"));
    apply_.setTip(pfe::tr(L"Set these values in the map (one undo step a page)"));
    apply_.onClick = [this] { apply(); };
    revert_.setText(pfe::tr(L"Revert"));
    revert_.setTip(pfe::tr(L"Drop the changes that are not applied"));
    revert_.onClick = [this] { revert(); };
    add(apply_, {});
    add(revert_, {});
}

int WorkspaceView::footerH() const { return (pfe::mapPagesOf(ws_).empty() || !doc_ || !doc_->map) && !ownPage() ? 0 : kit::px(kBarH); }

WorkspacePage* WorkspaceView::ownPage() const { return doc_ && doc_->project ? dynamic_cast<WorkspacePage*>(content_) : nullptr; }

void WorkspaceView::focusPage() {
    if (WorkspacePage* p = ownPage()) p->focusFirst();
    else if (auto* t = dynamic_cast<TriggersView*>(content_)) t->focusList();
    else if (tabs_.visible()) tabs_.focus();
    else if (auto* ai = dynamic_cast<AiScriptsView*>(content_)) ai->focusList();
}

void WorkspaceView::forget(Document* d) {
    if (doc_ != d) return;
    if (content_) remove(*content_);
    content_ = nullptr;
    doc_ = nullptr;
}

void WorkspaceView::sync(bool remake) {
    Document* d = shownDoc();
    const pfe::Workspace ws = d ? of(*d).state.shown() : pfe::Workspace::Map;
    draw::View* want = nullptr;
    std::vector<kit::Tab> tabs;
    const bool mapPage = ws != pfe::Workspace::Map && pfe::isMapWorkspace(ws);
    if (d && d->project && !(d->map && mapPage)) {
        // (a project's map pages with no map: the Map workspace's page, which picks one)
        want = projectWorkspace(*d, mapPage ? pfe::Workspace::Map : ws);
    } else if (d && ws == pfe::Workspace::AiScripts) {
        DocWorkspaces& w = of(*d);
        if (!w.ai) {
            w.ai = makeAiScriptsView();
            w.ai->select(w.aiStart);
        }
        want = w.ai.get();
    } else if (d && ws == pfe::Workspace::Triggers) {
        DocWorkspaces& w = of(*d);
        if (!w.triggers) {
            w.triggers = makeTriggersView(*d);
            // (a snapshot's clicks come before the first paint, which is what places the tabs)
            if (const char* tab = app().settingsOff ? std::getenv("PUDFORGE_TRIGGERS_TAB") : nullptr) w.state.setTab(ws, std::atoi(tab));
        } else {
            w.triggers->sync();
        }
        w.triggers->setTab(w.state.tab(ws));
        for (int i = 0; i < kTriggersTabCount; ++i) tabs.push_back({triggersTabName(i), triggersTabIcon(i)});
        want = w.triggers.get();
    } else if (d && ws != pfe::Workspace::Map) {
        DocWorkspaces& w = of(*d);
        const std::vector<int> pages = pfe::mapPagesOf(ws);
        const int tab = w.state.tab(ws);
        for (size_t i = 0; i < pages.size(); ++i) {
            kit::Tab t{pfe::tr(pageName(pages[i])), int(pageIcon(pages[i]))};
            t.changed = w.pages[pages[i]] && w.pages[pages[i]]->edited();
            tabs.push_back(t);
        }
        if (!pages.empty()) want = pageOf(*d, pages[size_t(tab)], remake, content_);
    }
    const bool changedPage = want != content_;
    if (changedPage) {
        if (content_ && content_->parent() == this) remove(*content_);
        content_ = want;
        if (content_) add(*content_, {});
    }
    doc_ = d, ws_ = ws;
    if (WorkspacePage* p = ownPage()) {
        apply_.setTip(p->applyTip());
        revert_.setTip(pfe::tr(L"Drop the changes that are not applied"));
    } else {
        apply_.setTip(pfe::tr(L"Set these values in the map (one undo step a page)"));
    }
    tabs_.setTabs(tabs);
    if (!tabs.empty()) tabs_.select(of(*d).state.tab(ws));
    tabs_.setVisible(!tabs.empty());
    place();
    if (changedPage)
        if (auto* p = dynamic_cast<mapwin::Page*>(content_)) p->shown();
    invalidate();
}

void WorkspaceView::mapChanged() {
    if (syncQueued_) return;
    syncQueued_ = true;
    app().later([this] {
        syncQueued_ = false;
        if (shown()) sync();
    });
}

void WorkspaceView::place() {
    const int W = width(), H = height(), pad = kit::px(kit::kDialogPad);
    int top = kit::px(kTitleH);
    if (tabs_.visible()) {
        tabs_.setFrame({pad - kit::px(12), top, W - pad, top + kit::px(kTabsH)});
        top += kit::px(kTabsH);
    }
    const int foot = footerH();
    apply_.setVisible(foot > 0), revert_.setVisible(foot > 0);
    if (foot > 0) {
        const int bh = kit::px(kit::kButtonH), bw = kit::px(kit::kButtonMinW), by = H - foot + (foot - bh) / 2;
        revert_.setFrame({W - pad - bw, by, W - pad, by + bh});
        apply_.setFrame({W - pad - 2 * bw - kit::px(kit::kButtonGap), by, W - pad - bw - kit::px(kit::kButtonGap), by + bh});
    }
    if (content_) content_->setFrame({pad, top + kit::px(12), W - pad, std::max(top + kit::px(12), H - foot - kit::px(12))});
}

void WorkspaceView::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const int W = width(), H = height(), pad = kit::px(kit::kDialogPad);
    c.fill({0, 0, W, H}, t.bg);
    const pfe::RailItem* item = pfe::railItemOf(ws_);
    {
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(22), false, false, false, 600}));
        c.text({pad, 0, W - pad, kit::px(kTitleH)}, item ? pfe::tr(item->label) : L"", t.text, draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
    }
    const int headH = kit::px(kTitleH) + (tabs_.visible() ? kit::px(kTabsH) : 0);
    c.fill({0, headH - 1, W, headH}, t.border);
    const int foot = footerH();
    if (!foot || !doc_) return;
    // The bar: a line over it; the dot and "Unapplied changes"; Apply and Revert at the right (VIEW-67).
    bool changed = false;
    if (WorkspacePage* own = ownPage()) {
        changed = own->edited();
    } else {
        DocWorkspaces& w = of(*doc_);
        pollEdited(w);
        const std::vector<int> pages = pfe::mapPagesOf(ws_);
        for (size_t i = 0; i < pages.size(); ++i) tabs_.setChanged(int(i), w.state.edited(pages[i]));
        changed = w.state.edited(ws_);
    }
    const int barTop = H - foot;
    c.fill({0, barTop, W, barTop + 1}, t.border);
    if (changed) {
        const int r = kit::px(3), cx = pad + kit::px(4), cy = barTop + foot / 2;
        c.ellipse({cx - r, cy - r, cx + r + 1, cy + r + 1}, t.good, draw::kNone);
        c.text({pad + kit::px(16), barTop, W / 2, H}, pfe::tr(L"Unapplied changes"), t.dim, draw::kMiddle | draw::kEllipsis);
    }
    if (apply_.enabled() != changed) apply_.setEnabled(changed);
    if (revert_.enabled() != changed) revert_.setEnabled(changed);
}

void WorkspaceView::apply() {
    if (!doc_) return;
    if (WorkspacePage* own = ownPage()) {
        own->apply();
        app().main->invalidate();  // (the rail's dot, the tab's)
        return;
    }
    DocWorkspaces& w = of(*doc_);
    std::vector<mapwin::Page*> pages;
    for (int p : pfe::mapPagesOf(ws_))
        if (w.pages[p] && w.pages[p]->edited()) pages.push_back(w.pages[p].get());
    if (pages.empty()) return;
    Document* d = doc_;
    mapwin::applyPages(*d, pages);
    // The pages read the map they changed: a page's copy is its own, not the map's.
    if (doc_ == d) dropPages();
}

void WorkspaceView::revert() {
    if (!doc_) return;
    if (WorkspacePage* own = ownPage()) {
        own->revert();
        app().main->invalidate();
        app().status(pfe::tr(L"Dropped the changes that were not applied"));
        return;
    }
    dropPages();
    app().status(pfe::tr(L"Dropped the changes that were not applied"));
}

void WorkspaceView::dropPages() {
    DocWorkspaces& w = of(*doc_);
    if (content_ && content_->parent() == this) remove(*content_);
    content_ = nullptr;
    for (int p : pfe::mapPagesOf(ws_)) {
        w.pages[p].reset();
        w.state.forget(p);
    }
    sync();
    app().main->invalidate();  // (the rail's dot)
}

// ------------------------------------------------------------------ commands

namespace {

void addWorkspaceCommands() {
    // Each workspace by itself (the rail's items and View > Workspaces run these), and Ctrl+1 to Ctrl+9 by place.
    // (each enabled while the active tab's rail has it: the mod project's in a project, the map's in a map)
    for (int i = 0; i < int(pfe::Workspace::Help); ++i) {
        const pfe::Workspace ws = pfe::Workspace(i);
        const pfe::RailItem* it = pfe::railItemOf(ws);
        if (!it) continue;
        defineCommand(it->command, narrow(it->label), "", {}, [ws] {
                if (ws == pfe::Workspace::AiScripts && app().doc()) showAiScriptsNow(of(*app().doc()).aiStart);
                else showWorkspace(ws);
            },
            [ws] { return pfe::railPlaceOf(activeRailItems(), ws) > 0; }, [ws] { return shownDoc() && shownWorkspace() == ws; }, true);
    }
    for (int n = 1; n <= pfe::kRailKeys; ++n)
        defineCommand(pfe::railKeyCommand(n), "Rail item " + std::to_string(n), "", {"Ctrl+" + std::to_string(n)}, [n] {
                const std::vector<pfe::RailItem> items = activeRailItems();
                if (const pfe::RailItem* it = pfe::railItemAt(items, n)) app().run(it->command);
            },
            [n] { return pfe::railItemAt(activeRailItems(), n) != nullptr; });
    defineCommand("view.rail", "Workspace &rail", "View", {}, [] { app().main->setRailShown(!app().main->railShown()); }, [] { return true; },
                  [] { return app().main && app().main->railShown(); });
}
MoreCommands registrar(addWorkspaceCommands);

}  // namespace

}  // namespace pfapp
