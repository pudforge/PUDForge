// View > Quick Picker (Q): type a few letters, get the item of the mode in use (StarDraft's VIEW-9): the units in Units
// and Movement mode, the terrains and the custom terrain in Terrain mode. The palette is where browsing happens; this
// is a box of its own rather than a mode of the palette, which lost the user's place in the grid every time they
// searched. It looks like StarDraft's quick picker: a search row, a line, rows with the item's picture, its name and
// its palette heading.
//
// The core ranks the units (pf_unit_name_filter), so every client agrees about what "dk" means; the terrains rank by
// where the letters are found (the start of the name, a word's start, anywhere).

#include <algorithm>
#include <cwctype>

#include "app_commands.h"
#include "custom_terrain_ui.h"
#include "list_view.h"
#include "main_window.h"
#include "radial.h"
#include "recent_files.h"
#include "res/ui_icons.h"
#include "sdl_host.h"
#include "terrain_panel.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"
#include "unit_icons.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

// At 100 %.
constexpr int kW = 520, kH = 460, kPad = 12, kSearchH = 36, kRowH = 46, kPic = 36;
// The best 40, as the old client and the web one cap it: past that the list is no shortlist, and one more letter is
// quicker than scrolling.
constexpr int kMaxRows = 40;

// The arrows and the page keys move the list's choice from the search box: the whole interaction is type, arrow, Enter.
class SearchField : public kit::TextField {
public:
    std::function<void(int)> move;
    bool key(const draw::KeyEvent& e) override {
        if (e.down && move && !(e.mods & (draw::kCtrl | draw::kAlt))) {
            switch (e.key) {
            case draw::Key::Up: return move(-1), true;
            case draw::Key::Down: return move(1), true;
            case draw::Key::PageUp: return move(-10), true;
            case draw::Key::PageDown: return move(10), true;
            default: break;
            }
        }
        return kit::TextField::key(e);
    }
};

// A click on any row takes it, the row already chosen included: "click the top match" is the natural thing to do with a
// shortlist. On the release, so nothing is left to land on the map once the box has gone.
class PickList : public kit::ListView {
public:
    std::function<void(int)> pick;
    bool mouse(const draw::MouseEvent& e) override {
        const int row = rowAt(e.pt);
        if (e.kind == draw::MouseKind::Down && e.button == 0) pressed_ = row;
        const bool used = kit::ListView::mouse(e);
        if (e.kind == draw::MouseKind::Up && e.button == 0 && row >= 0 && row == pressed_ && pick) pick(row);
        if (e.kind == draw::MouseKind::Up) pressed_ = -1;
        return used;
    }

private:
    int pressed_ = -1;
};

// A terrain-mode row: a brush of the palette or a piece of custom terrain.
struct TerrainItem {
    int brush = -1;  // else custom terrain
    pfe::CustomTerrain custom;
    std::wstring name, heading;
    std::shared_ptr<draw::Bitmap> picture;
};

std::wstring lower(std::wstring s) {
    for (wchar_t& ch : s) ch = wchar_t(std::towlower(ch));
    return s;
}

// How well `name` matches the typed `q` (lower case): 0 not at all; the start of the name best, then a word's start.
int terrainScore(const std::wstring& name, const std::wstring& q) {
    if (q.empty()) return 1;
    const std::wstring n = lower(name);
    const size_t at = n.find(q);
    if (at == std::wstring::npos) return 0;
    if (at == 0) return 3;
    return std::iswalnum(n[at - 1]) ? 1 : 2;
}

class QuickPick : public draw::View {
public:
    int chosen = -1;
    // Terrain mode: the items to pick from (`chosen` is an index of them).
    std::vector<TerrainItem> terrain;

    QuickPick(char lead, bool withUnused, int owner, std::vector<TerrainItem> terrainItems = {})
        : terrain(std::move(terrainItems)), lead_(lead), withUnused_(withUnused), owner_(owner) {
        terrainMode_ = !terrain.empty();
        field_.setPlaceholder(terrainMode_ ? pfe::tr(L"Search terrain") : pfe::tr(L"Search units"));
        field_.setPlain(true);
        field_.onChange = [this] { refresh(); };
        field_.onEnter = [this] { take(list_.cursor()); };
        field_.onEscape = [this] { finish(); };
        field_.move = [this](int step) {
            const int n = list_.count();
            if (!n) return;
            // Wraps, so holding Down runs round the shortlist rather than sticking at its end.
            const int at = list_.cursor() < 0 ? 0 : list_.cursor();
            const int next = ((at + step) % n + n) % n;
            list_.selectOnly(next);
            list_.ensureVisible(next);
        };
        list_.setRowHeight(kRowH);
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.label = [this](int i) { return name(rows_[size_t(i)]); };
        list_.paintRow = [this](draw::Canvas& c, int i, Rect r, kit::RowState s) { paintRow(c, i, r, s); };
        list_.onActivate = [this](int i) { take(i); };
        list_.pick = [this](int i) { take(i); };
        add(field_, {});
        add(list_, {});
        refresh();
    }

