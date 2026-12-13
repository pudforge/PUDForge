#include "unit_icons.h"

#include <algorithm>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "app.h"
#include "text.h"
#include "theme.h"

namespace pfapp {
namespace {

constexpr int kNeutral = 15;

struct Key {
    int type, owner, tileset;
    int kind;  // 0: the icon, 1: the sprite, 2: the Remastered sprite
    bool operator<(const Key& o) const {
        return std::tie(type, owner, tileset, kind) < std::tie(o.type, o.owner, o.tileset, o.kind);
    }
};

struct Cache {
    std::string folder;  // the game folder the pictures came from
    int hdGeneration = -1;  // and the Remastered artwork
    std::map<Key, UnitIcon> icons;
};
Cache& cache() {
    static Cache c;
    return c;
}

int tilesetOr(int tileset) {
    if (tileset >= 0 && tileset <= 3) return tileset;
    Document* d = app().doc();
    const int ts = d ? pf_map_tileset(d->map) : 0;
    return ts >= 0 && ts <= 3 ? ts : 0;
}

int ownerOr(int owner) { return owner >= 0 && owner < PF_PLAYER_COUNT ? owner : kNeutral; }

std::shared_ptr<ui::draw::Bitmap> rasterise(const pf_sprite* sprite, int frame, int owner, const pf_tileset_art* art) {
    const int w = pf_sprite_width(sprite), h = pf_sprite_height(sprite);
    if (w <= 0 || h <= 0 || frame >= pf_sprite_frame_count(sprite)) return nullptr;
    auto b = std::make_shared<ui::draw::Bitmap>(w, h);
    if (pf_sprite_draw(sprite, frame, owner, art, b->pixels()) != PF_OK) return nullptr;
    b->changed();
    return b;
}

// The middle square of a portrait: the game's are wider than tall, and a square cell wants the face, not the frame.
std::shared_ptr<ui::draw::Bitmap> middleSquare(const ui::draw::Bitmap& src) {
    const int side = std::min(src.width(), src.height());
    const int x0 = (src.width() - side) / 2, y0 = (src.height() - side) / 2;
    auto b = std::make_shared<ui::draw::Bitmap>(side, side);
    for (int y = 0; y < side; ++y) {
        const uint32_t* row = src.pixels() + size_t(y0 + y) * size_t(src.width()) + size_t(x0);
        std::copy(row, row + side, b->pixels() + size_t(y) * size_t(side));
    }
    b->opaque = std::all_of(b->pixels(), b->pixels() + size_t(side) * size_t(side), [](uint32_t p) { return (p >> 24) == 255; });
    b->changed();
    return b;
}

UnitIcon* cached(const Key& k) {
    Cache& c = cache();
    if (c.folder != app().data.folder() || c.hdGeneration != app().data.hdGeneration())
        c.icons.clear(), c.folder = app().data.folder(), c.hdGeneration = app().data.hdGeneration();
    auto it = c.icons.find(k);
    return it == c.icons.end() ? nullptr : &it->second;
}

}  // namespace

std::shared_ptr<ui::draw::Bitmap> unitSprite(int type, int owner, int tileset) {
    if (type < 0 || type >= PF_UNIT_COUNT) return nullptr;
    const Key k{type, ownerOr(owner), tilesetOr(tileset), 1};
    if (UnitIcon* hit = cached(k)) return hit->bitmap;
    // An empty answer is kept too: a unit whose artwork is missing must not be decoded again on every repaint.
    UnitIcon icon;
    if (app().data.ready()) {
        if (pf_sprite* s = app().data.openUnitSprite(type, k.tileset)) {
            icon.bitmap = rasterise(s, 0, k.owner, app().data.tileset(k.tileset));
            pf_sprite_free(s);
        }
    }
    return cache().icons.emplace(k, std::move(icon)).first->second.bitmap;
}

std::shared_ptr<ui::draw::Bitmap> unitSpriteHd(int type, int owner, int tileset, int* tilePx) {
    const pf_hd_cache* hd = app().data.hd();
    if (tilePx) *tilePx = hd ? pf_hd_cache_tile_px(hd) : 0;
    if (!hd || type < 0 || type >= PF_UNIT_COUNT) return nullptr;
    const Key k{type, ownerOr(owner), tilesetOr(tileset), 2};
    if (UnitIcon* hit = cached(k)) return hit->bitmap;
    UnitIcon icon;
    if (pf_sprite* s = pf_hd_cache_tileset_sprite(hd, type, k.tileset, k.owner, nullptr)) {
        icon.bitmap = rasterise(s, 0, k.owner, nullptr);
        pf_sprite_free(s);
    }
    return cache().icons.emplace(k, std::move(icon)).first->second.bitmap;
}

UnitIcon unitIcon(int type, int owner, int tileset) {
    if (type < 0 || type >= PF_UNIT_COUNT) return {};
    // Options > Unit art: the units as the map draws them, for the mapper who knows them by sight rather than by button.
    if (app().number("View/UnitArt", 0) == 1) {
        if (auto hd = unitSpriteHd(type, owner, tileset, nullptr)) return {hd, false, true};
        if (auto sprite = unitSprite(type, owner, tileset)) return {sprite, false};
    }
    const Key k{type, ownerOr(owner), tilesetOr(tileset), 0};
    if (UnitIcon* hit = cached(k)) return *hit;
    UnitIcon icon;
    const int frame = pf_unit_icon(type);
    // The Remastered icon, one cut out of the cache for this owner rather than a sheet built for them.
    if (frame >= 0 && app().data.hd())
        if (pf_sprite* hd = pf_hd_cache_portrait(app().data.hd(), k.tileset, frame, k.owner, nullptr)) {
            if (auto full = rasterise(hd, 0, k.owner, nullptr)) icon.bitmap = middleSquare(*full), icon.portrait = true, icon.smooth = true;
            pf_sprite_free(hd);
        }
    if (!icon.bitmap && frame >= 0 && app().data.ready()) {
        if (const pf_sprite* sheet = app().data.portraits(k.tileset))
            if (auto full = rasterise(sheet, frame, k.owner, app().data.tileset(k.tileset))) icon.bitmap = middleSquare(*full), icon.portrait = true;
    }
    if (!icon.bitmap) icon.bitmap = unitSprite(type, k.owner, k.tileset);
    return cache().icons.emplace(k, std::move(icon)).first->second;
}

void drawUnitIcon(ui::draw::Canvas& c, ui::draw::Rect box, int type, int owner, int tileset) {
    const UnitIcon icon = unitIcon(type, owner, tileset);
    if (!icon.bitmap || icon.bitmap->width() <= 0) {
        const char* name = pf_unit_name(type);
        c.text(box, name ? widen(name).substr(0, 2) : std::wstring(L"?"), ui::kit::theme().dim, ui::draw::kCenter | ui::draw::kMiddle);
        return;
    }
    ui::draw::Bitmap& b = *icon.bitmap;
    const int margin = icon.portrait ? 0 : ui::kit::px(2);
    const int cw = box.width() - 2 * margin, ch = box.height() - 2 * margin;
    if (cw <= 0 || ch <= 0) return;
    // Grown with hard edges so the game's pixel art stays crisp; shrunk smoothly so a big sprite stays legible.
    int dw = cw, dh = ch;
    if (b.width() * ch > b.height() * cw) dh = std::max(1, b.height() * cw / b.width());
    else dw = std::max(1, b.width() * ch / b.height());
    const bool grows = dw >= b.width() && !icon.smooth;
    const ui::draw::Rect dst{box.left + (box.width() - dw) / 2, box.top + (box.height() - dh) / 2, 0, 0};
    c.nearest(grows);
    c.bitmap(b, {0, 0, b.width(), b.height()}, {dst.left, dst.top, dst.left + dw, dst.top + dh}, !grows);
    c.nearest(false);
}

void forgetUnitIcons() { cache().icons.clear(); }

}  // namespace pfapp
