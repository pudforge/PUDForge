// Edit > Symmetry beyond the mirrors (app_commands.cpp has those): the turns, the centre, and the Symmetry Options
// window, StarDraft's "Symmetry copies" for a square grid. What a copy is and where it lands is the Editor's; this only
// shows the choices and keeps them per map name in the user's settings, never in the PUD.

#include "symmetry_window.h"

#include <cmath>
#include <memory>

#include "Symmetry.hpp"
#include "app_commands.h"
#include "button.h"
#include "check_box.h"
#include "dialog_kit.h"
#include "dropdown.h"
#include "floating_card.h"
#include "label.h"
#include "map_view.h"
#include "text.h"
#include "text_field.h"
#include "unit_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {
void refreshSymmetryCard();
// Saves the settings and redraws, without showing the card's state again (the card's own controls call this).
void symmetrySaved() {
    Document* d = app().doc();
    if (!d) return;
    Editor& e = *d->ed;
    if (!e.last_refusal.empty()) app().status(widen(e.last_refusal), 1);
    app().setText("Symmetry/" + d->name, e.SymmetrySettings());
    app().editorChanged();
    if (app().main) app().main->mapView().invalidate();
}
}  // namespace

void symmetryChanged() {
    symmetrySaved();
    // (later: a change can come from one of the card's own controls, which the refresh would take away under it)
    app().later(refreshSymmetryCard);
}

namespace {

bool haveDoc() { return app().doc() != nullptr; }
Editor& E() { return *app().ed(); }

draw::Color playerColour(int p) {
    const uint32_t c = pf_player_color(p);
    return draw::rgb(int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255));
}

// Half tiles as the user reads them: 32, or 32.5 for the edge between two tiles' middles.
std::wstring halfTiles(int v2) { return v2 % 2 ? format(L"%d.5", v2 / 2) : format(L"%d", v2 / 2); }

// A number of tiles typed, rounded to the nearest half tile; -1 when it is not one.
int parseHalfTiles(const std::wstring& t) {
    if (t.empty()) return -1;
    wchar_t* end = nullptr;
    const double v = std::wcstod(t.c_str(), &end);
    if (!end || *end || v < 0) return -1;
    return int(std::lround(v * 2));
}

class SymmetrySheet : public draw::View {
public:
    explicit SymmetrySheet(Editor& e) : e_(e) {
        static const struct {
            const wchar_t* label;
            int flag;
        } kMirrors[] = {{L"Left and right", PF_MIRROR_LEFT_RIGHT},
                        {L"Top and bottom", PF_MIRROR_TOP_BOTTOM},
                        {L"Diagonal", PF_MIRROR_DIAG_NW_SE},
                        {L"Other diagonal", PF_MIRROR_DIAG_SW_NE}};
        for (int i = 0; i < 4; ++i) {
            const int flag = kMirrors[i].flag;
            mirror_[i].setLabel(kMirrors[i].label);
            mirror_[i].onChange = [this, flag](bool) {
                e_.ToggleMirror(flag);
                symmetrySaved();
                app().later(refreshSymmetryCard);
            };
            add(mirror_[i], {});
        }
        static const wchar_t* const kTurns[] = {L"None", L"Half (2)", L"Quarters (4)"};
        for (int i = 0; i < 3; ++i) {
            turn_[i] = std::make_unique<kit::RadioButton>(kTurns[i], turnGroup_);
            add(*turn_[i], {});
        }
        turnGroup_.onChange = [this](kit::RadioButton& b) {
            const int turns = &b == turn_[2].get() ? 4 : &b == turn_[1].get() ? 2 : 1;
            e_.SetSymmetryTurns(turns);
            symmetrySaved();
            app().later(refreshSymmetryCard);
        };
        for (auto* l : {&mirrorLabel_, &turnLabel_, &centreLabel_, &copiesLabel_}) add(*l, {});
        mirrorLabel_.setText(L"Mirror");
        turnLabel_.setText(L"Turn");
        centreLabel_.setText(L"Centre");
        copiesLabel_.setText(L"Copies");
        for (kit::TextField* f : {&cx_, &cy_}) {
            f->setFilter([](wchar_t c) { return (c >= L'0' && c <= L'9') || c == L'.'; });
            f->onChange = [this] { centreTyped(); };
            add(*f, {});
        }
        middle_.setText(L"Middle");
        middle_.setTip(pfe::tr(L"Centre on the middle of the map"));
        middle_.onClick = [this] {
            e_.SetSymmetryCentre(-1, -1);
            symmetrySaved();
            app().later(refreshSymmetryCard);
        };
        add(middle_, {});
        note_.setWrap(true);
        note_.setTone(kit::LabelTone::Dim);
        add(note_, {});
        refresh();
    }

