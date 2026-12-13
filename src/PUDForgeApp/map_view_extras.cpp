// The map view's smaller parts, after StarDraft's: the arrow keys move the selected units (OBJ-25), a stack of units
// is gone round with a second click and listed with Alt (OBJ-23), Esc ends a stroke before anything else (VIEW-15),
// Ctrl+Space held shows the whole map (VIEW-29), the in-game view (VIEW-30), the grid's bigger cells (VIEW-31), the
// zone round a gold mine (OBJ-81), the resize handles' cursors (VIEW-17), Copy Position (VIEW-78) and the mark at the
// pointer that says what a held key does there (map_mod_mark.inc). The rules are in PUDForgeEditor/unit_tools.*.

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>

#include "app_commands.h"
#include "dialog_kit.h"
#include "form.h"
#include "label.h"
#include "main_window.h"
#include "sdl_host.h"
#include "map_view.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "tips.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {
// What the game shows of the map at 640 x 480: the HUD's panel on the left and the borders leave 448 x 448 pixels.
constexpr int kGameTiles = 14;
constexpr draw::Color kZone = draw::rgb(240, 80, 70);

std::wstring unitName(int type) {
    const char* n = pf_unit_name(type);
    return n ? widen(n) : format(pfe::tr(L"Unit %d"), type);
}
}  // namespace

// ------------------------------------------------------------------ units: the arrows, the stack

bool MapView::unitArrowKey(const draw::KeyEvent& k) {
    Editor* e = ed();
    if (!e || e->mode() != Mode::kUnit || !e->HasSelection() || e->pasting() || drag_ != Drag::None) return false;
    int dx = 0, dy = 0;
    switch (k.key) {
    case draw::Key::Left: dx = -1; break;
    case draw::Key::Right: dx = 1; break;
    case draw::Key::Up: dy = -1; break;
    case draw::Key::Down: dy = 1; break;
    default: return false;
    }
    // Shift: a step of four tiles, a quarter of a game screen, as far as a base usually needs to go.
    const int step = (k.mods & draw::kShift) ? 4 : 1;
    if (nudger_.nudge(*e, dx * step, dy * step, SDL_GetTicks())) {
        app().mapEdited();
        app().editorChanged();
    } else if (!e->last_refusal.empty()) {
        app().status(widen(e->last_refusal), 1);
    }
    invalidate();
    return true;
}

int MapView::stackPress(const draw::MouseEvent& m, int tx, int ty) {
    Editor* e = ed();
    cyclePending_ = false;
    const std::vector<int> stack = pfe::unitsAt(map(), tx, ty);
    if (stack.empty()) return -1;
    if ((m.mods & draw::kAlt) && stack.size() >= 2) {
        // The stack as a menu, top first: the units under one another are otherwise only reached one click at a time.
        host()->capture(*this, false);
        std::vector<kit::MenuItem> items;
        for (int index : stack) {
            pf_unit u{};
            if (pf_map_unit(map(), index, &u) != PF_OK) continue;
            kit::MenuItem it;
            it.label = unitName(u.type) + L", " + widen(pfe::unitsListOwner(u.owner));
            it.checked = e->selected().count(index) != 0;
            it.run = [this, index] {
                if (!ed()) return;
                ed()->SelectOnly(index);
                app().editorChanged();
                invalidate();
            };
            items.push_back(std::move(it));
        }
        contextMenu(*this, m.pt, std::move(items), pfe::tr(L"the stack"));
        return -2;
    }
    // A click on the selected unit of a stack: the next one when the button comes up with no move.
    if (!(m.mods & draw::kShift) && stack.size() >= 2 && e->selected().size() == 1 &&
        std::find(stack.begin(), stack.end(), *e->selected().begin()) != stack.end()) {
        cyclePending_ = true;
        cycleX_ = tx, cycleY_ = ty;
        return *e->selected().begin();
    }
    return stack.front();
}

