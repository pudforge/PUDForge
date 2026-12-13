// Custom terrain on the map: the stamp brush that places it (hover shows its ghost, a click places it, a drag repeats
// it), the commands that save a terrain selection as custom terrain or copy it as text, and Ctrl+V of that text.

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <map>

#include "app_commands.h"
#include "custom_terrain_ui.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "dropdown.h"
#include "form.h"
#include "label.h"
#include "main_window.h"
#include "map_view.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Rect;

namespace {

int gRevision = 0;
// What Copy as Text last put on the clipboard, and the editor's own clipboard then: a fragment copied after it is the
// newer of the two, and Ctrl+V pastes that.
std::string gOurText;
int gOurClipRevision = -1;

Editor* E() { return app().ed(); }

std::shared_ptr<draw::Bitmap> picture(int w, int h, const std::vector<uint16_t>& tiles, const std::vector<uint8_t>& mask,
                                      const pf_tileset_art* art, int tilePx, bool hd) {
    if (w <= 0 || h <= 0 || tilePx <= 0) return nullptr;
    auto b = std::make_shared<draw::Bitmap>(w * tilePx, h * tilePx);
    uint32_t* out = b->pixels();
    std::fill(out, out + size_t(w * tilePx) * size_t(h * tilePx), 0u);
    // The tile drawn at the size of the art in hand: the Remastered tiles' own, else the game's 32.
    const int hdPx = hd && art ? pf_tileset_art_hd_size(art) : 0;
    const int src = hdPx > 0 ? hdPx : 32;
    std::map<int, std::vector<uint32_t>> megas;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            if (!mask[i]) continue;
            const int mega = art ? pf_tileset_art_megatile_for(art, tiles[i]) : -1;
            std::vector<uint32_t>* px = nullptr;
            if (mega >= 0) {
                auto it = megas.find(mega);
                if (it == megas.end()) {
                    it = megas.emplace(mega, std::vector<uint32_t>(size_t(src) * size_t(src))).first;
                    pf_tileset_art_draw_at(art, mega, src, it->second.data(), src);
                }
                px = &it->second;
            }
            // Nearest for the game's art: a picture a few pixels a tile is a map in miniature, and the eye reads it as
            // one. The Remastered art is painted, and shrunk by averaging, or its detail turns to noise.
            const int step = hdPx > 0 && tilePx < src ? src / tilePx : 1;
            for (int py = 0; py < tilePx; ++py)
                for (int pxx = 0; pxx < tilePx; ++pxx) {
                    uint32_t v = 0x00808080u;
                    if (px && step > 1) {
                        uint32_t r = 0, g = 0, bl = 0;
                        const int sy0 = py * src / tilePx, sx0 = pxx * src / tilePx;
                        for (int sy = sy0; sy < sy0 + step; ++sy)
                            for (int sx = sx0; sx < sx0 + step; ++sx) {
                                const uint32_t q = (*px)[size_t(sy) * size_t(src) + size_t(sx)];
                                r += q & 0xFF, g += q >> 8 & 0xFF, bl += q >> 16 & 0xFF;
                            }
                        const uint32_t n = uint32_t(step * step);
                        v = r / n | (g / n) << 8 | (bl / n) << 16;
                    } else if (px) {
                        v = (*px)[size_t(py * src / tilePx) * size_t(src) + size_t(pxx * src / tilePx)];
                    }
                    out[size_t(y * tilePx + py) * size_t(w * tilePx) + size_t(x * tilePx + pxx)] = v | 0xFF000000u;
                }
        }
    b->opaque = false;
    b->changed();
    return b;
}

pfe::CustomTerrain fromSelection(const std::string& name) {
    pfe::CustomTerrain t;
    Editor::StampBrush s;
    if (!E() || !E()->CaptureTerrainSelection(s)) return t;
    t.name = name;
    t.tileset = pf_map_tileset(app().doc()->map);
    t.width = s.w, t.height = s.h;
    t.tiles = std::move(s.tiles);
    t.mask = std::move(s.mask);
    t.created = int64_t(std::time(nullptr));
    return t;
}

bool haveTerrainSelection() { return E() && !E()->terrain_selection().empty(); }

void copyAsText() {
    pfe::CustomTerrain t = fromSelection("Copied terrain");
    if (t.width <= 0 || !app().host) return;
    gOurText = pfe::customTerrainText(t);
    gOurClipRevision = E()->clipboard_revision();
    app().host->setClipboardText(gOurText);
    app().status(format(L"Copied %d x %d tiles as text. Ctrl+V places them; the text can be pasted anywhere.", t.width, t.height));
}

}  // namespace

