// The Terrain and Movement panels: a palette of what a stroke lays, and the rows that say how it lays it (shape, size,
// detail, shade, mirrors). The brush itself is the Editor's; these only show it and set it. Also the custom tile
// picker the Terrain palette's last cell opens.

#include "terrain_panel.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <map>

#include "app_commands.h"
#include "button.h"
#include "dialog.h"
#include "icon_button.h"
#include "label.h"
#include "main_window.h"
#include "panel.h"
#include "scroll_view.h"
#include "slider.h"
#include "symmetry_window.h"
#include "text.h"
#include "tips.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

draw::Color fromRgb(uint32_t rgb) { return draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)); }

// A tile's picture, or null when the artwork cannot draw it: a variation a tileset leaves unused is a valid megatile
// whose every pixel is nothing, and drawing it would show a black square as if it were a tile. 32 x 32, or the size
// the Remastered tiles were cut for when they are in: a palette cell is bigger than 32 at most sizes.
std::shared_ptr<draw::Bitmap> tilePicture(const pf_tileset_art* art, int tile) {
    if (!art || tile < 0) return nullptr;
    const int mega = pf_tileset_art_megatile_for(art, uint16_t(tile));
    if (mega < 0 || pf_tileset_art_is_blank(art, mega)) return nullptr;
    if (const int hd = pf_tileset_art_hd_size(art); hd > 0) {
        auto b = std::make_shared<draw::Bitmap>(hd, hd);
        std::fill(b->pixels(), b->pixels() + size_t(hd) * size_t(hd), 0u);
        pf_tileset_art_draw_at(art, mega, hd, b->pixels(), hd);
        // A tile the Remastered sheet holds nothing for leaves it clear (its pixels carry alpha; the game's do not).
        if (std::any_of(b->pixels(), b->pixels() + size_t(hd) * size_t(hd), [](uint32_t p) { return (p >> 24) != 0; })) {
            for (int i = 0; i < hd * hd; ++i) b->pixels()[i] |= 0xFF000000u;
            b->opaque = true;
            b->changed();
            return b;
        }
    }
    auto b = std::make_shared<draw::Bitmap>(32, 32);
    pf_tileset_art_draw(art, mega, b->pixels(), 32);
    // The artwork leaves alpha at zero; the tile is opaque everywhere.
    for (int i = 0; i < 32 * 32; ++i) b->pixels()[i] |= 0xFF000000u;
    b->opaque = true;
    b->changed();
    return b;
}

// The game's pixel art with hard edges; the Remastered tiles, painted, filtered.
void drawPicture(draw::Canvas& c, draw::Bitmap& b, Rect r) {
    const bool painted = b.width() > 32;
    c.nearest(!painted);
    c.bitmap(b, {0, 0, b.width(), b.height()}, r, painted);
    c.nearest(false);
}

// Black on the light classes and white on the dark ones: they run from near black to a pale green, and one ink
// cannot be read on both.
draw::Color inkOn(uint32_t rgb) {
    const int luma = (int(rgb >> 16 & 255) * 299 + int(rgb >> 8 & 255) * 587 + int(rgb & 255) * 114) / 1000;
    return luma > 140 ? draw::rgb(0, 0, 0) : draw::rgb(255, 255, 255);
}

// Wrapped text in the middle of `r`, top to bottom too (kMiddle is one line only).
void centredText(draw::Canvas& c, Rect r, const std::wstring& t, draw::Color col) {
    const draw::Point m = c.measureBox(t, r.width(), draw::kWrap | draw::kCenter);
    const int slack = r.height() - m.y;
    if (slack > 0) r.top += slack / 2;
    c.text(r, t, col, draw::kWrap | draw::kCenter);
}

// ------------------------------------------------------------------ a grid of pictures

// The palettes and the tile picker: square cells, with headings between runs of them. Either the column count holds
// and the cells share the width (a palette: a brush is a texture, big enough to recognise), or the cell size holds and
// the width decides the count (the picker: a thousand tiles four across is not a picker). Sets its own height, so a
// ScrollView around it scrolls it.
class Grid : public draw::View {
public:
    struct Entry {
        int id = -1;
        std::wstring label;  // the tip, or a heading's text
        bool heading = false;
    };

    std::function<void(draw::Canvas&, Rect, int id)> drawCell;
    std::function<void(int id)> onPick;
    std::function<void(int id)> onActivate;  // a double click, or Enter
    std::function<void(draw::Point)> onMenu;  // the right button, anywhere on the grid
    // Alt or Ctrl with the left button (the terrain mask and the patch terrains): true when it was taken.
    std::function<bool(int id, unsigned mods)> onModClick;

    void setColumns(int lo, int hi, int cell100) { lo_ = lo, hi_ = hi, cell100_ = cell100, fixed_ = false, fit(); }
    void setFixedCell(int cell100) { cell100_ = cell100, fixed_ = true, fit(); }
    void setEntries(std::vector<Entry> e) {
        entries_ = std::move(e);
        hot_ = -1;
        fit();
        invalidate();
    }
    const std::vector<Entry>& entries() const { return entries_; }
    void setSelected(int id) {
        if (id != selected_) selected_ = id, invalidate();
    }
    int selected() const { return selected_; }
    // The cell of `id` in the grid's coordinates (empty: none).
    Rect cellOf(int id) const {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (!entries_[i].heading && entries_[i].id == id && i < rects_.size()) return rects_[i];
        return {};
    }

    int heightFor(int w) const {
        std::vector<Rect> r;
        return arrange(w, r);
    }
    // The height down to the end of the first row of tiles (and the heading above it, if any).
    int firstRowHeight(int w) const {
        std::vector<Rect> r;
        const int all = arrange(w, r);
        for (size_t i = 0; i < r.size() && i < entries_.size(); ++i)
            if (!entries_[i].heading) return std::min(all, r[i].bottom + kit::px(2));
        return all;
    }

    void resized() override { fit(); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        // Only what shows: inside a scroll view the grid is far taller than its window, and each picture drawn costs
        // a texture.
        Rect vis{0, 0, width(), height()};
        if (const View* p = parent()) vis = {-frame().left, -frame().top, -frame().left + p->width(), -frame().top + p->height()};
        const int band = std::max(2, kit::px(3));
        for (size_t i = 0; i < entries_.size() && i < rects_.size(); ++i) {
            const Rect r = rects_[i];
            if (r.bottom <= vis.top || r.top >= vis.bottom) continue;
            const Entry& e = entries_[i];
            if (e.heading) {
                c.text({r.left, r.top, r.right, r.bottom}, e.label, t.dim, draw::kLeft | draw::kBottom | draw::kEllipsis);
                continue;
            }
            const bool sel = e.id == selected_;
            if (sel) {
                // A mat of the accent round the picture rather than a heavier outline: two weights of one colour
                // differ by a pixel, which across a grid of pixel art nobody sees.
                c.fill(r, t.accent);
                const Rect in{r.left + band, r.top + band, r.right - band, r.bottom - band};
                c.fill(in, t.panel);
                if (drawCell) drawCell(c, in, e.id);
                c.frame({in.left - 1, in.top - 1, in.right + 1, in.bottom + 1}, t.panel);
            } else {
                if (drawCell) drawCell(c, r, e.id);
                c.frame(r, int(i) == hot_ ? t.borderStrong : t.border, int(i) == hot_ ? 2 : 1);
            }
        }
        if (hasFocus()) {
            const Rect r = cellOf(selected_);
            if (!r.empty()) c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, t.accentBright);
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        switch (e.kind) {
        case MouseKind::Move: {
            const int h = indexAt(e.pt);
            if (h != hot_) hot_ = h, invalidate();
            return true;
        }
        case MouseKind::Leave:
            if (hot_ >= 0) hot_ = -1, invalidate();
            return true;
        case MouseKind::Down:
        case MouseKind::DoubleClick: {
            if (e.button == 1 && e.kind == MouseKind::Down && onMenu) {
                onMenu(e.pt);
                return true;
            }
            if (e.button != 0) return false;
            const int i = indexAt(e.pt);
            if (i < 0) return true;
            const int id = entries_[size_t(i)].id;
            if ((e.mods & (draw::kAlt | draw::kCtrl)) && onModClick && onModClick(id, e.mods)) {
                invalidate();
                return true;
            }
            if (e.kind == MouseKind::DoubleClick && onActivate) {
                setSelected(id);
                onActivate(id);
                return true;
            }
            setSelected(id);
            if (onPick) onPick(id);
            return true;
        }
        default:
            return false;
        }
    }