void MapView::stackRelease(bool moved) {
    Editor* e = ed();
    const bool cycle = std::exchange(cyclePending_, false);
    if (!e || !cycle || moved || e->selected().size() != 1) return;
    const int next = pfe::nextInStack(map(), cycleX_, cycleY_, *e->selected().begin());
    if (next < 0) return;
    e->SelectOnly(next);
    pf_unit u{};
    if (pf_map_unit(map(), next, &u) == PF_OK) app().status(format(pfe::tr(L"%ls (the next unit of the stack)"), unitName(u.type).c_str()));
}

// ------------------------------------------------------------------ Esc, the overview, the in-game view

bool MapView::escapeStroke() {
    // A shape or a lasso is put down by leaveActiveTool (no edit); a stroke ends here as the one undo step it is.
    if (drag_ == Drag::None || drag_ == Drag::Pan || drag_ == Drag::Shape || drag_ == Drag::Lasso || drag_ == Drag::Resize) return false;
    const bool edits = drag_ == Drag::Paint || drag_ == Drag::Spray || drag_ == Drag::Place || drag_ == Drag::Stamp || drag_ == Drag::Move;
    endDrag();
    if (edits) app().status(pfe::tr(L"Stroke ended"));
    return true;
}

bool MapView::overviewKey(const draw::KeyEvent& k) {
    if (k.key != draw::Key::Space || !doc_) return false;
    if (k.down) {
        if (overview_.on) return true;  // (the key repeats)
        if (k.repeat || !(k.mods & draw::kCtrl) || (k.mods & draw::kAlt) || drag_ != Drag::None) return false;
        overview_.on = true;
        overview_.before = camNow();
        const double px = std::max(1, pf_view_tile_px(view_));
        overview_.tilesW = width() / px, overview_.tilesH = height() / px;
        overview_.pressAt = pointer_;
        stopGlide();
        pf_view_fit(view_, 0);
        app().viewChanged();
        app().status(pfe::tr(L"The whole map. Release Space to go to the outline; keep the mouse still to go back."));
        invalidate();
        return true;
    }
    if (!overview_.on) return false;
    overview_.on = false;
    // Where the outline is, at the zoom there was; a mouse that did not move: the view that was.
    double cx = overview_.before.cx, cy = overview_.before.cy;
    if (std::abs(pointer_.x - overview_.pressAt.x) > 3 || std::abs(pointer_.y - overview_.pressAt.y) > 3) mapPoint(pointer_, cx, cy);
    pf_view_set_zoom(view_, int(std::lround(overview_.before.zoom)));
    const double px = std::max(1, pf_view_tile_px(view_));
    pf_view_set_scroll(view_, cx - width() / 2.0 / px, cy - height() / 2.0 / px);
    pf_view_clamp(view_);
    storeCamera();
    app().viewChanged();
    app().status(L"");
    invalidate();
    return true;
}

void MapView::drawOverview(draw::Canvas& c) {
    if (!overview_.on) return;
    double fx = 0, fy = 0;
    mapPoint(pointer_, fx, fy);
    const double px = std::max(1, pf_view_tile_px(view_));
    const Rect o = tileRect(0, 0, 1, 1);
    const int w = int(overview_.tilesW * px), h = int(overview_.tilesH * px);
    const int x = o.left + int((fx - overview_.tilesW / 2) * px), y = o.top + int((fy - overview_.tilesH / 2) * px);
    const Rect r{x, y, x + w, y + h};
    c.fill(r, kit::theme().accent, 36);
    c.frame(r, draw::rgb(255, 255, 255), 2);
}

