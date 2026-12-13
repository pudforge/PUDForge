#include "sprite_folder.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

#include "../file_write.h"
#include "../json.h"

namespace pfe {

namespace fs = std::filesystem;

namespace {

constexpr const char* kMaskSuffix = PF_W2R_GRID_MASK_SUFFIX;
constexpr int kErrorCap = 512;

struct AtlasFree {
    void operator()(pf_w2r_atlas* a) const { pf_w2r_atlas_free(a); }
};
struct ImageFree {
    void operator()(pf_w2r_image* i) const { pf_w2r_image_free(i); }
};
using AtlasPtr = std::unique_ptr<pf_w2r_atlas, AtlasFree>;
using ImagePtr = std::unique_ptr<pf_w2r_image, ImageFree>;

bool readBytes(const fs::path& file, std::string& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return bool(in) || in.eof();
}

AtlasPtr openAtlas(const std::string& json) { return AtlasPtr(pf_w2r_atlas_open(json.data(), json.size(), nullptr)); }

ImagePtr openImage(const std::string& png) {
    return ImagePtr(pf_w2r_image_decode_png(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
}

std::string takeBuffer(uint8_t* bytes, size_t length) {
    std::string out(reinterpret_cast<const char*>(bytes), length);
    pf_buffer_free(bytes);
    return out;
}

std::string encode(const pf_w2r_image* image) {
    size_t length = 0;
    uint8_t* bytes = pf_w2r_image_encode_png(image, &length);
    return bytes ? takeBuffer(bytes, length) : std::string();
}

std::string atlasJson(const pf_w2r_atlas* atlas) {
    size_t length = 0;
    uint8_t* bytes = pf_w2r_atlas_json(atlas, &length);
    return bytes ? takeBuffer(bytes, length) : std::string();
}

int sequenceLength(const pf_w2r_atlas* atlas, const std::string& prefix, const char* suffix) {
    return pf_w2r_atlas_sequence(atlas, prefix.c_str(), suffix, nullptr, 0);
}

bool fail(std::string& error, const std::string& message) {
    error = message;
    return false;
}

// System.Text.Json's default encoder: HTML-sensitive characters and everything past ASCII go out as \uXXXX, upper
// case, so a sidecar written here is byte for byte one RuneFoundry would have written.
std::string netQuote(const std::string& s) {
    std::string out = "\"";
    auto unit = [&out](unsigned v) {
        char b[8];
        std::snprintf(b, sizeof b, "\\u%04X", v & 0xffff);
        out += b;
    };
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            switch (c) {
            case '"': out += "\\u0022"; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '&': case '<': case '>': case '\'': case '+': case '`': unit(c); break;
            default:
                if (c < 0x20 || c == 0x7f) unit(c);
                else out += char(c);
            }
            ++i;
            continue;
        }
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        unsigned cp = extra == 3 ? c & 0x07 : extra == 2 ? c & 0x0F : c & 0x1F;
        if (extra == 0 || i + size_t(extra) >= s.size()) {
            unit(0xFFFD);   // a stray byte: what .NET substitutes for invalid UTF-8
            ++i;
            continue;
        }
        for (int k = 1; k <= extra; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3F);
        i += size_t(extra) + 1;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            unit(0xD800 + (cp >> 10));
            unit(0xDC00 + (cp & 0x3FF));
        } else {
            unit(cp);
        }
    }
    return out + "\"";
}

}  // namespace

std::string spriteStem(const std::string& prefix) {
    std::string stem = prefix;
    while (!stem.empty() && stem.back() == '_') stem.pop_back();
    return stem;
}

std::string spriteSidecarJson(const std::string& sprite, const std::string& atlas, const std::string& prefix,
                              int canvasW, int canvasH, int columns, int rows, int frames, const std::string& sheet,
                              const std::optional<std::string>& mask, int maskFrames) {
    const char* nl = "\r\n";
    std::string o = std::string("{") + nl;
    auto field = [&](const char* key, const std::string& value, bool last = false) {
        o += std::string("  \"") + key + "\": " + value + (last ? "" : ",") + nl;
    };
    field("sprite", netQuote(sprite));
    field("atlas", netQuote(atlas));
    field("prefix", netQuote(prefix));
    o += std::string("  \"canvas\": {") + nl + "    \"w\": " + std::to_string(canvasW) + "," + nl +
         "    \"h\": " + std::to_string(canvasH) + nl + "  }," + nl;
    field("columns", std::to_string(columns));
    field("rows", std::to_string(rows));
    field("frames", std::to_string(frames));
    field("sheet", netQuote(sheet));
    field("mask", mask ? netQuote(*mask) : "null");
    field("maskFrames", std::to_string(maskFrames));
    field("note",
          netQuote("Keep the grid: same cell size, same number of cells, one row per facing. "
                   "Everything inside a cell is yours. Straight (non-premultiplied) alpha."),
          true);
    return o + "}";
}