std::filesystem::path customTerrainRoot() {
    if (const char* dir = std::getenv("PUDFORGE_CUSTOM_TERRAIN_DIR"); dir && *dir) return pathOf(dir);
    if (app().settingsOff) return {};
    const std::string prefs = dataDir();
    return prefs.empty() ? std::filesystem::path() : pathOf(prefs) / "CustomTerrain";
}

int customTerrainRevision() { return gRevision; }
void customTerrainChanged() {
    ++gRevision;
    if (app().main) app().main->refreshPanels("customTerrain");
}

std::shared_ptr<draw::Bitmap> customTerrainPicture(const pfe::CustomTerrain& t, const pf_tileset_art* art, int tilePx, bool hd) {
    return picture(t.width, t.height, t.tiles, t.mask, art, tilePx, hd);
}

bool armCustomTerrain(const pfe::CustomTerrain& t) {
    Document* d = app().doc();
    if (!d) return false;
    if (t.tileset != pf_map_tileset(d->map)) {
        app().status(format(L"\"%ls\" is %ls terrain, and this map is %ls.", widen(t.name).c_str(), tilesetName(t.tileset),
                            tilesetName(pf_map_tileset(d->map))),
                     1);
        return false;
    }
    Editor::StampBrush s;
    s.w = t.width, s.h = t.height, s.tiles = t.tiles, s.mask = t.mask, s.name = t.name;
    d->ed->ArmStamp(std::move(s));
    app().status(format(L"%ls: click to place it, drag to repeat it. Esc or a right click puts it down.", widen(t.name).c_str()));
    app().editorChanged();
    return true;
}

bool pasteCustomTerrainText() {
    if (!app().host || !E()) return false;
    const std::string text = app().host->clipboardText();
    if (text.empty() || text.find("\"tiles\"") == std::string::npos) return false;
    // Our own text, with a fragment copied since: the fragment is what was copied last.
    if (text == gOurText && E()->HasClipboard() && E()->clipboard_revision() != gOurClipRevision) return false;
    pfe::CustomTerrain t;
    std::string error;
    if (!pfe::parseCustomTerrain(text, t, error)) return false;
    armCustomTerrain(t);
    return true;
}

std::string askCustomTerrainName(const std::wstring& title, const std::string& start, const std::wstring& ok) {
    kit::TextField field;
    field.setText(widen(start));
    field.setPlaceholder(L"Coast_Bay_Left");
    kit::Label why;
    why.setTone(kit::LabelTone::Dim);
    why.setText(L"Letters, digits, spaces, \"_\" and \"-\". \"_\" groups names in the list.");
    kit::Form form;
    form.setLabelWidth(70);
    form.addRow(L"Name", field);
    form.addRow(L"", why);
    const int w = kit::px(420);
    form.setFrame({0, 0, w, 0});
    kit::Dialog d;
    d.setContent(form);
    d.setButtons({{ok, 1, true}, {L"Cancel", 0, false, true}});
    auto check = [&] {
        std::string reason;
        const bool good = pfe::customTerrainNameOk(narrow(field.text()), reason);
        d.setEnabledFor(1, good);
        if (!good && !field.text().empty()) why.setText(widen(reason)), why.setTone(kit::LabelTone::Warn);
        else why.setText(L"Letters, digits, spaces, \"_\" and \"-\". \"_\" groups names in the list."), why.setTone(kit::LabelTone::Dim);
    };
    field.onChange = check;
    field.onEnter = [&] {
        std::string reason;
        if (pfe::customTerrainNameOk(narrow(field.text()), reason)) d.close(1);
    };
    check();
    field.focus();
    if (runDialog(d, title, w, form.contentHeight()) != 1) return {};
    return narrow(field.text());
}

void showSaveCustomTerrain() {
    if (!haveTerrainSelection()) return;
    const std::filesystem::path root = customTerrainRoot();
    if (root.empty()) return app().status(L"There is no folder to keep custom terrain in.", 1);
    const int tileset = pf_map_tileset(app().doc()->map);
    std::string name = askCustomTerrainName(L"Save as Custom Terrain", {}, L"Save");
    if (name.empty()) return;
    pfe::CustomTerrain t = fromSelection(name);
    if (t.width <= 0) return;
    // A name is there once per tileset, whatever its folder or case.
    pfe::CustomTerrain old;
    if (pfe::findCustomTerrain(root, tileset, name, old)) {
        if (!confirm(L"Save as Custom Terrain", format(L"There is custom terrain named \"%ls\" already. Replace it?", widen(old.name).c_str()),
                     L"Replace"))
            return;
        t.folder = old.folder;
    }
    std::string error;
    if (!pfe::writeCustomTerrain(root, t, error)) return message(L"Save as Custom Terrain", widen(error), true);
    if (!old.file.empty() && old.file != t.file) {
        std::error_code ec;
        std::filesystem::remove(old.file, ec);
    }
    customTerrainChanged();
    app().main->showPanel("customTerrain");
    app().status(format(L"Saved \"%ls\", %d x %d tiles.", widen(t.name).c_str(), t.width, t.height));
}