void MapView::inGameView() {
    if (!doc_) return;
    if (inGame_) {
        inGame_ = false;
        app().status(pfe::tr(L"In-game view ended"));
        return invalidate();
    }
    const Cam now = camNow();
    const int x = std::clamp(int(std::lround(now.cx - kGameTiles / 2.0)), 0, std::max(0, mapW_ - kGameTiles));
    const int y = std::clamp(int(std::lround(now.cy - kGameTiles / 2.0)), 0, std::max(0, mapH_ - kGameTiles));
    stopGlide();
    pf_view_fit_rect(view_, x, y, kGameTiles, kGameTiles);
    pf_view_clamp(view_);
    inGame_ = true;
    inGameZoom_ = pf_view_zoom(view_);
    storeCamera();
    app().viewChanged();
    app().status(format(pfe::tr(L"In-game view: the frame is what the game shows at 640 x 480 (%d x %d tiles). Another zoom ends it."), kGameTiles,
                        kGameTiles));
    invalidate();
}

// ------------------------------------------------------------------ the marks over the map

void MapView::drawExtras(draw::Canvas& c) {
    Editor* e = ed();
    int x0 = 0, y0 = 0, cols = 0, rows = 0;
    pf_view_region(view_, &x0, &y0, &cols, &rows);
    // A grid of bigger cells (the core draws the one-tile grid with the chunks).
    if (e->show_grid && (e->grid_cell_w > 1 || e->grid_cell_h > 1)) {
        const Rect all = tileRect(0, 0, mapW_, mapH_);
        const draw::Color ink = draw::rgb(255, 255, 255);
        const int cw = std::max(1, e->grid_cell_w), ch = std::max(1, e->grid_cell_h);
        for (int x = x0; x <= std::min(mapW_, x0 + cols); ++x)
            if (((x - e->grid_offset_x) % cw + cw) % cw == 0) {
                const Rect t = tileRect(x, 0, 1, 1);
                c.fill({t.left, all.top, t.left + 1, all.bottom}, ink, 110);
            }
        for (int y = y0; y <= std::min(mapH_, y0 + rows); ++y)
            if (((y - e->grid_offset_y) % ch + ch) % ch == 0) {
                const Rect t = tileRect(0, y, 1, 1);
                c.fill({all.left, t.top, all.right, t.top + 1}, ink, 110);
            }
    }
    if (showMineZones)
        for (const pfwin::TileRect& z : pfe::mineZones(map())) {
            const Rect r = tileRect(z.x, z.y, z.w, z.h);
            c.fill(r, kZone, 34);
            c.frame(r, kZone, 1, draw::LineStyle::Dash);
        }
    if (inGame_) {
        // Any zoom but the one it set ends it; a pan keeps it (the frame goes with the view's middle).
        if (pf_view_zoom(view_) != inGameZoom_) {
            inGame_ = false;
        } else {
            const Cam now = camNow();
            const double px = std::max(1, pf_view_tile_px(view_));
            const Rect o = tileRect(0, 0, 1, 1);
            const int x = o.left + int((now.cx - kGameTiles / 2.0) * px), y = o.top + int((now.cy - kGameTiles / 2.0) * px);
            const int s = int(kGameTiles * px);
            c.frame({x, y, x + s, y + s}, kit::theme().accentBright, 2);
            const std::wstring label = pfe::tr(L"In-game view");
            c.text({x + kit::px(6), y + kit::px(4), x + s, y + kit::px(24)}, label, kit::theme().accentBright, draw::kLeft);
        }
    }
}