    bool key(const draw::KeyEvent& k) override {
        if (!k.down) return false;
        using draw::Key;
        if (k.key == Key::Enter || k.key == Key::Space) {
            if (selected_ >= 0 && k.key == Key::Enter && onActivate) onActivate(selected_);
            else if (selected_ >= 0 && onPick) onPick(selected_);
            return true;
        }
        int dx = 0, dy = 0;
        if (k.key == Key::Left) dx = -1;
        else if (k.key == Key::Right) dx = 1;
        else if (k.key == Key::Up) dy = -1;
        else if (k.key == Key::Down) dy = 1;
        else return false;
        // Cells only, in reading order; up and down jump a row's worth by position.
        std::vector<int> cells;
        for (size_t i = 0; i < entries_.size(); ++i)
            if (!entries_[i].heading) cells.push_back(int(i));
        if (cells.empty()) return true;
        int at = 0;
        for (size_t k2 = 0; k2 < cells.size(); ++k2)
            if (entries_[size_t(cells[k2])].id == selected_) at = int(k2);
        int next = at;
        if (dx) next = std::clamp(at + dx, 0, int(cells.size()) - 1);
        else {
            const Rect cur = rects_[size_t(cells[size_t(at)])];
            const int cx = (cur.left + cur.right) / 2;
            int best = -1, bestD = 1 << 30;
            for (size_t k2 = 0; k2 < cells.size(); ++k2) {
                const Rect r = rects_[size_t(cells[k2])];
                if (dy < 0 ? r.top >= cur.top : r.top <= cur.top) continue;
                const int d = std::abs(r.top - cur.top) * 4 + std::abs((r.left + r.right) / 2 - cx);
                if (d < bestD) bestD = d, best = int(k2);
            }
            if (best >= 0) next = best;
        }
        const int id = entries_[size_t(cells[size_t(next)])].id;
        if (id != selected_) {
            setSelected(id);
            if (onPick) onPick(id);
        }
        return true;
    }

    std::wstring tip(draw::Point p) override {
        const int i = indexAt(p);
        return i >= 0 ? entries_[size_t(i)].label : std::wstring();
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return indexAt(a) == indexAt(b); }
    draw::Cursor cursor(draw::Point p) override { return indexAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool focusable() const override { return !entries_.empty(); }
    void focusChanged(bool) override { invalidate(); }

private:
    // The whole sizing rule; returns the height.
    int arrange(int w, std::vector<Rect>& out) const {
        out.assign(entries_.size(), Rect{});
        if (w <= 0) return 0;
        const int gap = kit::px(2), headH = kit::px(22);
        int cols = 1, cell = 0, left = 0;
        if (fixed_) {
            cell = kit::px(cell100_);
            cols = std::max(1, (w + gap) / (cell + gap));
            left = std::max(0, (w - (cols * (cell + gap) - gap)) / 2);  // the rest is margin: never a resampled tile
        } else {
            cols = std::clamp((w + kit::px(cell100_) / 2) / std::max(1, kit::px(cell100_)), lo_, hi_);
            cell = std::max(8, (w - gap * (cols - 1)) / cols);
        }
        int y = 0, col = 0;
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i].heading) {
                if (col) y += cell + gap, col = 0;
                out[i] = {left, y, w - left, y + headH};
                y += headH + gap;
                continue;
            }
            const int x = left + col * (cell + gap);
            out[i] = {x, y, x + cell, y + cell};
            if (++col == cols) col = 0, y += cell + gap;
        }
        if (col) y += cell + gap;
        return std::max(0, y - gap);
    }
    void fit() {
        const int h = arrange(width(), rects_);
        if (h != height()) setSize(width(), h);
    }
    int indexAt(draw::Point p) const {
        for (size_t i = 0; i < rects_.size() && i < entries_.size(); ++i)
            if (!entries_[i].heading && rects_[i].contains(p)) return int(i);
        return -1;
    }

    std::vector<Entry> entries_;
    std::vector<Rect> rects_;
    int lo_ = 3, hi_ = 5, cell100_ = 64;
    bool fixed_ = false;
    int selected_ = -1, hot_ = -1;
};

// ------------------------------------------------------------------ a row of choices

// Segments of one box, each an icon, a word or a mirror's axis, with a tip. Radio rows and the mirror toggles both:
// what a click means is the owner's business; the row only shows which are on.
class Segments : public draw::View {
public:
    static constexpr int kTurnHalf = 16, kTurnQuarter = 32;  // Seg::mirror values past the pf_mirror flags
    struct Seg {
        int icon = -1;
        std::wstring text;
        int mirror = -1;  // a PF_MIRROR_* flag, or kTurnHalf/kTurnQuarter
        std::wstring tip;
        bool on = false;
        bool shown = true;
    };
    std::vector<Seg> segs;
    std::function<void(int)> onClick;