    void resized() override {
        const int p = kit::px(kPad), sh = kit::px(kSearchH), fh = kit::px(kit::kFieldH);
        const int fx = p + kit::px(28);
        field_.setFrame({fx, p + (sh - fh) / 2, width() - p - kit::px(80), p + (sh - fh) / 2 + fh});
        list_.setFrame({kit::px(6), p + sh + kit::px(9) + kit::px(6), width() - kit::px(6), height() - kit::px(6)});
    }

    void paint(draw::Canvas& c) override {
        // Here rather than at once: the field can take the keys only once its window is up.
        if (!focused_ && host()) focused_ = true, field_.focus();
        const auto& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        c.frame({0, 0, width(), height()}, t.borderHot);
        const int p = kit::px(kPad), sh = kit::px(kSearchH), is = kit::px(20);
        c.icon({p, p + (sh - is) / 2, p + is, p + (sh + is) / 2}, int(UiIcon::Search), t.dim, is);
        const int n = int(rows_.size());
        const std::wstring count = matched_ > n            ? format(pfe::tr(L"%d of %d"), n, matched_)
                                   : terrainMode_          ? plural(n, L"item", L"items")
                                   : n == 1                ? pfe::tr(L"1 unit")
                                                           : format(pfe::tr(L"%d units"), n);
        c.text({width() - p - kit::px(80), p, width() - p, p + sh}, count, t.dim, draw::kRight | draw::kMiddle);
        c.fill({p, p + sh + kit::px(8), width() - p, p + sh + kit::px(9)}, t.border);
    }

    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) return finish(), true;
        return false;
    }

private:
    std::wstring name(int row) const {
        if (terrainMode_) return terrain[size_t(row)].name;
        const char* n = pf_unit_name(row);
        return n ? widen(n) : L"?";
    }

    void refresh() {
        if (terrainMode_) {
            const std::wstring q = lower(field_.text());
            std::vector<std::pair<int, int>> found;  // score, item
            for (size_t i = 0; i < terrain.size(); ++i)
                if (const int sc = terrainScore(terrain[i].name, q)) found.push_back({sc, int(i)});
            std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            rows_.clear();
            for (const auto& f : found) rows_.push_back(f.second);
            matched_ = int(rows_.size());
            rows_.resize(std::min(rows_.size(), size_t(kMaxRows)));
            list_.setCount(int(rows_.size()));
            list_.setScrollTop(0);
            if (!rows_.empty()) list_.selectOnly(0);
            invalidate();
            return;
        }
        rows_ = unitsInPaletteOrder(lead_, withUnused_);
        const int kept = pf_unit_name_filter(narrow(field_.text()).c_str(), rows_.data(), int(rows_.size()));
        matched_ = std::max(0, kept);
        rows_.resize(size_t(std::clamp(kept, 0, kMaxRows)));
        list_.setCount(int(rows_.size()));
        list_.setScrollTop(0);
        if (!rows_.empty()) list_.selectOnly(0);
        invalidate();
    }

    // The picture, the name, and under it the palette heading it sits under: two units can read alike, and the group
    // tells them apart.
    void paintRow(draw::Canvas& c, int i, Rect r, kit::RowState s) {
        const auto& t = kit::theme();
        if (s.selected) c.roundBox({r.left + kit::px(2), r.top + kit::px(2), r.right - kit::px(2), r.bottom - kit::px(2)}, t.sel, t.sel, float(kit::px(6)));
        else if (s.hot) c.roundBox({r.left + kit::px(2), r.top + kit::px(2), r.right - kit::px(2), r.bottom - kit::px(2)}, t.rowHot, t.rowHot, float(kit::px(6)));
        const int type = rows_[size_t(i)], pic = kit::px(kPic), mid = (r.top + r.bottom) / 2;
        const Rect box{r.left + kit::px(10), mid - pic / 2, r.left + kit::px(10) + pic, mid - pic / 2 + pic};
        if (terrainMode_) {
            if (const auto& b = terrain[size_t(type)].picture; b && b->width() > 0) {
                // (custom terrain keeps its shape: fitted into the box, not stretched)
                const double k = std::min(double(box.width()) / b->width(), double(box.height()) / b->height());
                const int w = std::max(1, int(b->width() * k)), h = std::max(1, int(b->height() * k));
                const int x0 = box.left + (box.width() - w) / 2, y0 = box.top + (box.height() - h) / 2;
                c.bitmap(*b, {0, 0, b->width(), b->height()}, {x0, y0, x0 + w, y0 + h});
            }
        } else {
            drawUnitIcon(c, box, type, paletteOwner(type, owner_));
        }
        const int x = box.right + kit::px(12);
        c.text({x, r.top + kit::px(4), r.right - kit::px(12), mid + kit::px(1)}, name(type), s.selected && !t.light ? t.onText : t.text, draw::kMiddle);
        const draw::Font was = c.setFont(c.font({draw::Face::Ui, kit::px(11)}));
        c.text({x, mid + kit::px(1), r.right - kit::px(12), r.bottom - kit::px(4)}, terrainMode_ ? terrain[size_t(type)].heading : unitGroupHeading(type),
               t.dim, draw::kMiddle);
        c.setFont(was);
    }

    void take(int row) {
        if (row < 0 || row >= int(rows_.size())) return;
        chosen = rows_[size_t(row)];
        finish();
    }

    void finish() {
        if (draw::Host* h = host()) h->closeWindow(*this);
    }

    SearchField field_;
    PickList list_;
    std::vector<int> rows_;
    bool terrainMode_ = false;
    char lead_;
    bool withUnused_;
    int owner_;
    int matched_ = 0;
    bool focused_ = false;
};