void MapView::drawModMark(draw::Canvas& c) {
    Editor* e = ed();
    if (!e || !host() || hoverX_ < 0 || resize_.on || overview_.on || (drag_ != Drag::None && drag_ != Drag::Shape)) return;
    const unsigned mods = host()->modifiers();
    const bool shift = mods & draw::kShift, ctrl = mods & draw::kCtrl, alt = mods & draw::kAlt;
    if (!shift && !ctrl && !alt) return;
    int mark = -1;
    if (e->pasting()) return;
    switch (e->mode()) {
    case Mode::kTerrain:
        if (Editor::IsTerrainSelectTool(e->tool())) {
            if (!e->terrain_selection().empty()) mark = shift ? int(UiIcon::Add) : alt ? int(UiIcon::Remove) : -1;
            if (ctrl && e->tool() != Tool::kWand) mark = int(UiIcon::Pipette);
        } else if (e->tool() == Tool::kShape) {
            if (ctrl && drag_ == Drag::None) mark = int(UiIcon::Pipette);
            else if (shift) {
                const pfwin::ShapeKind k = e->shape_kind;
                mark = k == pfwin::ShapeKind::kLine ? int(UiIcon::Lock)
                       : k == pfwin::ShapeKind::kRect || k == pfwin::ShapeKind::kRectFilled ? int(UiIcon::ShapeSquare)
                                                                                           : int(UiIcon::ShapeCircle);
            }
        } else if (ctrl) {
            mark = int(UiIcon::Pipette);
        } else if (shift && e->tool() == Tool::kPaint) {
            if (e->brush_shape == Editor::kShapeFill && !e->BrushIsCustom()) mark = int(UiIcon::SelectAll);
            else if (e->brush_shape == PF_BRUSH_SQUARE || e->brush_shape == PF_BRUSH_CIRCLE) mark = int(UiIcon::Lock);
        }
        break;
    case Mode::kUnit: {
        const int hit = pf_map_unit_at(map(), hoverX_, hoverY_);
        if (ctrl) {
            if (hit >= 0) mark = int(UiIcon::Pipette);
        } else if (alt && e->tool() == Tool::kSelect && pfe::unitsAt(map(), hoverX_, hoverY_).size() > 1) {
            mark = int(UiIcon::Log);
        } else if (shift && e->tool() == Tool::kSelect && e->HasSelection()) {
            mark = hit >= 0 && e->selected().count(hit) ? int(UiIcon::Remove) : int(UiIcon::Add);
        }
        break;
    }
    case Mode::kMovement:
        if (ctrl) mark = int(UiIcon::Pipette);
        break;
    }
    if (mark < 0) return;
    const kit::Theme& t = kit::theme();
    const int s = kit::px(20), x = pointer_.x + kit::px(14), y = pointer_.y + kit::px(14);
    c.roundBox({x, y, x + s, y + s}, t.panel, t.borderStrong, float(kit::px(4)));
    c.icon({x, y, x + s, y + s}, mark, t.text, kit::px(16));
}

bool MapView::resizeCursor(draw::Point p, draw::Cursor& out) const {
    if (!resize_.on) return false;
    using H = Editor::ResizeHandle;
    const H h = resize_.handle != H::kNone ? resize_.handle : resizeHandleAt(p);
    switch (h) {
    case H::kLeft:
    case H::kRight: out = draw::Cursor::SizeWE; return true;
    case H::kTop:
    case H::kBottom: out = draw::Cursor::SizeNS; return true;
    case H::kTopLeft:
    case H::kBottomRight: out = draw::Cursor::SizeNWSE; return true;
    case H::kTopRight:
    case H::kBottomLeft: out = draw::Cursor::SizeNESW; return true;
    case H::kMove: out = draw::Cursor::SizeAll; return true;
    default: return false;
    }
}

// ------------------------------------------------------------------ the commands