    void setOn(int i, bool on) {
        if (segs[size_t(i)].on != on) segs[size_t(i)].on = on, invalidate();
    }
    void setShown(int i, bool s) {
        if (segs[size_t(i)].shown != s) segs[size_t(i)].shown = s, invalidate();
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const std::vector<int> vis = visibleSegs();
        const int n = int(vis.size()), rad = kit::px(kit::kRadius), over = rad + 2;
        for (int k = 0; k < n; ++k) {
            const Seg& s = segs[size_t(vis[size_t(k)])];
            const Rect r = segRect(k, n);
            const bool hot = vis[size_t(k)] == hot_;
            draw::Color fill = s.on ? t.sel : t.ctl, line = s.on ? t.accentLine : t.border;
            if (hot) fill = s.on ? t.selHot : t.ctlHot, line = s.on ? t.accent : t.borderHot;
            if (hot && down_ == hot_) fill = s.on ? t.sel : t.ctlDown;
            const bool jl = k > 0, jr = k < n - 1;
            c.pushClip(r);
            c.roundBox({r.left - (jl ? over : 0), r.top, r.right + (jr ? over : 0), r.bottom}, fill, line, float(rad));
            if (jr) c.fill({r.right - 1, r.top + 1, r.right, r.bottom - 1}, t.border);
            c.popClip();
            // The on face is the pale sel in the light theme: its icon and text in the accent there, white on the dark one.
            const draw::Color ink = s.on ? (t.light ? t.accent : draw::rgb(255, 255, 255)) : t.text;
            if (s.icon >= 0) c.icon(r, s.icon, ink, kit::px(16));
            else c.text({r.left + 2, r.top, r.right - 2, r.bottom}, s.text, s.on ? (t.light ? t.accent : t.onText) : t.text, draw::kCenter | draw::kMiddle | draw::kEllipsis);
            if (hasFocus() && vis[size_t(k)] == focus_) {
                if (kit::keyboardFocus()) kit::paintFocusRing(c, r, rad);
                else c.roundBox({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, draw::kNone, t.accent, float(rad));
            }
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        switch (e.kind) {
        case MouseKind::Move: {
            const int h = segAt(e.pt);
            if (h != hot_) hot_ = h, invalidate();
            return true;
        }
        case MouseKind::Leave:
            if (hot_ >= 0 && down_ < 0) hot_ = -1, invalidate();
            return true;
        case MouseKind::Down:
        case MouseKind::DoubleClick:
            if (e.button != 0) return false;
            down_ = segAt(e.pt);
            if (down_ >= 0) host()->capture(*this, true);
            invalidate();
            return true;
        case MouseKind::Up: {
            if (e.button != 0 || down_ < 0) return false;
            const int was = down_;
            down_ = -1;
            host()->capture(*this, false);
            hot_ = segAt(e.pt);
            invalidate();
            if (hot_ == was) {
                focus_ = was;
                if (onClick) onClick(was);
            }
            return true;
        }
        default:
            return false;
        }
    }
    bool key(const draw::KeyEvent& k) override {
        if (!k.down) return false;
        const std::vector<int> vis = visibleSegs();
        if (vis.empty()) return false;
        int at = int(std::find(vis.begin(), vis.end(), focus_) - vis.begin());
        if (at >= int(vis.size())) at = 0;
        if (k.key == draw::Key::Left || k.key == draw::Key::Right) {
            at = std::clamp(at + (k.key == draw::Key::Left ? -1 : 1), 0, int(vis.size()) - 1);
            focus_ = vis[size_t(at)];
            invalidate();
            return true;
        }
        if (k.key == draw::Key::Space || k.key == draw::Key::Enter) {
            if (onClick) onClick(vis[size_t(at)]);
            return true;
        }
        return false;
    }
    std::wstring tip(draw::Point p) override {
        const int i = segAt(p);
        return i >= 0 ? segs[size_t(i)].tip : std::wstring();
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return segAt(a) == segAt(b); }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    bool focusable() const override { return true; }
    void focusChanged(bool has) override {
        if (has) {
            for (size_t i = 0; i < segs.size(); ++i)
                if (segs[i].on && segs[i].shown) {
                    focus_ = int(i);
                    break;
                }
        }
        invalidate();
    }
    void captureLost() override { down_ = -1, hot_ = -1, invalidate(); }

private:
    std::vector<int> visibleSegs() const {
        std::vector<int> v;
        for (size_t i = 0; i < segs.size(); ++i)
            if (segs[i].shown) v.push_back(int(i));
        return v;
    }
    Rect segRect(int k, int n) const {
        const int x0 = width() * k / std::max(1, n), x1 = width() * (k + 1) / std::max(1, n);
        return {x0, 0, x1, height()};
    }
    int segAt(draw::Point p) const {
        if (p.y < 0 || p.y >= height() || p.x < 0 || p.x >= width()) return -1;
        const std::vector<int> vis = visibleSegs();
        for (int k = 0; k < int(vis.size()); ++k)
            if (segRect(k, int(vis.size())).contains(p)) return vis[size_t(k)];
        return -1;
    }
    int hot_ = -1, down_ = -1, focus_ = 0;
};

// ------------------------------------------------------------------ the custom tile picker

// Every tile the artwork can draw, under the terrain it mostly shows: a thousand unlabelled squares is a wall, and the
// terrain a tile belongs to is what a person scanning for it already knows. Pictures are made as they scroll into view.
class TilePickerView : public draw::View {
public:
    TilePickerView(const pf_tileset_art* art, int tileset, int current) : art_(art), tileset_(tileset), chosen_(current) {
        std::vector<int> byTerrain[PF_TERRAIN_UNKNOWN + 1];
        for (int group = 0; group <= 0x9f; ++group)
            for (int variation = 0; variation < 16; ++variation) {
                const int tile = group << 4 | variation;
                const int mega = pf_tileset_art_megatile_for(art, uint16_t(tile));
                if (mega < 0 || pf_tileset_art_is_blank(art, mega)) continue;
                int terrain = pf_tile_dominant_terrain(uint16_t(tile));
                if (terrain < 0 || terrain > PF_TERRAIN_UNKNOWN) terrain = PF_TERRAIN_UNKNOWN;
                byTerrain[terrain].push_back(tile);
            }
        std::vector<Grid::Entry> entries;
        for (int terrain = 0; terrain <= PF_TERRAIN_UNKNOWN; ++terrain) {
            if (byTerrain[terrain].empty()) continue;
            const char* name = pf_terrain_name(terrain, tileset);
            entries.push_back({-1, name ? widen(name) : std::wstring(pfe::tr(L"Other")), true});
            for (int tile : byTerrain[terrain]) {
                entries.push_back({tile, format(L"0x%04X", unsigned(tile)), false});
                ++count_;
            }
        }
        if (chosen_ >= 0 && pf_tileset_art_megatile_for(art, uint16_t(chosen_)) < 0) chosen_ = -1;
        grid_.setFixedCell(40);
        grid_.setEntries(std::move(entries));
        grid_.setSelected(chosen_);
        grid_.drawCell = [this](draw::Canvas& c, Rect r, int tile) {
            auto& pic = pics_[tile];
            if (!pic) pic = tilePicture(art_, tile);
            if (pic) drawPicture(c, *pic, r);
        };
        grid_.onPick = [this](int tile) { choose(tile); };
        grid_.onActivate = [this](int tile) {
            choose(tile);
            if (onActivate) onActivate();
        };
        scroll_.setContent(&grid_);
        add(scroll_, {});
        add(note_, {});
        note_.setTone(kit::LabelTone::Dim);
        updateNote();
    }
    ~TilePickerView() override { scroll_.setContent(nullptr); }

    int count() const { return count_; }
    int chosen() const { return chosen_; }
    std::function<void()> onChange, onActivate;

    void resized() override {
        const int noteH = kit::px(24);
        scroll_.setFrame({0, 0, width(), std::max(0, height() - noteH - kit::px(4))});
        note_.setFrame({0, height() - noteH, width(), height()});
        scroll_.refresh();
        // Open on the tile in use, so changing it is a look at its neighbours rather than a hunt.
        if (!scrolled_ && chosen_ >= 0 && scroll_.viewportHeight() > 0) {
            scrolled_ = true;
            const Rect r = grid_.cellOf(chosen_);
            if (!r.empty()) scroll_.scrollTo({r.left, r.top - scroll_.viewportHeight() / 3, r.right, r.bottom + scroll_.viewportHeight() / 3});
        }
    }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kit::theme().bg); }

private:
    void choose(int tile) {
        chosen_ = tile;
        updateNote();
        if (onChange) onChange();
    }
    // The value as well as the picture, so a pick can be checked against a tile id read out of a map elsewhere.
    void updateNote() {
        if (chosen_ < 0) {
            note_.setText(format(L"Select one of %d tiles", count_));
            return;
        }
        const char* name = pf_terrain_name(pf_tile_dominant_terrain(uint16_t(chosen_)), tileset_);
        note_.setText(format(L"Tile 0x%04X is mostly %ls", unsigned(chosen_), name ? widen(name).c_str() : L"unknown"));
    }

    const pf_tileset_art* art_;
    int tileset_, chosen_, count_ = 0;
    bool scrolled_ = false;
    kit::ScrollView scroll_;
    Grid grid_;
    kit::Label note_;
    std::map<int, std::shared_ptr<draw::Bitmap>> pics_;
};