// ------------------------------------------------------------------ the brush on the map

void MapView::stampPress(int tx, int ty) {
    Editor* e = ed();
    drag_ = Drag::Stamp;
    e->BeginStampRun();
    int ox = 0, oy = 0;
    e->StampOrigin(tx, ty, ox, oy);
    if (e->PlaceStampAt(ox, oy)) app().mapStroke();
    else if (!e->last_refusal.empty()) app().status(widen(e->last_refusal), 1);
    lastX_ = tx, lastY_ = ty;
    invalidate();
}

void MapView::stampMove(int tx, int ty) {
    if (tx == lastX_ && ty == lastY_) return;
    lastX_ = tx, lastY_ = ty;
    Editor* e = ed();
    int ox = 0, oy = 0;
    e->StampOrigin(tx, ty, ox, oy);
    if (e->PlaceStampAt(ox, oy)) app().mapStroke();
    invalidate();
}

void MapView::stampEnd() {
    Editor* e = ed();
    if (!e) return;
    const int placed = e->stamp_run_placed();
    const int removed = e->EndStampRun();
    if (removed > 0)
        app().status(format(L"%ls removed: the new terrain could not hold them.", plural(removed, L"unit", L"units").c_str()), 1);
    else if (placed > 1)
        app().status(format(L"Placed %ls %d times.", widen(e->stamp().name).c_str(), placed));
    app().mapEdited();
}

void MapView::drawStamp(draw::Canvas& c) {
    Editor* e = ed();
    const Editor::StampBrush& s = e->stamp();
    if (s.w <= 0) return;
    // The picture is made once for each stamp held: a 64 x 64 one is four thousand tiles to draw.
    static std::shared_ptr<draw::Bitmap> pic;
    static std::string key;
    // In the art the map is drawn in: the Remastered tiles, up to the size they were cut for, when the chunks are.
    const bool hd = composedTilePx_ != PF_TILE_PX;
    std::string k = s.name + "/" + std::to_string(s.w) + "x" + std::to_string(s.h) + "/" + std::to_string(pf_map_tileset(map())) +
                    (hd ? "/hd" + std::to_string(composedTilePx_) : "");
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < s.tiles.size(); ++i) hash = (hash ^ (uint32_t(s.tiles[i]) * 2u + s.mask[i])) * 16777619u;
    k += "/" + std::to_string(hash);
    if (k != key || !pic) {
        const int tp = std::clamp(2048 / std::max(s.w, s.h), 4, hd ? composedTilePx_ : 32);
        pic = picture(s.w, s.h, s.tiles, s.mask, app().art(), tp, hd);
        key = k;
    }
    int ox = 0, oy = 0;
    e->StampOrigin(hoverX_, hoverY_, ox, oy);
    const Rect r = tileRect(ox, oy, s.w, s.h);
    if (pic) c.bitmap(*pic, {0, 0, pic->width(), pic->height()}, r, hd || pf_view_tile_px(view_) < pic->width() / std::max(1, s.w), 170);
    // Its shape: the edges between a tile in it and one that is not.
    const draw::Color line = draw::rgb(96, 220, 120);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            if (!s.has(x, y)) continue;
            const Rect t = tileRect(ox + x, oy + y, 1, 1);
            if (!s.has(x, y - 1)) c.line(t.left, t.top, t.right, t.top, line, 2);
            if (!s.has(x, y + 1)) c.line(t.left, t.bottom - 1, t.right, t.bottom - 1, line, 2);
            if (!s.has(x - 1, y)) c.line(t.left, t.top, t.left, t.bottom, line, 2);
            if (!s.has(x + 1, y)) c.line(t.right - 1, t.top, t.right - 1, t.bottom, line, 2);
        }
}

namespace {

void addCustomTerrainCommands() {
    defineCommand("customTerrain.save", "Save as Custom &Terrain...", "Edit", {}, [] { app().later(showSaveCustomTerrain); },
                  haveTerrainSelection);
    defineCommand("customTerrain.copyText", "Copy as Te&xt", "Edit", {}, copyAsText, haveTerrainSelection);
    defineCommand("view.customTerrain", "Show the &Custom Terrain", "View/&Panels", {}, [] { app().main->showPanel("customTerrain"); },
                  [] { return true; });
}

MoreCommands reg(addCustomTerrainCommands);

}  // namespace

}  // namespace pfapp
