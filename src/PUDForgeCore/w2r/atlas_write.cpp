// TexturePacker frame tables, read and written, and room on a full sheet.

#include <algorithm>

#include "../hd_art.hpp"
#include "w2r_art.hpp"

namespace pf {
namespace w2r {

std::unique_ptr<SpriteAtlas> SpriteAtlas::parse(const char* json, size_t length,
                                                std::string* error) {
  JsonPtr doc = parse_json(json, length);
  if (!doc || !doc->is_object()) {
    if (error) *error = "Not an atlas: the file is not a JSON object.";
    return nullptr;
  }
  JsonPtr frames = doc->get("frames");
  if (!frames || !frames->is_object()) {
    if (error) *error = "Not an atlas: it has no \"frames\".";
    return nullptr;
  }
  auto atlas = std::unique_ptr<SpriteAtlas>(new SpriteAtlas());
  atlas->doc_ = doc;
  atlas->frames_ = frames;
  for (size_t i = 0; i < frames->fields().size(); i++) {
    atlas->index_.emplace(frames->fields()[i].first, i);
  }
  return atlas;
}

std::unique_ptr<SpriteAtlas> SpriteAtlas::clone() const {
  auto copy = std::unique_ptr<SpriteAtlas>(new SpriteAtlas());
  copy->doc_ = doc_->clone();
  copy->frames_ = copy->doc_->get("frames");
  copy->index_ = index_;
  return copy;
}

int SpriteAtlas::width() const {
  const JsonPtr meta = doc_->get("meta");
  const JsonPtr size = meta ? meta->get("size") : nullptr;
  return size ? size->get_int("w", 0) : 0;
}

int SpriteAtlas::height() const {
  const JsonPtr meta = doc_->get("meta");
  const JsonPtr size = meta ? meta->get("size") : nullptr;
  return size ? size->get_int("h", 0) : 0;
}

bool SpriteAtlas::read(const JsonPtr& entry, const std::string& name, AtlasFrame& out) const {
  if (!entry || !entry->is_object()) return false;
  const JsonPtr box = entry->get("frame");
  if (!box || !box->is_object()) return false;
  int x = 0, y = 0, w = 0, h = 0;
  const JsonPtr jx = box->get("x"), jy = box->get("y"), jw = box->get("w"), jh = box->get("h");
  if (!jx || !jy || !jw || !jh || !jx->as_int(x) || !jy->as_int(y) || !jw->as_int(w) ||
      !jh->as_int(h)) {
    return false;
  }
  const JsonPtr source = entry->get("spriteSourceSize");
  const JsonPtr canvas = entry->get("sourceSize");
  out.name = name;
  out.rect = Rect{x, y, w, h};
  out.offset_x = source ? source->get_int("x", 0) : 0;
  out.offset_y = source ? source->get_int("y", 0) : 0;
  out.canvas_w = canvas ? canvas->get_int("w", w) : w;
  out.canvas_h = canvas ? canvas->get_int("h", h) : h;
  return true;
}

bool SpriteAtlas::frame_at(size_t index, AtlasFrame& out) const {
  if (index >= frames_->fields().size()) return false;
  const auto& field = frames_->fields()[index];
  return read(field.second, field.first, out);
}

bool SpriteAtlas::frame(const std::string& name, AtlasFrame& out) const {
  const auto it = index_.find(name);
  return it != index_.end() && frame_at(it->second, out);
}

std::vector<AtlasFrame> SpriteAtlas::frames() const {
  std::vector<AtlasFrame> out;
  out.reserve(frames_->fields().size());
  AtlasFrame frame;
  for (size_t i = 0; i < frames_->fields().size(); i++) {
    if (frame_at(i, frame)) out.push_back(frame);
  }
  return out;
}

std::vector<std::string> SpriteAtlas::sorted_names() const {
  std::vector<std::string> names;
  for (const auto& field : frames_->fields()) names.push_back(field.first);
  std::sort(names.begin(), names.end());
  return names;
}

JsonPtr SpriteAtlas::entry(const std::string& name) const {
  const auto it = index_.find(name);
  return it == index_.end() ? nullptr : frames_->fields()[it->second].second;
}

void SpriteAtlas::set_entry(const std::string& name, JsonPtr value) {
  const bool fresh = index_.find(name) == index_.end();
  frames_->set(name, std::move(value));
  if (fresh) index_.emplace(name, frames_->fields().size() - 1);
}

std::vector<AtlasFrame> SpriteAtlas::sequence(const std::string& prefix,
                                              const std::string& suffix) const {
  std::vector<AtlasFrame> out;
  AtlasFrame frame;
  for (int i = 0;; i++) {
    const std::string stem = prefix + std::to_string(i);
    if (!this->frame(stem + suffix, frame)) break;
    out.push_back(frame);

    // Counting alone stops at the first gap, so it found rock_0 and left the
    // five drawings that follow it (rock_0_f0 to _f4) out entirely: ninety
    // frames across the game's atlases are named this way. Sorted, because
    // the order is what the export grid and the import are laid out by.
    const std::string start = stem + "_";
    const std::string self = stem + suffix;
    std::vector<std::string> variants;
    for (const auto& field : frames_->fields()) {
      const std::string& name = field.first;
      if (name.size() < start.size() || name.compare(0, start.size(), start) != 0) continue;
      if (name.size() < suffix.size() ||
          name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
        continue;
      }
      if (name == self) continue;
      variants.push_back(name);
    }
    std::sort(variants.begin(), variants.end());
    for (const std::string& name : variants) {
      if (this->frame(name, frame)) out.push_back(frame);
    }
  }
  return out;
}

void SpriteAtlas::write(const AtlasFrame& frame) {
  auto rect = [](int x, int y, int w, int h) {
    JsonPtr o = JsonValue::make_object();
    o->set("x", JsonValue::make_int(x));
    o->set("y", JsonValue::make_int(y));
    o->set("w", JsonValue::make_int(w));
    o->set("h", JsonValue::make_int(h));
    return o;
  };
  JsonPtr entry = JsonValue::make_object();
  entry->set("frame", rect(frame.rect.x, frame.rect.y, frame.rect.w, frame.rect.h));
  // Never written true: no frame the game ships is rotated, so the path is
  // untested, and upright costs nothing but a little sheet area.
  entry->set("rotated", JsonValue::make_bool(false));
  entry->set("trimmed", JsonValue::make_bool(frame.trimmed()));
  entry->set("spriteSourceSize", rect(frame.offset_x, frame.offset_y, frame.rect.w, frame.rect.h));
  JsonPtr canvas = JsonValue::make_object();
  canvas->set("w", JsonValue::make_int(frame.canvas_w));
  canvas->set("h", JsonValue::make_int(frame.canvas_h));
  entry->set("sourceSize", canvas);
  set_entry(frame.name, entry);
}

void SpriteAtlas::resize(int width, int height) {
  const JsonPtr meta = doc_->get("meta");
  if (!meta || !meta->is_object()) return;
  JsonPtr size = JsonValue::make_object();
  size->set("w", JsonValue::make_int(width));
  size->set("h", JsonValue::make_int(height));
  meta->set("size", size);
}

std::string SpriteAtlas::to_json() const { return write_json(*doc_); }

void SpriteAtlas::to_hd(HdAtlas& out) const {
  out.width = width();
  out.height = height();
  out.frames.clear();
  for (size_t i = 0; i < frames_->fields().size(); i++) {
    AtlasFrame f;
    if (!frame_at(i, f)) continue;
    HdFrame hd;
    hd.key = f.name;
    hd.x = f.rect.x;
    hd.y = f.rect.y;
    hd.w = f.rect.w;
    hd.h = f.rect.h;
    hd.offset_x = f.offset_x;
    hd.offset_y = f.offset_y;
    hd.source_w = f.canvas_w;
    hd.source_h = f.canvas_h;
    const JsonPtr rotated = frames_->fields()[i].second->get("rotated");
    hd.rotated = rotated && rotated->kind() == JsonValue::Kind::Bool && rotated->boolean();
    out.frames.push_back(std::move(hd));
  }
}

std::vector<std::string> changed_frames(const SpriteAtlas& mine, const SpriteAtlas& stock) {
  std::vector<std::string> out;
  AtlasFrame was;
  for (const AtlasFrame& f : mine.frames()) {
    if (!stock.frame(f.name, was) || was.rect != f.rect || was.offset_x != f.offset_x ||
        was.offset_y != f.offset_y) {
      out.push_back(f.name);
    }
  }
  return out;
}

// -------------------------------------------------------------- SheetSpace

SheetSpace::SheetSpace(int width, int height, const std::vector<Rect>& occupied)
    : width_(width),
      columns_((width + kCell - 1) / kCell),
      rows_((height + kCell - 1) / kCell),
      taken_(size_t(columns_) * size_t(rows_), 0) {
  for (const Rect& r : occupied) take(r);
}

// No padding here: separation is the new frame's to ask for in place(), and
// charging it at both ends would keep frames twice as far apart as needed.
void SheetSpace::take(const Rect& r) {
  const int c0 = std::max(0, r.x / kCell);
  const int r0 = std::max(0, r.y / kCell);
  const int c1 = std::min(columns_, (r.x + r.w + kCell - 1) / kCell);
  const int r1 = std::min(rows_, (r.y + r.h + kCell - 1) / kCell);
  for (int row = r0; row < r1; row++) {
    for (int c = c0; c < c1; c++) taken_[size_t(row) * size_t(columns_) + size_t(c)] = 1;
  }
}

bool SheetSpace::place(int width, int height, Rect& out) {
  const int need_columns = (width + 2 * kPadding + kCell - 1) / kCell;
  const int need_rows = (height + 2 * kPadding + kCell - 1) / kCell;
  if (need_columns > columns_) return false;
  while (true) {
    int c = 0, r = 0;
    if (find(need_columns, need_rows, c, r)) {
      out = Rect{c * kCell + kPadding, r * kCell + kPadding, width, height};
      take(out);
      return true;
    }
    grow(need_rows);
  }
}

bool SheetSpace::find(int need_columns, int need_rows, int& column, int& row) const {
  // How far down each column stays clear, rebuilt row by row: a clear block
  // is found without rescanning it for every candidate position.
  std::vector<int> clear(size_t(columns_), 0);
  bool found = false;
  for (int r = rows_ - 1; r >= 0; r--) {
    for (int c = 0; c < columns_; c++) {
      clear[size_t(c)] = taken_[size_t(r) * size_t(columns_) + size_t(c)] ? 0 : clear[size_t(c)] + 1;
    }
    int run = 0;
    for (int c = 0; c < columns_; c++) {
      run = clear[size_t(c)] >= need_rows ? run + 1 : 0;
      // Kept rather than returned: rows are walked upwards, so the last match
      // is the highest, and filling from the top keeps the sheet from growing
      // while there are holes further up.
      if (run >= need_columns) {
        column = c - need_columns + 1;
        row = r;
        found = true;
      }
    }
  }
  return found;
}

void SheetSpace::grow(int extra_rows) {
  rows_ += std::max(extra_rows, 16);
  taken_.resize(size_t(columns_) * size_t(rows_), 0);
}

}  // namespace w2r
}  // namespace pf
