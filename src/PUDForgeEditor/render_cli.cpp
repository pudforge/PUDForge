#include "render_cli.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace pfe {

namespace {

constexpr const char* kUsage =
    "usage: PUDForge --render <map.pud> [options]\n"
    "       PUDForge --tilesheet <0-3> [options]\n"
    "       PUDForge --version\n"
    "\n"
    "  --out <file.png>     output path (default render.png)\n"
    "  --tiles x,y,w,h      render only this tile rect (default whole map)\n"
    "  --scale <n>          integer pixel scale, 1 = one composed tile per tile\n"
    "  --art <classic|remastered>\n"
    "                       classic: the game's own 32 px artwork (default)\n"
    "                       remastered: Warcraft II Remastered's artwork, 64 or\n"
    "                       96 px a tile (needs Remastered on this computer)\n"
    "  --tile-px <n>        pixels a tile is composed at (default 32 classic,\n"
    "                       64 remastered; 96 is the sharpest remastered)\n"
    "  --width <px>         picture width; the height follows the map's shape\n"
    "  --height <px>        picture height; the width follows the map's shape\n"
    "  --size <w>x<h>       fit the picture inside w x h, keeping its shape\n"
    "  --no-units           terrain only\n"
    "  --grid               overlay a one-pixel tile grid\n"
    "  --overlay <0-3>      art / movement / regions / tiles\n"
    "  --data <dir>         Warcraft II folder (default: the usual search)\n"
    "  --columns <n>        tilesheet only: megatiles per row (default 16)\n"
    "\n"
    "Examples:\n"
    "  PUDForge --render map.pud --out map.png\n"
    "  PUDForge --render map.pud --art remastered --tile-px 96 --out map-hd.png\n"
    "  PUDForge --render map.pud --width 512 --out thumb.png\n"
    "\n"
    "Writes a PNG without creating a window. Exit status is non-zero on\n"
    "failure, so this is usable as a check.\n";

// "x,y,w,h", four whole numbers and a size above nothing.
bool parseRect(const std::string& text, RenderArgs& a) {
    int v[4] = {};
    const char* p = text.c_str();
    for (int i = 0; i < 4; ++i) {
        char* end = nullptr;
        const long n = std::strtol(p, &end, 10);
        if (end == p) return false;
        v[i] = int(n);
        p = end;
        if (i < 3) {
            if (*p != ',') return false;
            ++p;
        }
    }
    a.x = v[0], a.y = v[1], a.w = v[2], a.h = v[3];
    a.haveRect = a.w > 0 && a.h > 0;
    return a.haveRect;
}

}  // namespace

const char* renderUsage() { return kUsage; }

bool wantsRenderCli(const std::vector<std::string>& args) {
    for (const std::string& a : args)
        if (a == "--render" || a == "--tilesheet" || a == "--help" || a == "--version") return true;
    return false;
}