// The chosen tile, or -1 when cancelled.
int showTilePicker(const pf_tileset_art* art, int tileset, int current) {
    if (!art || !app().main) return -1;
    TilePickerView view(art, tileset, current);
    if (view.count() == 0) return -1;
    kit::Dialog d;
    d.setContent(view);
    d.setButtons({{pfe::tr(L"OK"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
    // A pick is not a commit: the value can be read before OK, and a wrong one corrected without reopening.
    d.setAllow([&view](int r) { return r != 1 || view.chosen() >= 0; });
    d.setEnabledFor(1, view.chosen() >= 0);
    view.onChange = [&] { d.setEnabledFor(1, view.chosen() >= 0); };
    view.onActivate = [&] { d.close(1); };
    d.setResizable(true);
    const int r = d.run(*app().main, L"Select a Tile", {kit::px(620), kit::px(520)});
    return r == 1 ? view.chosen() : -1;
}

// ------------------------------------------------------------------ the variations strip

// The drawings of the selected tiles' groups (StarDraft's TER-47): the mouse over one shows it on the map over those
// tiles, a click gives it to them (one undo step, the symmetry's copies too).
class VariationStrip : public draw::View {
public:
    std::vector<int> tiles;
    const pf_tileset_art* art = nullptr;
    std::map<int, std::shared_ptr<draw::Bitmap>> pics;

    static int cell() { return kit::px(30); }
    int heightFor(int w) const {
        const int per = std::max(1, (w + kit::px(2)) / (cell() + kit::px(2)));
        const int rows = (int(tiles.size()) + per - 1) / per;
        return rows * (cell() + kit::px(2));
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        Editor* e = app().ed();
        for (size_t i = 0; i < tiles.size(); ++i) {
            const Rect r = rectOf(int(i));
            auto& pic = pics[tiles[i]];
            if (!pic) pic = tileBitmap(art, tiles[i]);
            if (pic) drawPicture(c, *pic, r);
            else c.fill(r, t.ctl);
            // The drawing a selected tile has now is marked: the strip says what is there as well as what could be.
            if (e && hasTile(*e, tiles[i])) c.fill({r.left + 2, r.bottom - kit::px(4), r.right - 2, r.bottom - 2}, t.accent);
            c.frame(r, int(i) == hovered_ ? t.accentBright : t.border, int(i) == hovered_ ? 2 : 1);
        }
    }
    bool mouse(const draw::MouseEvent& m) override {
        const int at = indexAt(m.pt);
        switch (m.kind) {
        case draw::MouseKind::Move:
            if (at != hovered_) {
                hovered_ = at;
                variationPreview() = at >= 0 ? tiles[size_t(at)] : -1;
                previewChanged();
                invalidate();
            }
            return true;
        case draw::MouseKind::Leave:
            hovered_ = -1;
            variationPreview() = -1;
            previewChanged();
            invalidate();
            return true;
        case draw::MouseKind::Down:
            if (m.button != 0 || at < 0) return true;
            if (Editor* e = app().ed()) {
                const int n = e->SetSelectionVariation(tiles[size_t(at)]);
                if (n > 0) {
                    app().mapEdited();
                    app().status(format(pfe::tr(L"Gave %ls drawing 0x%04X"), plural(n, L"tile", L"tiles").c_str(), unsigned(tiles[size_t(at)])));
                } else {
                    app().status(pfe::tr(L"Those tiles already have that drawing"));
                }
            }
            return true;
        default:
            return false;
        }
    }
    std::wstring tip(draw::Point p) override {
        const int at = indexAt(p);
        return at >= 0 ? format(pfe::tr(L"Tile 0x%04X: click to give it to the selected tiles of its kind"), unsigned(tiles[size_t(at)])) : std::wstring();
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return indexAt(a) == indexAt(b); }
    draw::Cursor cursor(draw::Point p) override { return indexAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    Rect rectOf(int i) const {
        const int step = cell() + kit::px(2);
        const int per = std::max(1, (width() + kit::px(2)) / step);
        const int x = (i % per) * step, y = (i / per) * step;
        return {x, y, x + cell(), y + cell()};
    }
    int indexAt(draw::Point p) const {
        for (size_t i = 0; i < tiles.size(); ++i)
            if (rectOf(int(i)).contains(p)) return int(i);
        return -1;
    }
    static bool hasTile(const Editor& e, int tile) {
        const pfwin::TileRect& b = e.terrain_selection();
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x)
                if (e.TerrainSelected(x, y) && pf_map_tile_at(e.map(), x, y) == tile) return true;
        return false;
    }
    static void previewChanged() {
        if (app().main) app().main->mapView().invalidate();
    }
    int hovered_ = -1;
};

// ------------------------------------------------------------------ the panels

// What the two panels share: the palette at the top, its choice named under it, and the shape, size and mirror rows
// the two brushes have in common. The rows say what a stroke lays, so touching one picks this panel's brush up too.
class BrushPanel : public Panel {
public:
    BrushPanel() {
        grid_.setColumns(3, 5, 64);
        grid_.drawCell = [this](draw::Canvas& c, Rect r, int id) { drawCell(c, r, id); };
        grid_.onPick = [this](int id) { picked(id); };
        grid_.onMenu = [this](draw::Point at) { sizingMenu(grid_, at); };
        scroll_.setContent(&grid_);
        add(scroll_, {});
        add(name_, {});
        name_.setFont({draw::Face::Ui, 0, true});

        shape_.segs = {{int(UiIcon::ShapeSquare), {}, -1, L"Square brush"},
                       {int(UiIcon::ShapeCircle), {}, -1, L"Round brush"},
                       {int(UiIcon::Spray), {}, -1, L"Spray"},
                       {int(UiIcon::Fill), {}, -1, L"Fill. Ctrl+click terrains in the palette to fill in patches of several"},
                       {int(UiIcon::Shuffle), {}, -1, {}}};
        shape_.onClick = [this](int i) {
            if (Editor* e = app().ed()) {
                e->brush_shape = i == 3 ? Editor::kShapeFill : i == 4 ? Editor::kShapeJumble : i;
                arm(*e);
                app().editorChanged();
            }
        };
        addRow(shapeLabel_, pfe::tr(L"Shape"), shape_);

        size_.setRange(0, pf_brush_size_count() - 1);
        size_.setTip(pfe::tr(L"Brush size. Also Alt+wheel, or [ and ]"));
        // By rung, not by tiles: the ladder is the core's (pf_brush_size), from a corner up.
        size_.onChange = [this](int i) {
            if (Editor* e = app().ed()) {
                e->brush_size = pf_brush_size(i);
                arm(*e);
                app().editorChanged();
            }
        };
        addRow(sizeLabel_, pfe::tr(L"Size"), size_);
        add(sizeValue_, {});

        // The height (StarDraft's TER-20): linked, the brush is as high as it is wide.
        link_.setGlyph(kit::IconGlyph::ofIcon(int(UiIcon::Link)));
        link_.setStyle(kit::IconStyle::Boxed);
        link_.setTip(pfe::tr(L"Link the height to the width"));
        link_.onClick = [this] {
            if (Editor* e = app().ed()) {
                e->brush_height = e->BrushLinked() ? e->BrushWidth() : 0;
                arm(*e);
                app().editorChanged();
            }
        };
        add(link_, {});
        height_.setRange(1, pf_brush_size_count() - 1);
        height_.setTip(pfe::tr(L"Brush height, when it is not linked to the width"));
        height_.onChange = [this](int i) {
            if (Editor* e = app().ed()) {
                e->brush_height = pf_brush_size(i);
                arm(*e);
                app().editorChanged();
            }
        };
        // In the Size row, after the link: a row of its own squeezed the palette.
        add(height_, {});
    }
    ~BrushPanel() override { scroll_.setContent(nullptr); }

    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        if (!app().doc()) c.text({0, 0, width(), height()}, L"None", t.faint, draw::kCenter | draw::kMiddle);
    }
    void documentChanged() override {
        rebuild();
        refresh();
    }
    void mapChanged(bool full) override {
        if (full) refresh();
    }
    void editorChanged() override { refresh(); }
    // The palette's own menu, from the margin and rows around it too: that is what somebody grabs when they mean
    // "this whole thing".
    bool mouse(const draw::MouseEvent& m) override {
        if (m.kind != draw::MouseKind::Down || m.button != 1 || !app().doc()) return false;
        sizingMenu(*this, m.pt);
        return true;
    }
    void refresh() override {
        applySizing();
        Editor* e = app().ed();
        for (View* v : children()) v->setVisible(e != nullptr);
        if (e) {
            if (stale() || grid_.entries().empty()) rebuild();
            if (e->BrushLinked() != placedLinked_) place();
            sync(*e);
            int rung = 0;
            for (int i = 0; i < pf_brush_size_count(); ++i)
                if (pf_brush_size(i) == e->brush_size) rung = i;
            size_.setValue(rung);
            // The bottom rung is a corner, smaller than a tile: "0" would read as a brush that paints nothing.
            sizeValue_.setText(e->BrushIsCorner() ? L"½" : std::to_wstring(e->brush_size));
            for (int i = 0; i < 5; ++i)
                shape_.setOn(i, i == 3 ? e->brush_shape == Editor::kShapeFill : i == 4 ? e->brush_shape == Editor::kShapeJumble : e->brush_shape == i);
            shape_.segs[4].tip = commandTip("brush.jumble") + pfe::tr(L": mix the terrains already under the brush");
            // Size means nothing to the bucket.
            size_.setEnabled(e->brush_shape != Editor::kShapeFill);
            link_.setOn(e->BrushLinked());
            link_.setEnabled(e->brush_shape != Editor::kShapeFill);
            int hrung = 1;
            for (int i = 1; i < pf_brush_size_count(); ++i)
                if (pf_brush_size(i) <= e->BrushHeight()) hrung = i;
            height_.setValue(hrung);
            height_.setEnabled(!e->BrushLinked() && e->brush_shape != Editor::kShapeFill);
            if (!e->BrushLinked() && !e->BrushIsCorner())
                sizeValue_.setText(std::to_wstring(e->brush_size) + L"\u00d7" + std::to_wstring(e->BrushHeight()));
            static const int kFlags[] = {PF_MIRROR_NONE, PF_MIRROR_LEFT_RIGHT, PF_MIRROR_TOP_BOTTOM, PF_MIRROR_DIAG_SW_NE, PF_MIRROR_DIAG_NW_SE};
            for (int i = 1; i < 5; ++i) mirror_.setOn(i, (e->mirrors & kFlags[i]) != 0);
            mirror_.setOn(0, e->SymmetryGroupOps().size() <= 1);
            mirror_.setOn(5, e->symmetry_turns() == 2);
            mirror_.setOn(6, e->symmetry_turns() == 4);
            // The height's slider only while it is not linked; the movement brush has none.
            if (!hasHeight() || e->BrushLinked()) height_.setVisible(false);
            if (!hasHeight()) link_.setVisible(false);
        }
        invalidate();
    }

protected:
    // The tool this panel's brush is, and the mode it belongs to.
    virtual Tool brushTool() const = 0;
    virtual Mode ownMode() const = 0;
    // The palette's entries and pictures, for the active map.
    virtual void rebuild() = 0;
    // Whether the pictures were made for something else (another tileset, another custom tile).
    virtual bool stale() const { return false; }
    virtual void sync(Editor& e) = 0;
    virtual void drawCell(draw::Canvas& c, Rect r, int id) = 0;
    virtual void picked(int id) = 0;
    // The rows between Size and Mirror, and the ones under Mirror; each lays its own out from `y`.
    virtual void placeMiddle(int&, int, int) {}
    virtual int middleRows() const { return 0; }
    virtual void placeFoot(int&, int, int) {}
    virtual int footRows() const { return 0; }
    // Where the rows from Shape to the Mirror row are, once they are laid out.
    virtual void rowsArea(Rect) {}
    // Whether the brush can be higher than it is wide (TER-20): the terrain brush can, the movement brush cannot.
    virtual bool hasHeight() const { return true; }

    // Arms this panel's brush. Every row describes what a stroke lays, and setting one while the select tool is in hand
    // used to change a brush the next click would not use: Round, drag, and a rectangle.
    void arm(Editor& e) {
        // A shape tool lays this panel's brush too, so it stays in hand.
        if (e.tool() != brushTool() && !(brushTool() == Tool::kPaint && e.tool() == Tool::kShape)) e.SetTool(brushTool());
    }

    // The mirror row last of the shared rows, so the tab order follows the order on screen.
    void addMirrorRow() {
        mirror_.segs = {{int(UiIcon::MirrorNone), {}, PF_MIRROR_NONE, L"No mirroring"},
                        {int(UiIcon::MirrorLeftRight), {}, PF_MIRROR_LEFT_RIGHT, L"Mirror left to right"},
                        {int(UiIcon::MirrorTopBottom), {}, PF_MIRROR_TOP_BOTTOM, L"Mirror top to bottom"},
                        {int(UiIcon::MirrorDiagonal), {}, PF_MIRROR_DIAG_SW_NE, L"Mirror diagonally south-west to north-east"},
                        {int(UiIcon::MirrorDiagonal2), {}, PF_MIRROR_DIAG_NW_SE, L"Mirror diagonally north-west to south-east"},
                        {int(UiIcon::TurnHalf), {}, Segments::kTurnHalf, L"Turn half way round the centre: two copies"},
                        {int(UiIcon::TurnQuarter), {}, Segments::kTurnQuarter, L"Turn in quarters round the centre: four copies, on a square map"}};
        // Toggles after the first: the axes and the turns combine, and "none" clears them.
        mirror_.onClick = [this](int i) {
            static const int kFlags[] = {PF_MIRROR_NONE, PF_MIRROR_LEFT_RIGHT, PF_MIRROR_TOP_BOTTOM, PF_MIRROR_DIAG_SW_NE, PF_MIRROR_DIAG_NW_SE};
            if (Editor* e = app().ed()) {
                if (i >= 5) {
                    const int turns = i == 5 ? 2 : 4;
                    e->SetSymmetryTurns(e->symmetry_turns() == turns ? 1 : turns);
                } else {
                    e->ToggleMirror(kFlags[i]);
                }
                arm(*e);
                symmetryChanged();
            }
        };
        addRow(mirrorLabel_, pfe::tr(L"Mirror"), mirror_);
    }

    void addRow(kit::Label& label, const wchar_t* text, draw::View& field) {
        label.setText(text);
        label.setTone(kit::LabelTone::Dim);
        add(label, {});
        add(field, {});
    }
    void placeRow(kit::Label& label, draw::View& field, int& y, int x, int w) {
        const int lw = kit::px(54), h = kit::px(26);
        label.setFrame({x, y, x + lw, y + h});
        field.setFrame({x + lw, y, x + w, y + h});
        y += h + kit::px(6);
    }
    static int rowStep() { return kit::px(26) + kit::px(6); }

    void sizingMenu(draw::View& from, draw::Point at) {
        paletteMenu(from, at, id(), [this] { refresh(); }, leadMenu());
    }
    // The panel's own items before the sizing ones.
    virtual std::vector<kit::MenuItem> leadMenu() { return {}; }
    // Scaled, the tile picker's cell: a 32-pixel tile with room for the selected cell's band.
    void applySizing() {
        const bool scaled = paletteScaled(id());
        if (scaled == scaled_) return;
        scaled_ = scaled;
        if (scaled) grid_.setFixedCell(40);
        else grid_.setColumns(3, 5, 64);
        place();
    }
    bool scaled_ = false;

    void place() {
        const int pad = kit::px(8), w = width() - 2 * pad;
        if (w <= 0) return;
        const int nameH = kit::px(22);
        const int rows = 3 + middleRows() + footRows();
        const int below = kit::px(4) + nameH + kit::px(8) + rows * rowStep();
        // The palette takes what its rows need and the rest follows it, rather than being pinned to the bottom with a
        // gap in the middle; a short panel gives up palette (which scrolls) before it gives up a row.
        const int natural = grid_.heightFor(w);
        const int room = height() - 2 * pad - below;
        // Two rows of tiles when there is room for them; on a short panel one whole row (the palette scrolls), so the
        // tool rows below stay in view. Never a part of a row: one and a half rows hid the terrain being looked for.
        const int oneRow = grid_.firstRowHeight(w);
        const int ph = natural <= room ? natural : room >= kit::px(140) ? room : std::min(natural, oneRow);
        scroll_.setFrame({pad, pad, pad + w, pad + ph});
        scroll_.refresh();
        int y = pad + ph + kit::px(4);
        name_.setFrame({pad, y, pad + w, y + nameH});
        y += nameH + kit::px(8);
        const int rowsTop = y;
        placeRow(shapeLabel_, shape_, y, pad, w);
        // Size: the width's slider, the link, and while unlinked the height's slider beside it (W x H in the value).
        Editor* ed = app().ed();
        placedLinked_ = !ed || ed->BrushLinked();
        const int valueW = hasHeight() && !placedLinked_ ? kit::px(40) : kit::px(26);
        const int linkW = hasHeight() ? kit::px(26) + kit::px(4) : 0;
        const int fieldL = pad + kit::px(54), fieldR = pad + w - valueW;
        sizeLabel_.setFrame({pad, y, fieldL, y + kit::px(26)});
        if (hasHeight() && !placedLinked_) {
            const int half = (fieldR - fieldL - linkW) / 2;
            size_.setFrame({fieldL, y, fieldL + half, y + kit::px(26)});
            link_.setFrame({fieldL + half + kit::px(2), y, fieldL + half + linkW - kit::px(2), y + kit::px(26)});
            height_.setFrame({fieldL + half + linkW, y, fieldR, y + kit::px(26)});
        } else {
            size_.setFrame({fieldL, y, fieldR - linkW, y + kit::px(26)});
            link_.setFrame({fieldR - linkW + kit::px(4), y, fieldR, y + kit::px(26)});
        }
        sizeValue_.setFrame({fieldR + kit::px(4), y, pad + w, y + kit::px(26)});
        y += rowStep();
        placeMiddle(y, pad, w);
        rowsArea({pad, rowsTop, pad + w, y - kit::px(6)});
        placeRow(mirrorLabel_, mirror_, y, pad, w);
        placeFoot(y, pad, w);
    }


    kit::ScrollView scroll_;
    Grid grid_;
    kit::Label name_;
    kit::Label shapeLabel_, sizeLabel_, mirrorLabel_, sizeValue_;
    bool placedLinked_ = true;  // the Size row was laid out for a linked brush
    Segments shape_, mirror_;
    kit::Slider size_, height_;
    kit::IconButton link_;
};

// The terrains, one cell each (the dark drawing of a pair is the Shade row's), and Custom: one tile from the whole
// tileset, without which a good third of the artwork is unreachable.
class TerrainPanel : public BrushPanel {
public:
    TerrainPanel() {
        // The brush or a shape tool (shape_tools.cpp): what a drag on the map does with the terrain.
        draw_.segs = {{int(UiIcon::Brush), {}, -1, {}},   {int(UiIcon::Line), {}, -1, {}},    {int(UiIcon::Rect), {}, -1, {}},
                      {int(UiIcon::RectFill), {}, -1, {}}, {int(UiIcon::Ellipse), {}, -1, {}}, {int(UiIcon::EllipseFill), {}, -1, {}},
                      {int(UiIcon::Contour), {}, -1, {}},  {int(UiIcon::Polygon), {}, -1, {}}};
        draw_.onClick = [](int i) { app().run(kDrawCommands[i]); };
        addRow(drawLabel_, pfe::tr(L"Draw"), draw_);
        // The tile selection's tools: they were the top bar's, and are this mode's own (StarDraft's VIEW-3).
        select_.segs = {{int(UiIcon::SelectTiles), {}, -1, {}}, {int(UiIcon::Lasso), {}, -1, {}}, {int(UiIcon::Wand), {}, -1, {}}};
        select_.onClick = [](int i) { app().run(kSelectCommands[i]); };
        addRow(selectLabel_, pfe::tr(L"Select"), select_);
        detail_.segs = {{int(UiIcon::DetailPlain), {}, -1, L"Plain: plain terrain tiles"},
                        {int(UiIcon::DetailMixed), {}, -1, L"Mixed: mixed plain and detailed terrain tiles"},
                        {int(UiIcon::DetailFull), {}, -1, L"Detail: detailed terrain tiles"}};
        detail_.onClick = [this](int i) {
            static const int kPolicy[] = {PF_VARIATION_PLAIN, PF_VARIATION_ANY, PF_VARIATION_DECORATED};
            if (Editor* e = app().ed()) {
                e->SetVariationPolicy(kPolicy[i]);
                arm(*e);
                app().editorChanged();
            }
        };
        addRow(detailLabel_, pfe::tr(L"Detail"), detail_);
        // Three answers to one question: a tick for Mix beside two radios said a stroke could be dark and mixed.
        shade_.segs = {{int(UiIcon::ShadeLight), {}, -1, L"Light: paint the light shade"},
                       {int(UiIcon::ShadeDark), {}, -1, L"Dark: paint the dark shade"},
                       {int(UiIcon::ShadeMix), {}, -1, L"Mix: mix the light and dark shade of the terrain being painted"}};
        shade_.onClick = [this](int i) {
            if (Editor* e = app().ed()) {
                // Mix leaves paint_dark alone, so turning Mix off goes back to the shade that was being laid.
                e->mix_shades = i == 2;
                if (!e->mix_shades) e->paint_dark = i == 1;
                arm(*e);
                app().editorChanged();
            }
        };
        add(shade_, {});  // beside Detail, in its row: a row of its own squeezed the palette
        addMirrorRow();
        // The whole-map terrain edits, beside the brushes that do the same job a tile at a time.
        replace_.setGlyph(kit::IconGlyph::ofIcon(int(UiIcon::Replace)));
        replace_.setStyle(kit::IconStyle::Face);
        replace_.setTip(pfe::tr(L"Replace Terrain: repaint one terrain as another, across the selected tiles or the whole map"));
        replace_.onClick = [] { app().run("tools.replaceTerrain"); };
        decorate_.setGlyph(kit::IconGlyph::ofIcon(int(UiIcon::Jumble)));  // (the Wand is the Magic Wand's)
        decorate_.setStyle(kit::IconStyle::Face);
        decorate_.setTip(pfe::tr(L"Decorate with a Terrain: scatter a terrain across the selected tiles or the whole map"));
        decorate_.onClick = [] { app().run("tools.decorateTerrain"); };
        add(replace_, {});
        add(decorate_, {});
        // Alt+click a terrain: paint only over it (TER-29); Ctrl+click: fill in patches with it too (TER-26).
        grid_.onModClick = [this](int id, unsigned mods) { return modClick(id, mods); };
        stripLabel_.setText(pfe::tr(L"Variations"));
        stripLabel_.setTone(kit::LabelTone::Dim);
        add(stripLabel_, {});
        add(strip_, {});
    }

    std::string id() const override { return "terrain"; }
    std::wstring title() const override { return pfe::tr(L"Terrain"); }
    int icon() const override { return int(UiIcon::Terrain); }

protected:
    Tool brushTool() const override { return Tool::kPaint; }
    Mode ownMode() const override { return Mode::kTerrain; }
    int middleRows() const override { return 3; }
    int footRows() const override { return 1; }
    void placeMiddle(int& y, int x, int w) override {
        placeRow(drawLabel_, draw_, y, x, w);
        placeRow(selectLabel_, select_, y, x, w);
        // Detail and Shade share a row: three icons each, the tooltips say which.
        const int lw = kit::px(54), h = kit::px(26), gap = kit::px(8), half = (w - lw - gap) / 2;
        detailLabel_.setFrame({x, y, x + lw, y + h});
        detail_.setFrame({x + lw, y, x + lw + half, y + h});
        shade_.setFrame({x + lw + half + gap, y, x + w, y + h});
        y += rowStep();
    }
    void placeFoot(int& y, int x, int) override {
        const int h = kit::px(kit::kButtonH), gap = kit::px(6);
        y += kit::px(2);
        // Square icon buttons under the rows' fields (the width of a row's label in from the edge).
        const int at = x + kit::px(54), side = kit::px(34);
        replace_.setFrame({at, y, at + side, y + h});
        decorate_.setFrame({at + side + gap, y, at + 2 * side + gap, y + h});
        y += h;
    }

    bool stripShown() const { return !strip_.tiles.empty(); }

    bool modClick(int id, unsigned mods) {
        Editor* e = app().ed();
        if (!e || id >= pf_brush_count()) return false;
        const int terrain = pf_brush_terrain(id);
        const std::wstring name = widen(pf_terrain_name(terrain, tileset_) ? pf_terrain_name(terrain, tileset_) : "?");
        if (mods & draw::kAlt) {
            const bool in = e->TogglePaintOnlyOver(terrain);
            app().status(e->paint_only_over.empty() ? std::wstring(pfe::tr(L"Painting goes over every terrain again"))
                                                    : format(in ? pfe::tr(L"Painting goes over %ls too") : pfe::tr(L"Painting no longer goes over %ls"), name.c_str()));
        } else {
            const bool in = e->TogglePatchTerrain(terrain);
            if (e->brush_shape != Editor::kShapeFill) e->brush_shape = Editor::kShapeFill, arm(*e);
            app().status(format(in ? pfe::tr(L"Fill lays %ls in patches too") : pfe::tr(L"Fill no longer lays %ls"), name.c_str()));
        }
        app().editorChanged();
        return true;
    }

    std::vector<kit::MenuItem> leadMenu() override {
        std::vector<kit::MenuItem> items;
        Editor* e = app().ed();
        if (!e) return items;
        // Mix 1 is the largest patches, 10 single tiles (StarDraft's Mix setting).
        kit::MenuItem patches;
        patches.label = pfe::tr(L"Patch Size");
        static const struct { const wchar_t* label; int mix; } kSizes[] = {{L"Large", 2}, {L"Medium", 5}, {L"Small", 8}};
        for (const auto& k : kSizes) {
            kit::MenuItem it;
            it.label = pfe::tr(k.label);
            it.radio = true;
            it.checked = e->patch_mix == k.mix;
            const int mix = k.mix;
            it.run = [mix] {
                if (Editor* ed = app().ed()) ed->patch_mix = mix, app().setNumber("Terrain/PatchMix", mix), app().editorChanged();
            };
            patches.sub.push_back(std::move(it));
        }
        items.push_back(std::move(patches));
        kit::MenuItem clearPatches;
        clearPatches.label = pfe::tr(L"Fill With One Terrain");
        clearPatches.enabled = !e->patch_terrains.empty();
        clearPatches.run = [] {
            if (Editor* ed = app().ed()) ed->patch_terrains.clear(), app().editorChanged();
        };
        items.push_back(std::move(clearPatches));
        kit::MenuItem clearMask;
        clearMask.label = pfe::tr(L"Paint Over Every Terrain");
        clearMask.enabled = !e->paint_only_over.empty();
        clearMask.run = [] {
            if (Editor* ed = app().ed()) ed->paint_only_over.clear(), app().editorChanged();
        };
        items.push_back(std::move(clearMask));
        return items;
    }

    // The tiles of the selection's groups, each group's drawings in a row.
    void syncStrip(Editor& e) {
        std::vector<int> tiles;
        for (int group : e.SelectionGroups())
            for (int t : e.TileVariations(group << 4)) tiles.push_back(t);
        // Only while a selection tool is in hand: then the brush's rows say nothing, and the strip takes their place.
        if (tiles.size() < 2 || !Editor::IsTerrainSelectTool(e.tool())) tiles.clear();
        if (tiles != strip_.tiles || art_ != strip_.art) {
            strip_.tiles = std::move(tiles);
            strip_.art = art_;
            strip_.pics.clear();
            strip_.invalidate();
        }
        cover();
    }

    void rowsArea(Rect r) override {
        rowsArea_ = r;
        cover();
    }
    // The strip over the brush's rows, or the rows.
    void cover() {
        const bool on = stripShown();
        for (draw::View* v : std::initializer_list<draw::View*>{&shapeLabel_, &shape_, &sizeLabel_, &size_, &sizeValue_, &link_, &height_, &drawLabel_,
                                                               &draw_, &selectLabel_, &select_, &detailLabel_, &detail_, &shade_})
            v->setVisible(!on);
        stripLabel_.setVisible(on);
        strip_.setVisible(on);
        if (!on) return;
        const Rect r = rowsArea_;
        stripLabel_.setFrame({r.left, r.top, r.right, r.top + kit::px(20)});
        strip_.setFrame({r.left, r.top + kit::px(24), r.right, std::min(r.bottom, r.top + kit::px(24) + strip_.heightFor(r.width()))});
    }

    bool stale() const override {
        Document* d = app().doc();
        Editor* e = app().ed();
        return d && e &&
               (app().art() != art_ || pf_map_tileset(d->map) != tileset_ || e->custom_tile != customTile_ ||
                app().data.hdGeneration() != hdGeneration_);
    }

    void rebuild() override {
        Document* d = app().doc();
        Editor* e = app().ed();
        art_ = app().art();
        hdGeneration_ = app().data.hdGeneration();
        tileset_ = d ? pf_map_tileset(d->map) : 0;
        customTile_ = e ? e->custom_tile : -1;
        pics_.assign(size_t(pf_brush_count()), nullptr);
        for (int i = 0; i < pf_brush_count(); ++i) pics_[size_t(i)] = terrainPicture(art_, pf_brush_terrain(i), tileset_);
        customPic_ = tilePicture(art_, customTile_);
        std::vector<Grid::Entry> entries;
        for (int i = 0; i < pf_brush_count(); ++i) {
            if (pf_brush_shade(i) < 0) continue;  // the dark member of a pair: the Shade row reaches it
            const char* name = pf_terrain_name(pf_brush_terrain(i), tileset_);
            entries.push_back({i, name ? widen(name) : std::wstring()});
        }
        entries.push_back({pf_brush_count(), customTile_ >= 0 ? format(pfe::tr(L"Tile 0x%04X"), unsigned(customTile_)) : std::wstring(pfe::tr(L"Select a Tile"))});
        grid_.setEntries(std::move(entries));
        place();
    }

    void sync(Editor& e) override {
        grid_.setSelected(e.brush_index);
        name_.setText(widen(e.BrushName()));
        // DarkWanted, not paint_dark: Alt held borrows the other shade, and the row shows what the next stroke lays.
        const bool mix = e.mix_shades, dark = e.DarkWanted();
        shade_.setOn(0, !mix && !dark);
        shade_.setOn(1, !mix && dark);
        shade_.setOn(2, mix);
        const int policy = e.variation_policy();
        detail_.setOn(0, policy == PF_VARIATION_PLAIN);
        detail_.setOn(1, policy == PF_VARIATION_ANY);
        detail_.setOn(2, policy == PF_VARIATION_DECORATED);
        syncStrip(e);
        for (int i = 0; i < 8; ++i) {
            const pfe::Command* c = app().commands.find(kDrawCommands[i]);
            draw_.setOn(i, c && c->isChecked());
            draw_.segs[size_t(i)].tip = commandTip(kDrawCommands[i]);
        }
        for (int i = 0; i < 3; ++i) {
            const pfe::Command* c = app().commands.find(kSelectCommands[i]);
            select_.setOn(i, c && c->isChecked());
            select_.segs[size_t(i)].tip = commandTip(kSelectCommands[i]);
        }
        // The cells draw the shade in hand.
        if (dark != shownDark_) shownDark_ = dark, grid_.invalidate();
    }

    void drawCell(draw::Canvas& c, Rect r, int brush) override {
        // The cell shows the drawing the Shade row has chosen, so a palette on Dark is a picture of what is laid. As
        // sync() saw it: a copy of the panel that is not the active one has a shade of its own.
        if (shownDark_ && brush < pf_brush_count()) {
            const int terrain = pf_brush_terrain(brush), twin = pf_terrain_other_shade(terrain);
            if (twin != terrain)
                for (int i = 0; i < pf_brush_count(); ++i)
                    if (pf_brush_terrain(i) == twin) {
                        brush = i;
                        break;
                    }
        }
        std::shared_ptr<draw::Bitmap> pic = brush < pf_brush_count() ? pics_[size_t(brush)] : customPic_;
        if (pic) {
            drawPicture(c, *pic, r);
            // The mask and the patches, as a mark in the corner: the palette says what a stroke will do.
            if (Editor* e = app().ed(); e && brush < pf_brush_count()) {
                const int terrain = pf_brush_terrain(brush);
                const int badge = std::max(kit::px(12), r.width() / 4);
                auto mark = [&](int icon, Rect at) {
                    c.roundBox(at, draw::rgb(20, 20, 22), kit::theme().accent, float(kit::px(3)));
                    c.icon(at, icon, draw::rgb(255, 255, 255), badge - kit::px(4));
                };
                if (!e->paint_only_over.empty() && e->MaskAllows(terrain))
                    mark(int(UiIcon::Filter), {r.right - badge - 2, r.top + 2, r.right - 2, r.top + 2 + badge});
                if (!e->patch_terrains.empty() &&
                    std::find(e->patch_terrains.begin(), e->patch_terrains.end(), terrain) != e->patch_terrains.end())
                    mark(int(UiIcon::Shuffle), {r.left + 2, r.bottom - badge - 2, r.left + 2 + badge, r.bottom - 2});
            }
            return;
        }
        // Custom with nothing picked yet: say what the cell is for.
        const kit::Theme& t = kit::theme();
        // An empty slot, not a white tile: the panel's own ground with a dashed edge, in both themes.
        c.fill(r, t.panel);
        c.frame(r, t.border, 1, draw::LineStyle::Dash);
        centredText(c, {r.left + 3, r.top, r.right - 3, r.bottom}, pfe::tr(L"Select a Tile"), t.dim);
    }

    void picked(int id) override {
        Editor* e = app().ed();
        if (!e) return;
        if (id < pf_brush_count()) {
            e->SetBrush(id);
            // Always painting: choosing a terrain is the way back to the brush (a shape tool stays: it lays it too).
            if (e->tool() != Tool::kShape) e->SetTool(Tool::kPaint);
            app().editorChanged();
            app().status(widen(e->BrushName()));
            return;
        }
        // The picker is a window of its own; not from inside the click that asked for it.
        app().later([this, id] {
            Editor* e = app().ed();
            if (!e) return;
            const int previous = e->brush_index;
            e->SetBrush(id);
            e->SetTool(Tool::kPaint);
            if (!art_) {
                app().status(pfe::tr(L"No artwork loaded"), 1);
            } else if (const int tile = showTilePicker(art_, tileset_, e->custom_tile); tile >= 0) {
                e->custom_tile = tile;
            }
            // Cancelled with nothing ever chosen: a custom brush would paint nothing, so stay on the brush there was.
            if (e->custom_tile < 0) e->brush_index = previous;
            app().editorChanged();
            if (e->custom_tile >= 0) app().status(widen(e->BrushName()));
        });
    }

private:
    static constexpr const char* kDrawCommands[8] = {"tool.paint", "tool.line", "tool.rectangle", "tool.rectangleFilled", "tool.ellipse", "tool.ellipseFilled",
                                                     "tool.contour", "tool.polygon"};
    static constexpr const char* kSelectCommands[3] = {"tool.rect", "tool.lasso", "tool.wand"};
    kit::Label detailLabel_, drawLabel_, selectLabel_, stripLabel_;
    VariationStrip strip_;
    Rect rowsArea_{};  // where the brush's rows are, which the strip covers
    Segments detail_, shade_, draw_, select_;
    kit::IconButton replace_, decorate_;
    const pf_tileset_art* art_ = nullptr;
    int tileset_ = -1, customTile_ = -1, hdGeneration_ = -1;
    bool shownDark_ = false;
    std::vector<std::shared_ptr<draw::Bitmap>> pics_;
    std::shared_ptr<draw::Bitmap> customPic_;
};

// The movement classes, in the overlay's own colours, so a cell and the tiles it paints are the same colour; and the
// way back, first: not a class but the absence of one, which takes an override off a tile at a time.
class MovementPanel : public BrushPanel {
public:
    MovementPanel() {
        // The bucket floods what the terrain says, which a layer that is not drawn has nothing to do with.
        shape_.setShown(3, false);
        shape_.setShown(4, false);  // (Jumble mixes terrains, which this layer has none of)
        addMirrorRow();
    }

    std::string id() const override { return "movement"; }
    std::wstring title() const override { return pfe::tr(L"Movement"); }
    int icon() const override { return int(UiIcon::Movement); }

protected:
    Tool brushTool() const override { return Tool::kWalkable; }
    bool hasHeight() const override { return false; }
    Mode ownMode() const override { return Mode::kMovement; }
    int reset() const { return pf_movement_class_count(); }

    void rebuild() override {
        std::vector<Grid::Entry> entries;
        entries.push_back({reset(), pfe::tr(L"Reset")});
        for (int i = 0; i < pf_movement_class_count(); ++i) {
            // Named but not offered: a value a real map holds still reads as something under the pointer, without
            // being a cell to paint more of.
            if (!pf_movement_class_offered(i)) continue;
            const char* name = pf_movement_class_name(i);
            entries.push_back({i, name ? widen(name) : std::wstring()});
        }
        grid_.setEntries(std::move(entries));
        place();
    }

    void sync(Editor& e) override {
        // A value the bits have taken somewhere no class names lights no cell, rather than one it does not lay.
        grid_.setSelected(e.movement_from_terrain ? reset() : e.MovementClassIndex());
        if (e.movement_from_terrain) {
            name_.setText(L"Reset");
        } else {
            // The value as well as its name: once it is one no class has a name for, the hex is the honest answer.
            const int cls = e.MovementClassIndex();
            const char* name = cls >= 0 ? pf_movement_class_name(cls) : nullptr;
            name_.setText(format(L"%ls  0x%04X", name ? widen(name).c_str() : L"Custom", unsigned(e.movement_value)));
        }
        // The bucket is not on this row, so a brush left on it in this mode would make the next click do nothing.
        if (e.mode() == Mode::kMovement && e.brush_shape == Editor::kShapeFill) e.brush_shape = PF_BRUSH_SQUARE;
    }

    void drawCell(draw::Canvas& c, Rect r, int id) override {
        // The name on the cell, not in a tip: the two shore mixes and the two walls are four blues and two greys, and
        // nobody learns which is which by looking.
        const uint32_t rgb = id == reset() ? 0xf0f0f0u : pf_movement_colour(pf_movement_class_value(id));
        c.fill(r, fromRgb(rgb));
        const char* name = id == reset() ? nullptr : pf_movement_class_name(id);
        const draw::Font was = c.setFont(c.font({draw::Face::Ui, kit::px(11)}));
        centredText(c, {r.left + 2, r.top + 2, r.right - 2, r.bottom - 2}, id == reset() ? std::wstring(pfe::tr(L"Reset")) : name ? widen(name) : L"?",
                    inkOn(rgb));
        c.setFont(was);
    }

    void picked(int id) override {
        Editor* e = app().ed();
        if (!e) return;
        e->movement_from_terrain = id == reset();
        if (!e->movement_from_terrain) e->movement_value = pf_movement_class_value(id);
        if (e->brush_shape == Editor::kShapeFill) e->brush_shape = PF_BRUSH_SQUARE;
        e->SetTool(Tool::kWalkable);
        app().editorChanged();
    }
};

}  // namespace

bool paletteScaled(const std::string& panelId) { return app().number("Palette/" + panelId, 0) != 0; }

void paletteMenu(draw::View& from, draw::Point at, const std::string& panelId, std::function<void()> changed,
                 std::vector<kit::MenuItem> lead) {
    // One question, which of the count and the cell size the panel's width may move, and its two answers. Docking
    // side, the old menu's other half, is the dock's own business now.
    std::vector<kit::MenuItem> items = std::move(lead);
    if (!items.empty()) items.push_back({}), items.back().separator = true;
    const bool scaled = paletteScaled(panelId);
    for (int scale = 0; scale < 2; ++scale) {
        kit::MenuItem it;
        it.label = scale ? pfe::tr(L"Scale the Tiles Automatically") : pfe::tr(L"Fit to the Panel");
        it.radio = true;
        it.checked = scaled == (scale != 0);
        it.run = [panelId, scale, changed] {
            app().setNumber("Palette/" + panelId, scale);
            if (changed) changed();
        };
        items.push_back(std::move(it));
    }
    contextMenu(from, at, std::move(items), feedbackNameAt(from, at, pfe::tr(L"the palette")));
}

std::shared_ptr<draw::Bitmap> tileBitmap(const pf_tileset_art* art, int tile) { return tilePicture(art, tile); }

std::shared_ptr<draw::Bitmap> terrainPicture(const pf_tileset_art* art, int terrain, int tileset) {
    if (auto pic = tilePicture(art, pf_solid_tile(terrain, 0))) return pic;
    auto b = std::make_shared<draw::Bitmap>(32, 32);
    const uint32_t rgb = pf_terrain_flat_colour(terrain, tileset);
    const uint32_t px = 0xFF000000u | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | (rgb >> 16 & 0xFF);
    std::fill(b->pixels(), b->pixels() + 32 * 32, px);
    b->opaque = true;
    b->changed();
    return b;
}

std::unique_ptr<Panel> makeTerrainPanel() { return std::make_unique<TerrainPanel>(); }
std::unique_ptr<Panel> makeMovementPanel() { return std::make_unique<MovementPanel>(); }

}  // namespace pfapp