    void resized() override { place(); }
    // The height the sheet needs at the card's width.
    int preferredHeight() { return place(); }
    Editor& editor() const { return e_; }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kit::theme().panel); }

    // The state shown again from the Editor's: a toggle can change the group, and the group decides the copy rows.
    void refresh() {
        for (int i = 0; i < 4; ++i) {
            static const int kFlags[] = {PF_MIRROR_LEFT_RIGHT, PF_MIRROR_TOP_BOTTOM, PF_MIRROR_DIAG_NW_SE, PF_MIRROR_DIAG_SW_NE};
            mirror_[i].setOn((e_.mirrors & kFlags[i]) != 0);
        }
        const int t = e_.symmetry_turns();
        turnGroup_.select(*turn_[t == 4 ? 2 : t == 2 ? 1 : 0]);
        int x2 = 0, y2 = 0;
        e_.SymmetryCentre(x2, y2);
        if (parseHalfTiles(cx_.text()) != x2) cx_.setText(halfTiles(x2));
        if (parseHalfTiles(cy_.text()) != y2) cy_.setText(halfTiles(y2));
        rebuildCopies();
        refreshNote();
        place();
        invalidate();
    }

private:
    void centreTyped() {
        const int x2 = parseHalfTiles(cx_.text()), y2 = parseHalfTiles(cy_.text());
        if (x2 < 0 || y2 < 0) return;
        e_.SetSymmetryCentre(x2, y2);
        symmetrySaved();
        refreshNote();
    }

    void refreshNote() {
        std::wstring n;
        if (!e_.last_refusal.empty()) n = widen(e_.last_refusal) + L" ";
        const int copies = int(e_.SymmetryCopies().size());
        const int group = int(e_.SymmetryGroupOps().size());
        if (group <= 1) n += pfe::tr(L"No symmetry: an edit is made once.");
        else n += format(pfe::tr(L"Each edit is made %d times: here and at %ls. The centre snaps to whole and half tiles."), copies + 1,
                         copies == 1 ? pfe::tr(L"1 copy") : format(pfe::tr(L"%d copies"), copies).c_str());
        note_.setText(n);
    }

    struct CopyRow {
        int op = 0;
        kit::CheckBox on;
        std::vector<std::unique_ptr<kit::Label>> heads;      // "1 →": the player whose units the drop-down's are
        std::vector<std::unique_ptr<kit::Dropdown>> owners;  // one per player in use
    };

    void rebuildCopies() {
        for (auto& r : rows_) {
            remove(r->on);
            for (auto& d : r->owners) remove(*d);
            for (auto& h : r->heads) remove(*h);
        }
        rows_.clear();
        players_ = e_.PlayersInUse();
        std::vector<kit::DropdownItem> items;
        for (int p = 0; p < 8; ++p) {
            kit::DropdownItem it;
            it.label = format(pfe::tr(L"Player %d"), p + 1);
            it.swatch = playerColour(p);
            items.push_back(std::move(it));
        }
        for (int op : e_.SymmetryGroupOps()) {
            if (op == pfwin::kSymIdentity) continue;
            auto r = std::make_unique<CopyRow>();
            r->op = op;
            r->on.setLabel(widen(pfwin::SymOpName(op)));
            r->on.setOn(e_.SymmetryCopyOn(op));
            r->on.setPlainLabel(true);
            r->on.onChange = [this, op](bool on) {
                e_.SetSymmetryCopyOn(op, on);
                symmetrySaved();
                refreshNote();
            };
            add(r->on, {});
            for (int p : players_) {
                auto h = std::make_unique<kit::Label>(format(L"%d \x2192", p + 1), kit::LabelTone::Dim);
                add(*h, {});
                r->heads.push_back(std::move(h));
                auto d = std::make_unique<kit::Dropdown>(items, e_.SymmetryOwner(op, p));
                d->onChange = [this, op, p](int v) {
                    // Picking what the default already gives clears the setting, so it follows the players in use.
                    e_.SetSymmetryOwner(op, p, v == e_.DefaultSymmetryOwner(op, p) ? -1 : v);
                    symmetrySaved();
                };
                add(*d, {});
                r->owners.push_back(std::move(d));
            }
            rows_.push_back(std::move(r));
        }
    }

    // Lays the sheet out at its width (the card's: narrow, so the copies' owners wrap two to a line); the height used.
    int place() {
        const int labelW = kit::px(64), rowH = kit::px(kit::kFormRowH), fieldH = kit::px(kit::kFieldH);
        const int w = std::max(width(), kit::px(300)), gap = kit::px(8);
        int y = 0;
        auto field = [&](int top) { return top + (rowH - fieldH) / 2; };
        mirrorLabel_.setFrame({0, y, labelW, y + rowH});
        const int mw = (w - labelW) / 2;
        for (int i = 0; i < 4; ++i) {
            const int x = labelW + (i % 2) * mw, top = y + (i / 2) * rowH;
            mirror_[i].setFrame({x, field(top), x + mw, field(top) + fieldH});
        }
        y += 2 * rowH;
        turnLabel_.setFrame({0, y, labelW, y + rowH});
        const int tw = (w - labelW) / 3;
        for (int i = 0; i < 3; ++i) turn_[i]->setFrame({labelW + i * tw, field(y), labelW + (i + 1) * tw, field(y) + fieldH});
        y += rowH;
        centreLabel_.setFrame({0, y, labelW, y + rowH});
        const int nw = kit::px(64);
        cx_.setFrame({labelW, field(y), labelW + nw, field(y) + fieldH});
        cy_.setFrame({labelW + nw + gap, field(y), labelW + 2 * nw + gap, field(y) + fieldH});
        middle_.setFrame({labelW + 2 * (nw + gap), field(y) - kit::px(2), std::min(w, labelW + 2 * (nw + gap) + kit::px(96)), field(y) + fieldH + kit::px(2)});
        y += rowH;
        const int noteH = std::max(kit::px(20), kit::px(18) * int((note_.text().size() * kit::px(7)) / std::max(1, w - labelW) + 1));
        note_.setFrame({labelW, y, w, y + noteH});
        y += noteH + kit::px(8);
        copiesLabel_.setVisible(!rows_.empty());
        copiesLabel_.setFrame({0, y, labelW, y + rowH});
        const int per = 2, cellW = (w - labelW) / per, headW = kit::px(34);
        for (auto& r : rows_) {
            r->on.setFrame({labelW, field(y), w, field(y) + fieldH});
            y += rowH;
            for (size_t i = 0; i < r->owners.size(); ++i) {
                const int x = labelW + int(i % per) * cellW;
                if (i > 0 && i % per == 0) y += rowH;
                r->heads[i]->setFrame({x + kit::px(18), y, x + kit::px(18) + headW, y + rowH});
                r->owners[i]->setFrame({x + kit::px(18) + headW, field(y), x + cellW - gap, field(y) + fieldH});
            }
            if (!r->owners.empty()) y += rowH;
        }
        return y;
    }

    Editor& e_;
    kit::Label mirrorLabel_, turnLabel_, centreLabel_, copiesLabel_, note_;
    kit::CheckBox mirror_[4];
    kit::RadioGroup turnGroup_;
    std::unique_ptr<kit::RadioButton> turn_[3];
    kit::TextField cx_, cy_;
    kit::Button middle_;
    std::vector<int> players_;
    std::vector<std::unique_ptr<CopyRow>> rows_;
};

