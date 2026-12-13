#include "mods/art_edits.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "mods/path_safety.h"
#include "mods/sprite_folder.h"

namespace pfe::mods {
namespace fs = std::filesystem;

namespace {

struct AtlasFree {
    void operator()(pf_w2r_atlas* a) const { pf_w2r_atlas_free(a); }
};
struct ImageFree {
    void operator()(pf_w2r_image* i) const { pf_w2r_image_free(i); }
};
struct IndexFree {
    void operator()(pf_w2r_sprite_index* i) const { pf_w2r_sprite_index_free(i); }
};
using Atlas = std::unique_ptr<pf_w2r_atlas, AtlasFree>;
using Image = std::unique_ptr<pf_w2r_image, ImageFree>;
using Index = std::unique_ptr<pf_w2r_sprite_index, IndexFree>;

Atlas openAtlas(const std::string& json) {
    if (json.empty()) return nullptr;
    pf_status st = PF_OK;
    return Atlas(pf_w2r_atlas_open(json.data(), json.size(), &st));
}

Image openImage(const std::string& png) {
    if (png.empty()) return nullptr;
    return Image(pf_w2r_image_decode_png(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
}

std::string takeBuffer(uint8_t* b, size_t n) {
    std::string out(reinterpret_cast<const char*>(b), b ? n : 0);
    if (b) pf_buffer_free(b);
    return out;
}

// (the call first, then the length it wrote: arguments are evaluated in no set order)
std::string encodePng(const pf_w2r_image* image) {
    size_t n = 0;
    uint8_t* b = pf_w2r_image_encode_png(image, &n);
    return takeBuffer(b, n);
}

std::string atlasJson(const pf_w2r_atlas* atlas) {
    size_t n = 0;
    uint8_t* b = pf_w2r_atlas_json(atlas, &n);
    return takeBuffer(b, n);
}

// The bytes a write of `path` earlier in this action left, else the project's, else the game's.
bool current(const ModProject& project, const GameFiles& game, const std::vector<ArtWrite>& pending, const std::string& path, std::string& bytes) {
    for (auto it = pending.rbegin(); it != pending.rend(); ++it)
        if (it->path == path) return bytes = it->bytes, true;
    return readProjectOrStock(project, game, path, bytes);
}

void put(std::vector<ArtWrite>& out, const std::string& path, std::string bytes) {
    for (ArtWrite& w : out)
        if (w.path == path) {
            w.bytes = std::move(bytes);
            return;
        }
    out.push_back({path, std::move(bytes)});
}

std::string lower(std::string s) {
    for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

bool endsWith(const std::string& s, const char* tail) {
    const std::string t = tail;
    return s.size() >= t.size() && lower(s.substr(s.size() - t.size())) == t;
}

struct IconSheet {
    const char* json;
    const char* png;
    const char* suffix;
};
const IconSheet kFace{PF_W2R_ICON_FACE_JSON, PF_W2R_ICON_FACE_IMAGE, ""};
const IconSheet kMask{PF_W2R_ICON_MASK_JSON, PF_W2R_ICON_MASK_IMAGE, PF_W2R_ICON_MASK_SUFFIX};

// The icon's own rectangles (the game's) in each tileset.
std::vector<pf_w2r_rect> ownRects(const pf_w2r_atlas* stock, const char* suffix, int id) {
    std::vector<pf_w2r_rect> out;
    for (int t = 0; t < pf_w2r_icon_tileset_count(); ++t) {
        pf_w2r_rect r{};
        if (pf_w2r_icon_rect(stock, suffix, pf_w2r_icon_tileset(t), id, &r)) out.push_back(r);
    }
    return out;
}

// Points the icon's frames back at its own art in one sheet's table; writes the table when that changed anything.
bool restoreFrames(const ModProject& project, const GameFiles& game, const IconSheet& sheet, int id, std::vector<ArtWrite>& out) {
    std::string mineJson, stockJson;
    if (!current(project, game, out, sheet.json, mineJson) || !game.readStock(sheet.json, stockJson)) return false;
    Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
    if (!mine || !stock) return false;
    if (pf_w2r_icon_restore(mine.get(), sheet.suffix, stock.get(), id) > 0) put(out, sheet.json, atlasJson(mine.get()));
    return true;
}

}  // namespace

namespace {

// A sheet or a frame table written back can say what the game's says in other bytes (an encoder's, an indent's):
// that is the game's file again, so the game's bytes, which writeOrDropOverride then drops (DAT-88).
bool sameAsStock(const std::string& path, const std::string& bytes, const std::string& stock) {
    if (endsWith(path, ".png")) {
        Image a = openImage(bytes), b = openImage(stock);
        if (!a || !b) return false;
        const int w = pf_w2r_image_width(a.get()), h = pf_w2r_image_height(a.get());
        return w == pf_w2r_image_width(b.get()) && h == pf_w2r_image_height(b.get()) &&
               pf_w2r_image_channels(a.get()) == pf_w2r_image_channels(b.get()) && pf_w2r_image_same_area(a.get(), b.get(), {0, 0, w, h});
    }
    if (!endsWith(path, ".json")) return false;
    if (lower(path) == lower(PF_W2R_SPRITE_INDEX_PATH)) {
        pf_status st = PF_OK;
        Index a(pf_w2r_sprite_index_open(bytes.data(), bytes.size(), &st)), b(pf_w2r_sprite_index_open(stock.data(), stock.size(), &st));
        if (!a || !b) return false;
        size_t n = 0, m = 0;
        uint8_t* x = pf_w2r_sprite_index_json(a.get(), &n);
        uint8_t* y = pf_w2r_sprite_index_json(b.get(), &m);
        return takeBuffer(x, n) == takeBuffer(y, m);
    }
    Atlas a = openAtlas(bytes), b = openAtlas(stock);
    return a && b && pf_w2r_atlas_frame_count(a.get()) == pf_w2r_atlas_frame_count(b.get()) &&
           pf_w2r_atlas_width(a.get()) == pf_w2r_atlas_width(b.get()) && pf_w2r_atlas_height(a.get()) == pf_w2r_atlas_height(b.get()) &&
           pf_w2r_atlas_changed_frames(a.get(), b.get(), nullptr, 0) == 0;
}

}  // namespace

bool writeArt(ModProject& project, const GameFiles& game, const std::vector<ArtWrite>& writes, std::string& error) {
    for (const ArtWrite& w : writes) {
        bool kept = false;
        std::string stock;
        const bool settled = game.readStock(w.path, stock) && stock != w.bytes && sameAsStock(w.path, w.bytes, stock);
        if (!writeOrDropOverride(project, game, w.path, settled ? stock : w.bytes, kept, error)) return false;
    }
    return true;
}

bool pictureFromImage(const pf_w2r_image* image, RgbaPicture& out) {
    if (!image) return false;
    Image rgba(pf_w2r_image_convert(image, 4));
    if (!rgba) return false;
    out.width = pf_w2r_image_width(rgba.get());
    out.height = pf_w2r_image_height(rgba.get());
    const uint8_t* px = pf_w2r_image_pixels(rgba.get());
    out.pixels.resize(size_t(out.width) * size_t(out.height));
    for (size_t i = 0; i < out.pixels.size(); ++i)
        out.pixels[i] = uint32_t(px[i * 4]) | uint32_t(px[i * 4 + 1]) << 8 | uint32_t(px[i * 4 + 2]) << 16 | uint32_t(px[i * 4 + 3]) << 24;
    return out.width > 0 && out.height > 0;
}

// ------------------------------------------------------------------ icons

std::vector<int> iconIds(const ModProject& project, const GameFiles& game) {
    std::string json;
    if (!game.readStock(kFace.json, json) && !readProjectOrStock(project, game, kFace.json, json)) return {};
    Atlas atlas = openAtlas(json);
    if (!atlas) return {};
    std::vector<int> ids(size_t(std::max(0, pf_w2r_icon_ids(atlas.get(), "", nullptr, 0))));
    if (!ids.empty()) ids.resize(size_t(pf_w2r_icon_ids(atlas.get(), "", ids.data(), int(ids.size()))));
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::string iconUnits(int id) {
    std::string out;
    std::set<std::string> seen;
    for (int u = 0; u < pf_w2r_icon_unit_count(); ++u) {
        if (pf_w2r_icon_for_unit(u) != id) continue;
        const char* n = pf_unit_name(u);
        // (the table's placeholder rows name no unit anyone sees)
        if (!n || !*n || std::string(n).rfind("Unused", 0) == 0 || !seen.insert(n).second) continue;
        out += (out.empty() ? "" : ", ") + std::string(n);
    }
    return out;
}

int iconDrawnBy(const ModProject& project, const GameFiles& game, int id) {
    std::string mineJson, stockJson;
    if (!readProjectOrStock(project, game, kFace.json, mineJson) || !game.readStock(kFace.json, stockJson)) return id;
    Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
    if (!mine || !stock) return id;
    const char* ts = pf_w2r_icon_tileset(0);
    pf_w2r_rect now{}, own{};
    if (!pf_w2r_icon_rect(mine.get(), "", ts, id, &now) || !pf_w2r_icon_rect(stock.get(), "", ts, id, &own)) return id;
    auto same = [](const pf_w2r_rect& a, const pf_w2r_rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; };
    if (same(now, own)) return id;
    for (int other : iconIds(project, game)) {
        pf_w2r_rect r{};
        if (pf_w2r_icon_rect(stock.get(), "", ts, other, &r) && same(r, now)) return other;
    }
    return id;
}

std::vector<int> changedIcons(const ModProject& project, const GameFiles& game) {
    std::set<int> out;
    for (const IconSheet* sheet : {&kFace, &kMask}) {
        std::string mineJson, stockJson;
        if (!project.hasOverride(sheet->json) || !readProjectOrStock(project, game, sheet->json, mineJson) || !game.readStock(sheet->json, stockJson)) continue;
        Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
        if (!mine || !stock) continue;
        std::vector<int> ids(512);
        ids.resize(size_t(std::min(512, pf_w2r_icon_changed(mine.get(), sheet->suffix, stock.get(), ids.data(), int(ids.size())))));
        out.insert(ids.begin(), ids.end());
    }
    // New pixels: only where the project has its own sheet, compared at each icon's own place.
    for (const IconSheet* sheet : {&kFace, &kMask}) {
        if (!project.hasOverride(sheet->png)) continue;
        std::string minePng, stockPng, stockJson;
        if (!readProjectOrStock(project, game, sheet->png, minePng) || !game.readStock(sheet->png, stockPng) || !game.readStock(sheet->json, stockJson)) continue;
        Image mine = openImage(minePng), stock = openImage(stockPng);
        Atlas atlas = openAtlas(stockJson);
        if (!mine || !stock || !atlas) continue;
        const bool sameSize = pf_w2r_image_width(mine.get()) == pf_w2r_image_width(stock.get()) &&
                              pf_w2r_image_height(mine.get()) == pf_w2r_image_height(stock.get());
        for (int id : iconIds(project, game))
            for (const pf_w2r_rect& r : ownRects(atlas.get(), sheet->suffix, id))
                if (!sameSize || !pf_w2r_image_same_area(mine.get(), stock.get(), r)) out.insert(id);
    }
    return std::vector<int>(out.begin(), out.end());
}

bool iconUseArt(const ModProject& project, const GameFiles& game, int id, int from, std::vector<ArtWrite>& out, std::string& error) {
    bool any = false;
    for (const IconSheet* sheet : {&kFace, &kMask}) {
        std::string mineJson, stockJson;
        if (!game.readStock(sheet->json, stockJson)) continue;  // (no mask sheet: the face alone)
        if (!current(project, game, out, sheet->json, mineJson)) continue;
        Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
        if (!mine || !stock) return error = std::string(sheet->json) + " is not a frame table this program reads.", false;
        if (pf_w2r_icon_remap(mine.get(), sheet->suffix, id, from, stock.get()) <= 0) continue;
        put(out, sheet->json, atlasJson(mine.get()));
        any = true;
    }
    if (!any) return error = "Icon " + std::to_string(id) + " already draws that art.", false;
    return true;
}

bool iconRestore(const ModProject& project, const GameFiles& game, int id, std::vector<ArtWrite>& out, std::string& error) {
    for (const IconSheet* sheet : {&kFace, &kMask}) {
        std::string stockJson;
        if (!game.readStock(sheet->json, stockJson)) continue;
        restoreFrames(project, game, *sheet, id, out);
        // The game's pixels back where the icon stands, when the project has its own sheet.
        if (!project.hasOverride(sheet->png)) continue;
        std::string minePng, stockPng;
        if (!current(project, game, out, sheet->png, minePng) || !game.readStock(sheet->png, stockPng)) continue;
        Image mine = openImage(minePng), stock = openImage(stockPng);
        Atlas atlas = openAtlas(stockJson);
        if (!mine || !stock || !atlas) return error = std::string(sheet->png) + " is not a picture this program reads.", false;
        std::vector<pf_w2r_rect> rects;
        std::vector<Image> cuts;
        for (const pf_w2r_rect& r : ownRects(atlas.get(), sheet->suffix, id)) {
            if (pf_w2r_image_same_area(mine.get(), stock.get(), r)) continue;
            cuts.emplace_back(pf_w2r_image_cut(stock.get(), r));
            rects.push_back(r);
        }
        if (rects.empty()) continue;
        std::vector<const pf_w2r_image*> pics;
        for (const Image& c : cuts) pics.push_back(c.get());
        pf_w2r_image_replace_frames(mine.get(), pics.data(), rects.data(), int(rects.size()));
        put(out, sheet->png, encodePng(mine.get()));
    }
    if (out.empty()) return error = "Icon " + std::to_string(id) + " is the game's already.", false;
    return true;
}

bool iconReplacePicture(const ModProject& project, const GameFiles& game, int id, const std::string& png, bool mask, std::vector<ArtWrite>& out,
                        std::string& error) {
    const IconSheet& sheet = mask ? kMask : kFace;
    Image picture = openImage(png);
    if (!picture) return error = "That file is not a PNG picture this program reads.", false;
    std::string stockJson, sheetPng;
    if (!game.readStock(sheet.json, stockJson)) return error = std::string("The game has no ") + sheet.json + ".", false;
    // The icon draws its own place again first: a picture drawn where a swapped icon points would land on the other icon.
    restoreFrames(project, game, kFace, id, out);
    restoreFrames(project, game, kMask, id, out);
    if (!current(project, game, out, sheet.png, sheetPng)) return error = std::string("The game has no ") + sheet.png + ".", false;
    Image image = openImage(sheetPng);
    Atlas atlas = openAtlas(stockJson);
    if (!image || !atlas) return error = std::string(sheet.png) + " is not a picture this program reads.", false;
    const std::vector<pf_w2r_rect> rects = ownRects(atlas.get(), sheet.suffix, id);
    if (rects.empty()) return error = "The sheet has no icon " + std::to_string(id) + ".", false;
    std::vector<const pf_w2r_image*> pics(rects.size(), picture.get());
    pf_w2r_image_replace_frames(image.get(), pics.data(), rects.data(), int(rects.size()));
    put(out, sheet.png, encodePng(image.get()));
    return true;
}

IconSheets::~IconSheets() { clear(); }

void IconSheets::clear() {
    if (face_) pf_w2r_atlas_free(face_), face_ = nullptr;
    if (mask_) pf_w2r_atlas_free(mask_), mask_ = nullptr;
    if (faceImage_) pf_w2r_image_free(faceImage_), faceImage_ = nullptr;
    if (maskImage_) pf_w2r_image_free(maskImage_), maskImage_ = nullptr;
}

bool IconSheets::load(const ModProject& project, const GameFiles& game, std::string& error) {
    clear();
    std::string json, png;
    if (!readProjectOrStock(project, game, kFace.json, json) || !readProjectOrStock(project, game, kFace.png, png))
        return error = "The game's portrait sheet (" + std::string(kFace.png) + ") is not there.", false;
    face_ = openAtlas(json).release();
    faceImage_ = openImage(png).release();
    if (readProjectOrStock(project, game, kMask.json, json) && readProjectOrStock(project, game, kMask.png, png)) {
        mask_ = openAtlas(json).release();
        maskImage_ = openImage(png).release();
    }
    if (!loaded()) return error = "The portrait sheet is not one this program reads.", false;
    return true;
}

bool IconSheets::picture(int id, int tileset, bool mask, RgbaPicture& out) const {
    const pf_w2r_atlas* atlas = mask ? mask_ : face_;
    const pf_w2r_image* image = mask ? maskImage_ : faceImage_;
    if (!atlas || !image || tileset < 0 || tileset >= pf_w2r_icon_tileset_count()) return false;
    pf_w2r_rect r{};
    if (!pf_w2r_icon_rect(atlas, mask ? PF_W2R_ICON_MASK_SUFFIX : "", pf_w2r_icon_tileset(tileset), id, &r)) return false;
    Image cut(pf_w2r_image_cut(image, r));
    return pictureFromImage(cut.get(), out);
}

// ------------------------------------------------------------------ sprites

namespace {

Index openIndex(const ModProject& project, const GameFiles& game) {
    std::string json;
    if (!readProjectOrStock(project, game, PF_W2R_SPRITE_INDEX_PATH, json)) return nullptr;
    pf_status st = PF_OK;
    return Index(pf_w2r_sprite_index_open(json.data(), json.size(), &st));
}

std::string indexString(int (*fn)(const pf_w2r_sprite_index*, const char*, char*, int), const pf_w2r_sprite_index* index, const char* path) {
    char buf[512] = {};
    return fn(index, path, buf, int(sizeof buf)) > 0 ? std::string(buf) : std::string();
}

std::string eraFile(const pf_w2r_sprite_index* index, const std::string& era, const std::string& group, int which) {
    char buf[512] = {};
    return pf_w2r_sprite_index_file(index, era.c_str(), group.c_str(), which, buf, int(sizeof buf)) > 0 ? std::string(buf) : std::string();
}

std::vector<std::string> erasOf(const pf_w2r_sprite_index* index) {
    std::vector<std::string> out;
    for (int i = 0; index && i < pf_w2r_sprite_index_era_count(index); ++i)
        if (const char* e = pf_w2r_sprite_index_era(index, i)) out.push_back(e);
    return out;
}

// One era's sheets of a sprite's group, by path; the bytes the project has (or this action wrote), else the game's.
struct EraSheets {
    std::string json, png, maskJson, maskPng;  // paths
};
EraSheets eraSheets(const pf_w2r_sprite_index* index, const std::string& era, const std::string& group) {
    return {eraFile(index, era, group, PF_W2R_ATLAS_JSON), eraFile(index, era, group, PF_W2R_ATLAS_IMAGE),
            eraFile(index, era, group, PF_W2R_ATLAS_MASK_JSON), eraFile(index, era, group, PF_W2R_ATLAS_MASK_IMAGE)};
}

bool readSheets(const ModProject& project, const GameFiles& game, const std::vector<ArtWrite>& pending, const EraSheets& s, SheetFiles& out) {
    out = SheetFiles{};
    if (s.json.empty() || !current(project, game, pending, s.json, out.atlasJson) || !current(project, game, pending, s.png, out.sheetPng)) return false;
    if (!s.maskJson.empty() && !s.maskPng.empty()) {
        current(project, game, pending, s.maskJson, out.maskJson);
        current(project, game, pending, s.maskPng, out.maskPng);
    }
    return true;
}

bool readStockSheets(const GameFiles& game, const EraSheets& s, SheetFiles& out) {
    out = SheetFiles{};
    if (s.json.empty() || !game.readStock(s.json, out.atlasJson) || !game.readStock(s.png, out.sheetPng)) return false;
    if (!s.maskJson.empty() && !s.maskPng.empty()) {
        game.readStock(s.maskJson, out.maskJson);
        game.readStock(s.maskPng, out.maskPng);
    }
    return true;
}

int sequenceLength(const std::string& json, const std::string& prefix) {
    Atlas atlas = openAtlas(json);
    return atlas ? pf_w2r_atlas_sequence(atlas.get(), prefix.c_str(), nullptr, nullptr, 0) : 0;
}

// The eras that draw the sprite, one per sheet (eras can share a sheet), in the index's order.
std::vector<std::pair<std::string, EraSheets>> drawingEras(const ModProject& project, const GameFiles& game, const pf_w2r_sprite_index* index,
                                                          const SpriteEntry& sprite) {
    std::vector<std::pair<std::string, EraSheets>> out;
    std::set<std::string> seen;
    for (const std::string& era : erasOf(index)) {
        EraSheets s = eraSheets(index, era, sprite.group);
        if (s.json.empty() || !seen.insert(lower(s.json)).second) continue;
        std::string json;
        if (!readProjectOrStock(project, game, s.json, json) || sequenceLength(json, sprite.prefix) <= 0) continue;
        out.push_back({era, s});
    }
    return out;
}

// Every frame of the sheet that is not the game's is one of the sprite's (an import's, or a copy that grew it).
bool onlySpriteChanged(const std::string& mineJson, const std::string& stockJson, const std::string& prefix) {
    Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
    if (!mine || !stock || pf_w2r_atlas_frame_count(mine.get()) != pf_w2r_atlas_frame_count(stock.get())) return false;
    const int n = pf_w2r_atlas_sequence(mine.get(), prefix.c_str(), nullptr, nullptr, 0);
    std::vector<int> seq(size_t(std::max(0, n)));
    if (!seq.empty()) pf_w2r_atlas_sequence(mine.get(), prefix.c_str(), nullptr, seq.data(), int(seq.size()));
    const int m = pf_w2r_atlas_changed_frames(mine.get(), stock.get(), nullptr, 0);
    std::vector<int> changed(size_t(std::max(0, m)));
    if (!changed.empty()) pf_w2r_atlas_changed_frames(mine.get(), stock.get(), changed.data(), int(changed.size()));
    const std::set<int> own(seq.begin(), seq.end());
    return std::all_of(changed.begin(), changed.end(), [&](int c) { return own.count(c) > 0; });
}

void putImport(std::vector<ArtWrite>& out, const EraSheets& s, const SpriteImport& r) {
    put(out, s.png, r.sheetPng);
    put(out, s.json, r.atlasJson);
    if (!r.maskPng.empty() && !s.maskPng.empty()) put(out, s.maskPng, r.maskPng);
    if (!r.maskJson.empty() && !s.maskJson.empty()) put(out, s.maskJson, r.maskJson);
}

}  // namespace

std::vector<SpriteEntry> listSprites(const ModProject& project, const GameFiles& game) {
    std::vector<SpriteEntry> out;
    Index index = openIndex(project, game);
    if (!index) return out;
    for (int i = 0; i < pf_w2r_sprite_index_count(index.get()); ++i) {
        const char* path = pf_w2r_sprite_index_path(index.get(), i);
        if (!path) continue;
        SpriteEntry e;
        e.path = path;
        char label[256] = {};
        e.label = pf_w2r_sprite_describe(path, label, int(sizeof label)) > 0 ? label : path;
        e.group = indexString(&pf_w2r_sprite_index_group, index.get(), path);
        e.prefix = indexString(&pf_w2r_sprite_index_prefix, index.get(), path);
        if (!e.group.empty() && !e.prefix.empty()) out.push_back(std::move(e));
    }
    return out;
}

std::vector<std::string> spriteEras(const ModProject& project, const GameFiles& game) {
    Index index = openIndex(project, game);
    return erasOf(index.get());
}

std::vector<std::string> spriteFiles(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era) {
    Index index = openIndex(project, game);
    if (!index) return {};
    const EraSheets s = eraSheets(index.get(), era, sprite.group);
    return {s.json, s.png, s.maskJson, s.maskPng};
}

bool spriteGrid(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era, RgbaPicture& out, int& frames) {
    Index index = openIndex(project, game);
    if (!index) return false;
    SheetFiles files;
    if (!readSheets(project, game, {}, eraSheets(index.get(), era, sprite.group), files)) return false;
    Atlas atlas = openAtlas(files.atlasJson);
    Image sheet = openImage(files.sheetPng);
    if (!atlas || !sheet) return false;
    pf_w2r_grid_info info{};
    char error[256] = {};
    Image grid(pf_w2r_grid_export(sheet.get(), atlas.get(), sprite.prefix.c_str(), nullptr, 0, 0, &info, error, int(sizeof error)));
    frames = info.frames;
    return grid && pictureFromImage(grid.get(), out);
}

bool spriteChanged(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite) {
    Index index = openIndex(project, game);
    if (!index) return false;
    // Pointed at another sprite's art.
    if (project.hasOverride(PF_W2R_SPRITE_INDEX_PATH)) {
        std::string stockJson;
        pf_status st = PF_OK;
        if (game.readStock(PF_W2R_SPRITE_INDEX_PATH, stockJson))
            if (Index stock = Index(pf_w2r_sprite_index_open(stockJson.data(), stockJson.size(), &st))) {
                const std::string a = indexString(&pf_w2r_sprite_index_prefix, index.get(), sprite.path.c_str());
                const std::string b = indexString(&pf_w2r_sprite_index_prefix, stock.get(), sprite.path.c_str());
                const std::string ga = indexString(&pf_w2r_sprite_index_group, index.get(), sprite.path.c_str());
                const std::string gb = indexString(&pf_w2r_sprite_index_group, stock.get(), sprite.path.c_str());
                if (a != b || ga != gb) return true;
            }
    }
    std::set<std::string> seen;
    for (const std::string& era : erasOf(index.get())) {
        const EraSheets s = eraSheets(index.get(), era, sprite.group);
        if (s.json.empty() || !seen.insert(lower(s.json)).second || !project.hasOverride(s.json)) continue;
        std::string mineJson, stockJson;
        if (!readProjectOrStock(project, game, s.json, mineJson) || !game.readStock(s.json, stockJson)) continue;
        Atlas mine = openAtlas(mineJson), stock = openAtlas(stockJson);
        if (!mine || !stock) continue;
        const int n = pf_w2r_atlas_sequence(mine.get(), sprite.prefix.c_str(), nullptr, nullptr, 0);
        std::vector<int> seq(size_t(std::max(0, n)));
        if (!seq.empty()) pf_w2r_atlas_sequence(mine.get(), sprite.prefix.c_str(), nullptr, seq.data(), int(seq.size()));
        const int m = pf_w2r_atlas_changed_frames(mine.get(), stock.get(), nullptr, 0);
        std::vector<int> changed(size_t(std::max(0, m)));
        if (!changed.empty()) pf_w2r_atlas_changed_frames(mine.get(), stock.get(), changed.data(), int(changed.size()));
        const std::set<int> seqSet(seq.begin(), seq.end());
        for (int c : changed)
            if (seqSet.count(c)) return true;
        if (n != pf_w2r_atlas_sequence(stock.get(), sprite.prefix.c_str(), nullptr, nullptr, 0)) return true;
    }
    return false;
}

bool exportSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const std::string& era, const fs::path& folder,
                  std::string& written, std::string& error) {
    Index index = openIndex(project, game);
    if (!index) return error = "Art/hd/sprites.json is not there.", false;
    SheetFiles files;
    if (!readSheets(project, game, {}, eraSheets(index.get(), era, sprite.group), files))
        return error = sprite.label + " has no art in " + era + ".", false;
    SpriteExport out;
    if (!exportSpriteFolder(folder, sprite.path, sprite.group, sprite.prefix, files, out, error)) return false;
    written = std::to_string(out.frames) + " frames in " + std::to_string(out.columns) + " columns and " + std::to_string(out.rows) + " rows" +
              (out.mask ? ", with the team colour" : "");
    return true;
}

bool importSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, const fs::path& folder, std::vector<ArtWrite>& out,
                  std::vector<std::string>& report, std::string& error) {
    Index index = openIndex(project, game);
    if (!index) return error = "Art/hd/sprites.json is not there.", false;
    const auto eras = drawingEras(project, game, index.get(), sprite);
    if (eras.empty()) return error = sprite.label + " has no art to replace.", false;
    for (const auto& [era, sheets] : eras) {
        const auto from = spriteArtFolder(folder, era, int(eras.size()));
        if (!from) return error = "frames.json is not in that folder. Choose a folder that Export Art made.", false;
        SheetFiles files;
        if (!readSheets(project, game, out, sheets, files)) continue;
        SpriteImport r;
        if (!importSpriteFolder(*from, sprite.prefix, files, r, error)) return error = era + ": " + error, false;
        putImport(out, sheets, r);
        report.push_back(era + ": " + std::to_string(r.frames) + " frames" + (r.grew ? ", the sheet grew to " + std::to_string(r.height) + " rows" : ""));
    }
    return true;
}

bool restoreSprite(const ModProject& project, const GameFiles& game, const SpriteEntry& sprite, std::vector<ArtWrite>& out, std::string& error) {
    Index index = openIndex(project, game);
    if (!index) return error = "Art/hd/sprites.json is not there.", false;
    // Pointed at another sprite's art: point it back.
    if (project.hasOverride(PF_W2R_SPRITE_INDEX_PATH)) {
        std::string stockJson;
        pf_status st = PF_OK;
        if (game.readStock(PF_W2R_SPRITE_INDEX_PATH, stockJson))
            if (Index stock = Index(pf_w2r_sprite_index_open(stockJson.data(), stockJson.size(), &st)))
                if (pf_w2r_sprite_index_restore(index.get(), stock.get(), sprite.path.c_str()) > 0) {
                    size_t n = 0;
                    uint8_t* b = pf_w2r_sprite_index_json(index.get(), &n);
                    put(out, PF_W2R_SPRITE_INDEX_PATH, takeBuffer(b, n));
                }
    }
    std::set<std::string> seen;
    for (const std::string& era : erasOf(index.get())) {
        const EraSheets s = eraSheets(index.get(), era, sprite.group);
        if (s.json.empty() || !seen.insert(lower(s.json)).second || !project.hasOverride(s.json)) continue;
        SheetFiles mine, stock;
        if (!readSheets(project, game, out, s, mine) || !readStockSheets(game, s, stock)) continue;
        if (sequenceLength(stock.atlasJson, sprite.prefix) <= 0) continue;
        SpriteImport r;
        if (onlySpriteChanged(mine.atlasJson, stock.atlasJson, sprite.prefix)) {
            // The sheet's only changed sprite: the game's sheet whole, not one packed afresh with the art back in it.
            r.atlasJson = stock.atlasJson, r.sheetPng = stock.sheetPng;
            r.maskJson = stock.maskJson, r.maskPng = stock.maskPng;
        } else if (!pfe::restoreSprite(sprite.prefix, mine, stock, r, error)) {
            return error = era + ": " + error, false;
        }
        putImport(out, s, r);
    }
    if (out.empty()) return error = sprite.label + " is the game's already.", false;
    return true;
}

// ------------------------------------------------------------------ media

std::vector<MediaItem> listMedia() {
    std::vector<MediaItem> out;
    if (pf_w2r_pictures* p = pf_w2r_pictures_game()) {
        for (int i = 0; i < pf_w2r_pictures_count(p); ++i) {
            MediaItem m;
            m.kind = MediaKind::Picture;
            m.group = "Game pictures";
            m.label = pf_w2r_picture_label(p, i) ? pf_w2r_picture_label(p, i) : "?";
            const char* image = pf_w2r_picture_image(p, i);
            const char* frame = pf_w2r_picture_frame(p, i);
            const char* atlas = pf_w2r_picture_atlas(p, i);
            m.path = image ? image : "";
            m.frame = frame ? frame : "";
            m.atlas = atlas ? atlas : "";
            if (!m.path.empty()) out.push_back(m);
        }
        pf_w2r_pictures_free(p);
    }
    std::set<std::string> seen;
    auto cues = [&](pf_w2r_cues* c, const std::string& group, bool music) {
        if (!c) return;
        for (int i = 0; i < pf_w2r_cues_count(c); ++i)
            for (int f = 0; f < pf_w2r_cue_file_count(c, i); ++f) {
                const char* path = pf_w2r_cue_file_path(c, i, f);
                if (!path || !seen.insert(lower(path)).second) continue;  // (a cue two campaigns share: once)
                MediaItem m;
                m.kind = music ? MediaKind::Music : pf_w2r_cue_file_is_audio(c, i, f) ? MediaKind::Sound : MediaKind::Movie;
                m.group = group;
                m.label = pf_w2r_cue_label(c, i) ? pf_w2r_cue_label(c, i) : "?";
                const char* fl = pf_w2r_cue_file_label(c, i, f);
                if (pf_w2r_cue_file_count(c, i) > 1 && fl && *fl) m.label += std::string(" (") + fl + ")";
                m.note = pf_w2r_cue_note(c, i) ? pf_w2r_cue_note(c, i) : "";
                m.path = path;
                out.push_back(m);
            }
        pf_w2r_cues_free(c);
    };
    cues(pf_w2r_cues_global(), "Game", false);
    const std::pair<const char*, const char*> campaigns[] = {
        {"human", "Human campaign"}, {"orc", "Orc campaign"}, {"xhuman", "Human expansion"}, {"xorc", "Orc expansion"}};
    for (const auto& [id, name] : campaigns) cues(pf_w2r_cues_campaign(id), name, false);
    cues(pf_w2r_cues_music(), "Music", true);
    return out;
}

bool mediaChanged(const ModProject& project, const MediaItem& item) { return project.hasOverride(item.path); }

bool mediaPicture(const ModProject& project, const GameFiles& game, const MediaItem& item, RgbaPicture& out) {
    if (item.kind != MediaKind::Picture) return false;
    std::string png;
    if (!readProjectOrStock(project, game, item.path, png)) return false;
    Image image = openImage(png);
    if (!image) return false;
    if (item.frame.empty()) return pictureFromImage(image.get(), out);
    std::string json;
    if (!readProjectOrStock(project, game, item.atlas, json)) return false;
    Atlas atlas = openAtlas(json);
    pf_w2r_frame f{};
    if (!atlas || !pf_w2r_atlas_find(atlas.get(), item.frame.c_str(), &f)) return false;
    Image cut(pf_w2r_image_cut(image.get(), f.rect));
    return pictureFromImage(cut.get(), out);
}

bool mediaReplace(const ModProject& project, const GameFiles& game, const MediaItem& item, const fs::path& source, std::vector<ArtWrite>& out,
                  std::string& error) {
    std::string bytes;
    if (!readFileBytes(source, bytes)) return error = "Cannot read " + pathUtf8(source) + ".", false;
    switch (item.kind) {
    case MediaKind::Picture: {
        Image picture = openImage(bytes);
        if (!picture) return error = "That file is not a PNG picture this program reads.", false;
        std::string target;
        if (!readProjectOrStock(project, game, item.path, target)) return error = "The game has no " + item.path + ".", false;
        Image sheet = openImage(target);
        if (!sheet) return error = item.path + " is not a picture this program reads.", false;
        pf_w2r_rect r{0, 0, pf_w2r_image_width(sheet.get()), pf_w2r_image_height(sheet.get())};
        if (!item.frame.empty()) {
            std::string json;
            pf_w2r_frame f{};
            Atlas atlas = readProjectOrStock(project, game, item.atlas, json) ? openAtlas(json) : nullptr;
            if (!atlas || !pf_w2r_atlas_find(atlas.get(), item.frame.c_str(), &f)) return error = "The sheet has no frame " + item.frame + ".", false;
            r = f.rect;
        }
        // Scaled to the size the game shows and in the sheet's own format (a grey mask stays grey).
        const pf_w2r_image* pics[] = {picture.get()};
        pf_w2r_image_replace_frames(sheet.get(), pics, &r, 1);
        put(out, item.path, encodePng(sheet.get()));
        return true;
    }
    case MediaKind::Music:
    case MediaKind::Sound: {
        pf_wav_format f{};
        if (!pf_wav_describe(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), -1, &f))
            return error = "That file is not a plain PCM WAV, which is all the game plays.", false;
        put(out, item.path, bytes);
        return true;
    }
    case MediaKind::Movie:
        if (!endsWith(pathUtf8(source), ".webm")) return error = "The game plays its movies as WebM (.webm) files.", false;
        put(out, item.path, bytes);
        return true;
    }
    return false;
}

bool mediaRestore(const ModProject& project, const GameFiles& game, const MediaItem& item, std::vector<ArtWrite>& out, std::string& error) {
    if (item.frame.empty()) return true;  // a whole file: the override goes
    std::string mine, stock, json;
    if (!readProjectOrStock(project, game, item.path, mine) || !game.readStock(item.path, stock) || !game.readStock(item.atlas, json))
        return error = "The game has no " + item.path + ".", false;
    Image a = openImage(mine), b = openImage(stock);
    Atlas atlas = openAtlas(json);
    pf_w2r_frame f{};
    if (!a || !b || !atlas || !pf_w2r_atlas_find(atlas.get(), item.frame.c_str(), &f)) return error = item.path + " is not one this program reads.", false;
    Image cut(pf_w2r_image_cut(b.get(), f.rect));
    const pf_w2r_image* pics[] = {cut.get()};
    pf_w2r_image_replace_frames(a.get(), pics, &f.rect, 1);
    put(out, item.path, encodePng(a.get()));
    return true;
}

}  // namespace pfe::mods
