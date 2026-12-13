// A sprite's frames as a grid anyone can paint on, and the way back.
//
// The game's sheets are packed for the machine: frames trimmed, one unit's
// walk cycle scattered across an 8076x7644 image among seventeen others.
// Exporting lays one sprite out as it reads, a row per facing and a column per
// frame, each frame untrimmed at its place on its canvas; importing trims each
// cell back and packs the frames into the room the old ones leave. The artist
// keeps the grid; everything inside a cell is theirs. Pixels only: the folder,
// its PNGs and frames.json are PUDForgeEditor/mods/sprite_folder's.

#include <string>
#include <unordered_map>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

// Every animated unit the game ships divides by five, consecutive frames
// belonging to one facing (the knight's 70 are five of fourteen). Anything
// else is one row, which suits the one- and two-frame odds and ends.
void grid_shape(int frames, int& columns, int& rows) {
  if (frames > kGridFacings && frames % kGridFacings == 0) {
    columns = frames / kGridFacings;
    rows = kGridFacings;
  } else {
    columns = frames;
    rows = 1;
  }
}

bool export_grid(const Image& sheet, const SpriteAtlas& atlas, const std::string& prefix,
                 const std::string& suffix, int canvas_w, int canvas_h, GridExport& out,
                 std::string& error) {
  const std::vector<AtlasFrame> frames = atlas.sequence(prefix, suffix);
  if (frames.empty()) {
    error = "The sheet has no frames named " + prefix + "0" + suffix + " and up.";
    return false;
  }
  if (canvas_w <= 0 || canvas_h <= 0) {
    canvas_w = frames[0].canvas_w;
    canvas_h = frames[0].canvas_h;
    for (const AtlasFrame& f : frames) {
      if (f.canvas_w != canvas_w || f.canvas_h != canvas_h) {
        error = "Every frame needs the same canvas for a grid export. " + prefix +
                " uses a different one per frame.";
        return false;
      }
    }
  }

  int columns = 0, rows = 0;
  grid_shape(int(frames.size()), columns, rows);
  const int grid_rows = (int(frames.size()) + columns - 1) / columns;

  out.grid = Image::blank(columns * canvas_w, grid_rows * canvas_h, sheet.channels);
  for (size_t i = 0; i < frames.size(); i++) {
    const AtlasFrame& f = frames[i];
    const int cell_x = int(i) % columns * canvas_w;
    const int cell_y = int(i) / columns * canvas_h;
    draw_image(out.grid, sheet, f.rect.x, f.rect.y, f.rect.w, f.rect.h, cell_x + f.offset_x,
               cell_y + f.offset_y);
  }
  out.columns = columns;
  out.rows = rows;
  out.frames = int(frames.size());
  out.canvas_w = canvas_w;
  out.canvas_h = canvas_h;
  return true;
}

namespace {

/// Where one frame's new pixels come from, and where they sit on its canvas.
struct FrameArt {
  int x, y, w, h, offset_x, offset_y;
};

/// Place a sprite's frames and write the table to match. Everything that is
/// not this sprite keeps its space reserved, so a frame shared with another
/// sprite is never trodden on. The sprite's old pixels stay where they lie:
/// nothing points at them, and clearing them costs a pass over the sheet to
/// no visible end.
bool pack(SpriteAtlas& atlas, const std::vector<AtlasFrame>& frames,
          const std::vector<FrameArt>& art, const Image& from, const Image& sheet, int canvas_w,
          int canvas_h, PackResult& out, std::string& error) {
  std::unordered_map<std::string, bool> mine;
  for (const AtlasFrame& f : frames) mine[f.name] = true;
  std::vector<Rect> occupied;
  for (const AtlasFrame& f : atlas.frames()) {
    if (!mine.count(f.name)) occupied.push_back(f.rect);
  }

  SheetSpace space(sheet.width, sheet.height, occupied);

  // Identical frames share one rectangle, as the game's own packing does: a
  // walk cycle that repeats a pose costs the sheet nothing.
  std::unordered_map<std::string, Rect> seen;
  struct Placed {
    Rect to;
    int from_x, from_y;
  };
  std::vector<Placed> placed;
  const size_t bpp = size_t(from.channels);

  for (size_t i = 0; i < frames.size(); i++) {
    const FrameArt& a = art[i];
    std::string key = std::to_string(a.w) + "x" + std::to_string(a.h) + ":";
    key.reserve(key.size() + size_t(a.w) * size_t(a.h) * bpp);
    for (int r = 0; r < a.h; r++) {
      const int y = a.y + r;
      if (y < 0 || y >= from.height || a.x < 0 || a.x + a.w > from.width) continue;
      key.append(reinterpret_cast<const char*>(from.px.data() + size_t(y) * from.stride() +
                                               size_t(a.x) * bpp),
                 size_t(a.w) * bpp);
    }

    Rect at;
    const auto found = seen.find(key);
    if (found != seen.end()) {
      at = found->second;
    } else {
      if (!space.place(a.w, a.h, at)) {
        error = "A frame " + std::to_string(a.w) + " wide does not fit a sheet " +
                std::to_string(sheet.width) + " wide.";
        return false;
      }
      seen.emplace(std::move(key), at);
      placed.push_back({at, a.x, a.y});
    }

    AtlasFrame written;
    written.name = frames[i].name;
    written.rect = at;
    written.offset_x = a.offset_x;
    written.offset_y = a.offset_y;
    written.canvas_w = canvas_w;
    written.canvas_h = canvas_h;
    atlas.write(written);
  }

  out.grew = space.height() > sheet.height;
  const int height = out.grew ? space.height() : sheet.height;
  if (out.grew) {
    out.sheet = Image::blank(sheet.width, height, sheet.channels);
    draw_image(out.sheet, sheet, 0, 0, sheet.width, sheet.height, 0, 0);
  } else {
    out.sheet = sheet;
  }
  for (const Placed& p : placed) {
    draw_image(out.sheet, from, p.from_x, p.from_y, p.to.w, p.to.h, p.to.x, p.to.y);
  }
  atlas.resize(out.sheet.width, out.sheet.height);
  out.frames = int(frames.size());
  out.width = out.sheet.width;
  out.height = out.sheet.height;
  return true;
}

}  // namespace