void toggleTurns(int turns) {
    Editor& e = E();
    e.SetSymmetryTurns(e.symmetry_turns() == turns ? 1 : turns);
    symmetryChanged();
}

void addCommands() {
    defineCommand("sym.turn2", "Turn &Half Way Round", "Edit/&Symmetry", {"F9"}, [] { toggleTurns(2); }, haveDoc,
                  [] { return haveDoc() && E().symmetry_turns() == 2; });
    defineCommand("sym.turn4", "Turn in &Quarters", "Edit/&Symmetry", {"Shift+F9"}, [] { toggleTurns(4); }, haveDoc,
                  [] { return haveDoc() && E().symmetry_turns() == 4; });
    defineCommand("sym.none", "&None", "Edit/&Symmetry", {"Shift+F5"}, [] { E().ToggleMirror(PF_MIRROR_NONE), symmetryChanged(); },
                  haveDoc, [] { return haveDoc() && E().SymmetryGroupOps().size() <= 1; });
    defineCommand("sym.pickCentre", "&Pick the Centre on the Map", "Edit/&Symmetry", {"Shift+F7"}, [] {
            E().picking_symmetry_centre = true;
            app().status(L"Click where the symmetry centre goes. It snaps to whole and half tiles. Esc cancels.");
            app().editorChanged();
        });
    defineCommand("sym.middle", "Centre on the &Middle of the Map", "Edit/&Symmetry", {"Shift+F8"},
                  [] { E().SetSymmetryCentre(-1, -1), symmetryChanged(); }, haveDoc,
                  [] { return haveDoc() && E().SymmetryCentreIsDefault(); });
    defineCommand("sym.options", "Symmetry &Options", "Edit/&Symmetry", {"Ctrl+Shift+M"}, [] { showSymmetryOptions(); }, haveDoc,
                  [] { return symmetryOptionsShown(); });
    menuGapBefore("sym.turn2");
    menuGapBefore("sym.none");
    menuGapBefore("sym.options");
}