bool exportSpriteFolder(const fs::path& folder, const std::string& sprite, const std::string& atlasName,
                        const std::string& prefix, const SheetFiles& files, SpriteExport& out, std::string& error) {
    const AtlasPtr atlas = openAtlas(files.atlasJson);
    if (!atlas) return fail(error, "The sheet's frame table is not readable.");
    const ImagePtr sheet = openImage(files.sheetPng);
    if (!sheet) return fail(error, "The sheet is not a PNG this can read.");

    char message[kErrorCap] = {};
    pf_w2r_grid_info info{};
    const ImagePtr grid(pf_w2r_grid_export(sheet.get(), atlas.get(), prefix.c_str(), nullptr, 0, 0, &info, message,
                                           kErrorCap));
    if (!grid) return fail(error, message);

    // The mask is drawn on the sprite's canvas, not its own: a mask frame trimmed tighter than the picture has to
    // land where the picture is.
    ImagePtr maskGrid;
    int maskFrames = 0;
    if (files.hasMask()) {
        const AtlasPtr maskAtlas = openAtlas(files.maskJson);
        if (maskAtlas && sequenceLength(maskAtlas.get(), prefix, kMaskSuffix) > 0) {
            const ImagePtr maskSheet = openImage(files.maskPng);
            if (!maskSheet) return fail(error, "The team-colour sheet is not a PNG this can read.");
            pf_w2r_grid_info maskInfo{};
            maskGrid.reset(pf_w2r_grid_export(maskSheet.get(), maskAtlas.get(), prefix.c_str(), kMaskSuffix,
                                              info.canvas_w, info.canvas_h, &maskInfo, message, kErrorCap));
            if (!maskGrid) return fail(error, message);
            maskFrames = maskInfo.frames;
        }
    }

    std::error_code ec;
    fs::create_directories(folder, ec);
    const std::string stem = spriteStem(prefix);
    out.sheet = folder / (stem + ".png");
    if (!writeFile(out.sheet, encode(grid.get()), error)) return false;
    out.mask.reset();
    std::optional<std::string> maskName;
    if (maskGrid) {
        maskName = stem + kMaskSuffix + ".png";
        out.mask = folder / *maskName;
        if (!writeFile(*out.mask, encode(maskGrid.get()), error)) return false;
    }
    out.columns = info.columns;
    out.rows = info.rows;
    out.frames = info.frames;
    const std::string sidecar = spriteSidecarJson(sprite, atlasName, prefix, info.canvas_w, info.canvas_h,
                                                  info.columns, info.rows, info.frames, stem + ".png", maskName,
                                                  maskFrames);
    return writeFile(folder / kSpriteSidecar, sidecar, error);
}

bool importSpriteFolder(const fs::path& folder, const std::string& prefix, const SheetFiles& files, SpriteImport& out,
                        std::string& error) {
    std::string text;
    if (!readBytes(folder / kSpriteSidecar, text)) {
        return fail(error, std::string(kSpriteSidecar) + " is not in that folder. Import the folder an export wrote.");
    }
    JsonParser parser{text};
    const Json sidecar = parser.value();
    if (!parser.ok || sidecar.type != Json::Type::Object) {
        return fail(error, std::string(kSpriteSidecar) + " is not readable.");
    }

    // The prefix is the key the atlas files the frames under, not a label. Renaming it to match a new drawing breaks
    // the only link back to the sprite it came from, and "holds hut_, not rock_" does not say that; the sidecar
    // records where it came from, so the message can.
    const Json* had = sidecar.get("prefix");
    const bool hasPrefix = had && had->type == Json::Type::String;
    if (!hasPrefix || had->s != prefix) {
        const Json* from = sidecar.get("sprite");
        if (!from || from->type != Json::Type::String) {
            return fail(error, "That folder holds " + (hasPrefix ? had->s : std::string("something else")) +
                                   ", not " + prefix + ". Import it onto the sprite it was exported from.");
        }
        return fail(error, "That folder was exported from " + from->s + ", and this sprite files its frames under " +
                               prefix + ". Either select " + from->s + " instead, or, if you renamed \"prefix\" in " +
                               kSpriteSidecar + ", put it back to \"" + prefix + "\".");
    }

    struct Part {
        std::string pngOut, jsonOut;
        pf_w2r_pack_result result{};
    };
    auto rebuild = [&](const std::string& atlasJsonIn, const std::string& sheetPng, const std::string& name,
                       const char* suffix, Part& part) {
        std::string gridPng;
        if (!readBytes(folder / name, gridPng)) return fail(error, name + " is not in that folder.");
        const ImagePtr grid = openImage(gridPng);
        if (!grid) return fail(error, name + " is not a PNG this can read.");
        const AtlasPtr atlas = openAtlas(atlasJsonIn);
        if (!atlas) return fail(error, "The sheet's frame table is not readable.");
        const ImagePtr sheet = openImage(sheetPng);
        if (!sheet) return fail(error, "The sheet is not a PNG this can read.");
        char message[kErrorCap] = {};
        const ImagePtr packed(pf_w2r_grid_import(atlas.get(), sheet.get(), grid.get(), prefix.c_str(), suffix,
                                                 name.c_str(), &part.result, message, kErrorCap));
        if (!packed) return fail(error, message);
        part.pngOut = encode(packed.get());
        part.jsonOut = atlasJson(atlas.get());
        return true;
    };

    Part main;
    if (!rebuild(files.atlasJson, files.sheetPng, sidecar.str("sheet", spriteStem(prefix) + ".png"), nullptr, main)) {
        return false;
    }
    out = SpriteImport{};
    out.sheetPng = std::move(main.pngOut);
    out.atlasJson = std::move(main.jsonOut);
    out.frames = main.result.frames;
    out.width = main.result.width;
    out.height = main.result.height;
    out.grew = main.result.grew != 0;

    const Json* mask = sidecar.get("mask");
    if (files.hasMask() && mask && mask->type == Json::Type::String) {
        Part team;
        if (!rebuild(files.maskJson, files.maskPng, mask->s, kMaskSuffix, team)) return false;
        out.maskPng = std::move(team.pngOut);
        out.maskJson = std::move(team.jsonOut);
        out.maskFrames = team.result.frames;
    }
    return true;
}