RenderCommand parseRenderCli(const std::vector<std::string>& args, const std::string& version) {
    RenderCommand c;
    RenderArgs& a = c.args;
    auto print = [&c](std::string text, int code) {
        c.kind = RenderCommand::Kind::Print, c.text = std::move(text), c.code = code;
        return c;
    };
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const bool hasValue = i + 1 < args.size();
        auto value = [&] { return args[++i]; };
        const bool takesValue = arg == "--render" || arg == "--tilesheet" || arg == "--out" || arg == "--data" || arg == "--scale" ||
                                arg == "--overlay" || arg == "--columns" || arg == "--tiles" || arg == "--art" || arg == "--tile-px" ||
                                arg == "--width" || arg == "--height" || arg == "--size";
        if (takesValue && !hasValue) return print(arg + " needs a value\n", 2);
        if (arg == "--help") return print(kUsage, 0);
        if (arg == "--version") return print("PUDForge " + version + " (core " + pf_version() + ")\n", 0);
        if (arg == "--render") a.map = value();
        else if (arg == "--tilesheet") a.tilesheet = std::atoi(value().c_str());
        else if (arg == "--out") a.out = value();
        else if (arg == "--data") a.data = value();
        else if (arg == "--scale") a.scale = std::atoi(value().c_str());
        else if (arg == "--overlay") a.overlay = std::atoi(value().c_str());
        else if (arg == "--columns") a.columns = std::atoi(value().c_str());
        else if (arg == "--art") {
            const std::string v = value();
            if (v == "classic") a.remastered = false;
            else if (v == "remastered" || v == "hd") a.remastered = true;
            else return print("--art wants classic or remastered\n", 2);
        } else if (arg == "--tile-px") a.tilePx = std::atoi(value().c_str());
        else if (arg == "--width") a.outW = std::atoi(value().c_str());
        else if (arg == "--height") a.outH = std::atoi(value().c_str());
        else if (arg == "--size") {
            if (std::sscanf(value().c_str(), "%dx%d", &a.outW, &a.outH) != 2 || a.outW <= 0 || a.outH <= 0)
                return print("--size wants <w>x<h>, both above 0\n", 2);
        } else if (arg == "--no-units") a.units = false;
        else if (arg == "--grid") a.grid = true;
        else if (arg == "--tiles") {
            if (!parseRect(value(), a)) return print("--tiles wants x,y,w,h with a positive size\n", 2);
        } else
            return print("unknown option " + arg + "\n\n" + kUsage, 2);
    }
    if (a.scale < 1 || a.scale > 8) return print("--scale wants 1 to 8\n", 2);
    if (a.tilePx != 0 && (a.tilePx < 8 || a.tilePx > 256)) return print("--tile-px wants 8 to 256\n", 2);
    if (a.outW < 0 || a.outH < 0 || a.outW > 32768 || a.outH > 32768) return print("--width and --height want 1 to 32768\n", 2);
    c.kind = RenderCommand::Kind::Run;
    return c;
}

int renderTilePx(const RenderArgs& a, int mapCols, int mapRows) {
    if (a.tilePx > 0) return a.tilePx;
    if (!a.remastered) return PF_TILE_PX;
    // The tile size the asked-for picture needs; 96 only when 64 would be stretched to reach it.
    int need = 0;
    if (a.outW > 0 && mapCols > 0) need = std::max(need, (a.outW + mapCols - 1) / mapCols);
    if (a.outH > 0 && mapRows > 0) need = std::max(need, (a.outH + mapRows - 1) / mapRows);
    return need * a.scale > 64 ? 96 : 64;
}

void fitSize(int w, int h, int wantW, int wantH, int& outW, int& outH) {
    outW = w, outH = h;
    if (w <= 0 || h <= 0 || (wantW <= 0 && wantH <= 0)) return;
    double k = 0;
    if (wantW > 0 && wantH > 0) k = std::min(double(wantW) / w, double(wantH) / h);
    else k = wantW > 0 ? double(wantW) / w : double(wantH) / h;
    outW = std::max(1, int(w * k + 0.5));
    outH = std::max(1, int(h * k + 0.5));
    if (wantW > 0) outW = std::min(outW, wantW);
    if (wantH > 0) outH = std::min(outH, wantH);
}