MoreCommands reg(addCommands);

}  // namespace

// ------------------------------------------------------------------ on the map

namespace {
constexpr draw::Color kAxisInk = draw::rgb(74, 209, 255);
constexpr draw::Color kWhite_ = draw::rgb(255, 255, 255);
constexpr draw::Color kCopyOk = draw::rgb(96, 220, 120);
constexpr draw::Color kCopyRefused = draw::rgb(240, 80, 70);
}  // namespace

bool MapView::pickSymmetryCentre(draw::Point p) {
    Editor* e = ed();
    if (!e || !e->picking_symmetry_centre) return false;
    const double px = std::max(1, pf_view_tile_px(view_));
    const draw::Point o = centring();
    // To the nearest half tile: a tile's middle or the edge between two.
    const int x2 = int(std::lround(2 * (pf_view_scroll_x(view_) + (p.x - o.x) / px)));
    const int y2 = int(std::lround(2 * (pf_view_scroll_y(view_) + (p.y - o.y) / px)));
    e->picking_symmetry_centre = false;
    e->SetSymmetryCentre(std::max(0, x2), std::max(0, y2));
    int cx2 = 0, cy2 = 0;
    e->SymmetryCentre(cx2, cy2);
    symmetryChanged();
    app().status(format(pfe::tr(L"Put the symmetry centre at %ls, %ls"), halfTiles(cx2).c_str(), halfTiles(cy2).c_str()));
    invalidate();
    return true;
}