bool restoreSprite(const std::string& prefix, const SheetFiles& mine, const SheetFiles& stock, SpriteImport& out,
                   std::string& error) {
    auto restoreOne = [&](const std::string& json, const std::string& png, const std::string& stockJson,
                          const std::string& stockPng, const char* suffix, std::string& pngOut,
                          std::string& jsonOut, pf_w2r_pack_result& result) {
        const AtlasPtr atlas = openAtlas(json);
        const AtlasPtr stockAtlas = openAtlas(stockJson);
        const ImagePtr sheet = openImage(png);
        const ImagePtr stockSheet = openImage(stockPng);
        if (!atlas || !stockAtlas || !sheet || !stockSheet) return fail(error, "A sheet or its frame table is not readable.");
        char message[kErrorCap] = {};
        const ImagePtr packed(pf_w2r_grid_restore(atlas.get(), sheet.get(), stockAtlas.get(), stockSheet.get(),
                                                  prefix.c_str(), suffix, &result, message, kErrorCap));
        if (!packed) return fail(error, message);
        pngOut = encode(packed.get());
        jsonOut = atlasJson(atlas.get());
        return true;
    };

    out = SpriteImport{};
    pf_w2r_pack_result result{};
    if (!restoreOne(mine.atlasJson, mine.sheetPng, stock.atlasJson, stock.sheetPng, nullptr, out.sheetPng,
                    out.atlasJson, result)) {
        return false;
    }
    out.frames = result.frames;
    out.width = result.width;
    out.height = result.height;
    out.grew = result.grew != 0;

    if (mine.hasMask() && stock.hasMask()) {
        const AtlasPtr stockMask = openAtlas(stock.maskJson);
        if (stockMask && sequenceLength(stockMask.get(), prefix, kMaskSuffix) > 0) {
            pf_w2r_pack_result maskResult{};
            if (!restoreOne(mine.maskJson, mine.maskPng, stock.maskJson, stock.maskPng, kMaskSuffix, out.maskPng,
                            out.maskJson, maskResult)) {
                return false;
            }
            out.maskFrames = maskResult.frames;
        }
    }
    return true;
}

// A sprite drawn once and meant for every season is the normal case; asking for four identical copies of it was
// RuneFoundry's idea, not the game's.
std::optional<fs::path> spriteArtFolder(const fs::path& root, const std::string& era, int eraCount) {
    std::error_code ec;
    const fs::path own = root / era;
    if (fs::is_regular_file(own / kSpriteSidecar, ec)) return own;
    if (fs::is_regular_file(root / kSpriteSidecar, ec)) return root;
    if (eraCount <= 1 || !fs::is_directory(root, ec)) return std::nullopt;
    // Sorted, so which folder answers does not depend on the order the file system lists them in.
    std::vector<fs::path> folders;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) folders.push_back(it->path());
    }
    std::sort(folders.begin(), folders.end());
    for (const fs::path& folder : folders) {
        if (fs::is_regular_file(folder / kSpriteSidecar, ec)) return folder;
    }
    return std::nullopt;
}

}  // namespace pfe