std::vector<uint32_t> resizePixels(const std::vector<uint32_t>& px, int w, int h, int ow, int oh) {
    if (ow == w && oh == h) return px;
    std::vector<uint32_t> out(size_t(ow) * size_t(oh));
    if (ow >= w && oh >= h) {  // bigger: the nearest
        for (int y = 0; y < oh; ++y) {
            const uint32_t* in = px.data() + size_t(int64_t(y) * h / oh) * size_t(w);
            uint32_t* row = out.data() + size_t(y) * size_t(ow);
            for (int x = 0; x < ow; ++x) row[x] = in[int64_t(x) * w / ow];
        }
        return out;
    }
    // Smaller (or smaller one way): each output pixel averages the source pixels whose centres fall in it, so no
    // source pixel is skipped and none counts twice.
    for (int y = 0; y < oh; ++y) {
        const int y0 = int(int64_t(y) * h / oh), y1 = std::max(y0 + 1, int(int64_t(y + 1) * h / oh));
        for (int x = 0; x < ow; ++x) {
            const int x0 = int(int64_t(x) * w / ow), x1 = std::max(x0 + 1, int(int64_t(x + 1) * w / ow));
            uint64_t sum[4] = {};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const uint32_t p = px[size_t(sy) * size_t(w) + size_t(sx)];
                    for (int c = 0; c < 4; ++c) sum[c] += (p >> (c * 8)) & 0xffu;
                }
            const uint64_t n = uint64_t(y1 - y0) * uint64_t(x1 - x0);
            uint32_t v = 0;
            for (int c = 0; c < 4; ++c) v |= uint32_t((sum[c] + n / 2) / n) << (c * 8);
            out[size_t(y) * size_t(ow) + size_t(x)] = v;
        }
    }
    return out;
}

std::vector<uint32_t> magnifyPixels(const std::vector<uint32_t>& px, int w, int h, int scale) {
    if (scale <= 1) return px;
    const int ow = w * scale, oh = h * scale;
    std::vector<uint32_t> out(size_t(ow) * size_t(oh));
    for (int y = 0; y < oh; ++y) {
        const uint32_t* in = px.data() + size_t(y / scale) * size_t(w);
        uint32_t* row = out.data() + size_t(y) * size_t(ow);
        for (int x = 0; x < ow; ++x) row[x] = in[x / scale];
    }
    return out;
}

bool composeMapImage(const pf_map* map, const MapImage& what, std::vector<uint32_t>& out, int& outW, int& outH) {
    if (!map || what.cols <= 0 || what.rows <= 0 || what.x0 < 0 || what.y0 < 0 || what.x0 + what.cols > pf_map_width(map) ||
        what.y0 + what.rows > pf_map_height(map) || what.scale < 1)
        return false;
    pf_render_options o{};
    o.x0 = what.x0, o.y0 = what.y0, o.cols = what.cols, o.rows = what.rows;
    o.art = what.art;
    o.sprites = what.sprites;
    o.overlay = what.overlay;
    o.grid = what.grid ? 1 : 0;
    o.placeholders = 1;
    o.vary_facing = 0;
    const int tp = what.tilePx > 0 ? what.tilePx : PF_TILE_PX;
    o.tile_px = tp;
    const int needed = pf_map_compose_region(map, &o, nullptr, 0);
    if (needed <= 0) return false;
    std::vector<uint32_t> px(static_cast<size_t>(needed));
    if (pf_map_compose_region(map, &o, px.data(), px.size()) != needed) return false;
    const int pw = what.cols * tp, ph = what.rows * tp;
    out = magnifyPixels(px, pw, ph, what.scale);
    outW = pw * what.scale, outH = ph * what.scale;
    return true;
}

bool composeTilesheet(const pf_tileset_art* art, int columns, int scale, std::vector<uint32_t>& out, int& outW, int& outH, int& count) {
    if (!art) return false;
    count = pf_tileset_art_megatile_count(art);
    if (columns <= 0) columns = 16;
    const int rows = (count + columns - 1) / columns;
    const int pw = columns * PF_TILE_PX, ph = rows * PF_TILE_PX;
    // Every megatile the tileset holds: the check that separates "the artwork decodes wrong" from "the map picks the
    // wrong tiles". The draw's last argument is the destination's stride, so each lands straight in its place.
    std::vector<uint32_t> sheet(size_t(pw) * size_t(ph), 0xff000000u);
    for (int i = 0; i < count; ++i) {
        const int ox = (i % columns) * PF_TILE_PX, oy = (i / columns) * PF_TILE_PX;
        pf_tileset_art_draw(art, i, sheet.data() + size_t(oy) * size_t(pw) + size_t(ox), pw);
    }
    out = magnifyPixels(sheet, pw, ph, scale);
    outW = pw * scale, outH = ph * scale;
    return true;
}

}  // namespace pfe