void MapView::drawSymmetry(draw::Canvas& c) {
    Editor* e = ed();
    pf_map* m = map();
    if (!e || !m) return;
    const std::vector<int> group = e->SymmetryGroupOps();
    if (group.size() <= 1 && !e->picking_symmetry_centre) return;
    const int w = pf_map_width(m), h = pf_map_height(m);
    const draw::Rect origin = tileRect(0, 0, 0, 0);
    const int px = pf_view_tile_px(view_);
    // Half tiles to pixels.
    auto at = [&](int x2, int y2) { return draw::Point{origin.left + x2 * px / 2, origin.top + y2 * px / 2}; };
    int cx2 = 0, cy2 = 0;
    e->SymmetryCentre(cx2, cy2);

    // The axis of each mirror in the group, through the centre and cut at the map's edge. A mirror the others make
    // (two mirrors and a turn) is drawn too: it is as much a place the edit is repeated across.
    auto axis = [&](int dx, int dy) {
        if (!showSymmetryAxes) return;  // (View > Display > Symmetry Axes)
        double t0 = -1e9, t1 = 1e9;
        auto clip = [&](int d, int c0, int limit) {
            if (d == 0) return;
            const double a = double(-c0) / d, b = double(limit - c0) / d;
            t0 = std::max(t0, std::min(a, b));
            t1 = std::min(t1, std::max(a, b));
        };
        clip(dx, cx2, 2 * w);
        clip(dy, cy2, 2 * h);
        if (t0 > t1) return;
        const draw::Point a = at(int(cx2 + t0 * dx), int(cy2 + t0 * dy)), b = at(int(cx2 + t1 * dx), int(cy2 + t1 * dy));
        c.line(a.x, a.y, b.x, b.y, kAxisInk, 1, draw::LineStyle::Dot);
    };
    for (int op : group) {
        if (op == pfwin::kSymLeftRight) axis(0, 1);
        if (op == pfwin::kSymTopBottom) axis(1, 0);
        if (op == pfwin::kSymDiagonal) axis(1, 1);
        if (op == pfwin::kSymAntiDiagonal) axis(1, -1);
    }
    // The centre: a ring, with a spoke for each turn position.
    const draw::Point ctr = at(cx2, cy2);
    const int rad = std::max(5, px / 3);
    if (showSymmetryAxes || e->picking_symmetry_centre) {
    c.ellipse({ctr.x - rad, ctr.y - rad, ctr.x + rad + 1, ctr.y + rad + 1}, draw::kNone, kAxisInk);
    const int turns = std::any_of(group.begin(), group.end(), [](int op) { return op == pfwin::kSymTurn90; }) ? 4
                      : std::any_of(group.begin(), group.end(), [](int op) { return op == pfwin::kSymTurn180; }) ? 2
                                                                                                                  : 0;
    static const int kSpokes[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    for (int i = 0; i < turns; i += (turns == 2 ? 2 : 1))
        c.line(ctr.x, ctr.y, ctr.x + kSpokes[i][0] * rad, ctr.y + kSpokes[i][1] * rad, kAxisInk, 2);
    }

    // Where a click would set the centre.
    if (e->picking_symmetry_centre) {
        const double tpx = std::max(1, px);
        const draw::Point o = centring();
        const int x2 = int(std::lround(2 * (pf_view_scroll_x(view_) + (pointer_.x - o.x) / tpx)));
        const int y2 = int(std::lround(2 * (pf_view_scroll_y(view_) + (pointer_.y - o.y) / tpx)));
        const draw::Point p = at(x2, y2);
        c.line(p.x - 2 * rad, p.y, p.x + 2 * rad, p.y, kWhite_, 2);
        c.line(p.x, p.y - 2 * rad, p.x, p.y + 2 * rad, kWhite_, 2);
    }

    // The copies of what the pointer would do, as outlines: the brush, the unit, the fragment.
    if (hoverX_ < 0 || drag_ == Drag::Pan) return;
    const std::vector<int> copies = e->SymmetryCopies();
    auto each = [&](pfwin::TileRect src, auto&& fn) {
        for (int op : copies) {
            pfwin::TileRect r;
            if (e->SymmetryRect(op, src, r)) fn(op, r);
        }
    };
    auto rect = [&](const pfwin::TileRect& r) { return tileRect(r.x, r.y, r.w, r.h); };
    if (e->pasting()) {
        const pfwin::TileRect frag = e->ClipboardBounds();
        each({hoverX_, hoverY_, frag.w, frag.h}, [&](int, const pfwin::TileRect& r) { c.frame(rect(r), kAxisInk, 2, draw::LineStyle::Dash); });
    } else if (e->tool() == Tool::kPlace) {
        int ox = 0, oy = 0, fw = 1, fh = 1;
        e->PlaceOrigin(hoverX_, hoverY_, e->placing_type, ox, oy);
        pf_map_unit_footprint(m, e->placing_type, &fw, &fh);
        const int forced = pf_unit_default_owner(e->placing_type);
        each({ox, oy, fw, fh}, [&](int op, const pfwin::TileRect& r) {
            if (r.x == ox && r.y == oy) return;
            const int owner = forced >= 0 ? forced : e->SymmetryOwner(op, e->placing_owner);
            const int type = e->TypeForOwner(e->placing_type, owner, r.x, r.y);
            const bool ok = e->PlacementRefusal(r.x, r.y, type).empty();
            const draw::Rect pr = rect(r);
            if (auto spr = unitSprite(type, paletteOwner(type, owner)); spr && spr->width() > 0) {
                const int sw = spr->width() * px / 32, sh = spr->height() * px / 32;
                const int mx = (pr.left + pr.right) / 2, my = (pr.top + pr.bottom) / 2;
                c.bitmap(*spr, {0, 0, spr->width(), spr->height()}, {mx - sw / 2, my - sh / 2, mx - sw / 2 + sw, my - sh / 2 + sh}, px < 32, 110);
            }
            c.frame(pr, ok ? kCopyOk : kCopyRefused, 2, draw::LineStyle::Dash);
        });
    } else if (e->tool() == Tool::kPaint || e->tool() == Tool::kWalkable) {
        const bool walkable = e->tool() == Tool::kWalkable;
        const int shape = e->brush_shape;
        const int size = shape == Editor::kShapeFill ? 1 : walkable ? e->MovementBrushSize() : e->brush_size;
        if (!walkable && size == PF_BRUSH_SIZE_CORNER && shape != Editor::kShapeFill) {
            int ccx = 0, ccy = 0;
            if (!cornerAt(pointer_, ccx, ccy)) return;
            const int arm = std::max(3, px / 4);
            for (int op : copies) {
                int qx = 0, qy = 0;
                pfwin::SymTransformCorner(op, cx2, cy2, ccx, ccy, qx, qy);
                if (qx < 0 || qy < 0 || qx > w || qy > h) continue;
                const draw::Point q = at(2 * qx, 2 * qy);
                c.frame({q.x - arm, q.y - arm, q.x + arm, q.y + arm}, kAxisInk, 2);
            }
            return;
        }
        // The copies of the brush's centre tile carry the brush, as the Editor paints them.
        const int r = (size - 1) / 2;
        const bool round = (shape == PF_BRUSH_CIRCLE || shape == PF_BRUSH_SCATTER) && size > 1;
        each({hoverX_, hoverY_, 1, 1}, [&](int, const pfwin::TileRect& t) {
            const draw::Rect pr = tileRect(t.x - r, t.y - r, size, size);
            if (round) c.ellipse(pr, draw::kNone, kAxisInk);
            else c.frame(pr, kAxisInk, 2, draw::LineStyle::Dash);
        });
    }
}

// The Symmetry Options card (StarDraft's SHL-122): over the map, applied as it changes, following the map in front.
namespace {
class SymmetryCardContent : public draw::View {
public:
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kit::theme().panel); }
    void resized() override {
        if (sheet_) sheet_->setFrame({FloatingCard::pad(), FloatingCard::pad(), width() - FloatingCard::pad(), height() - FloatingCard::pad()});
    }
    // The sheet for the map in front (another map: a sheet of its own); its height.
    int sync() {
        Editor* e = app().ed();
        if (!e) {
            if (sheet_) remove(*sheet_), sheet_.reset();
            return kit::px(40);
        }
        if (!sheet_ || &sheet_->editor() != e) {
            if (sheet_) remove(*sheet_);
            sheet_ = std::make_unique<SymmetrySheet>(*e);
            add(*sheet_, {0, 0, kWidth(), kit::px(400)});
        } else {
            sheet_->refresh();
        }
        sheet_->setFrame({FloatingCard::pad(), FloatingCard::pad(), FloatingCard::pad() + kWidth(), FloatingCard::pad() + kit::px(400)});
        return sheet_->preferredHeight() + 2 * FloatingCard::pad();
    }
    static int kWidth() { return kit::px(400); }

private:
    std::unique_ptr<SymmetrySheet> sheet_;
};

SymmetryCardContent& symmetryContent() {
    static SymmetryCardContent c;
    return c;
}
FloatingCard& symmetryCard() {
    static FloatingCard card(L"Symmetry Options", symmetryContent(), [] { app().editorChanged(); });
    return card;
}
bool symmetryCardShown() { return app().main && symmetryCard().isShown(); }

void refreshSymmetryCard() {
    if (!symmetryCardShown()) return;
    if (!app().doc()) return symmetryCard().closeCard();
    const int h = symmetryContent().sync();
    symmetryCard().resizeContent({SymmetryCardContent::kWidth() + 2 * FloatingCard::pad(), h});
}
}  // namespace

void showSymmetryOptions() {
    if (!app().doc() || !app().main) return;
    if (symmetryCardShown()) return symmetryCard().closeCard();
    app().ed()->last_refusal.clear();
    const int h = symmetryContent().sync();
    symmetryCard().show({SymmetryCardContent::kWidth() + 2 * FloatingCard::pad(), h});
}

void symmetryDocumentChanged() { refreshSymmetryCard(); }

bool symmetryOptionsShown() { return symmetryCardShown(); }

}  // namespace pfapp