namespace {

bool haveDoc() { return app().doc() != nullptr; }
Editor& E() { return *app().ed(); }
MapView& view() { return app().main->mapView(); }

void setGrid(int w, int h, int ox, int oy) {
    Editor& e = E();
    e.grid_cell_w = std::max(1, w), e.grid_cell_h = std::max(1, h);
    e.grid_offset_x = ox, e.grid_offset_y = oy;
    e.show_grid = true;
    view().redrawAll();
    app().editorChanged();
}

void customGrid() {
    Editor& e = E();
    kit::TextField fw, fh, fx, fy;
    fw.setText(std::to_wstring(e.grid_cell_w));
    fh.setText(std::to_wstring(e.grid_cell_h));
    fx.setText(std::to_wstring(e.grid_offset_x));
    fy.setText(std::to_wstring(e.grid_offset_y));
    kit::Label why;
    why.setTone(kit::LabelTone::Dim);
    why.setText(pfe::tr(L"In tiles: a cell 1 to 128, an offset 0 to 127."));
    kit::Form form;
    form.setLabelWidth(90);
    form.addRow(pfe::tr(L"Width"), fw);
    form.addRow(pfe::tr(L"Height"), fh);
    form.addRow(pfe::tr(L"Offset x"), fx);
    form.addRow(pfe::tr(L"Offset y"), fy);
    form.addRow(L"", why);
    const int w = kit::px(320);
    form.setFrame({0, 0, w, 0});
    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{pfe::tr(L"OK"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    auto num = [](const kit::TextField& f, int lo, int hi, int& out) {
        try {
            size_t used = 0;
            const int v = std::stoi(f.text(), &used);
            if (used != f.text().size() || v < lo || v > hi) return false;
            out = v;
            return true;
        } catch (...) {
            return false;
        }
    };
    int cw = 1, ch = 1, ox = 0, oy = 0;
    auto check = [&] {
        const bool ok = num(fw, 1, 128, cw) && num(fh, 1, 128, ch) && num(fx, 0, 127, ox) && num(fy, 0, 127, oy);
        d.setEnabledFor(1, ok);
        why.setTone(ok ? kit::LabelTone::Dim : kit::LabelTone::Warn);
    };
    for (kit::TextField* f : {&fw, &fh, &fx, &fy}) f->onChange = check;
    check();
    fw.focus();
    if (runDialog(d, pfe::tr(L"Custom Grid"), w, form.contentHeight()) != 1) return;
    check();
    setGrid(cw, ch, ox, oy);
}

void addCommands() {
    // View > Grid Size (VIEW-31): the cells in tiles, Ctrl+K and the digit; Custom is any size and where it starts.
    for (int n : {1, 2, 4, 8})
        defineCommand("view.gridSize." + std::to_string(n), n == 1 ? std::string("&1 Tile") : "&" + std::to_string(n) + " Tiles", "View/Grid Si&ze",
                      {"Ctrl+K, " + std::to_string(n)}, [n] { setGrid(n, n, 0, 0); }, haveDoc,
                      [n] {
                          return haveDoc() && E().grid_cell_w == n && E().grid_cell_h == n && (n == 1 || (E().grid_offset_x == 0 && E().grid_offset_y == 0));
                      },
                      true);
    defineCommand("view.gridCustom", "&Custom...", "View/Grid Si&ze", {}, [] { customGrid(); }, haveDoc, [] {
        if (!haveDoc()) return false;
        const Editor& e = E();
        const int w = e.grid_cell_w;
        const bool fixed = w == e.grid_cell_h && (w == 1 || ((w == 2 || w == 4 || w == 8) && e.grid_offset_x == 0 && e.grid_offset_y == 0));
        return !fixed;
    },
                  true);
    menuGapBefore("view.gridCustom");

    defineCommand("view.inGame", "In-&Game View", "View/&Zoom", {}, [] { view().inGameView(); }, haveDoc,
                  [] { return app().main && view().inGame(); });

    // The map's menu: "x, y" of the selected units, or of the tile the menu was opened on (VIEW-78).
    defineCommand("map.copyPosition", "Copy &Position", "", {}, [] {
        MapView& v = view();
        const int x = v.menuTileX() >= 0 ? v.menuTileX() : v.hoverX(), y = v.menuTileX() >= 0 ? v.menuTileY() : v.hoverY();
        const std::string text = pfe::copyPositionText(E(), x, y);
        if (text.empty()) return app().status(pfe::tr(L"Point at the map, or select units, to copy a position"), 1);
        if (app().host) app().host->setClipboardText(text);
        const int lines = int(std::count(text.begin(), text.end(), '\n')) + 1;
        app().status(lines == 1 ? format(pfe::tr(L"Copied %ls"), widen(text).c_str()) : format(pfe::tr(L"Copied %d positions"), lines));
    },
                  haveDoc);
}

MoreCommands reg(addCommands);

}  // namespace

}  // namespace pfapp