// Terrain mode's items: the palette's brushes in its order, then the custom terrain of the map's tileset.
std::vector<TerrainItem> terrainItems() {
    std::vector<TerrainItem> out;
    const pf_map* m = app().doc() ? app().doc()->map : nullptr;
    const int tileset = m ? pf_map_tileset(m) : 0;
    for (int b = 0; b < pf_brush_count(); ++b) {
        TerrainItem it;
        it.brush = b;
        const char* n = pf_terrain_name(pf_brush_terrain(b), tileset);
        it.name = n ? widen(n) : L"?";
        it.heading = pfe::tr(L"Terrain");
        it.picture = terrainPicture(app().art(), pf_brush_terrain(b), tileset);
        out.push_back(std::move(it));
    }
    const auto root = customTerrainRoot();
    if (!root.empty())
        for (pfe::CustomTerrain& t : pfe::listCustomTerrain(root, tileset)) {
            TerrainItem it;
            it.name = widen(t.name);
            it.heading = t.folder.empty() ? std::wstring(pfe::tr(L"Custom terrain")) : pfe::tr(L"Custom terrain") + std::wstring(L" > ") + widen(t.folder);
            it.picture = customTerrainPicture(t, app().art(), 4);
            it.custom = std::move(t);
            out.push_back(std::move(it));
        }
    return out;
}

void showQuickPick() {
    Editor* e = app().ed();
    if (!e || !app().main || !app().host) return;
    // Led by the chosen player's race, so an empty query lists the units in the order the palette has them.
    const pf_map* m = app().doc()->map;
    const char lead = m && pf_map_race(m, e->placing_owner) == PF_RACE_ORC ? 'o' : 'h';
    QuickPick pick(lead, e->offer_unused_units, e->placing_owner, e->mode() == Mode::kTerrain ? terrainItems() : std::vector<TerrainItem>{});
    MainWindow& w = *app().main;
    // In the middle of the window, every time: a box you type into should not have to be found first.
    const int pw = kit::px(kW), ph = kit::px(kH);
    const int x = std::max(0, (w.width() - pw) / 2), y = std::max(0, (w.height() - ph) / 3);
    draw::WindowSpec spec;
    spec.kind = draw::WindowKind::Popup;
    spec.at = {x, y, x + pw, y + ph};
    pick.setSize(pw, ph);
    app().host->runModal(w, pick, spec);
    if (pick.chosen < 0) return;
    e = app().ed();
    if (!e) return;
    if (!pick.terrain.empty()) {
        TerrainItem& it = pick.terrain[size_t(pick.chosen)];
        if (it.brush < 0) {
            armCustomTerrain(it.custom);
        } else {
            // Picking what to paint with means painting, as the terrain ring does.
            e->SetBrush(it.brush);
            e->SetTool(Tool::kPaint);
            app().status(widen(e->BrushName()));
        }
        app().editorChanged();
        return;
    }
    // Choosing a unit means placing one, so the tool follows rather than leaving the choice armed behind another mode.
    e->placing_type = pick.chosen;
    if (Document* d = app().doc()) d->recentUnits = pfe::recentPicked(d->recentUnits, pick.chosen);
    e->SetTool(Tool::kPlace);
    if (const char* n = pf_unit_name(pick.chosen)) app().status(widen(n));
    app().editorChanged();
}

void addCommands() {
    menuGapBefore("view.quickPick");
    defineCommand("view.quickPick", "&Quick Picker...", "View", {"Q"}, [] { app().later(showQuickPick); }, haveDocument, {}, false,
                  pfe::KeyScope::Map);
    // Space is also the hand (Space+drag pans): the map opens the ring on a tap only (radial.cpp).
    defineCommand("view.terrainRing", "Terrain &Ring", "View", {"Space"}, [] { app().later(openTerrainRing); }, haveDocument, {}, false,
                  pfe::KeyScope::Map);
}

MoreCommands reg(addCommands);

}  // namespace

}  // namespace pfapp