bool import_grid(SpriteAtlas& atlas, const Image& sheet, const Image& grid_in,
                 const std::string& prefix, const std::string& suffix,
                 const std::string& grid_name, PackResult& out, std::string& error) {
  const std::vector<AtlasFrame> existing = atlas.sequence(prefix, suffix);
  if (existing.empty()) {
    error = "The sheet has no " + prefix + " frames to replace.";
    return false;
  }
  const int canvas_w = existing[0].canvas_w;
  const int canvas_h = existing[0].canvas_h;
  int columns = 0, rows = 0;
  grid_shape(int(existing.size()), columns, rows);
  rows = (int(existing.size()) + columns - 1) / columns;

  if (grid_in.width != columns * canvas_w || grid_in.height != rows * canvas_h) {
    error = grid_name + " is " + std::to_string(grid_in.width) + " x " +
            std::to_string(grid_in.height) + ". It has to stay " +
            std::to_string(columns * canvas_w) + " x " + std::to_string(rows * canvas_h) + ": " +
            std::to_string(columns) + " across and " + std::to_string(rows) +
            " down, each cell " + std::to_string(canvas_w) + " x " + std::to_string(canvas_h) +
            ".";
    return false;
  }
  // A paint program may save a grey mask as colour, or the other way round;
  // what goes into the sheet has to be the sheet's own format.
  const Image grid = convert_image(grid_in, sheet.channels);

  std::vector<FrameArt> art;
  for (size_t i = 0; i < existing.size(); i++) {
    const int cell_x = int(i) % columns * canvas_w;
    const int cell_y = int(i) / columns * canvas_h;
    Rect bounds = content_bounds(grid, cell_x, cell_y, canvas_w, canvas_h);
    // A cell drawn empty is legitimate, and still needs a rectangle: the
    // table has no way to say "no picture".
    if (bounds.w == 0) bounds = Rect{0, 0, 1, 1};
    art.push_back({cell_x + bounds.x, cell_y + bounds.y, bounds.w, bounds.h, bounds.x, bounds.y});
  }
  return pack(atlas, existing, art, grid, sheet, canvas_w, canvas_h, out, error);
}

bool restore_sprite(SpriteAtlas& atlas, const Image& sheet, const SpriteAtlas& stock,
                    const Image& stock_sheet, const std::string& prefix,
                    const std::string& suffix, PackResult& out, std::string& error) {
  const std::vector<AtlasFrame> wanted = stock.sequence(prefix, suffix);
  if (wanted.empty()) {
    error = "The game's sheet has no " + prefix + " frames.";
    return false;
  }
  std::vector<FrameArt> art;
  for (const AtlasFrame& f : wanted) {
    art.push_back({f.rect.x, f.rect.y, f.rect.w, f.rect.h, f.offset_x, f.offset_y});
  }
  // The old rectangles cannot simply be reused: the import freed them, and
  // another sprite's import may since have taken them. So the stock art is
  // packed in afresh.
  return pack(atlas, wanted, art, convert_image(stock_sheet, sheet.channels), sheet,
              wanted[0].canvas_w, wanted[0].canvas_h, out, error);
}

}  // namespace w2r
}  // namespace pf
